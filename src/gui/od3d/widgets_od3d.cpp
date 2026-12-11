/// @file
#include "widgets_od3d.hpp"
#include "theme_od3d.hpp"
#include "screen_calib_assistant_od3d.hpp" // calibration_follow
#include "screen_files_od3d.hpp"
#include "screen_mmu_od3d.hpp"
#include "screen_printing_od3d.hpp"
#include "screen_themes_od3d.hpp"
#include "screen_temperatures_od3d.hpp"
#include "island_od3d.hpp"
#include "op_status_gui_od3d.hpp"
#include "page_screen_od3d.hpp"
#include "status_sheet_od3d.hpp"
#include "layout_od3d.hpp"
#include "frost_od3d.hpp"
#include "perf_od3d.hpp"
#include "spinner_od3d.hpp"
#include "text_od3d.hpp"
#include "thumbnail_od3d.hpp"

#include <algorithm>
#include <utility>
#include <cmath>
#include <numbers>
#include <cstdio>
#include <cstring>
#include <display.hpp>
#include <feature/od3d/ui_sounds_od3d.hpp>
#include <display_helper.h>
#include <feature/prusa/MMU2/mmu2_state.h>
#include <option/has_loadcell.h>
#include <option/has_mmu2.h>
#include <option/has_toolchanger.h>
#include <option/has_indx.h>
#if HAS_INDX()
    #include <config_store/store_instance.hpp>
    #include <selftest_result.hpp>
#endif
#if HAS_MMU2()
    #include <feature/od3d/filament_memory_od3d.hpp>
    #include <feature/od3d/spool_usage_od3d.hpp>
#endif
#if HAS_LOADCELL() && HAS_MMU2()
    #include <feature/od3d/collision_od3d.hpp>
#endif
#include <filament.hpp>
#include <i18n.h>
#include <i_window_menu_item.hpp>
#include <ili9488.hpp>
#include <img_resources.hpp>
#include <common/marlin_vars.hpp>
#include <netdev.h>
#include <option/has_chamber_api.h>
#include <option/has_esp.h>
#include <screen_filebrowser.hpp>
#include <screen_menu_filament.hpp>
#include <screen_menu_filament_mmu.hpp>
#include "screen_settings_od3d.hpp"
#include <sound.hpp>
#include <time_tools.hpp>
#include <timing.h>
#include <tool_index.hpp>
#include <window_msgbox.hpp>

#if HAS_CHAMBER_API()
    #include <feature/chamber/chamber.hpp>
#endif
#if HAS_ESP()
    #include <espif.h>
#endif

namespace od3d {

Slot Slot::read(uint8_t index) {
    static_assert(sizeof(Slot::material) == filament_name_buffer_size);
    const VirtualToolIndex tool = VirtualToolIndex::from_raw(index);
    Slot slot;
    slot.enabled = tool.is_enabled();
    const FilamentType type = FilamentType::for_tool(tool);
#if HAS_MMU2()
    // « Chargé » seulement s'il est sûr (F43) : jamais l'outil 0 que Prusa rend quand le MMU ne répond pas (mise à jour
    // USB, démarrage), ni l'ancien emplacement d'un changement d'outil interrompu (retour du 25/11 : « PETG chargé ») ;
    // MMU absent ou coupé : l'outil 0, seulement s'il a une matière (filament_memory::loaded_slot)
    slot.loaded = filament_memory::loaded_slot() == index && type;
#else
    // INDX : chaque tête a son filament, chargée si sa matière est connue
    slot.loaded = bool(type);
#endif
    if (type && slot.enabled) {
        const FilamentTypeParameters params = type.parameters();
        strlcpy(slot.material.data(), params.name.data(), slot.material.size());
        // Seuls les filaments ad hoc ont une couleur : sinon une couleur par matière
        slot.look.filament = params.color.has_value() ? *params.color : spool::default_color(params.name.data());
#if HAS_MMU2()
        // Remplissage réel (F13, ou étiquette OpenPrintTag) ; bobine pleine dessinée si le poids n'est pas suivi
        if (const auto usage = spool_usage::report(index)) {
            slot.look.fill_percent = usage->fill_percent();
            slot.low = usage->low();
        }
#endif
    } else {
        strlcpy(slot.material.data(), "-", slot.material.size()); // « — » n'est pas dans la police
    }
    return slot;
}

// ---- Dessin ----

namespace {

    Rect16 inner(Rect16 outer) {
        return Rect16(outer.Left() + style::ring, outer.Top() + style::ring, outer.Width() - 2 * style::ring, outer.Height() - 2 * style::ring);
    }

    Parts *recording = nullptr; ///< Record en cours

    /// Corps de la carte dont le contenu se dessine (draw_text n'y touche pas les coins arrondis), rayon 0 : aucune
    struct {
        Rect16 body;
        uint8_t radius = 0;
    } card_clip;

    /// Le temps du contenu d'une carte : ses textes s'arrêtent avant ses coins arrondis (retour du 08/12 la nuit : une
    /// ligne de texte sur toute la largeur repeignait les coins des cartes Vitesse et Absorption)
    class ContentOf {
    public:
        ContentOf(Rect16 body, uint8_t radius)
            : was(card_clip) {
            card_clip = { body, radius };
        }
        ~ContentOf() {
            card_clip = was;
        }

