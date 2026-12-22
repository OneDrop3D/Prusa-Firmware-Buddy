/// @file
#include "file_list_od3d.hpp"

#include "perf_od3d.hpp"

#include <FreeRTOS.h>
#include <buddy/usb_ahead_od3d.hpp>
#include <common/heap.h>
#include <lfn.h>
#include <marlin_client.hpp>
#include <marlin_vars.hpp>
#include <screen_home.hpp>
#include <timing.h>
#include <transfers/changed_path.hpp>
#include <transfers/monitor.hpp>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <strings.h>
#include <utility>

// FatFS et dirent.h déclarent chacun un DIR : celui de FatFS est renommé, seul le montage est lu ici
#define DIR FATFS_DIR
#include <buddy/fatfs.h>
#undef DIR

namespace od3d::file_list {

namespace {

    constexpr const char *root = "/usb";
    constexpr int few_kept = 8; ///< tas serré : la première page et deux rangées
    // Réserves laissées au réseau : celles des caches de la grille pour ce qui reste pris, moins pour la lecture (~0,1 s)
    constexpr size_t reserve = 32 * 1024, few_reserve = 24 * 1024, work_reserve = 16 * 1024;
    constexpr uint32_t slice_us = 5000; ///< et la demande à la clé en cours : ~10 ms au plus

    /// Liste gardée : pour chaque entrée, sa date et sa taille (4 octets chacune), ses drapeaux, son nom court et, s'il diffère, son nom long
    enum Flags : uint8_t {
        folder = 1,
        one_name = 2,
    };
    char *packed = nullptr;
    int packed_count = 0;
    int packed_total = 0;
    uint16_t packed_mount = 0;
    uint32_t packed_changes = 0;

    uint32_t list_version = 1;
    bool failed = false; ///< la dernière lecture n'est pas allée au bout
    uint32_t shown_ms = 0; ///< dernière tranche demandée par un écran
    uint32_t retry_ms = 0; ///< pas de nouvelle lecture avant ; 0 : tout de suite

    /// Lecture en cours
    struct Work {
        Window::Ptr view;
        usb_ahead::Scope ahead;
        uint16_t mount = 0;
        uint32_t changes = 0;
        uint32_t start_ms = 0;
        uint32_t busy_us = 0;
        perf::Usb usb_before {};
    };
    std::optional<Work> work;

    size_t window_bytes(int entries) {
        return sizeof(Window) + entries * (sizeof(FileSort::Entry) + sizeof(LazyDirViewBase::Index));
    }

    void drop() {
        if (packed) {
            free(packed);
            packed = nullptr;
            packed_count = packed_total = 0;
            ++list_version;
        }
    }

    size_t packed_size(const FileSort::EntryRef &e) {
        const size_t canonical = strlen(e.canonical) + 1;
        return 2 * sizeof(uint32_t) + 1 + canonical + (strcmp(e.canonical, e.display.s) ? strlen(e.display.s) + 1 : 0);
    }

    char *pack(char *at, const FileSort::EntryRef &e) {
        const uint32_t numbers[] = { uint32_t(e.time), e.size };
        const bool same = strcmp(e.canonical, e.display.s) == 0;
        memcpy(at, numbers, sizeof(numbers));
        at += sizeof(numbers);
        *at++ = char((e.type == FileSort::EntryType::DIR ? folder : 0) | (same ? one_name : 0));
        at = stpcpy(at, e.canonical) + 1;
        return same ? at : stpcpy(at, e.display.s) + 1;
    }

    const char *unpack(const char *at, Item &out) {
        memcpy(&out.time, at, sizeof(out.time));
        at += sizeof(out.time);
        memcpy(&out.size, at, sizeof(out.size));
        at += sizeof(out.size);
        const uint8_t flags = uint8_t(*at++);
        out.folder = flags & folder;
        out.canonical = out.display = at;
        at += strlen(at) + 1;
        if (!(flags & one_name)) {
            out.display = at;
            at += strlen(at) + 1;
        }
        return at;
    }

    /// La fenêtre lue (« .. », puis les premières entrées) devient la liste gardée ; false : pas la place
    bool keep(const Window &view) {
        const int read = view.VisibleFilesCount() - 1;
        for (const int most : { max_kept, few_kept }) {
            const int n = std::min(read, most);
            size_t bytes = 1; // un dossier vide aussi se garde
            for (int i = 0; i < n; ++i) {
                bytes += packed_size(view.entry_at(i + 1));
            }
            // La fenêtre et l'ancienne liste sont rendues juste après
            const size_t left = xPortGetFreeHeapSize();
            if (left < bytes + work_reserve / 2 || left + window_bytes(view.WindowSize()) < bytes + (most == max_kept ? reserve : few_reserve)) {
                continue;
            }
            char *const block = static_cast<char *>(malloc_fallible(bytes));
            if (!block) {
                continue;
            }
            char *at = block;
            for (int i = 0; i < n; ++i) {
                at = pack(at, view.entry_at(i + 1));
            }
            free(packed);
            packed = block;
            packed_count = n;
            packed_total = view.TotalFilesCount() - 1;
            return true;
        }
        return false;
    }

    bool sending() {
        return transfers::Monitor::instance.id().has_value();
    }

