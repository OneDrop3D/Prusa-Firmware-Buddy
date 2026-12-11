/// @file
#include "page_screen_od3d.hpp"

#include "perf_od3d.hpp"

#include <display.hpp>
#include <feature/od3d/ui_sounds_od3d.hpp>
#include <gui_invalidate.hpp>
#include <ili9488.hpp>
#include <ScreenHandler.hpp>

namespace od3d::ui {

const Sink screen_sink = ili9488_draw_bands;

namespace {
    const PageScreen *current_page = nullptr; ///< l'écran migré construit (un seul écran vit à la fois)
} // namespace

// ---- Targets ----

void Targets::mark(Rect16 r) {
    r = r.Intersection(bounds_);
    if (drawing_ || r.IsEmpty()) {
        return;
    }
    gui_invalidate();
    for (uint8_t i = 0; i < marked_; ++i) {
        if (marks_[i].Contain(r)) {
            return;
        }
    }
    uint8_t n = 0;
    for (uint8_t i = 0; i < marked_; ++i) {
        if (!r.Contain(marks_[i])) {
            marks_[n++] = marks_[i]; // ceux que r contient partent
        }
    }
    marked_ = n;
    if (marked_ == marks_.size()) {
        for (uint8_t i = 1; i < marked_; ++i) {
            marks_[0] += marks_[i]; // trop de rectangles : leur enveloppe
        }
        marked_ = 0;
        r += marks_[0];
    }
    marks_[marked_++] = r;
}

void Targets::flush(Paint paint, const void *model, Rect16 keep_out, window_t *first, bool whole) {
    Rect16 done;
    uint8_t kept = 0;
    drawing_ = true; // les fenêtres invalidées ici ne marquent rien : le dessin les repeint
    for (uint8_t i = 0; i < marked_; ++i) {
        if (marks_[i].HasIntersection(keep_out)) {
            marks_[kept++] = marks_[i]; // sous un dialogue : à sa fermeture
            continue;
        }
        last_frame_ = render(marks_[i], paint, model, screen_sink);
        done += marks_[i];
    }
    marked_ = kept;
    // Fenêtres directes (courbe, vignette) : peintes après le flux, repeintes là où il est passé ; puis les dialogues.
    // Une Zone ne peint rien
    for (window_t *w = first; w; w = w->GetNext()) {
        if (whole || w->GetRect().HasIntersection(done)) {
            w->Invalidate();
        }
        w->Draw();
    }
    drawing_ = false;
}

// ---- Zone ----

Zone::Zone(window_t *parent, Targets &targets, Rect16 body, uint8_t tag)
    : window_t(parent, style::with_ring(body))
    , tag(tag)
    , targets(targets) {
    Enable();
}

void Zone::enable(bool set) {
    if (IsEnabled() == set) {
        return;
    }
    if (!set && IsFocused()) {
        const window_frame_t &frame = *static_cast<window_frame_t *>(GetParent()); // un PageScreen ou une Sheet
        window_t *next = frame.GetNextEnabledSubWin(this);
        if (!next) {
            next = frame.GetPrevEnabledSubWin(this);
        }
        if (next) {
            next->SetFocus();
        }
    }
    set_enabled(set);
    Invalidate();
}

void Zone::move(Rect16 body) {
    Invalidate(); // l'ancienne place
    SetRect(style::with_ring(body));
    Invalidate();
}

void Zone::invalidate(Rect16 rect) {
    window_t::invalidate(rect);
    if (!IsHiddenBehindDialog()) { // cachée par un dialogue : sa place est repeinte à sa fermeture
        targets.mark(rect.IsEmpty() ? GetRect() : GetRect().Intersection(rect));
    }
}

void Zone::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::CLICK:
    case GUI_event_t::TOUCH_CLICK:
        // Toujours consommé, comme Card : window_t le renverrait au parent, qui le renverrait à la cible
        if (event == GUI_event_t::TOUCH_CLICK) {
            ui_sounds::play(ui_sounds::Cue::tap);
        }
        GetParent()->WindowEvent(this, GUI_event_t::CHILD_CLICK, reinterpret_cast<void *>(uintptr_t(tag)));
        return;
    case GUI_event_t::FOCUS_IN:
        targets.focus_ = tag;
        break;
    case GUI_event_t::FOCUS_OUT:
        if (targets.focus_ == tag) {
            targets.focus_ = no_focus;
        }
        break;
    default:
        break;
    }
    window_t::windowEvent(sender, event, param);
}

// ---- PageScreen ----

PageScreen::PageScreen(bool has_back, Paint paint, const void *model, Chrome *page_chrome, Rect16 area)
    : Screen(has_back)
    , paint(paint)
    , model(model)
    , page_chrome(page_chrome) {
    bounds_ = area;
    current_page = this;
}

PageScreen::~PageScreen() {
    if (current_page == this) {
        current_page = nullptr;
    }
}

bool PageScreen::is_current_page() {
    return current_page && Screens::Access()->Get() == current_page;
}