    private:
        decltype(card_clip) was;
    };

} // namespace

Record::Record(Parts &parts)
    : was(std::exchange(recording, &parts)) {}

Record::~Record() {
    recording = was;
}

bool noted(Rect16 rect) {
    if (!recording) {
        return false;
    }
    if (!rect.IsEmpty()) {
        if (recording->n == recording->rects.size()) {
            recording->full = true;
        } else {
            recording->rects[recording->n++] = rect;
        }
    }
    return true;
}

void draw_margin(Rect16 outer, Color back, std::span<const Rect16> parts) {
    constexpr int16_t m = style::ring;
    for (const Rect16 strip : { Rect16(outer.Left(), outer.Top(), outer.Width(), m), Rect16(outer.Left(), outer.Bottom() + 1 - m, outer.Width(), m),
             Rect16(outer.Left(), outer.Top() + m, m, outer.Height() - 2 * m), Rect16(outer.Right() + 1 - m, outer.Top() + m, m, outer.Height() - 2 * m) }) {
        style::for_each_gap(strip, parts, [&](Rect16 r) { display::fill_rect(r, back); });
    }
}

void draw_rounded_frame(Rect16 rect, Color back, Color border, Color fill, uint8_t radius, uint8_t border_w, std::span<const Rect16> parts) {
    if (noted(rect)) {
        return; // une tuile ou une pastille dans le contenu d'une carte : un morceau du contenu
    }
    if (!border_w && parts.empty()) {
        display::draw_rounded_rect(rect, back, fill, radius, MIC_ALL_CORNERS);
        return;
    }
    const int w = rect.Width(), h = rect.Height(), r = std::min<int>({ radius, w / 2, h / 2 }), bw = std::min<int>(border_w, r);
    const auto corner = [&](int x, int y) { // relatif à rect, dans un carré de coin
        const int cx = x < r ? x : w - 1 - x; // position dans le carré de coin le plus proche
        const int cy = y < r ? y : h - 1 - y;
        // Coin anticrénelé (retour du 22/11 : « Annuler » en escalier) : contour entre deux arcs concentriques,
        // mélangé en quarts au fond à l'intérieur et à back à l'extérieur
        const float d = spool::radius_in_square(cx, cy, 2 * r);
        // Contre ce que l'écran montre vraiment là : une couleur clé du thème y montre l'illustration (doc/od3d/DESIGN.md)
        const int ax = rect.Left() + x, ay = rect.Top() + y;
        const Color f = theme::under(fill, ax, ay);
        const Color inside = bw ? spool::mix_quarters(f, theme::under(border, ax, ay), spool::beyond_quarters(d, r - bw)) : f;
        return spool::mix_quarters(inside, theme::under(back, ax, ay), spool::beyond_quarters(d, r));
    };
    style::for_each_frame_piece(
        rect, r, bw, parts, [&](Rect16 p, bool inside) { display::fill_rect(p, inside ? fill : border); },
        [&](Rect16 p) { draw_pixels(p, [&](int x, int y) { return corner(p.Left() - rect.Left() + x, p.Top() - rect.Top() + y); }); });
}

void draw_frame(Rect16 outer, Color back, Color border, Color fill, uint8_t radius, uint8_t border_w, std::span<const Rect16> parts) {
    draw_margin(outer, back, parts);
    draw_rounded_frame(inner(outer), back, border, fill, radius, border_w, parts);
}

void draw_text(Rect16 rect, const string_view_utf8 &text, Font font, Color fg, Color bg, Align_t align) {
    if (card_clip.radius && style::inside(card_clip.body, rect)) {
        rect = layout::clear_of_corners(card_clip.body, card_clip.radius, rect);
    }
    if (noted(rect)) {
        return;
    }
    render_text_align(rect, text, font, bg, fg, { 0, 0, 0, 0 }, text_flags(align, is_multiline::no, check_overflow::no));
}

void draw_icon(point_i16_t at, const img::Resource &icon, Color bg, ropfn rop) {
    if (noted(Rect16(at, icon.w, icon.h))) {
        return;
    }
    display::draw_img(point_ui16(at.x, at.y), icon, bg, rop);
}

void draw_computed(Rect16 rect, PixelFn pixel, const void *ctx) {
    const Rect16 clip = rect.Intersection(style::screen_rect);
    if (clip.IsEmpty()) {
        return;
    }
    // Lot UI-0 : la bande suivante est calculée pendant que la précédente part par DMA, en une seule fenêtre
    struct Job {
        Rect16 rect;
        PixelFn pixel;
        const void *ctx;
    } const job { rect, pixel, ctx };
    ili9488_draw_bands(clip, [](const void *p, uint8_t *out, Rect16 band) {
        const Job &j = *static_cast<const Job *>(p);
        store_pixels(out, j.rect, band, j.pixel, j.ctx);
        theme::finish(out, band); // un pixel resté d'une couleur clé : ce qu'elle montre là, jamais la clé elle-même
    }, &job);
}

void draw_spool(point_i16_t at, const spool::Look &look, uint8_t d, Color back, std::optional<Color> ring) {
    if (noted(ring ? Rect16(at.x - 2, at.y - 2, d + 4, d + 4) : Rect16(at, d, d))) {
        return;
    }
    const spool::Disc disc(look, d);
    // Le bord de la bobine se mélange à ce que l'écran montre vraiment là (illustration du thème sous une couleur clé)
    if (!ring) {
        draw_pixels(Rect16(at.x, at.y, d, d), [&](int x, int y) { return disc.pixel(x, y, theme::under(back, at.x + x, at.y + y)); });
        return;
    }
    const int outer = d + 4; // anneau de 2 px, même centre que la bobine
    draw_pixels(Rect16(at.x - 2, at.y - 2, outer, outer), [&](int x, int y) {
        const float r = spool::radius_in_square(x, y, outer);
        return disc.at_radius(r, spool::edge_color(r, outer / 2, *ring, theme::under(back, at.x - 2 + x, at.y - 2 + y)));
    });
}

void fill_background(const window_t &frame, window_t *first, window_t *last) {
    std::array<Rect16, 40> rects;
    size_t n = 0;
    for (window_t *w = first; w; w = w == last ? nullptr : w->GetNext()) {
        if (!w->IsVisible() || w->GetRect().IsEmpty()) {
            continue;
        }
        if (n == rects.size()) {
            chrome::forget_all(); // effacés avant d'être repeints
            display::fill_rect(frame.GetRect(), frame.GetBackColor()); // trop d'éléments : tout le fond, comme Prusa
            return;
        }
        rects[n++] = w->GetRect();
    }
    style::for_each_gap(frame.GetRect(), std::span<const Rect16>(rects.data(), n), [&](Rect16 r) {
        display::fill_rect(r, frame.GetBackColor());
    });
}

bool draw_whole(window_frame_t &frame, window_t *first, window_t *last, void (*on_background)(window_frame_t &)) {
    if (!frame.IsVisible() || !frame.IsInvalid()) {
        return false;
    }
    // Comme window_frame_t::draw() : tout est à peindre, sauf une fenêtre cachée dont la place est couverte. Une fenêtre
    // neuve est déjà toute à peindre : l'invalider encore ferait oublier à l'en-tête et aux onglets qu'ils sont déjà à
    // l'écran (chrome::forget), et ils se repeignaient à chaque page
    for (window_t *w = first; w; w = w->GetNext()) {
        if (w->IsVisible() || !frame.GetFirstEnabledSubWin(w->GetRect())) {
            if (!w->IsInvalid() || w->HasValidBackground()) {
                w->Invalidate();
            }
        } else {
            w->Validate();
        }
    }
    std::array<window_t *, style::max_gap_rects> wins;
    std::array<Rect16, style::max_gap_rects> rects;
    size_t n = 0;
    for (window_t *w = first; w && n < wins.size(); w = w == last ? nullptr : w->GetNext()) {
        if (w->IsVisible() && !w->GetRect().IsEmpty()) {
            wins[n] = w;
            rects[n++] = w->GetRect();
        }
    }
    const auto draw = [&](size_t i) { wins[i]->Draw(); };
    const auto fill = [&](Rect16 r) { display::fill_rect(r, frame.GetBackColor()); };
    const std::span<const Rect16> elements(rects.data(), n);
    perf::note_whole(); // OD3D_UI.CSV : la ligne d'un changement de page
    // De haut en bas, sans onde depuis l'élément touché : la page arrive d'un coup (retour de l'utilisateur, 24/11)
    (void)chrome::take_origin();
    if (n == wins.size()) {
        fill_background(frame, first, last); // trop d'éléments : comme avant, le fond puis les éléments
    } else {
        style::paint_top_down(frame.GetRect(), elements, draw, fill);
    }
    for (window_t *w = first; w; w = w == last ? nullptr : w->GetNext()) {
        w->Draw(); // le reste (cachés, ou au-delà de 40) ; ceux déjà peints sont valides et passent
    }
    if (on_background) {
        on_background(frame);
    }
    for (window_t *w = last ? last->GetNext() : nullptr; w; w = w->GetNext()) {
        w->Draw(); // dialogues, par-dessus
    }
    return true;
}

// ---- Navigation ----

bool cleaner_ready() {
#if HAS_INDX()
    // Comme FilamentBtn_cb (screen_home.cpp), que notre accueil remplace
    if (config_store().selftest_result_nozzle_cleaner_calibration.get() != TestResult::passed) {
        return MsgBoxWarning(_("Please calibrate nozzle cleaner first before loading/unloading filaments."), { Response::Ok, Response::Ignore }) == Response::Ignore;
    }
#endif
    return true;
}

void open_filament_menu() {
#if !HAS_MMU2()
    if (cleaner_ready()) {
        open_screen<ScreenMenuFilament>(); // INDX : le menu de Prusa, par tête
    }
#else
    switch (MMU2::xState(marlin_vars().mmu2_state.get())) {
    case MMU2::xState::Active:
        open_screen<ScreenMenuFilamentMMU>();
        break;
    case MMU2::xState::Stopped:
        open_screen<ScreenMenuFilament>();
        break;
    case MMU2::xState::Connecting:
    case MMU2::xState::Bootloader:
        break; // le MMU démarre : comme l'accueil Prusa, rien tant qu'il ne répond pas
    }
#endif
}

void open_files() {
    open_screen<ScreenFiles>(); // sans clé, la grille le dit
}

void open_temperatures() {
    if (!Screens::Access()->IsScreenOpened<ScreenTemperatures>()) {
        open_screen<ScreenTemperatures>();
    }
}

// ---- Changement d'écran ----

namespace chrome {
    namespace {
        std::array<uint64_t, size_t(Slot::count)> on_display {}; ///< clé de ce que montre l'écran, 0 : inconnu
        uint8_t drawn_slots = 0; ///< dessinés par l'écran courant
        bool handed = false;
        const window_t *gap_parent = nullptr;
        Rect16 origin; ///< élément cliqué ou touché au dernier changement d'écran
        uint32_t origin_ms = 0;
        uint32_t shown_generation = 0; ///< thème de ce qui est noté dans on_display
        static_assert(size_t(Slot::count) <= 8);
    } // namespace

