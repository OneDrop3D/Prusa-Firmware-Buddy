/// @file
#include "page_screen_od3d.hpp"

#include "perf_od3d.hpp"

#include <feature/od3d/ui_sounds_od3d.hpp>
#include <gui_invalidate.hpp>
#include <ili9488.hpp>

namespace od3d::ui {

const Sink screen_sink = ili9488_draw_bands;

// ---- Targets ----

void Targets::mark(Rect16 r) {
    r = r.Intersection(style::screen_rect);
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

PageScreen::PageScreen(bool has_back, Paint paint, const void *model, Chrome *page_chrome)
    : Screen(has_back)
    , paint(paint)
    , model(model)
    , page_chrome(page_chrome) {}

void PageScreen::draw() {
    const bool whole = IsInvalid();
    if (whole) {
        mark(GetRect()); // contient tous les autres
        perf::note_whole(); // OD3D_UI.CSV : la ligne d'un changement de page
    }
    mark(getInvalidationRect()); // dialogue refermé, fenêtre cachée ou retirée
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

// ---- Sheet ----

Sheet::Sheet(SheetSize size, Paint paint, const void *model, Paint under, const void *under_model)
    : IDialog(sheet_rect(size))
    , paint_(paint)
    , model_(model)
    , under_(under)
    , under_model_(under_model)
    , size_(size) {}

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
