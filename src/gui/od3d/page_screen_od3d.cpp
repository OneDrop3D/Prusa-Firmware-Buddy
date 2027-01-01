/// @file
#include "page_screen_od3d.hpp"

#include "knob_marker_od3d.hpp"
#include "menu_od3d.hpp" // MenuListBase : la molette et le doigt dans une liste
#include "perf_od3d.hpp"

#include <algorithm>
#include <DialogHandler.hpp>
#include <display.hpp>
#include <feature/od3d/ui_sounds_od3d.hpp>
#include <gui_invalidate.hpp>
#include <i18n.h>
#include <ili9488.hpp>
#include <option/has_touch.h>
#include <ScreenHandler.hpp>
#include <timing.h>
#include "gesture_od3d.hpp"
#if HAS_TOUCH()
    #include <gui.hpp>
    #include <hw/touchscreen/touchscreen.hpp>
#endif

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
    // Les marques que r coupe le rejoignent : leur enveloppe part d'un seul flux, jamais deux passes au même endroit (T135 :
    // une cible à cheval sur le haut d'une feuille refermée repassait sur sa place)
    for (bool grown = true; grown;) {
        grown = false;
        uint8_t n = 0;
        for (uint8_t i = 0; i < marked_; ++i) {
            if (marks_[i].HasIntersection(r)) {
                r += marks_[i];
                grown = true;
            } else {
                marks_[n++] = marks_[i];
            }
        }
        marked_ = n;
    }
    if (marked_ == marks_.size()) {
        for (uint8_t i = 1; i < marked_; ++i) {
            marks_[0] += marks_[i]; // trop de rectangles : leur enveloppe
        }
        marked_ = 0;
        r += marks_[0];
    }
    marks_[marked_++] = r;
}

void Targets::render_page(Rect16 r, Paint paint, const void *model) {
    // Les fenêtres directes prêtes que le flux coupe : des trous (ready() n'est demandé qu'à elles). Une déjà peinte par
    // une autre marque de ce dessin reste un trou, sans être repeinte
    struct Ctx {
        std::array<Direct *, max_holes> who;
        uint16_t fresh = 0; ///< à peindre à son tour
        uint16_t failed = 0; ///< peinte, mais sans tout couvrir
    } ctx {};
    static_assert(max_holes <= 16, "fresh et failed : un bit par trou");
    std::array<Rect16, max_holes> rects;
    uint8_t n = 0;
    for (Direct *d = directs_; d && n < max_holes; d = d->next_direct) {
        if (!d->IsVisible() || !d->GetRect().HasIntersection(r)) {
            continue;
        }
        if (d->in_hole || d->ready()) {
            ctx.fresh |= uint16_t(d->in_hole ? 0 : 1 << n);
            d->in_hole = true;
            rects[n] = d->GetRect();
            ctx.who[n++] = d;
        }
    }
    if (!n) {
        last_frame_ = render(r, paint, model, screen_sink); // sans trou : le cadre de pile le plus petit
        return;
    }
    last_frame_ = render(r, paint, model, screen_sink, Holes { std::span<const Rect16>(rects.data(), n), [](void *p, size_t i) {
                                                                  // Son tour, de haut en bas : l'image entière, d'une passe
                                                                  Ctx &c = *static_cast<Ctx *>(p);
                                                                  if (!(c.fresh & (1 << i))) {
                                                                      return;
                                                                  }
                                                                  Direct &d = *c.who[i];
                                                                  d.covered = false;
                                                                  d.Invalidate();
                                                                  d.Draw();
                                                                  if (!d.covered) {
                                                                      c.failed |= uint16_t(1 << i); // gardée, mais plus lisible à l'instant (la tâche de fond écrit) : la page dessous
                                                                  }
                                                              },
                                                           &ctx });
    for (uint8_t i = 0; i < n; ++i) {
        if (ctx.failed & (1 << i)) {
            render(rects[i].Intersection(r), paint, model, screen_sink); // l'aplat ou l'icône ; l'image viendra par bandes
        }
    }
}

bool Targets::painted_in_hole(const window_t *w) const {
    for (const Direct *d = directs_; d; d = d->next_direct) {
        if (d == w) {
            return d->in_hole;
        }
    }
    return false;
}

void Targets::forget_holes() {
    for (Direct *d = directs_; d; d = d->next_direct) {
        d->in_hole = false;
    }
}