    uint64_t shown(Slot slot) {
        return on_display[size_t(slot)];
    }

    Rect16 take_origin() {
        const Rect16 r = std::exchange(origin, Rect16());
        return ticks_diff(ticks_ms(), origin_ms) < 1000 ? r : Rect16();
    }

    void gap_screen(const window_t *screen) {
        gap_parent = screen;
    }

    bool kept(Slot slot, uint64_t key, bool first, const window_t *parent) {
        // Ce qui est à l'écran a été peint sous un autre thème : rien n'est gardé (pastille des températures restée dans
        // les couleurs d'avant, 08/12)
        if (shown_generation != theme::generation) {
            on_display = {};
            shown_generation = theme::generation;
        }
        // Même élément sur un autre fond (verre sur l'accueil illustré, uni ailleurs) : pas le même dessin
        key ^= uint64_t(parent ? parent->GetBackColor().raw : 0) << 32;
        uint64_t &shown = on_display[size_t(slot)];
        if (parent != gap_parent) {
            shown = 0; // un dialogue ou un écran de Prusa peint par-dessus
            return false;
        }
        const bool same = first && shown == key;
        shown = key;
        drawn_slots |= 1 << size_t(slot);
        return same;
    }

    void forget(Slot slot) {
        on_display[size_t(slot)] = 0;
    }

    void forget_all() {
        on_display = {};
    }

    void hand_over(window_frame_t &screen) {
        // Un élément (pas une liste entière) cliqué ou touché : le nouvel écran se peint en onde depuis lui ; sinon (appui
        // long, balayage, fin d'une opération) de haut en bas
        const window_t *focused = window_t::GetFocusedWindow();
        const bool clicked = last_gui_input_event == GUI_event_t::CLICK || last_gui_input_event == GUI_event_t::TOUCH_CLICK;
        origin = clicked && focused && 4 * uint32_t(focused->GetRect().Width()) * focused->GetRect().Height() < uint32_t(style::screen_w) * style::screen_h ? focused->GetRect() : Rect16();
        origin_ms = ticks_ms();
        if (&screen != gap_parent) {
            return;
        }
        // Zone à repeindre en attente (dialogue refermé, élément caché) : ce qu'elle couvre n'est plus sûr
        struct FrameAccess : window_frame_t {
            static Rect16 pending(const window_frame_t &f) {
                return (f.*(&FrameAccess::getInvalidationRect))();
            }
        };
        const bool on_screen = !screen.HasDialog() && !screen.IsInvalid() && FrameAccess::pending(screen).IsEmpty();
        // Ce que l'écran n'a pas dessiné lui-même (onglets d'un écran sans onglets, retour caché) a été recouvert
        for (size_t i = 0; i < on_display.size(); ++i) {
            if (!on_screen || !(drawn_slots & (1 << i))) {
                on_display[i] = 0;
            }
        }
        handed = true;
    }