    void wait(uint32_t ms) {
        work.reset();
        retry_ms = ticks_ms() + ms;
        retry_ms += retry_ms == 0;
    }

} // namespace

uint16_t usb_mount() {
    return USBHFatFS.fs_type ? USBHFatFS.id : 0;
}

uint32_t usb_changes() {
    return transfers::ChangedPath::instance.change_chain_hash(root);
}

State state() {
    if (!marlin_vars().media_inserted) {
        return State::no_usb;
    }
    if (packed && packed_mount == usb_mount()) {
        return State::ready;
    }
    return failed ? State::error : State::reading;
}

uint32_t version() {
    return list_version;
}

bool step(bool shown) {
    if (!marlin_vars().media_inserted) {
        work.reset();
        drop();
        failed = false;
        retry_ms = 0;
        return false;
    }
    if (packed && packed_mount != usb_mount()) {
        drop(); // une autre clé, ou la même qui a pu être modifiée ailleurs
        retry_ms = 0;
    }
    if (sending()) {
        work.reset();
        return false;
    }
    if (shown) {
        shown_ms = ticks_ms();
    } else if (marlin_client::is_printing()) {
        if (work && ticks_diff(ticks_ms(), shown_ms) > 500) {
            work.reset(); // l'écran qui l'attendait est fermé
        }
        return false;
    }
    if (!work) {
        if (packed && packed_changes == usb_changes()) {
            return false;
        }
        if (retry_ms && ticks_diff(ticks_ms(), retry_ms) < 0) {
            return false;
        }
        work.emplace();
        work->view = Window::take(max_kept + 1, work_reserve, few_kept + 1, work_reserve); // « .. » en tête de la fenêtre
        if (!work->view) {
            wait(1000);
            return false;
        }
        work->changes = usb_changes();
        work->start_ms = ticks_ms();
        work->usb_before = perf::usb;
        const uint32_t start_us = ticks_us();
        work->view->begin(root, FileSort::SortPolicy::BY_CRMOD_DATETIME);
        work->mount = usb_mount(); // l'ouverture monte la clé
        work->busy_us = ticks_us() - start_us;
        return true;
    }

    const uint32_t start_us = ticks_us();
    Window::Step s;
    do {
        s = work->view->step();
    } while (s == Window::Step::more && ticks_us() - start_us < slice_us);
    work->busy_us += ticks_us() - start_us;
    if (s == Window::Step::more) {
        return true;
    }
    perf::note(perf::Step::folder, work->start_ms, work->busy_us, perf::usb - work->usb_before);
    if (s == Window::Step::error || work->mount == 0 || work->mount != usb_mount()) {
        list_version += !failed;
        failed = true;
        wait(1000);
        return false;
    }
    if (work->changes != usb_changes()) {
        work.reset(); // un fichier est arrivé pendant la lecture
        return true;
    }
    failed = false;
    retry_ms = 0;
    if (keep(*work->view)) {
        packed_mount = work->mount;
        packed_changes = work->changes;
        ++list_version;
        work.reset();
    } else {
        wait(10'000); // tas serré : la grille lit elle-même
    }
    return false;
}

bool read_for(int32_t ms) {
    const uint32_t start_ms = ticks_ms();
    bool more;
    do {
        more = step(true);
    } while (more && ticks_diff(ticks_ms(), start_ms) < ms);
    return more;
}

std::optional<Item> at(int i) {
    if (state() != State::ready || i < 0 || i >= packed_count) {
        return std::nullopt;
    }
    Item item;
    for (const char *p = packed; i >= 0; --i) {
        p = unpack(p, item);
    }
    return item;
}

FileSort::EntryRef entry(const Item &item) {
    FileSort::EntryRef e;
    e.time = item.time;
    e.display = item.display;
    e.canonical = item.canonical;
    e.type = item.folder ? FileSort::EntryType::DIR : FileSort::EntryType::FILE;
    e.size = item.size;
    return e;
}

int kept() {
    return state() == State::ready ? packed_count : 0;
}

int total() {
    return state() == State::ready ? packed_total : 0;
}

std::optional<Item> find(const char *path) {
    const size_t len = strlen(root);
    if (strncmp(path, root, len) != 0 || path[len] != '/') {
        return std::nullopt;
    }
    for (int i = 0; const auto item = at(i); ++i) {
        if (!item->folder && strcmp(item->canonical, path + len + 1) == 0) {
            return item;
        }
    }
    return std::nullopt;
}

bool latest(std::span<char> path, std::span<char> name) {
    for (int i = 0; const auto item = at(i); ++i) {
        if (!item->folder) {
            snprintf(path.data(), path.size(), "%s/%s", root, item->canonical);
            strlcpy(name.data(), item->display, name.size());
            return true;
        }
    }
    // Plus de dossiers à la racine que d'entrées gardées, ou pas de place au tas pour la liste : cherché sur la clé
    if ((state() == State::ready ? total() <= kept() : state() != State::reading) || !screen_home_data_t::find_latest_gcode(path.data(), path.size())) {
        return false;
    }
    get_LFN(name.data(), name.size(), path.data());
    return true;
}

Window::Window(Entry *entries, Index *indices, int n) {
    files_data = entries;
    indices_data = indices;
    window_size = n;
    Clear();
}

Window::Ptr Window::take(int entries, size_t reserve, int fewer, size_t fewer_reserve) {
    static_assert(sizeof(Window) % alignof(Entry) == 0);
    if (sending()) {
        return nullptr; // comme heap_allows : le tas est au TLS
    }
    for (const auto &[n, left] : { std::pair { entries, reserve }, { fewer, fewer_reserve } }) {
        if (xPortGetFreeHeapSize() < window_bytes(n) + left) {
            continue;
        }
        if (void *const block = malloc_fallible(window_bytes(n))) {
            Entry *const data = reinterpret_cast<Entry *>(static_cast<std::byte *>(block) + sizeof(Window));
            std::uninitialized_default_construct_n(data, n);
            return Ptr(new (block) Window(data, reinterpret_cast<Index *>(data + n), n));
        }
    }
    return nullptr;
}

void Window::Free::operator()(Window *w) const {
    w->~Window();
    free(w);
}

} // namespace od3d::file_list