void Targets::flush(Paint paint, const void *model, Rect16 keep_out, window_t *first, bool whole) {
    Rect16 done;
    uint8_t kept = 0;
    drawing_ = true; // les fenêtres invalidées ici ne marquent rien : le dessin les repeint
    const motion::Drawing moving(moves(), whole && marked_); // une feuille arrive ici déjà peinte, sans marque
    forget_holes();
    for (uint8_t i = 0; i < marked_; ++i) {
        if (marks_[i].HasIntersection(keep_out)) {
            marks_[kept++] = marks_[i]; // sous un dialogue : à sa fermeture
            continue;
        }
        render_page(marks_[i], paint, model);
        done += marks_[i];
    }
    marked_ = kept;
    // Fenêtres directes (courbe, vignette) : peintes après le flux, repeintes là où il est passé (sauf celles déjà peintes
    // à leur tour dans le flux) ; puis les dialogues. Une Zone ne peint rien
    for (window_t *w = first; w; w = w->GetNext()) {
        if ((whole || w->GetRect().HasIntersection(done)) && !painted_in_hole(w)) {
            w->Invalidate();
        }
        w->Draw();
    }
    forget_holes();
    drawing_ = false;
}

// ---- Direct ----

Direct::Direct(window_t *parent, Targets &targets, Rect16 rect)
    : window_t(parent, rect)
    , next_direct(targets.directs_) {
    targets.directs_ = this;
}

// ---- Zone ----

Zone::Zone(window_t *parent, Targets &targets, Rect16 body, uint8_t tag)
    : window_t(parent, style::with_ring(body))
    , tag(tag)
    , targets(targets)
    , next_zone(targets.zones_) {
    targets.zones_ = this;
    Enable();
}

void say_print_lock() {
    show_notice(_(why::printing), true);
}

bool Targets::has_zone(const window_t *w) const {
    for (const Zone *z = zones_; z; z = z->next_zone) {
        if (z == w) {
            return true;
        }
    }
    return false;
}

bool Targets::explain_touch(point_ui16_t at) const {
    for (const Zone *z = zones_; z; z = z->next_zone) {
        if (!z->IsEnabled() && z->IsVisible() && z->reason_ && z->get_rect_for_touch().Contain(at)) {
            show_notice(_(z->reason_), true);
            return true;
        }
    }
    return false;
}

window_t *Targets::touched(window_frame_t &frame, point_ui16_t at) const {
    if (window_t *const child = frame.get_child_by_touch_point(at); child && child->IsVisible()) { // cachée, elle est rendue aussi
        return child;
    }
    constexpr int touch_slop = 6; // 1 mm : entre deux cibles de 5 mm, le doigt ne tombe plus dans un vide
    Zone *near = nullptr;
    int best = touch_slop + 1;
    for (Zone *z = zones_; z; z = z->next_zone) {
        if (!z->IsVisible()) {
            continue;
        }
        const Rect16 r = z->get_rect_for_touch();
        const int d = std::max({ r.Left() - at.x, at.x - r.Right(), r.Top() - at.y, at.y - r.Bottom(), 0 });
        if (!z->IsEnabled()) {
            if (d == 0) {
                return nullptr; // une cible éteinte : elle dit pourquoi, sa voisine n'agit pas
            }
        } else if (d < best) {
            best = d;
            near = z;
        }
    }
    return near;
}

void Targets::press(const Zone &zone, bool on) {
    if (on == (pressed_ == zone.tag)) {
        return;
    }
    for (const Zone *z = zones_; z; z = z->next_zone) {
        if (z == &zone || z->tag == pressed_ || z->tag == focus_) { // celle de la molette s'éteint le temps du toucher
            mark(z->GetRect());
        }
    }
    pressed_ = on ? zone.tag : no_focus;
    pressing = on ? this : nullptr;
}

void Targets::release() {
    if (Targets *const t = std::exchange(pressing, nullptr)) {
        for (const Zone *z = t->zones_; z; z = z->next_zone) {
            if (z->tag == t->pressed_ || z->tag == t->focus_) {
                t->mark(z->GetRect());
            }
        }
        t->pressed_ = no_focus;
    }
}

