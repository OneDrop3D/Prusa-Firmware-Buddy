/// @file
/// Fermeture d'une fenêtre posée sur un écran (frost_od3d.hpp)
#include "frost_od3d.hpp"
#include "page_screen_od3d.hpp"
#include "screen_progress_od3d.hpp"
#include "style_od3d.hpp"

#include <array>
#include <span>
#include <display.hpp>
#include <screen.hpp>
#include <ScreenHandler.hpp>

namespace od3d::frost {

namespace {

    /// Membres protégés d'un écran : ses fenêtres, et ce qu'il a déjà à repeindre (comme chrome::hand_over)
    struct FrameAccess : window_frame_t {
        static window_t *first(const window_frame_t &f) {
            return (f.*(&FrameAccess::getFirstNormal))();
        }
        static Rect16 pending(const window_frame_t &f) {
            return (f.*(&FrameAccess::getInvalidationRect))();
        }
    };

} // namespace

void close() {
    screen_t *screen = Screens::Access()->Get();
    // Un écran migré recompose lui-même la place de la fenêtre fermée (PageScreen::draw, ScreenLoadUnload::draw) ; ses cibles ne
    // peignent rien : repeindre ici ses fenêtres effacerait la page
    if (!screen || ui::PageScreen::is_current_page() || Screens::Access()->IsScreenOpened<ScreenLoadUnload>()) {
        return;
    }

    // Comme draw_whole() (widgets_od3d.hpp), sur la place de la fenêtre seulement : les éléments de l'écran qui y sont, de
    // haut en bas, chacun avec la bande du fond où il commence ; pas d'aplat sur toute la place avant eux
    constexpr Rect16 zone = style::below_header;
    std::array<window_t *, style::max_gap_rects> wins;
    std::array<Rect16, style::max_gap_rects> rects;
    size_t n = 0;
    bool whole = screen->IsInvalid() || Screens::Access()->is_change_pending();
    for (window_t *w = FrameAccess::first(*screen); w && !whole; w = w->GetNext()) {
        if (w->IsDialog() || (n == wins.size() && w->GetRect().HasIntersection(zone))) {
            whole = true; // un autre dialogue est encore ouvert, ou trop d'éléments
        } else if (w->IsVisible() && w->GetRect().HasIntersection(zone)) {
            wins[n] = w;
            rects[n++] = w->GetRect();
        }
    }
    if (const Rect16 pending = FrameAccess::pending(*screen); whole || !(pending.IsEmpty() || style::inside(zone, pending))) {
        screen->Invalidate(); // tout l'écran, d'une passe (draw_whole), au prochain dessin
        return;
    }
    const auto draw_one = [&](size_t i) {
        wins[i]->Invalidate();
        wins[i]->Draw();
    };
    style::paint_top_down(zone, std::span<const Rect16>(rects.data(), n), draw_one, [&](Rect16 r) { display::fill_rect(r, screen->GetBackColor()); });
    screen->Validate(zone); // la place de la fenêtre est repeinte ; l'en-tête garde ce qu'il a à repeindre
}

} // namespace od3d::frost