    void next_screen() {
        if (!handed) {
            forget_all();
        }
        handed = false;
        drawn_slots = 0;
        gap_parent = nullptr;
    }
} // namespace chrome

// ---- Écran ----

Panel::Panel(window_t *parent, Rect16 rect, const string_view_utf8 &title)
    : window_t(parent, rect)
    , title(title) {}

void Panel::unconditionalDraw() {
    const Rect16 r = GetRect();
    display::draw_rounded_rect(r, style::screen, style::surface, style::radius_big, MIC_ALL_CORNERS);
    draw_text(Rect16(r.Left() + 12, r.Top() + 7, 170, height(Font::small)), title, Font::small, style::text_strong, style::surface);
}

Screen::Screen(bool has_back, Color back)
    : has_back(has_back)
    , theme_generation(theme::generation) {
    SetBackColor(back);
    chrome::gap_screen(this);
}



screen_init_variant Screen::GetCurrentState() const {
    screen_init_variant state;
    size_t i = 0;
    for (window_t *w = GetFirstEnabledSubWin(); w; w = GetNextEnabledSubWin(w), ++i) {
        if (w->IsFocused()) {
            // Pas un onglet : on quitte l'écran par lui, et au retour son focus restait sur « Réglages » alors qu'on était
            // dans l'Accueil (retour du 22/11) ; l'écran revient alors avec son focus de départ
            if (!style::inside(style::tab_bar_rect, w->GetRect())) {
                state.SetPosition(i);
            }
            break;
        }
    }
    return state;
}

void Screen::InitState(screen_init_variant var) {
    if (!var.GetPosition()) {
        return;
    }
    size_t i = *var.GetPosition();
    window_t *w = GetFirstEnabledSubWin();
    while (w && i--) {
        w = GetNextEnabledSubWin(w);
    }
    if (w) {
        w->SetFocus();
    }
}

void Screen::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    // Construit sous un autre thème (choisi ailleurs, ou cet écran laissé sous un dialogue) : reconstruit à sa place,
    // ses fenêtres ont gardé les couleurs de leur construction
    if (event == GUI_event_t::LOOP && !HasDialog()) {
        follow_theme_changes(); // un thème personnel rangé ou retiré par le réseau
    }
    if (event == GUI_event_t::LOOP && theme_generation != theme::generation && !HasDialog()) {
        theme_generation = theme::generation;
        Screens::Access()->recreate_current();
    }
    if (event == GUI_event_t::LOOP && !HasDialog()) {
        calibration_follow(); // série de l'assistant : l'écran de la mesure en cours, avec ses courbes
#if HAS_MMU2()
        // F13 : une bobine vient de passer sous son seuil d'alerte (une fois par passage), sur nos écrans seulement
        // Sans boîte de message : elle bloquait les dialogues de l'impression (chargement, erreurs du MMU) tant qu'elle
        // restait ouverte (RET-22)
        if (const auto slot = spool_usage::take_low_alert()) {
            const auto usage = spool_usage::report(*slot);
            StringViewUtf8Parameters<16> params;
            show_notice(_("Spool %d: %d g\nrunning low").formatted(params, *slot + 1, usage ? int(usage->remaining_g) : 0));
        }
#endif
#if HAS_LOADCELL() && HAS_MMU2()
        // F38 : chocs répétés au même endroit (la pause, si demandée, est déjà faite par le fil de Marlin). En bandeau :
        // une boîte de message cachait les écrans de Prusa (M600, fin de bobine) tant qu'elle restait ouverte (I-01)
        if (const auto hit = collision::take_alert()) {
            StringViewUtf8Parameters<24> params;
            if (hit->test) {
                show_notice(_("Collision test\n%d hits seen").formatted(params, int(hit->hits)));
            } else {
                const string_view_utf8 text = hit->paused ? _("Hit X%d Y%d\nprint paused") : _("Hit X%d Y%d\nprint goes on");
                show_notice(text.formatted(params, int(hit->x_mm), int(hit->y_mm)));
            }
        }
#endif
    }
    if (event == GUI_event_t::HELD_RELEASED && has_back) {
        if (!GetFirstDialog()) { // sous un éditeur de valeur ou une question, l'écran ne se ferme pas derrière
            close_screen();
        }
        return;
    }
    // Sans capture, molette, clic et toucher passent par la fenêtre qui a le focus : un dialogue ou un élément détruit
    // qui l'avait le laisse à personne, et plus rien ne répondrait. Il revient au premier élément actif.
    if ((event == GUI_event_t::KNOB || event == GUI_event_t::CLICK || event == GUI_event_t::TOUCH_CLICK) && !get_focused_child_window()) {
        if (window_t *first = GetFirstEnabledSubWin()) {
            first->SetFocus();
        }
    }
    screen_t::windowEvent(sender, event, param);
}

void Screen::draw() {
    if (!draw_whole(*this, getFirstNormal(), getLastNormal(), [](window_frame_t &screen) { static_cast<Screen &>(screen).unconditionalDraw(); })) {
        screen_t::draw();
    }
}

void Screen::unconditionalDraw() {
    // Le fond est peint par draw_whole(), avec chaque élément
}

void GapFrame::draw() {
    if (!gaps_only || !draw_whole(*this, getFirstNormal(), getLastNormal())) {
        window_frame_t::draw();
    }
}

void draw_spinner(Rect16 box, uint8_t w, uint8_t step, Color bg, std::optional<uint8_t> from) {
    const uint8_t d = box.Width();
    const auto paint = [&](Rect16 part) { // part : relatif au carré
        if (part.IsEmpty()) {
            return;
        }
        draw_pixels(Rect16(box.Left() + part.Left(), box.Top() + part.Top(), part.Width(), part.Height()), [&](int x, int y) {
            return spinner::pixel(part.Left() + x, part.Top() + y, d, w, step, bg);
        });
    };
    if (!from) {
        paint(Rect16(0, 0, d, d));
        return;
    }
    for (const Rect16 &part : spinner::changed(d, w, *from, step)) {
        paint(part);
    }
}

// ---- Tampons partagés ----

namespace {
    // Un seul tampon par usage au lieu d'un par écran (2,7 Ko de courbes et 1,2 Ko de textes statiques avant). Jamais
    // deux utilisateurs à la fois : tous sont dans le fil de l'interface et un seul écran existe à la fois. Une courbe
    // remplit puis lit ses hauteurs dans un même unconditionalDraw(), sans rien dessiner d'autre entre les deux ; les boîtes
    // de message sont modales : celle qui est ouverte capte les entrées, aucune autre de ces boîtes ne s'ouvre avant sa
    // fermeture (clics bloqués).
    std::array<std::byte, scratch_size> scratch;
    std::array<char, message_size> message;
} // namespace

std::byte *scratch_bytes() {
    return scratch.data();
}

std::span<char> message_text() {
    return message;
}

// ---- Éléments ----

Spinner::Spinner(window_t *parent, point_i16_t at)
    : window_t(parent, Rect16(at.x, at.y, size, size)) {}

void Spinner::unconditionalDraw() {
    // Fond invalidé (ouverture, dialogue refermé) : tout ; sinon, ce qui a bougé depuis l'image d'avant
    const uint8_t step = spinner::step_at(ticks_ms());
    draw_spinner(GetRect(), 4, step, GetParent() ? GetParent()->GetBackColor() : GetBackColor(), HasValidBackground() ? drawn : std::nullopt);
    drawn = step;
}

void Spinner::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::TEXT_ROLL && drawn != spinner::step_at(ticks_ms())) {
        const bool background_valid = HasValidBackground(); // comme Card::invalidate_content
        Invalidate();
        if (background_valid) {
            ValidateBackground();
        }
    }
    window_t::windowEvent(sender, event, param);
}

Color ground(const window_t *parent) {
    return parent && parent->GetBackColor() == style::canvas ? style::canvas : style::screen;
}

namespace {
    /// COLOR_NONE : le fond de l'écran (DESIGN.md : un élément se détoure toujours sur le fond de son écran)
    Color back_of(const window_t *parent, Color back) {
        return back != COLOR_NONE ? back : ground(parent);
    }
} // namespace

Card::Card(window_t *parent, Rect16 rect, Action action, Color body_color, Color back, uint8_t radius)
    : window_t(parent, rect)
    , action(action)
    // COLOR_NONE : une carte sur le fond illustré est de verre, ailleurs de la couleur des cartes (DESIGN.md)
    , body_color(body_color != COLOR_NONE ? body_color : back_of(parent, back) == style::canvas ? style::glass : style::surface)
    , back(back_of(parent, back))
    , radius(radius) {
    Enable();
}

Rect16 Card::body() const {
    return inner(GetRect());
}

Color Card::fill() const {
    return IsFocused() ? style::focused(body_color) : body_color;
}

void Card::invalidate_content() {
    // Comme IWindowMenu : le fond reste valide si rien d'autre ne l'a invalidé (focus, dialogue refermé)
    const bool background_valid = HasValidBackground();
    Invalidate();
    if (background_valid) {
        ValidateBackground();
    }
}