void Zone::enable(bool set, const char *reason) {
    reason_ = set ? nullptr : reason;
    if (IsEnabled() == set) {
        return;
    }
    if (!set && IsFocused()) {
        const window_frame_t &frame = *static_cast<window_frame_t *>(GetParent()); // un PageScreen ou une Sheet
        // NAV-1 : une cible voisine de la page d'abord (après, puis avant ; pas une cachée, qui refuserait le focus) ;
        // l'en-tête ou un onglet seulement s'il n'y en a plus
        const auto takes = [this](window_t *w) { return targets.has_zone(w) && (w->IsVisible() || w->IsHiddenBehindDialog()) ? w : nullptr; };
        window_t *next = nullptr;
        for (window_t *w = frame.GetNextEnabledSubWin(this); w && !next; w = frame.GetNextEnabledSubWin(w)) {
            next = takes(w);
        }
        for (window_t *w = frame.GetPrevEnabledSubWin(this); w && !next; w = frame.GetPrevEnabledSubWin(w)) {
            next = takes(w);
        }
        if (!next) {
            next = frame.GetNextEnabledSubWin(this);
        }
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
    if (style::with_ring(body) == GetRect()) {
        return; // T169c : déjà là, rien à repeindre (l'écran Impression replaçait « Annuler » à chaque LOOP)
    }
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
        // Toujours consommé : window_t le renverrait au parent, qui le renverrait à la cible.
        // REGL-1 : l'action principale joue « Confirmer » (toucher ou molette) ; le tic d'un
        // toucher est joué par gui_handle_touch (REGL-2)
        if (ui::primary_at(GetRect())) {
            ui_sounds::play(ui_sounds::Cue::confirm);
        }
        GetParent()->WindowEvent(this, GUI_event_t::CHILD_CLICK, reinterpret_cast<void *>(uintptr_t(tag)));
        return;
    case GUI_event_t::FOCUS_IN:
        targets.focus_ = targets.marker_hides_ && knob_marker::hidden() ? no_focus : tag;
        break;
    case GUI_event_t::FOCUS_OUT:
        if (targets.focus_ == tag) {
            targets.focus_ = no_focus;
        }
        break;
    case GUI_event_t::LOOP: {
        const auto finger = finger_on(GetParent());
        targets.press(*this, finger && targets.touched(*static_cast<window_frame_t *>(GetParent()), *finger) == this);
        break;
    }
    default:
        break;
    }
    window_t::windowEvent(sender, event, param);
}

// ---- PageScreen ----

PageScreen::PageScreen(bool has_back, Paint paint, const void *model, Chrome *page_chrome, Rect16 area, Ground ground)
    : Screen(has_back)
    , paint(paint)
    , model(model)
    , page_chrome(page_chrome) {
    bounds_ = area;
    marker_hides_ = true;
    current_page = this;
    if (ground == Ground::illustration) {
        SetBackColor(style::canvas); // la couleur clé de l'illustration (DESIGN.md)
    }
}

PageScreen::~PageScreen() {
    if (current_page == this) {
        current_page = nullptr;
    }
}

void PageScreen::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP && !focus_checked_) {
        focus_checked_ = true;
        // NAV-3 : la cible de départ était éteinte (mesure pendant une impression) : le focus reste sur l'en-tête (au-dessus de la page), et le
        // premier clic fermerait l'écran. Repli : la première cible active de la page
        if (const window_t *focused = get_focused_child_window(); (!focused || focused->GetRect().Top() < bounds_.Top()) && !GetFirstDialog()) {
            focus_first_zone();
        }
    }
    if (event == GUI_event_t::TOUCH_CLICK && !GetFirstDialog()) {
        const point_ui16_t at = event_conversion_union { .pvoid = param }.point;
        window_t *const child = touched(*this, at);
        if (child ? child->IsVisible() : explain_touch(at)) {
            if (child) {
                child->WindowEvent(this, event, param); // sans SetFocus, que window_frame_t ferait
            }
            return;
        }
    }
    Screen::windowEvent(sender, event, param);
}

screen_init_variant PageScreen::GetCurrentState() const {
    for (const Zone *z = zones_; z; z = z->next_zone) {
        if (z->IsFocused()) {
            screen_init_variant state;
            state.SetPosition(uint16_t(place_by_tag | z->tag));
            return state;
        }
    }
    return Screen::GetCurrentState();
}

