/// @file
#include "thumb_od3d.hpp"

#include "file_list_od3d.hpp"
#include "perf_od3d.hpp"
#include "screen_files_od3d.hpp" // print_uses_usb
#include "spool_draw.hpp"
#include "theme_od3d.hpp"
#include "thumb_prep_od3d.hpp"
#include "thumbnail_od3d.hpp"

#include <buddy/usb_ahead_od3d.hpp>
#include <sys/stat.h>
#include <timing.h>
#include <utility>

namespace od3d {

using thumb_store::State;

namespace {
    /// Mesure (OD3D_UI.CSV, étape 6) : regarder et dessiner les images d'une même page font une seule ligne
    class Timed {
    public:
        ~Timed() {
            static uint32_t page_ms = 0;
            if (const uint32_t now = ticks_ms(); now - page_ms > 300) {
                page_ms = now;
            }
            perf::note(perf::Step::stored, page_ms, ticks_us() - from_us, {});
        }

    private:
        const uint32_t from_us = ticks_us();
    };
} // namespace

bool Thumb::Prep::busy() const {
    return thumb_prep::busy();
}

uint32_t Thumb::Prep::changes() const {
    return thumb_prep::changes();
}

State Thumb::Prep::state(print_info::FileInfo *info) const {
    const Timed timed;
    const State s = thumb_store::state(key, time, size, info);
    return s == State::absent && thumb_prep::off() ? State::no_image : s; // rien ne viendra : l'icône
}

void Thumb::show(const char *path, FileStamp stamp, print_info::FileInfo *info) {
    at.prep.key = thumb_store::key(path, stamp.time, stamp.bytes);
    at.prep.time = stamp.time;
    shown_ms = ticks_ms();
    at.look(info);
    Invalidate();
}

void Thumb::set_tint(const ThumbTint &colours) {
    if (!(tint == colours)) {
        tint = colours;
        Invalidate();
    }
}

bool Thumb::refresh(print_info::FileInfo *info) {
    return at.prep.key && at.refresh(info);
}

bool Thumb::ready() {
    return at.prep.key && at.ready();
}

bool Thumb::paint(Rect16 rect, uint16_t grey_rows, uint16_t first, uint16_t rows) {
    const Timed timed;
    const uint32_t since_ms = shown_ms;
    const bool done = ready() && thumb_store::draw(at.prep.key, at.prep.time, at.prep.size, rect, grey_rows, first, rows, tint);
    if (!done) {
        at.failed();
    } else if (std::exchange(shown_ms, 0) && (rounded || at.prep.size != ThumbSize::grid)) { // la grille note sa page entière
        perf::note_images(rounded ? perf::Step::preview_images : at.prep.size == ThumbSize::home ? perf::Step::home_images
                                                                                                 : perf::Step::print_images,
            since_ms);
    }
    return done;
}

void Thumb::unconditionalDraw() {
    covered = paint(GetRect());
    if (covered && rounded) {
        // style-debut: coins de l'image, fenêtre directe : le fond de la page sous l'arrondi de la case
        constexpr int r = style::radius_small;
        const Rect16 box = GetRect();
        for (int y = 0; y < r; ++y) {
            int n = 0;
            while (n < r && spool::corner_beyond_quarters(n, y, r)) {
                ++n;
            }
            for (const bool right : { false, true }) {
                for (const bool bottom : { false, true }) {
                    if (n) {
                        const Rect16 part(box.Left() + (right ? box.Width() - n : 0), box.Top() + (bottom ? box.Height() - 1 - y : y), n, 1);
                        draw_pixels(part, [&](int x, int) {
                            return spool::mix_quarters(style::thumb_back, theme::under(style::screen, part.Left() + x, part.Top()), spool::corner_beyond_quarters(right ? n - 1 - x : x, y, r));
                        });
                    }
                }
            }
        }
        // style-fin
    }
}

namespace {
    uint32_t known_path = 0; ///< dernier fichier dont un écran a donné la date (thumb_store::key(chemin, 0, 0))
    FileStamp known;
    uint32_t known_changes = 0; ///< file_list::usb_changes() d'alors : un envoi de plus, elle n'est plus sûre
} // namespace

void remember_stamp(const char *path, FileStamp stamp) {
    known_path = thumb_store::key(path, 0, 0);
    known = stamp;
    known_changes = file_list::usb_changes();
}

FileStamp remembered_stamp(const char *path) {
    return known_path == thumb_store::key(path, 0, 0) && known_changes == file_list::usb_changes() ? known : FileStamp {};
}

FileStamp file_stamp(const char *path) {
    if (const FileStamp stamp = remembered_stamp(path)) {
        return stamp;
    }
    if (const auto item = file_list::find(path)) {
        return { item->time, item->size };
    }
    return print_uses_usb() ? FileStamp {} : read_stamp(path);
}

FileStamp read_stamp(const char *path) {
    const usb_ahead::Scope ahead;
    struct stat st;
    return ::stat(path, &st) == 0 ? FileStamp { uint32_t(st.st_mtime), uint32_t(st.st_size) } : FileStamp {};
}

} // namespace od3d
