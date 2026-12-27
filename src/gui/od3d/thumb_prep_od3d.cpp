/// @file
#include "thumb_prep_od3d.hpp"

#include "file_list_od3d.hpp"
#include "perf_od3d.hpp"
#include "thumb_source_od3d.hpp"
#include "thumb_work_od3d.hpp"

#include <FreeRTOS.h>
#include <algorithm>
#include <common/async_job/async_job.hpp>
#include <common/data_exchange.hpp>
#include <common/marlin_vars.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <gui.hpp>
#include <heap.h>
#include <marlin_client.hpp>
#include <new>
#include <option/has_mmu2.h>
#include <option/has_touch.h>
#include <timing.h>
#include <transfers/monitor.hpp>
#include <utility>

#if HAS_MMU2()
    #include <feature/od3d/mmu_flash_od3d.hpp>
#endif
#if HAS_TOUCH()
    #include <hw/touchscreen/touchscreen.hpp>
#endif

namespace od3d::thumb_prep {

namespace {

    constexpr uint32_t slice_us = 10'000; ///< attente d'un départ d'impression pendant la lecture d'une image
    constexpr uint32_t rest_ms = 1000, rest_wanted_ms = 120; ///< sans geste, avant de lire ; l'écran attend une image
    constexpr uint32_t retry_ms = 2000, retry_max_ms = 64'000;

    /// À côté du bloc : le fichier de la clé (FILE, FIL), celui de la flash externe (lfs_file_t et ses 512 octets d'écriture)
    constexpr size_t files_bytes = 1400;
    /// Laissé au réseau : mbedTLS prend ses tampons avec repli, un manque de tas fait échouer une connexion, pas un écran
    /// bleu ; rien n'est pris pendant un envoi. Moins pour ce que l'écran attend et les 8 premiers fichiers : bloc de 6 Ko au plus,
    /// rendu en moins d'une seconde
    constexpr size_t reserve = 16 * 1024, reserve_wanted = 6 * 1024;

    using FileWork = Work<ThumbSource>;

    struct Wants {
        struct File {
            uint32_t key, time, bytes;
            uint16_t path; ///< place dans le texte qui suit le bloc
            ThumbSize size;
        };
        std::array<File, 8> files {};
        uint8_t count = 0, at = 0;
        char *text() { return reinterpret_cast<char *>(this + 1); }
        const File *current() const { return at < count ? &files[at] : nullptr; }
    };

    AsyncJob job;
    FileWork *work = nullptr; ///< à la tâche de fond tant que job.is_active()
    bool work_wanted = false;
    uint16_t work_mount = 0; ///< la clé où il lit
    uint32_t work_start_ms = 0, work_us = 0;
    Wants *wants = nullptr;
    uint32_t list_version = 0;
    uint8_t list_at = 0; ///< place dans turn()
    uint8_t unreadable = 0; ///< fois de suite, pour le même fichier
    uint32_t wait_from_ms = 0, wait_ms = 0; ///< nouvel essai
    uint32_t gesture_ms = 0;
    uint32_t finished = 0;

    void release() {
        if (work) {
            work->~FileWork();
            free(std::exchange(work, nullptr));
        }
    }

    void retry(uint32_t in_ms) {
        wait_from_ms = ticks_ms();
        wait_ms = in_ms;
    }

    /// Le travail fini : au suivant, ou nouvel essai
    void collect() {
        using Result = FileWork::Result;
        const Result result = work->result;
        if (result == Result::more) {
            return;
        }
        perf::note(perf::Step::ahead, work_start_ms, work_us, {});
        const bool next = result == Result::done;
        if (result == Result::unreadable) {
            perf::note_prep(perf::Prep::unreadable);
            ++unreadable; // au 3e essai, gardé sans image (give_up)
            retry(retry_ms);
        } else if (result == Result::refused) {
            perf::note_prep(perf::Prep::refused);
            retry(std::clamp(wait_ms * 2, retry_ms, retry_max_ms));
        } else {
            wait_ms = 0;
            if (work->written) {
                perf::note_prep(work->pictured ? perf::Prep::kept : perf::Prep::no_image);
            }
        }
        if (next) {
            unreadable = 0;
            ++finished;
            if (!work_wanted) {
                ++list_at;
            } else if (const auto *file = wants ? wants->current() : nullptr; file && file->key == work->key && (file->size != ThumbSize::grid) == work->big) {
                ++wants->at; // sinon l'écran attend autre chose depuis
            }
        }
        release();
    }