void PageScreen::InitState(screen_init_variant var) {
    const auto place = var.GetPosition();
    if (place && *place != place_none && (*place & place_in_header)) {
        focus_checked_ = true; // NAV-3 (relecture) : un focus rendu à l'en-tête au retour y reste, ce n'est pas un départ sans cible
    }
    if (!place || *place == place_none || !(*place & place_by_tag) || (*place & place_in_header)) {
        Screen::InitState(var);
    } else {
        for (Zone *z = zones_; z; z = z->next_zone) {
            if (z->tag == uint8_t(*place)) {
                z->SetFocus(); // éteinte : rien, le focus de départ reste
                break;
            }
        }
    }
    // Audit du 22/12, n° 141 : cible éteinte pendant une feuille qui se referme (le dernier dialogue) : plus rien n'avait le
    // focus, et le clic suivant allait à la flèche de retour
    if (!get_focused_child_window() && GetFirstDialog() == GetLastDialog()) {
        focus_first_zone();
    }
}

void PageScreen::focus_first_zone() {
    for (window_t *w = GetFirstEnabledSubWin(); w; w = GetNextEnabledSubWin(w)) {
        if (has_zone(w) && w->HasVisibleFlag()) { // cachée, elle refuserait le focus
            w->SetFocus();
            return;
        }
    }
}

bool PageScreen::is_current_page() {
    return current_page && Screens::Access()->Get() == current_page;
}

void PageScreen::paint_current(Canvas &c) {
    const screen_t *const screen = Screens::Access()->Get();
    const bool illustrated = screen && screen->GetBackColor() == style::canvas;
    c.background(illustrated ? Ground::illustration : Ground::page);
    bool tabs = true;
    if (is_current_page()) {
        tabs = current_page->bounds_.Bottom() < style::tab_line.Top(); // un guide plein écran n'a pas d'onglets
        if (current_page->paint) {
            Canvas page = c.within(current_page->bounds_);
            current_page->paint(page, current_page->model);
        }
    } else {
        MenuListBase::paint_top(c);
    }
    if (tabs) {
        Chrome chrome;
        chrome.tab = uint8_t(section_tab());
        Canvas bar = c.within(Rect16::fromLTRB(0, style::tab_line.Top(), style::screen_w, style::screen_h));
        tab_bar(bar, chrome);
    }
}

bool PageScreen::below_covered(Rect16 dirty) const {
    if (dirty.Top() < bounds_.Top()) {
        return false; // l'en-tête : un dessin entier, de haut en bas
    }
    std::array<Rect16, 16> rects;
    size_t n = 0;
    rects[n++] = bounds_;
    for (window_t *w = getFirstNormal(); w && n < rects.size(); w = w == getLastNormal() ? nullptr : w->GetNext()) {
        if (w->IsVisible() && !w->GetRect().IsEmpty() && !bounds_.Contain(w->GetRect())) {
            rects[n++] = w->GetRect();
        }
    }
    bool gap = false;
    style::for_each_gap<16>(dirty, std::span<const Rect16>(rects.data(), n), [&gap](Rect16) { gap = true; });
    return !gap;
}

void PageScreen::draw() {
    const Rect16 dirty = getInvalidationRect(); // dialogue refermé, fenêtre cachée ou retirée
    // Une feuille refermée sur les onglets : la page recompose sa part et les onglets se repeignent (invalidés avec elle),
    // un balayage depuis le haut de la feuille (T135). Avant : tout l'écran, depuis l'en-tête
    const bool whole = IsInvalid() || !(dirty.IsEmpty() || bounds_.Contain(dirty) || below_covered(dirty));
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
        if (w->HasVisibleFlag()) { // aussi une alerte sous une feuille : elle est encore à l'écran
            dialogs += w->GetRect();
        }
    }
    flush(paint, model, dialogs, getFirstNormal(), whole); // les dialogues suivent les fenêtres de l'écran dans la liste
}