void PageScreen::draw() {
    const Rect16 dirty = getInvalidationRect(); // dialogue refermé, fenêtre cachée ou retirée
    const bool whole = IsInvalid() || !(dirty.IsEmpty() || bounds_.Contain(dirty));
    if (whole && !(bounds_ == GetRect())) {
        draw_whole_page();
        return;
    }
    if (whole) {
        mark(GetRect()); // contient tous les autres
        perf::note_whole(); // OD3D_UI.CSV : la ligne d'un changement de page
    }
    mark(dirty);
    if (page_chrome) {
        page_chrome->focus = focus();
    }
    // Un dessin entier passe sous les dialogues, qui se repeignent ensuite ; sinon ce qui les coupe attend
    Rect16 dialogs;
    for (window_t *w = GetFirstDialog(); w && !whole; w = w->GetNext()) {
        if (w->IsVisible()) {
            dialogs += w->GetRect();
        }
    }
    flush(paint, model, dialogs, getFirstNormal(), whole); // les dialogues suivent les fenêtres de l'écran dans la liste
}

void PageScreen::draw_whole_page() {
    drawing_ = true; // les fenêtres invalidées ici ne marquent rien : ce dessin peint tout
    marked_ = 0;
    if (page_chrome) {
        page_chrome->focus = focus();
    }
    perf::note_whole(); // OD3D_UI.CSV : la ligne d'un changement de page
    (void)chrome::take_origin(); // de haut en bas, comme draw_whole
    window_t *const first = getFirstNormal(), *const last = getLastNormal();
    // Comme draw_whole : tout est à peindre, sauf une fenêtre cachée dont la place est couverte ; une fenêtre neuve n'est
    // pas invalidée encore (l'en-tête et les onglets oublieraient qu'ils sont déjà à l'écran, chrome::kept)
    for (window_t *w = first; w; w = w == last ? nullptr : w->GetNext()) {
        if (w->IsVisible() || !GetFirstEnabledSubWin(w->GetRect())) {
            if (!w->IsInvalid() || w->HasValidBackground()) {
                w->Invalidate();
            }
        } else {
            w->Validate();
        }
    }
    // La page d'abord dans la liste (la plus ancienne : une fenêtre qui la chevauche est peinte après elle), puis les
    // fenêtres hors d'elle (l'en-tête et les onglets : 12) ; celles de la page (cibles, fenêtres directes) suivent le
    // flux. Pile de l'interface (le flux est dessiné d'ici) : seuls les rectangles sont gardés, la fenêtre est retrouvée
    // dans la liste ; au-delà de 24, une fenêtre est peinte après les autres (comme draw_whole)
    const auto outside = [this](const window_t *w) {
        return w->IsVisible() && !w->GetRect().IsEmpty() && !bounds_.Contain(w->GetRect());
    };
    std::array<Rect16, 24> rects;
    size_t n = 0;
    rects[n++] = bounds_;
    for (window_t *w = first; w && n < rects.size(); w = w == last ? nullptr : w->GetNext()) {
        if (outside(w)) {
            rects[n++] = w->GetRect();
        }
    }
    const auto draw_one = [&](size_t i) {
        if (i == 0) {
            last_frame_ = render(bounds_, paint, model, screen_sink);
            return;
        }
        for (window_t *w = first; w; w = w == last ? nullptr : w->GetNext()) {
            if (outside(w) && --i == 0) {
                w->Draw();
                return;
            }
        }
    };
    style::paint_top_down(GetRect(), std::span<const Rect16>(rects.data(), n), draw_one, [&](Rect16 r) {
        display::fill_rect(r, GetBackColor()); // le dégradé du thème (couleur clé), entre l'en-tête et ses éléments
    });
    for (window_t *w = first; w; w = w == last ? nullptr : w->GetNext()) {
        w->Draw(); // celles de la page, après le flux (une cible ne peint rien)
    }
    for (window_t *w = last ? last->GetNext() : nullptr; w; w = w->GetNext()) {
        w->Invalidate(); // les dialogues, par-dessus
        w->Draw();
    }
    drawing_ = false;
}

// ---- Sheet ----

Sheet::Sheet(SheetSize size, Paint paint, const void *model, Paint under, const void *under_model)
    : IDialog(sheet_rect(size))
    , paint_(paint)
    , model_(model)
    , under_(under)
    , under_model_(under_model)
    , size_(size) {
    bounds_ = sheet_rect(size); // compose() peint toute la feuille, rien au-dessus
}

void Sheet::compose(Canvas &c, const void *sheet) {
    const Sheet &s = *static_cast<const Sheet *>(sheet);
    Canvas above = c.within(sheet_above(s.size_));
    if (s.under_) {
        s.under_(above, s.under_model_);
    } else {
        above.background(Ground::page);
    }
    s.paint_(c, s.model_);
}

void Sheet::draw() {
    const bool whole = IsInvalid();
    if (whole) {
        mark(GetRect());
    }
    mark(getInvalidationRect());
    flush(compose, this, Rect16(), getFirstNormal(), whole);
}

Rect16 Sheet::get_rect_for_touch() const {
    return style::screen_rect;
}

void Sheet::on_dismiss() {
    close_dialog();
}

void Sheet::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::HELD_RELEASED:
    case GUI_event_t::TOUCH_SWIPE_LEFT:
    case GUI_event_t::TOUCH_SWIPE_RIGHT:
        on_dismiss();
        return;
    case GUI_event_t::TOUCH_CLICK:
        if (!GetRect().Contain(event_conversion_union { .pvoid = param }.point)) {
            on_dismiss(); // au-dessus de la feuille
            return;
        }
        break;
    default:
        break;
    }
    IDialog::windowEvent(sender, event, param);
}

} // namespace od3d::ui