    constexpr size_t block_bytes(bool big) {
        return sizeof(FileWork) + FileWork::cells_bytes(big);
    }
    static_assert(sizeof(void *) > 4 || block_bytes(true) + files_bytes + 1024 <= 6 * 1024 + (print_info::max_tools - 5) * 48, "le mode serré tient dans 6 Ko (sur la carte ; INDX : 3 outils de plus dans FileInfo)");

    bool fits(bool big, size_t read_buffer, size_t left) {
        return xPortGetFreeHeapSize() >= block_bytes(big) + files_bytes + read_buffer + left;
    }

    /// Le prochain fichier ; false : rien à faire, ou pas de place au tas
    bool start(bool printing) {
        if (off()) {
            return false;
        }
        const Wants::File *file = wants ? wants->current() : nullptr;
        std::optional<file_list::Item> item;
        bool big = false;
        bool soon = file && !printing; // la réserve du mode serré
        if (file) {
            big = file->size != ThumbSize::grid;
        } else {
            int folders = 0;
            const int kept = file_list::kept();
            while (folders < kept && file_list::at(folders)->folder) {
                ++folders;
            }
            if (list_at >= 2 * (kept - folders)) {
                return false; // tout est prêt
            }
            const Turn t = turn(list_at, kept - folders);
            item = file_list::at(folders + t.file);
            big = t.big;
            soon = t.file < 8 && (!big || t.file == 0); // l'accueil, la première page et deux rangées : prêtes même tas serré
        }
        const size_t read_buffer = fits(big, 4096, reserve) ? 4096 : 1024;
        void *block = fits(big, read_buffer, soon ? reserve_wanted : reserve) ? malloc_fallible(block_bytes(big)) : nullptr;
        if (!block) {
            perf::note_prep(perf::Prep::no_heap);
            retry(retry_ms);
            return false;
        }
        work = new (block) FileWork(read_buffer, std::span(reinterpret_cast<thumb::Cell *>(static_cast<std::byte *>(block) + sizeof(FileWork)), FileWork::cells_bytes(big) / sizeof(thumb::Cell)));
        if (file) {
            strlcpy(work->path.data(), wants->text() + file->path, work->path.size());
        } else {
            snprintf(work->path.data(), work->path.size(), "/usb/%s", item->canonical);
        }
        work->time = file ? file->time : item->time;
        work->key = thumb_store::key(work->path.data(), work->time, file ? file->bytes : item->size);
        work->big = big;
        work->give_up = unreadable >= 2;
        for (uint8_t i = 0; wants && i < wants->count; ++i) {
            work->keep[i] = wants->files[i].key;
        }
        work_wanted = file;
        work_mount = file_list::usb_mount();
        work_start_ms = ticks_ms();
        work_us = 0;
        return true;
    }

} // namespace

void gui_step() {
#if HAS_TOUCH()
    if (touchscreen.held_point()) {
        pause();
    }
#endif
    const Wants::File *wanted = wants ? wants->current() : nullptr;
    const uint32_t now = ticks_ms();
    const bool rested = now - gesture_ms >= (wanted ? rest_wanted_ms : rest_ms);
    using marlin_server::State;
    const State state = marlin_vars().print_state;
    const bool printing = state != State::Idle && state != State::Finished && state != State::Aborted;
    if (job.is_active()) {
        return; // jamais attendue
    }
    file_list::collect();
    if (work) {
        collect();
        wanted = wants ? wants->current() : nullptr;
    }
    // Dès qu'un départ est demandé (printing, dès PrintPreviewInit), la clé et la tâche de fond sont à lui ; l'image de l'écran Impression
    // attend que l'impression soit partie (Printing : sa lecture d'avance est pleine), et rien n'est lu une fois qu'elle
    // imprime. De même pendant un envoi, une écriture du MMU, et si la clé n'est plus celle où le fichier est lu : regardé
    // avant chaque tranche, donc avant de garder
    const bool printing_image = wanted && wanted->size == ThumbSize::printing && (!work || work->key == wanted->key)
        && state == State::Printing && marlin_vars().max_printed_z.get() <= 0;
    bool stop = !marlin_vars().media_inserted || transfers::Monitor::instance.id().has_value() || (printing && !printing_image)
        || (work && work_mount != file_list::usb_mount())
        || (work && !rested && now - work_start_ms > 5000); // un fichier ouvert ne s'efface pas par le réseau
#if HAS_MMU2()
    stop = stop || mmu_flash::busy();
#endif
    if (list_version != file_list::version()) {
        list_version = file_list::version();
        list_at = 0;
        stop = true; // peut-être un fichier remplacé ou une autre clé : repris au tour suivant
    }
    // Un dossier d'abord, même sous un geste : l'interface n'attend pas. Pendant une impression, seulement si un écran l'attend
    bool folders = !printing || state == State::Printing || state == State::Paused;
#if HAS_MMU2()
    folders = folders && !mmu_flash::busy();
#endif
    if (!folders) {
        file_list::suspend();
    }
    const bool read_folder = folders && file_list::next(printing);
    if (stop) {
        if (work) {
            perf::note_prep(perf::Prep::stopped);
        }
        release();
        unreadable = 0;
    }
    if (read_folder) {
        job.issue([](AsyncJobExecutionControl &) { file_list::slice(); });
        return;
    }
    if (stop) {
        return;
    }
    if (!rested || now - wait_from_ms < wait_ms || (!work && !start(printing))) {
        return;
    }
    job.issue([](AsyncJobExecutionControl &) {
        const uint32_t from = ticks_us();
        data_exchange::set_thumb_guard(true);
        work->slice(slice_us);
        data_exchange::set_thumb_guard(false);
        work_us += ticks_us() - from;
    });
    if (wanted) {
        gui_reset_loop_timer(); // la tranche suivante sans attendre
    }
}

void want(std::span<const Want> visible) {
    const uint8_t count = std::min<size_t>(visible.size(), 8);
    std::array<Wants::File, 8> files {};
    uint16_t text = 0;
    bool same = count == (wants ? wants->count : 0);
    for (uint8_t i = 0; i < count; ++i) {
        const Want &w = visible[i];
        files[i] = { thumb_store::key(w.path, w.time, w.bytes), w.time, w.bytes, text, w.size };
        text += strlen(w.path) + 1;
        same = same && files[i].key == wants->files[i].key && files[i].size == wants->files[i].size;
    }
    if (same) {
        return;
    }
    free(std::exchange(wants, nullptr));
    unreadable = 0;
    wait_ms = 0;
    void *block = count ? malloc_fallible(sizeof(Wants) + text) : nullptr;
    if (!block) {
        return;
    }
    wants = new (block) Wants { files, count };
    for (uint8_t i = 0; i < count; ++i) {
        strcpy(wants->text() + files[i].path, visible[i].path);
    }
}

void pause() {
    gesture_ms = ticks_ms();
}

uint32_t changes() {
    return finished;
}

bool busy() {
    return thumb_store::writing();
}

bool off() {
    static const bool crashed = [] {
        const bool was_set = data_exchange::is_thumb_guard_set();
        data_exchange::set_thumb_guard(false);
        return was_set;
    }();
    return crashed;
}

} // namespace od3d::thumb_prep
