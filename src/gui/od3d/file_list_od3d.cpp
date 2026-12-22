/// @file
#include "file_list_od3d.hpp"

#include "perf_od3d.hpp"

#include <FreeRTOS.h>
#include <buddy/usb_ahead_od3d.hpp>
#include <common/heap.h>
#include <marlin_vars.hpp>
#include <timing.h>
#include <transfers/changed_path.hpp>
#include <transfers/monitor.hpp>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <utility>

// FatFS et dirent.h déclarent chacun un DIR : celui de FatFS est renommé, seul le montage est lu ici
#define DIR FATFS_DIR
#include <buddy/fatfs.h>
#undef DIR

namespace od3d::file_list {

namespace {

    constexpr const char *root = "/usb";
    constexpr auto by_date = FileSort::SortPolicy::BY_CRMOD_DATETIME;
    constexpr int few_kept = 8; ///< tas serré : la première page et deux rangées
    constexpr size_t work_reserve = 16 * 1024; ///< fenêtre de lecture entière, rendue en ~0,1 s
    constexpr size_t keep_reserve = 6 * 1024; ///< la liste serrée, le temps que la fenêtre soit rendue
    constexpr uint32_t slice_us = 10'000;
    /// Pendant une impression, la même tâche lit le G-code d'avance : des tranches courtes, espacées
    constexpr uint32_t printing_slice_us = 4'000;
    constexpr int32_t printing_pause_ms = 30;
    constexpr int32_t wanted_ms = 500; ///< après le dernier want()

    /// Liste gardée : pour chaque entrée, sa date et sa taille (4 octets chacune), ses drapeaux, son nom court et, s'il diffère,
    /// son nom long. Après les packed_count premières, le dernier fichier s'il n'en est pas (des dossiers seulement)
    enum Flags : uint8_t {
        folder = 1,
        one_name = 2,
    };
    char *packed = nullptr;
    int packed_count = 0;
    int packed_total = 0;
    bool packed_extra = false;
    uint16_t packed_mount = 0;
    uint32_t packed_changes = 0;

    uint32_t list_version = 1;
    bool failed = false; ///< la dernière lecture n'est pas allée au bout
    uint32_t retry_ms = 0; ///< pas de nouvelle lecture avant ; 0 : tout de suite
    uint32_t want_ms = 0;
    uint32_t slice_ms = 0; ///< fin de la dernière tranche

    Reading list; ///< la racine
    Reading *running = nullptr; ///< donné à la tâche de fond par next(), repris par collect()
    bool running_gently = false; ///< impression ou envoi en cours
    bool suspended = false; ///< de suspend() au prochain next() : pas de fenêtre à prendre pour la rendre aussitôt

    size_t window_bytes(int entries) {
        return sizeof(Window) + entries * (sizeof(FileSort::Entry) + sizeof(LazyDirViewBase::Index));
    }