void Card::draw_card(Color border, uint8_t border_w) {
    Parts parts;
    ContentOf content(body(), radius);
    {
        Record record(parts);
        draw_content(body());
    }
    draw_frame(GetRect(), back, border, fill(), radius, border_w, parts.span());
    draw_content(body());
}

void Card::unconditionalDraw() {
    if (HasValidBackground()) {
        ContentOf content(body(), radius);
        draw_content(body()); // invalidate_content : le contenu seul
    } else {
        draw_card(fill(), 0); // focus, ou tout à repeindre : le corps autour du contenu, puis le contenu
    }
}

void Card::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::CLICK:
    case GUI_event_t::TOUCH_CLICK:
        // Toujours consommé : window_t le renverrait au parent, qui le renverrait à l'élément ciblé
        if (action && IsEnabled()) {
            click_sound(event == GUI_event_t::TOUCH_CLICK);
            action();
        }
        break;
    default:
        window_t::windowEvent(sender, event, param);
        break;
    }
}

void Card::click_sound(bool touch) const {
    if (body_color == style::accent) {
        ui_sounds::play(ui_sounds::Cue::confirm);
    } else if (touch) {
        ui_sounds::play(ui_sounds::Cue::tap);
    }
}

IconButton::IconButton(window_t *parent, Rect16 rect, Action action, const img::Resource &icon, const string_view_utf8 &label, Color body_color, uint8_t radius)
    : Card(parent, rect, action, body_color, COLOR_NONE, radius)
    , icon(icon)
    , label(label) {}

void IconButton::draw_content(Rect16 body) {
    const int16_t x = body.Left() + (body.Width() - icon.w) / 2;
    if (label.isNULLSTR()) {
        draw_icon({ x, int16_t(body.Top() + (body.Height() - icon.h) / 2) }, icon, fill());
        return;
    }
    draw_icon({ x, int16_t(body.Top() + 12) }, icon, fill());
    // Le fond du libellé ne repeint pas les coins arrondis du bas (« MMU > » de l'accueil : 56 px de haut)
    draw_text(layout::clear_of_corners(body, radius, Rect16(body.Left(), body.Top() + 33, body.Width(), height(Font::small))), label, Font::small, style::text_strong, fill(), Align_t::Center());
}

IconCard::IconCard(window_t *parent, Rect16 body, Action action, const img::Resource &icon, Color tile, const string_view_utf8 &title, const string_view_utf8 &subtitle)
    : Card(parent, style::with_ring(body), action)
    , icon(icon)
    , tile(tile)
    , title(title)
    , subtitle(subtitle) {}

void IconCard::set_subtitle(const string_view_utf8 &set) {
    if (!subtitle.is_same_ref(set)) {
        subtitle = set;
        invalidate_content();
    }
}

void IconCard::draw_content(Rect16 body) {
    // Tuile de 22 px : le titre en gras (8 caractères, « Fichiers », « Contrôle ») garde une marge dans 128 px
    const Rect16 t(body.Left() + 7, body.Top() + (body.Height() - 22) / 2, 22, 22);
    const Rect16 glyph(t.Left() + 3, t.Top() + 3, 16, 16);
    draw_rounded_frame(t, fill(), tile, tile, style::radius_small, 0, std::span<const Rect16>(&glyph, 1)); // la tuile autour de l'icône
    draw_icon({ glyph.Left(), glyph.Top() }, icon, tile);
    const int16_t x = t.Left() + t.Width() + 5;
    const uint16_t w = body.Left() + body.Width() - x;
    // Textes jusqu'au bord droit : leur fond s'arrête avant les coins arrondis
    const Rect16 title_rect = layout::clear_of_corners(body, radius, Rect16(x, body.Top() + 7, w, height(Font::normal)));
    // En petit s'il ne tient pas en gras (« Steuerung », « Sterowanie » : 9 et 10 caractères pour 8)
    const Font title_font = title.computeNumUtf8Chars() * width(Font::normal) <= title_rect.Width() ? Font::normal : Font::small;
    draw_text(title_rect, title, title_font, style::text_strong, fill());
    draw_text(layout::clear_of_corners(body, radius, Rect16(x, body.Top() + 27, w, height(Font::small))), subtitle, Font::small, style::text_muted, fill());
}

Nozzle nozzle_shown() {
    auto &vars = marlin_vars();
#if HAS_TOOLCHANGER()
    if (!PhysicalToolIndex::currently_selected_opt()) {
        std::array<float, PhysicalToolIndex::count> temps;
        for (const PhysicalToolIndex tool : PhysicalToolIndex::all()) {
            temps[tool.to_raw()] = vars.hotend(tool).temp_nozzle.get();
        }
        auto &h = vars.hotend(PhysicalToolIndex::from_raw(uint8_t(style::hottest(temps))));
        return { h.temp_nozzle.get(), h.target_nozzle.get() };
    }
#endif
    auto &h = vars.active_hotend();
    return { h.temp_nozzle.get(), h.target_nozzle.get() };
}

Temps Temps::read() {
    static Temps held; // ce qui est à l'écran : en-tête de chaque écran, carte de l'accueil, écran Températures
    held.nozzle = style::held_degrees(nozzle_shown().temp, held.nozzle);
    held.bed = style::held_degrees(marlin_vars().temp_bed.get(), held.bed);
#if HAS_CHAMBER_API()
    const auto chamber = buddy::chamber().current_temperature();
    held.chamber = chamber ? style::held_degrees(static_cast<float>(*chamber), held.chamber) : int16_t(-1);
#endif
    return held;
}

void draw_temps(Rect16 rect, const Temps &temps, Color fg, Color bg, bool centered) {
    if (noted(rect)) {
        return;
    }
    const img::Resource *icons[] = { &img::nozzle_16x16, &img::heatbed_16x16, &img::enclosure_16x16 };
    const int16_t values[] = { temps.nozzle, temps.bed, temps.chamber };
    constexpr int16_t icon_gap = 2, item_gap = 6;
    constexpr uint16_t char_w = width(Font::small);

    char texts[3][8];
    uint16_t total = 2 * item_gap;
    for (int i = 0; i < 3; ++i) {
        // Négatif : pas encore mesuré (Marlin démarre à -1) ou chambre sans capteur
        if (values[i] < 0) {
            strlcpy(texts[i], "--\xC2\xB0", sizeof(texts[i]));
        } else {
            snprintf(texts[i], sizeof(texts[i]), "%d\xC2\xB0", std::min<int>(values[i], 999));
        }
        total += 16 + icon_gap + (strlen(texts[i]) - 1) * char_w; // « ° » : 2 octets, 1 caractère
    }

    // Chaque morceau peint son fond : pas d'effacement global, donc pas de clignotement
    int16_t pen = rect.Left();
    const auto fill_to = [&](int16_t x) {
        if (x > pen) {
            display::fill_rect(Rect16(pen, rect.Top(), x - pen, rect.Height()), bg);
            pen = x;
        }
    };
    fill_to(centered && rect.Width() > total ? pen + (rect.Width() - total) / 2 : pen);
    for (int i = 0; i < 3; ++i) {
        if (i) {
            fill_to(pen + item_gap);
        }
        draw_icon({ pen, rect.Top() }, *icons[i], bg);
        pen += 16;
        fill_to(pen + icon_gap);
        const uint16_t w = (strlen(texts[i]) - 1) * char_w;
        draw_text(Rect16(pen, rect.Top(), w, height(Font::small)), string_view_utf8::MakeRAM(texts[i]), Font::small, fg, bg);
        pen += w;
    }
    fill_to(rect.Left() + rect.Width());
}

