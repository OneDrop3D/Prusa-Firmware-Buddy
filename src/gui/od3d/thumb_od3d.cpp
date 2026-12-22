/// @file
#include "thumb_od3d.hpp"

#include "file_list_od3d.hpp"
#include "screen_files_od3d.hpp" // print_uses_usb
#include "spool_draw.hpp"
#include "theme_od3d.hpp"
#include "thumb_prep_od3d.hpp"
#include "thumbnail_od3d.hpp"

#include <sys/stat.h>

namespace od3d {

using thumb_store::State;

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

void Thumb::unconditionalDraw() {
    covered = ready() && thumb_store::draw(key, time, size, GetRect());
    if (!covered && key && state == State::ready) {
        state = State::absent; // une écriture commence, ou l'image est abîmée : le puits, puis un autre regard
        seen = thumb_prep::changes() - 1;
    }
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
    uint32_t known_key = 0, known_time = 0; ///< dernier fichier dont un écran connaît la date (thumb_store::key(chemin, 0))
}

void remember_time(const char *path, uint32_t time) {
    known_key = time ? thumb_store::key(path, 0) : 0;
    known_time = time;
}

uint32_t file_time(const char *path) {
    if (known_key && known_key == thumb_store::key(path, 0)) {
        return known_time;
    }
    if (const uint32_t t = file_list::time_of(path)) {
        return t;
    }
    struct stat st;
    return !print_uses_usb() && ::stat(path, &st) == 0 ? uint32_t(st.st_mtime) : 0;
}

} // namespace od3d