void PageScreen::draw_whole_page() {
    drawing_ = true; // les fenêtres invalidées ici ne marquent rien : ce dessin peint tout
    const motion::Drawing moving(moves(), true);
    marked_ = 0;
    if (page_chrome) {
        page_chrome->focus = focus();
    }
    perf::note_whole(); // OD3D_UI.CSV : la ligne d'un changement de page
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
    // De haut en bas : ce qui est au-dessus de la page (l'en-tête), la page d'un seul flux (les vignettes prêtes à leur
    // tour, dans ses trous), puis le reste (les onglets). Pile de l'interface : les rectangles des fenêtres hors de la
    // page ne sont sur la pile que le temps de peindre celles-ci (draw_outside), pas pendant le flux de la page
    const Rect16 screen = GetRect();
    draw_outside(Rect16::fromLTRB(screen.Left(), screen.Top(), screen.Right() + 1, bounds_.Top()), first, last);
    forget_holes();
    render_page(bounds_, paint, model);
    draw_outside(Rect16::fromLTRB(screen.Left(), bounds_.Top(), screen.Right() + 1, screen.Bottom() + 1), first, last);
    for (window_t *w = first; w; w = w == last ? nullptr : w->GetNext()) {
        w->Draw(); // celles de la page, après le flux (une cible ne peint rien ; une vignette déjà peinte est valide)
    }
    forget_holes();
    for (window_t *w = last ? last->GetNext() : nullptr; w; w = w->GetNext()) {
        w->Invalidate(); // les dialogues, par-dessus
        w->Draw();
    }
    drawing_ = false;
}

void PageScreen::draw_outside(Rect16 area, window_t *first, window_t *last) {
    if (area.IsEmpty()) {
        return;
    }
    // Les fenêtres hors de la page qui coupent area (l'en-tête et ses cibles, les onglets : 9), et la page elle-même,
    // déjà peinte ou à peindre à part : le fond n'est mis qu'entre elles. Au-delà de 16 : tout le fond, puis elles
    const auto outside = [this, area](const window_t *w) {
        return w->IsVisible() && !w->GetRect().IsEmpty() && !bounds_.Contain(w->GetRect()) && w->GetRect().HasIntersection(area);
    };
    constexpr size_t max_rects = 16;
    std::array<Rect16, max_rects> rects;
    size_t n = 0;
    rects[n++] = bounds_;
    for (window_t *w = first; w && n < rects.size(); w = w == last ? nullptr : w->GetNext()) {
        if (outside(w)) {
            rects[n++] = w->GetRect();
        }
    }
    const auto draw_one = [&](size_t i) {
        for (window_t *w = first; w && i; w = w == last ? nullptr : w->GetNext()) {
            if (outside(w) && --i == 0) {
                w->Draw();
            }
        }
    };
    style::paint_top_down<max_rects>(area, std::span<const Rect16>(rects.data(), n), draw_one, [&](Rect16 r) {
        display::fill_rect(r, GetBackColor()); // le dégradé du thème (couleur clé), entre l'en-tête et ses éléments
    });
    for (window_t *w = first; w; w = w == last ? nullptr : w->GetNext()) {
        if (outside(w)) {
            w->Draw(); // au-delà de 16 : après les autres
        }
    }
}

// ---- Sheet ----

Uncovered::Uncovered() {
    Targets::release();
    MenuListBase::release();
    Screens::Access()->Draw();
}

Uncovered::~Uncovered() {
    if (!window_t::GetFocusedWindow() && kept.window) {
        kept.window->SetFocus();
    }
    screen_t *const screen = Screens::Access()->Get();
    if (window_t::GetFocusedWindow() || !screen || screen->HasDialog()) {
        return;
    }
    if (window_t *const first = screen->GetFirstEnabledSubWin()) { // disparue ou éteinte entre-temps : comme à l'ouverture de l'écran (ScreenHandler)
        first->SetFocus();
    }
}

Sheet::Sheet(SheetSize size, Paint paint, const void *model, Paint under, const void *under_model)
    : IDialogMarlin(sheet_rect(size))
    , paint_(paint)
    , model_(model)
    , under_(under)
    , under_model_(under_model)
    , size_(size)
    , below(top_sheet) {
    bounds_ = sheet_rect(size); // compose() peint toute la feuille, rien au-dessus
    marker_hides_ = true;
    top_sheet = this;
}