TempsCard::TempsCard(window_t *parent, Rect16 body)
    : Card(parent, style::with_ring(body), open_temperatures)
    , temps(Temps::read()) {}

void TempsCard::draw_content(Rect16 body) {
    draw_text(Rect16(body.Left() + 10, body.Top() + 7, body.Width() - 20, height(Font::normal)), _("Temperatures"), Font::normal, style::text_strong, fill());
    draw_temps(Rect16(body.Left() + 10, body.Top() + 29, body.Width() - 20, 16), temps, style::text_soft, fill(), false);
}

void TempsCard::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP) {
        if (const Temps t = Temps::read(); t != temps) {
            temps = t;
            invalidate_content();
        }
    }
    Card::windowEvent(sender, event, param);
}

void menu_back() {
    Screens::Access()->close_screen_or_dialog(); // dans le dialogue de choix (T102) : le ferme, l'écran dessous reste
}

// ---- Alerte de l'en-tête ----

namespace {
    constexpr uint32_t notice_ms = 8000;
    std::array<char, 48> notice_text {}; ///< deux lignes séparées par '\n' ; vide : pas d'alerte
    std::optional<uint32_t> notice_since; ///< premier affichage en entier

} // namespace

void show_notice(const string_view_utf8 &text) {
    text.copyToRAM(notice_text.data(), notice_text.size());
    notice_since.reset();
}

namespace {
    std::optional<ClientFSM> fsm_top_type() {
        return marlin_vars().peek_fsm_states([](const auto &states) -> std::optional<ClientFSM> {
            const auto top = states.get_top();
            return top ? std::optional(top->fsm_type) : std::nullopt;
        });
    }
} // namespace

void loop_until_closed_or_fsm() {
    const auto opened_over = fsm_top_type();
    Screens::Access()->gui_loop_until_dialog_closed([opened_over] {
        if (fsm_top_type() != opened_over) {
            Screens::Access()->close_dialog(); // DialogHandler::Loop ouvre l'écran de Prusa au tour suivant
        }
    });
}

// ---- En-tête et barre d'onglets (T105) : une fenêtre peinte d'un flux, des cibles invisibles ----

namespace {
    int header_count = 0; ///< en-têtes construits (un seul écran vit à la fois ; un dialogue n'en a pas)
    constexpr uint32_t spin_step_ms = 100; ///< l'anneau de la pastille et du bandeau : 10 images/s, comme avant

    void go_back() {
        Screens::Access()->close_screen();
    }

    /// L'icône du réseau, comme l'en-tête de Prusa (window_header_t::updateNetwork) : nullptr sans lien ; up : connecté
    const img::Resource *network_icon(bool &up) {
        const uint32_t id = netdev_get_active_id();
        const auto status = netdev_get_status(id);
        up = status == NETDEV_NETIF_UP;
        if (status == NETDEV_UNLINKED) {
            return nullptr;
        }
#if HAS_ESP()
        if (id == NETDEV_ESP_ID) {
            static uint32_t last_signal_ms = 0;
            static int8_t signal = 0;
            if (const uint32_t now = ticks_ms(); ticks_diff(now, last_signal_ms) > 1000) {
                last_signal_ms = now;
                signal = esp_signal_strength().value_or(0);
            }
            return (!up || signal >= -70) ? &img::wifi_16x16 : (signal >= -80 ? &img::wifi_mid_16x16 : &img::wifi_low_16x16);
        }
#endif
        return &img::lan_16x16;
    }

    /// L'alerte tient-elle en entier (deux lignes) à la place du titre ? (la même règle que ui::header)
    bool notice_fits(Rect16 title) {
        // Caractères de la ligne la plus longue (UTF-8 : « č » compte pour un, pas deux)
        size_t longest = 0, chars = 0;
        for (const char *p = notice_text.data(); *p; ++p) {
            chars = *p == '\n' ? 0 : chars + ((*p & 0xC0) != 0x80);
            longest = std::max(longest, chars);
        }
        return title.Height() >= 2 * style::line_h(style::font_body) && longest * style::char_w(style::font_body) <= size_t(title.Width());
    }

    bool shows_band(const ui::Status &s) {
        return s.kind == ui::Status::Kind::busy || s.kind == ui::Status::Kind::ask || s.kind == ui::Status::Kind::failed;
    }

    /// Ce qu'un dessin de l'en-tête montre, en 64 bits (FNV-1a) : la clé de chrome::kept
    struct Hash {
        uint64_t h = 1469598103934665603ull;
        void mix(const void *p, size_t n) {
            for (size_t i = 0; i < n; ++i) {
                h = (h ^ static_cast<const uint8_t *>(p)[i]) * 1099511628211ull;
            }
        }
    };
} // namespace

bool header_shown() {
    return header_count > 0;
}

ChromeView::ChromeView(window_t *parent, Rect16 rect, chrome::Slot slot, ui::Paint paint)
    : window_t(parent, rect)
    , paint(paint)
    , slot(slot) {}

ui::Ground ChromeView::ground() const {
    return od3d::ground(GetParent()) == style::canvas ? ui::Ground::illustration : ui::Ground::page;
}

void ChromeView::mark(Rect16 r) {
    if (const Rect16 part = r.Intersection(GetRect()); !part.IsEmpty()) {
        Invalidate(part); // vide, Invalidate() voudrait dire « tout »
    }
}

void ChromeView::invalidate(Rect16 rect) {
    // L'écran passe à toutes ses fenêtres le rectangle qu'il repeint : seule la part qui coupe celle-ci compte
    if (!rect.IsEmpty()) {
        rect = rect.Intersection(GetRect());
        if (rect.IsEmpty()) {
            return;
        }
    }
    if (first_draw) {
        window_t::invalidate(rect); // pas encore dessinée : elle l'est en entier, ou gardée (titre, réglages de l'écran)
        return;
    }
    chrome::forget(slot);
    if (rect.IsEmpty()) {
        whole = true;
    } else {
        dirty += rect;
    }
    window_t::invalidate(rect);
}

void ChromeView::unconditionalDraw() {
    Rect16 r = whole || dirty.IsEmpty() ? GetRect() : dirty;
    whole = false;
    dirty = Rect16();
    // Le même en-tête (la même barre) est déjà à l'écran, laissé par l'écran d'avant : seul ce qui change d'un écran à
    // l'autre est recomposé (le titre), rien pour la barre d'onglets
    if (chrome::kept(slot, key(), std::exchange(first_draw, false), GetParent())) {
        r = kept_part();
    }
    ui::render(r, paint, this, ui::screen_sink);
}

// ---- En-tête ----

Header::View::View(window_t *parent, Header &owner, Rect16 rect)
    : ChromeView(parent, rect, chrome::Slot::back, paint)
    , owner(owner) {}

