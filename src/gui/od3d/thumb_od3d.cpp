/// @file
#include "thumb_od3d.hpp"

#include "file_list_od3d.hpp"
#include "perf_od3d.hpp"
#include "screen_files_od3d.hpp" // print_uses_usb
#include "spool_draw.hpp"
#include "theme_od3d.hpp"
#include "thumb_prep_od3d.hpp"
#include "thumbnail_od3d.hpp"

#include <sys/stat.h>
#include <timing.h>
#include <transfers/changed_path.hpp>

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

void Thumb::show(const char *path, uint32_t t, print_info::FileInfo *info) {
    key = thumb_store::key(path, t);
    time = t;
    look(info);
    Invalidate();
}

void Thumb::look(print_info::FileInfo *info) {
    if (thumb_prep::busy()) {
        state = State::absent; // la lire attendrait la fin d'un effacement (~50 ms, 400 au pire) : regardée au LOOP suivant
        seen = thumb_prep::changes() - 1;
        return;
    }
    const Timed timed;
    seen = thumb_prep::changes();
    state = thumb_store::state(key, time, size, info);
}

bool Thumb::refresh(print_info::FileInfo *info) {
    if (!absent() || seen == thumb_prep::changes() || thumb_prep::busy()) {
        return false;
    }
    look(info);
    return state != State::absent;
}

bool Thumb::ready() {
    return key && state == State::ready && !thumb_prep::busy();
}

bool Thumb::paint(Rect16 at, uint16_t grey_rows, uint16_t first, uint16_t rows) {
    const Timed timed;
    if (ready() && thumb_store::draw(key, time, size, at, grey_rows, first, rows)) {
        return true;
    }
    if (key && state == State::ready) {
        state = State::absent; // une écriture commence, ou l'image est abîmée : le puits, puis un autre regard
        seen = thumb_prep::changes() - 1;
    }
    return false;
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
    uint32_t known_key = 0, known_time = 0; ///< dernier fichier dont un écran a donné la date (thumb_store::key(chemin, 0))
    uint32_t known_changes = 0; ///< ce que le réseau avait changé sur la clé : un envoi de plus, la date n'est plus sûre

    uint32_t usb_changes() {
        return transfers::ChangedPath::instance.change_chain_hash("/usb");
    }
} // namespace

void remember_time(const char *path, uint32_t time) {
    known_key = time ? thumb_store::key(path, 0) : 0;
    known_time = time;
    known_changes = usb_changes();
}

uint32_t remembered_time(const char *path) {
    return known_key && known_key == thumb_store::key(path, 0) && known_changes == usb_changes() ? known_time : 0;
}

uint32_t file_time(const char *path) {
    if (const uint32_t known = remembered_time(path)) {
        return known;
    }
    const uint32_t listed = file_list::time_of(path);
    return listed || print_uses_usb() ? listed : read_time(path);
}

uint32_t read_time(const char *path) {
    struct stat st;
    return ::stat(path, &st) == 0 ? uint32_t(st.st_mtime) : 0;
}

} // namespace od3d