Sheet::~Sheet() {
    Sheet **p = &top_sheet; // pas toujours celle du dessus : « Patientez » se ferme sous la feuille d'une opération
    while (*p && *p != this) {
        p = &(*p)->below;
    }
    *p = *p ? below : nullptr;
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

void Sheet::paint_stack(Canvas &c, const Sheet *sheet) {
    if (sheet) {
        paint_stack(c, sheet->below);
        sheet->paint_(c, sheet->model_);
    }
}

void Sheet::compose_pulled(Canvas &c, const void *sheet) {
    const Sheet &s = *static_cast<const Sheet *>(sheet);
    PageScreen::paint_current(c);
    paint_stack(c, s.below);
    Canvas low = c.lowered(s.drop_);
    s.paint_(low, s.model_);
}

void Sheet::drop(int16_t to) {
    drop_ = to;
    mark(GetRect());
}

void Sheet::draw_pulled() {
    // De la plus haute de ses deux places jusqu'en bas : au-dessus, l'écran dessous y est déjà
    const Rect16 r = GetRect();
    const int16_t from = IsInvalid() ? 0 : std::min(drop_, dropped_);
    drawing_ = true;
    {
        const motion::Drawing moving(moves(), true);
        last_frame_ = render(Rect16::fromLTRB(r.Left(), r.Top() + from, r.Right() + 1, r.Bottom() + 1), compose_pulled, this, screen_sink);
    }
    marked_ = 0;
    dropped_ = drop_;
    for (window_t *w = getFirstNormal(); w; w = w->GetNext()) {
        w->Validate(); // des cibles : elles ne peignent rien
    }
    drawing_ = false;
}

void Sheet::draw() {
    if (drop_ || dropped_) {
        if (IsInvalid() || marked_) {
            draw_pulled();
        }
        return;
    }
    const bool whole = IsInvalid();
    if (whole) {
        drawing_ = true; // comme dans flush
        marked_ = 0;
        const motion::Drawing moving(moves(), true);
        last_frame_ = motion::rise(GetRect(), compose, this, screen_sink); // elle monte du bas
        drawing_ = false;
    } else {
        mark(getInvalidationRect());
    }
    flush(compose, this, Rect16(), getFirstNormal(), whole);
}

Rect16 Sheet::get_rect_for_touch() const {
    return style::screen_rect;
}

void Sheet::on_dismiss() {
    close_dialog();
}

void Sheet::follow_finger() {
#if HAS_TOUCH()
    const uint32_t now = ticks_ms();
    const int16_t height = GetRect().Height();
    if (const auto at = touchscreen.held_point()) {
        const point_ui16_t from = touchscreen.held_start();
        if (contact_ == Contact::none) {
            contact_ms_ = now;
            const window_t *const child = touched(*this, from);
            constexpr int16_t above = style::pad_l; // la poignée est fine : un doigt se pose souvent juste au-dessus
            const Rect16 r = GetRect();
            const Rect16 grab = Rect16::fromLTRB(r.Left(), r.Top() - above, r.Right() + 1, r.Top() + grab_h_);
            const bool on_top = grab.Contain(from) && !(child && child->IsEnabled());
            contact_ = on_top && !must_answer_ ? Contact::grab : Contact::other;
        }
        if (contact_ == Contact::grab) {
            const int16_t dy = int16_t(at->y - from.y);
            pulling_ = pulling_ || gesture::pull::grabs(int16_t(at->x - from.x), dy);
            if (pulling_) {
                springing_ = false;
                drop_ = gesture::pull::offset(dy, height - style::radius); // son bord arrondi reste à l'écran
            }
            gui_reset_loop_timer(); // le doigt est suivi à chaque tour de l'interface, pas toutes les 100 ms
        }
    } else if (contact_ != Contact::none) {
        // Doigt levé : tirée jusqu'au tiers, ou d'un coup bref, elle se ferme ; sinon elle remonte
        const bool closing = pulling_ && (gesture::pull::closes(drop_, height) || (drop_ > 0 && ticks_diff(now, contact_ms_) < int32_t(gesture::pull::flick_ms)));
        springing_ = pulling_ && !closing;
        drop_ = springing_ ? drop_ : dropped_;
        contact_ = Contact::none;
        pulling_ = false;
        if (closing) {
            on_dismiss();
            return;
        }
    }
    springing_ = springing_ && dropped_ > 0;
    if (drop_ == dropped_ && !springing_) {
        return;
    }
    if (ticks_diff(now, dropped_ms_) >= int32_t(gesture::pull::frame_ms)) {
        dropped_ms_ = now;
        drop(springing_ ? gesture::pull::spring(dropped_) : drop_);
    }
    gui_reset_loop_timer();
#endif
}

void Sheet::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (pulling_ && GUI_event_is_touch_event(event)) {
        return; // le geste qui lâche la feuille ne touche rien dedans : le lever décide (follow_finger)
    }
    switch (event) {
    case GUI_event_t::LOOP:
        follow_finger();
        break;
    case GUI_event_t::HELD_RELEASED:
    case GUI_event_t::TOUCH_SWIPE_LEFT:
    case GUI_event_t::TOUCH_SWIPE_RIGHT:
        on_dismiss();
        return;
    case GUI_event_t::TOUCH_SWIPE_DOWN:
        if (event_conversion_union { .pvoid = param }.point.y < GetRect().Top() + style::h_button) { // le doigt s'est posé sur la poignée, le titre ou au-dessus
            on_dismiss();
            return;
        }
        break;
    case GUI_event_t::TOUCH_CLICK: {
        const point_ui16_t at = event_conversion_union { .pvoid = param }.point;
        if (!GetRect().Contain(at)) {
            on_dismiss(); // au-dessus de la feuille
            return;
        }
        if (window_t *const child = touched(*this, at)) {
            child->SetFocus();
            child->WindowEvent(this, event, param);
            return;
        }
        if (explain_touch(at)) {
            return;
        }
        break;
    }
    default:
        break;
    }
    IDialogMarlin::windowEvent(sender, event, param);
}

} // namespace od3d::ui