void Header::View::paint(ui::Canvas &c, const void *view) {
    const View &v = *static_cast<const View *>(view);
    c.background(v.ground());
    ui::header(c, v.owner.chrome);
}

uint64_t Header::View::key() const {
    const ui::Chrome &ch = owner.chrome;
    Hash k;
    k.mix(&ch.has_back, sizeof(ch.has_back));
    k.mix(&ch.compact, sizeof(ch.compact));
    k.mix(&ch.nozzle, sizeof(ch.nozzle));
    k.mix(&ch.bed, sizeof(ch.bed));
    k.mix(&ch.chamber, sizeof(ch.chamber));
    k.mix(&ch.network, sizeof(ch.network));
    k.mix(&ch.network_up, sizeof(ch.network_up));
    k.mix(ch.clock.data(), ch.clock.size());
    k.mix(&ch.island, sizeof(ch.island));
    k.mix(ch.island_text.data(), ch.island_text.size());
    k.mix(&ch.spin, sizeof(ch.spin));
    k.mix(&ch.status, sizeof(ch.status));
    k.mix(ch.notice.data(), ch.notice.size());
    k.mix(&ch.focus, sizeof(ch.focus));
    return k.h | 1; // jamais 0 (inconnu)
}

Rect16 Header::View::kept_part() const {
    return owner.parts().title; // le titre, ou ce qui est à sa place (pastille, alerte, bandeau)
}

void Header::View::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP) {
        owner.refresh(false);
    }
    ChromeView::windowEvent(sender, event, param);
}

Header::Target::Target(window_t *parent, Header &owner, uint8_t tag, Rect16 body)
    : window_t(parent, style::with_ring(body))
    , tag(tag)
    , owner(owner) {
    Enable();
}

void Header::Target::enable(bool set) {
    // Toujours visible (elle ne peint rien) : cacher une fenêtre fait repeindre sa place par l'écran
    if (IsEnabled() == set) {
        return;
    }
    if (!set && IsFocused()) {
        // Comme ui::Zone : le focus passe à la voisine
        const window_frame_t &frame = *static_cast<window_frame_t *>(GetParent());
        window_t *next = frame.GetNextEnabledSubWin(this);
        if (!next) {
            next = frame.GetPrevEnabledSubWin(this);
        }
        if (next) {
            next->SetFocus();
        }
    }
    set_enabled(set);
}

void Header::Target::move(Rect16 body) {
    if (!body.IsEmpty() && !(style::with_ring(body) == GetRect())) {
        SetRect(style::with_ring(body));
    }
}

Rect16 Header::Target::get_rect_for_touch() const {
    return tag == ui::tag_back ? style::back_touch : GetRect();
}

void Header::Target::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::CLICK:
    case GUI_event_t::TOUCH_CLICK:
        // Toujours consommé, comme Card : window_t le renverrait au parent, qui le renverrait à la cible
        if (IsEnabled()) {
            if (tag == ui::tag_back) {
                if (!ui_sounds::play(ui_sounds::Cue::back)) {
                    sound::play(SoundType::button_echo); // sons de l'interface coupés : le bip de Prusa, comme avant
                }
            } else if (event == GUI_event_t::TOUCH_CLICK) {
                ui_sounds::play(ui_sounds::Cue::tap);
            }
            owner.activate(tag);
        }
        return;
    case GUI_event_t::TOUCH_SWIPE_LEFT:
    case GUI_event_t::TOUCH_SWIPE_RIGHT:
        // Le balayage, dans les deux sens, est le retour (comme les écrans de Prusa) ; pas pendant le réglage d'une valeur à
        // la molette ; dans un menu, sa ligne « Retour » le prend (WindowMenu) : un seul retour, un seul son
        if (tag == ui::tag_back && IsVisible() && IsEnabled() && !IWindowMenuItem::edited_item() && owner.back_action != menu_back) {
            if (!ui_sounds::play(ui_sounds::Cue::back)) {
                sound::play(SoundType::button_echo);
            }
            owner.activate(tag);
        }
        return;
    case GUI_event_t::FOCUS_IN:
    case GUI_event_t::FOCUS_OUT:
        owner.focus_changed(*this, event == GUI_event_t::FOCUS_IN);
        break;
    default:
        break;
    }
    window_t::windowEvent(sender, event, param);
}

Header::Header(window_t *parent, const string_view_utf8 &title, bool has_back, Card::Action back_action, bool compact)
    : chrome { .title = ui::of(title), .has_back = has_back && !compact, .compact = compact, .tab = ui::no_tab }
    , back_action(back_action)
    , view(parent, *this, Rect16::fromLTRB(0, 0, style::screen_w, ui::header_parts(false, compact, 5).line.Bottom() + 1))
    , back(parent, *this, ui::tag_back, ui::header_parts(true, false, 5).back)
    , first(parent, *this, ui::tag_island, ui::header_parts(true, compact, 5).island)
    , second(parent, *this, ui::tag_temps, ui::header_parts(true, compact, 5).temps) {
    ++header_count;
    refresh(true);
}

Header::~Header() {
    --header_count;
}

ui::HeaderParts Header::parts() const {
    return ui::header_parts(chrome.has_back, chrome.compact, uint8_t(std::max<size_t>(strnlen(chrome.clock.data(), chrome.clock.size()), 5)));
}

void Header::show_back(bool show) {
    show = show && !chrome.compact;
    if (show != chrome.has_back) {
        chrome.has_back = show;
        view.mark(view.GetRect()); // le titre se déplace
    }
    place_targets();
}

void Header::set_title(const string_view_utf8 &text) {
    chrome.title = ui::of(text);
    view.mark(parts().title);
}

void Header::keep_title() {
    band_allowed = false;
    chrome.status = {};
    view.mark(view.GetRect());
    place_targets();
}

void Header::set_inert() {
    inert = true;
    keep_title();
}