    void forget_list() {
        if (packed) {
            free(packed);
            packed = nullptr;
            packed_count = packed_total = 0;
            packed_extra = false;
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

    std::optional<Item> item_at(int i) {
        if (state() != State::ready || i < 0 || i >= packed_count + packed_extra) {
            return std::nullopt;
        }
        Item item;
        for (const char *p = packed; i >= 0; --i) {
            p = unpack(p, item);
        }
        return item;
    }

    /// La fenêtre lue (« .. », puis les premières entrées) devient la liste gardée ; false : pas la place
    bool keep(const Window &view) {
        const int read = view.VisibleFilesCount() - 1;
        for (const int most : { max_kept, few_kept }) {
            const int n = std::min(read, most);
            bool has_file = false;
            size_t bytes = 1; // un dossier vide aussi se garde
            for (int i = 0; i < n; ++i) {
                const auto e = view.entry_at(i + 1);
                bytes += packed_size(e);
                has_file |= e.type == FileSort::EntryType::FILE;
            }
            const bool extra = !has_file && view.last_file().is_valid();
            if (extra) {
                bytes += packed_size(view.last_file());
            }
            // La fenêtre et l'ancienne liste sont rendues juste après
            const size_t left = xPortGetFreeHeapSize();
            if (left < bytes + keep_reserve || left + window_bytes(view.WindowSize()) < bytes + (most == max_kept ? heap_reserve : few_reserve)) {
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
            if (extra) {
                pack(at, view.last_file());
            }
            free(packed);
            packed = block;
            packed_count = n;
            packed_extra = extra;
            packed_total = view.TotalFilesCount() - 1;
            return true;
        }
        return false;
    }

    bool sending() {
        return transfers::Monitor::instance.id().has_value();
    }

    void retry(uint32_t ms) {
        retry_ms = ticks_ms() + ms;
        retry_ms += retry_ms == 0;
    }

    /// La racine est lue
    void publish() {
        if (list.failed()) {
            list_version += !failed;
            failed = true;
            retry(1000);
        } else if (list.changes() == usb_changes()) { // sinon un fichier est arrivé pendant la lecture : à recommencer
            if (keep(*list.window())) {
                failed = false;
                retry_ms = 0;
                packed_mount = list.mount();
                packed_changes = list.changes();
                ++list_version;
            } else {
                retry(2000);
            }
        }
        list.drop();
    }

    /// Prépare la lecture de la racine si la liste manque ou a changé
    void start_list() {
        if ((packed && fresh()) || (retry_ms && ticks_diff(ticks_ms(), retry_ms) < 0)) {
            return;
        }
        if (!list.put(Window::take(max_kept + 1, work_reserve, few_kept + 1, few_reserve))) { // « .. » en tête de la fenêtre
            return;
        }
        if (!list.window()) {
            retry(1000);
            return;
        }
        list.window()->begin(root, by_date);
        list.queue();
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

bool fresh() {
    return packed_changes == usb_changes();
}

bool busy() {
    return page.busy() || list.busy();
}

std::optional<Item> at(int i) {
    return i < packed_count ? item_at(i) : std::nullopt;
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

std::optional<Item> find(const char *path, bool maybe_old) {
    const size_t len = strlen(root);
    if (strncmp(path, root, len) != 0 || path[len] != '/' || (!maybe_old && !fresh())) {
        return std::nullopt;
    }
    for (int i = 0; const auto item = item_at(i); ++i) {
        if (!item->folder && strcmp(item->canonical, path + len + 1) == 0) {
            return item;
        }
    }
    return std::nullopt;
}

bool latest(std::span<char> path, std::span<char> name) {
    for (int i = 0; const auto item = item_at(i); ++i) {
        if (!item->folder) {
            snprintf(path.data(), path.size(), "%s/%s", root, item->canonical);
            strlcpy(name.data(), item->display, name.size());
            return true;
        }
    }
    return false;
}

// ---- Lecture en fond ----

void want() {
    want_ms = ticks_ms();
    want_ms += want_ms == 0;
}

void collect() {
    if (!running) {
        return;
    }
    Reading &r = *std::exchange(running, nullptr);
    slice_ms = ticks_ms();
    if (r.dropped) {
        r.dropped = r.pending = false;
        r.view.reset();
        return;
    }
    if (r.step == Window::Step::more) {
        return;
    }
    r.pending = false;
    r.error = r.step == Window::Step::error || r.read_mount == 0 || r.read_mount != usb_mount();
    perf::note(perf::Step::folder, r.start_ms, uint32_t(ticks_diff(slice_ms, r.start_ms)) * 1000, {});
    if (&r == &list) {
        publish();
    }
}

namespace {
    void give_back() {
        list.drop();
        if (page.busy()) {
            page.drop();
        }
    }
} // namespace

void suspend() {
    suspended = true;
    give_back();
}

bool next(bool printing) {
    suspended = false;
    if (!marlin_vars().media_inserted) {
        give_back();
        forget_list();
        failed = false;
        retry_ms = 0;
        return false;
    }
    if (packed && packed_mount != usb_mount()) {
        forget_list(); // une autre clé, ou la même qui a pu être modifiée ailleurs
        retry_ms = 0;
    }
    const bool upload = sending();
    if (printing || upload) {
        if (!want_ms || ticks_diff(ticks_ms(), want_ms) > wanted_ms) {
            give_back(); // l'écran qui attendait est fermé
            return false;
        }
        if (ticks_diff(ticks_ms(), slice_ms) < printing_pause_ms) {
            return false;
        }
    }
    if (upload) {
        list.drop(); // relue à la fin de l'envoi ; le dossier demandé, lui, s'ouvre
    } else if (!page.busy() && !list.busy()) {
        start_list();
    }
    running = page.busy() ? &page : list.busy() ? &list
                                                : nullptr;
    running_gently = printing || upload;
    return running;
}

void slice() {
    const usb_ahead::Scope ahead;
    running->step = running->view->read(running_gently ? printing_slice_us : slice_us);
    const uint16_t mount = usb_mount(); // l'ouverture du dossier monte la clé
    if (running->read_mount && running->read_mount != mount) {
        running->step = Window::Step::error; // une autre clé depuis le début
    }
    running->read_mount = mount;
}

bool Reading::put(Window::Ptr window) {
    if (dropped) {
        return false;
    }
    drop();
    if (dropped) {
        return false;
    }
    view = std::move(window);
    read_mount = 0;
    return true;
}

void Reading::queue() {
    pending = true;
    error = false;
    read_changes = usb_changes();
    start_ms = ticks_ms();
}

void Reading::drop() {
    error = false;
    if (running == this) {
        dropped = true;
        return;
    }
    pending = false;
    view.reset();
}

Window::Window(Entry *entries, Index *indices, int n) {
    files_data = entries;
    indices_data = indices;
    window_size = n;
    Clear();
}

Window::Step Window::read(uint32_t us) {
    const uint32_t start_us = ticks_us();
    Step s;
    do {
        s = step([this](const EntryRef &e) {
            if (e.type == EntryType::FILE && (!latest.is_valid() || less_by_time(e, latest))) {
                latest.CopyFrom(e);
            }
        });
    } while (s == Step::more && ticks_us() - start_us < us);
    return s;
}

Window::Ptr Window::take(int entries, size_t reserve, int fewer, size_t fewer_reserve) {
    static_assert(sizeof(Window) % alignof(Entry) == 0);
    if (suspended) {
        return nullptr;
    }
    if (sending()) { // la petite seulement (~2 Ko), et plus de tas laissé au réseau
        entries = fewer;
        reserve = fewer_reserve = work_reserve;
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