// ---- Repère de la molette ----

namespace od3d::knob_marker {

namespace {
    Marker marker;

    /// w, qui a la molette, est à nous : sur la page à l'écran, sur la feuille du dessus (l'éditeur de valeur, que la molette
    /// règle, prend lui-même le focus : pas compté) ou dans une liste
    bool is_ours(const window_t *w) {
        if (w && ui::Sheet::open()) {
            return w->GetParent() == ui::Sheet::open();
        }
        // Une liste sous une alerte de Prusa : la molette va à l'alerte, dont le bouton est déjà éclairé
        return w && ((MenuListBase::owns(w) && !DialogHandler::Access().IsOpen()) || (ui::PageScreen::is_current_page() && !Screens::Access()->Get()->HasDialog()));
    }

    /// L'élément qui a le focus se redessine avec ou sans repère : il croit le prendre ou le perdre, et le garde
    void show(bool on) {
        window_t *const w = window_t::GetFocusedWindow();
        const window_t *const owner = ui::Sheet::open() ? static_cast<const window_t *>(ui::Sheet::open()) : ui::PageScreen::is_current_page() ? Screens::Access()->Get()
                                                                                                                                               : nullptr;
        if (!w || !owner || w->GetParent() != owner) {
            return; // une liste suit hidden() elle-même, à son LOOP
        }
        w->Invalidate();
        GuiEventContext ctx { gui_event::FocusInEvent { .reason = gui_event::FocusInEvent::Reason::unspecified } };
        w->WindowEvent(nullptr, on ? GUI_event_t::FOCUS_IN : GUI_event_t::FOCUS_OUT, on ? &ctx : nullptr);
    }
} // namespace

bool hidden() {
    return !marker.shown();
}

void gui_step() {
    if (marker.step(ticks_ms())) {
        show(false);
    }
}

void touch() {
    if (marker.touch()) {
        show(false);
    }
}

void light() {
    if (marker.wake(ticks_ms())) {
        show(true);
    }
}

void filter(int32_t &encoder_diff, bool &is_btn, BtnState_t btn) {
    static bool no_click = false; ///< l'appui qui a rallumé le repère ne clique pas sur un élément qu'on ne voyait pas
    if (encoder_diff == 0 && !is_btn) {
        return;
    }
    if (marker.wake(ticks_ms())) {
        show(true);
        if (const window_t *const w = window_t::GetFocusedWindow(); is_ours(w)) {
            no_click = is_btn; // aussi sans ligne ciblée : la liste en éclaire une à son LOOP, le clic l'ouvrirait en la découvrant
            if (!MenuListBase::owns(w) || MenuListBase::aims()) {
                encoder_diff = 0;
            }
        }
    }
    if (is_btn && btn != BtnState_t::Pressed) {
        is_btn = !(no_click && btn == BtnState_t::Released);
        no_click = false;
    }
}

} // namespace od3d::knob_marker