void Header::refresh(bool all) {
    ui::Chrome &ch = chrome;
    ui::HeaderParts p = parts();
    const uint32_t now = ticks_ms();

    // L'heure : sa largeur (12 ou 24 h) place les températures, la pastille et le titre
    time_tools::update_time();
    std::array<char, 9> clock {};
    strlcpy(clock.data(), time_tools::get_time(), clock.size());
    if (clock != ch.clock) {
        const bool moved = strlen(clock.data()) != strlen(ch.clock.data());
        ch.clock = clock;
        view.mark(moved ? view.GetRect() : p.clock);
        p = parts();
    }

    if (const Temps t = Temps::read(); t.nozzle != ch.nozzle || t.bed != ch.bed || t.chamber != ch.chamber) {
        ch.nozzle = t.nozzle;
        ch.bed = t.bed;
        ch.chamber = t.chamber;
        view.mark(p.temps);
    }

    bool up = true;
    if (const img::Resource *net = network_icon(up); net != ch.network || up != ch.network_up) {
        ch.network = net;
        ch.network_up = up;
        view.mark(Rect16(p.network.x, p.network.y, style::icon, style::icon));
    }

    // Le bandeau d'état : relu quand op_status change ; son anneau tourne seul (son carré seulement)
    const bool band_was = shows_band(ch.status);
    ui::Status st = ch.status;
    if (band_allowed && (all || op_status::serial() != status_serial)) {
        status_serial = op_status::serial();
        status_now(st);
    }
    if (st.kind == ui::Status::Kind::busy && st.percent < 0 && ticks_diff(now, spin_ms) >= int32_t(spin_step_ms)) {
        st.spin = spinner::step_at(now);
        spin_ms = now;
    }
    if (!(st == ch.status)) {
        ui::Status spun = ch.status;
        spun.spin = st.spin;
        ch.status = st;
        const bool band = shows_band(st);
        if (band != band_was) {
            view.mark(view.GetRect()); // le bandeau prend la place du titre, de la pastille, des températures et de l'heure
        } else if (band) {
            view.mark(spun == st ? Rect16(p.status.Left(), p.status.Top(), style::h_chrome, style::h_chrome) : p.status);
        }
    }
    const bool band = shows_band(ch.status);

    // La pastille (cachée sous le bandeau) : impression, processus, attente, préchauffage
    if (const island::Face f = island::face(); f != ch.island || all) {
        ch.island = f;
        island::text(f, ch.island_text.data(), ch.island_text.size());
        if (!band) {
            view.mark(p.title); // elle cache le titre, qui revient quand elle part
        }
    }
    if (island::spins(ch.island.kind) && ticks_diff(now, spin_ms) >= int32_t(spin_step_ms)) {
        ch.spin = spinner::step_at(now);
        spin_ms = now;
        if (!band) {
            view.mark(Rect16(p.island.Left(), p.island.Top(), style::h_chrome, style::h_chrome));
        }
    }

    // L'alerte de 8 s, à la place du titre, quand elle y tient en entier (le bandeau la retarde)
    if (notice_since && ticks_diff(now, *notice_since) >= int32_t(notice_ms)) {
        notice_text[0] = '\0'; // montrée assez longtemps : une seule fois
        notice_since.reset();
    }
    const bool notice = notice_text[0] && !band && notice_fits(p.title);
    if (notice && !notice_since) {
        notice_since = now;
    }
    if (std::array<char, 48> shown {}; (notice ? notice_text : shown) != ch.notice) {
        ch.notice = notice ? notice_text : shown;
        view.mark(p.title);
    }

    place_targets();
}

void Header::place_targets() {
    const ui::HeaderParts p = parts();
    const bool band = shows_band(chrome.status);
    back.enable(chrome.has_back && !inert);
    using K = ui::Status::Kind;
    if (band) {
        first.tag = ui::tag_status;
        first.move(p.status);
        first.enable(!inert && (chrome.status.kind == K::ask || (chrome.status.kind == K::failed && !op_status::now().active)));
        second.tag = ui::tag_cancel;
        second.move(ui::status_cancel(p.status));
        second.enable(!inert && chrome.status.kind == K::busy && chrome.status.can_cancel);
    } else {
        first.tag = ui::tag_island;
        first.move(p.island);
        first.enable(!inert && chrome.island.kind != island::Kind::none);
        second.tag = ui::tag_temps; // pas ciblable sous le bandeau, qui le cache
        second.move(p.temps);
        second.enable(!inert);
    }
    // Une cible qui change de rôle garde le focus : il suit son tag
    uint8_t focus = ui::no_focus;
    for (const Target *t : { &back, &first, &second }) {
        if (t->IsFocused()) {
            focus = t->tag;
        }
    }
    if (focus != chrome.focus) {
        chrome.focus = focus;
        view.mark(view.GetRect());
    }
}

void Header::focus_changed(const Target &target, bool in) {
    if (in) {
        chrome.focus = target.tag;
    } else if (chrome.focus == target.tag) {
        chrome.focus = ui::no_focus;
    }
    view.mark(target.GetRect());
}

void Header::activate(uint8_t tag) {
    switch (tag) {
    case ui::tag_back:
        (back_action ? back_action : go_back)();
        break;
    case ui::tag_island:
        island::activate();
        break;
    case ui::tag_temps:
        open_temperatures();
        break;
    case ui::tag_status:
        status_touched(); // une question : sa feuille ; un échec : Réessayer, Fermer
        break;
    case ui::tag_cancel:
        op_status::cancel();
        break;
    default:
        break;
    }
}

// ---- Barre d'onglets ----

namespace {

    void tab_home() {
        Screens::Access()->CloseAll();
    }
    void tab_print() {
        open_print_tab(); // l'écran Impression pendant une impression, sinon les fichiers
    }
    void tab_workshop() {
        open_section<ScreenMMU>(); // l'étagère ; INDX (IG-03) : une carte par tête, et le menu Filament de Prusa
    }
    void tab_settings() {
        open_section<ScreenSettings>();
    }
    constexpr Card::Action tab_actions[] = { tab_home, tab_print, tab_workshop, tab_settings };

} // namespace

TabBar::View::View(window_t *parent, Tab active)
    : ChromeView(parent, Rect16::fromLTRB(0, style::tab_line.Top(), style::screen_w, style::screen_h), chrome::Slot::marker, paint)
    , tab(uint8_t(active)) {}

void TabBar::View::paint(ui::Canvas &c, const void *view) {
    const View &v = *static_cast<const View *>(view);
    ui::Chrome ch; // la barre ne lit que l'onglet actif et le focus
    ch.tab = v.tab;
    ch.focus = v.focus;
    c.background(v.ground());
    ui::tab_bar(c, ch);
}

uint64_t TabBar::View::key() const {
    return 1 | uint64_t(tab) << 1 | uint64_t(focus) << 8;
}

TabBar::Button::Button(window_t *parent, View &view, Tab tab)
    : window_t(parent, ui::tab_rect(uint8_t(tab)))
    , view(view)
    , tab(tab) {
    Enable();
}

void TabBar::Button::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::CLICK:
    case GUI_event_t::TOUCH_CLICK:
        if (IsEnabled()) {
            if (event == GUI_event_t::TOUCH_CLICK) {
                ui_sounds::play(ui_sounds::Cue::tap);
            }
            tab_actions[uint8_t(tab)]();
        }
        return;
    case GUI_event_t::FOCUS_IN:
    case GUI_event_t::FOCUS_OUT: {
        const uint8_t tag = uint8_t(ui::tag_tab + uint8_t(tab));
        if (event == GUI_event_t::FOCUS_IN) {
            view.focus = tag;
        } else if (view.focus == tag) {
            view.focus = ui::no_focus;
        }
        view.mark(GetRect());
        break;
    }
    default:
        break;
    }
    window_t::windowEvent(sender, event, param);
}

TabBar::TabBar(window_t *parent, Tab active)
    : view(parent, active)
    , buttons {
        { parent, view, Tab::home },
        { parent, view, Tab::print },
        { parent, view, Tab::workshop },
        { parent, view, Tab::settings },
    } {}

void TabBar::hide() {
    view.Hide();
    for (Button &b : buttons) {
        b.Hide();
        b.Disable(); // caché, il recevait encore le toucher
    }
}

} // namespace od3d
