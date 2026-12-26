/// @file
#include "screen_objects_od3d.hpp"
#include "confirm_od3d.hpp"

#include "menu_od3d.hpp" // section_tab


#include <algorithm>
#include <common/marlin_vars.hpp>
#include <cstdio>
#include <cstring>
#include <display.hpp>
#include <feature/cancel_object/cancel_object.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <timing.h>

// Marlin en dernier : ses macros ne doivent pas toucher les en-têtes de l'interface
#include <inc/MarlinConfig.h>

namespace od3d {

namespace {

    namespace om = object_map;
    static_assert(om::max_objects == marlin_vars_t::CANCEL_OBJECTS_NAME_COUNT, "places et noms : les mêmes objets");

    // ---- Géométrie ----
    // Le plan à gauche, à l'échelle du plateau, réduit à la hauteur de la page (page_objects_od3d.hpp)
    constexpr float bed_x = X_BED_SIZE;
    constexpr float bed_y = Y_BED_SIZE;
    constexpr Rect16 map_rect = objects::map(bed_x, bed_y);
    // style-debut: plan du plateau, fenêtre directe peinte point par point
    constexpr int16_t pad = 6; ///< le plateau dans le plan, loin des coins arrondis
    constexpr int plan_w = map_rect.Width() - 2 * pad;
    constexpr int plan_h = map_rect.Height() - 2 * pad;
    constexpr int min_side = 10; ///< un petit objet se voit et se touche
    constexpr int reach = 12; ///< un toucher à côté d'un objet le choisit encore
    constexpr Rect16 plan(map_rect.Left() + pad, map_rect.Top() + pad, plan_w, plan_h);
    // style-fin
    static_assert(map_rect.Height() <= style::page.Height() && map_rect.Width() > 0);

    // ---- Couleurs ----
    const Color &map_back = style::thumb_back; ///< comme la carte de Déplacer les axes
    const Color &map_grid = style::grid;
    constexpr Color selected_ring = style::text_strong;

    /// Les deux diagonales d'un objet, 2 px
    constexpr bool crossed(const om::Px &o, int px, int py) {
        const int w = o.w - 1, h = o.h - 1, most = std::max(w, h);
        const int down = (px - o.x) * h - (py - o.y) * w, up = (o.x + w - px) * h - (py - o.y) * w;
        return (down >= 0 && down <= most) || (up >= 0 && up <= most);
    }
    static_assert(crossed({ 10, 10, 21, 11 }, 10, 10) && crossed({ 10, 10, 21, 11 }, 30, 10) && crossed({ 10, 10, 21, 11 }, 20, 15) && !crossed({ 10, 10, 21, 11 }, 20, 11));

    // ---- Choix ----

    int16_t selected = -1; ///< objet choisi ; un seul écran à la fois
    bool refresh = false; ///< tout de suite, sans attendre le prochain relevé

    ObjectState state_of(int16_t object, int16_t current) {
        if (buddy::cancel_object().is_object_cancelled(object)) {
            return ObjectState::canceled;
        }
        return object == current ? ObjectState::printing : ObjectState::waiting;
    }

    /// « 3 · Nom » (numéro de Prusa : à partir de 1), « 3 · Objet » sans nom
    void write_label(int16_t object, std::span<char> out) {
        char name[marlin_vars_t::CANCEL_OBJECT_NAME_LEN] = "";
        if (object < int16_t(marlin_vars_t::CANCEL_OBJECTS_NAME_COUNT)) {
            marlin_vars().cancel_object_names[object].copy_to(name, sizeof(name));
        }
        if (!name[0]) {
            _("Object").copyToRAM(name, sizeof(name));
        }
        snprintf(out.data(), out.size(), "%d · %s", object + 1, name);
    }

    void step(int d) {
        if (const int count = buddy::cancel_object().object_count(); count > 0) {
            selected = int16_t(((std::max<int>(selected, 0) + d) % count + count) % count);
            refresh = true;
        }
    }
    void select_previous() {
        step(-1);
    }
    void select_next() {
        step(1);
    }

    void cancel_selected() {
        if (selected < 0 || buddy::cancel_object().is_object_cancelled(selected)) {
            return;
        }
        std::array<char, 40> label;
        write_label(selected, label);
        char fmt[128];
        _("Cancel object %s? It will not be printed any more. This cannot be undone.").copyToRAM(fmt, sizeof(fmt));
        const std::span<char> text = message_text(); // la boîte le lit tant qu'elle est ouverte
        snprintf(text.data(), text.size(), fmt, label.data());
        if (confirm(string_view_utf8::MakeRAM(text.data()), style::Tone::danger, ui::tr(N_("Cancel this object")), ui::tr(N_("Keep it")))) {
            marlin_client::set_object_cancelled(selected, true);
        }
        refresh = true;
    }

} // namespace

// ---- Plan ----

ObjectMap::ObjectMap(ui::PageScreen *screen)
    : ui::Direct(screen, map_rect) {}

void ObjectMap::set(const View &v) {
    if (v == view) {
        return;
    }
    view = v;
    Invalidate();
}

int ObjectMap::hit(point_ui16_t p) const {
    std::array<om::Px, om::max_objects> rects;
    for (size_t i = 0; i < view.count; ++i) {
        rects[i] = view.items[i].rect;
    }
    return om::hit(std::span<const om::Px>(rects.data(), view.count), p.x - map_rect.Left() - pad, p.y - map_rect.Top() - pad, reach);
}

namespace {
    /// Le plateau, sa grille, les objets et leurs numéros
    void draw_plan(ui::Canvas &c, const ObjectMap::View &v) {
        using Item = ObjectMap::Item;
        // style-debut: plan du plateau, à l'échelle, dans une fenêtre directe
        const auto shown = [](const om::Px &o) { return Rect16(int16_t(plan.Left() + o.x), int16_t(plan.Top() + o.y), uint16_t(o.w), uint16_t(o.h)); };
        c.background(ui::Ground::page);
        c.round(map_rect, style::radius, map_back);
        // Grille tous les 50 mm en X et 55 mm en Y, comme la carte de Déplacer les axes
        for (int mm = 50; mm < bed_x; mm += 50) {
            c.fill(Rect16(int16_t(plan.Left() + int(mm * plan_w / bed_x + 0.5f)), plan.Top(), 1, plan_h), map_grid);
        }
        for (int mm = 55; mm < bed_y; mm += 55) {
            c.fill(Rect16(plan.Left(), int16_t(plan.Top() + plan_h - int(mm * plan_h / bed_y + 0.5f)), plan_w, 1), map_grid);
        }
        // Les objets qui se recouvrent : l'annulé sur celui à imprimer, celui en cours dessus, le choisi tout dessus ; sinon le premier
        for (int layer = 0; layer < 8; ++layer) {
            for (int i = v.count; i-- > 0;) {
                const Item &it = v.items[i];
                const bool chosen = i == v.selected;
                const Rect16 r = shown(it.rect);
                if (int(it.state) + (chosen ? 4 : 0) != layer || !c.touches(r)) {
                    continue;
                }
                c.fill(r, object_fill(it.state));
                if (it.state == ObjectState::canceled) { // son brun sombre se perd sur le plan : un contour et une croix (comme la légende)
                    c.border(r, 0, style::danger, 1);
                    c.pixels(
                        r, [](const void *o, int x, int y, Color under) { return crossed(*static_cast<const om::Px *>(o), x - plan.Left(), y - plan.Top()) ? style::danger : under; }, &it.rect);
                }
                if (chosen) {
                    c.border(r, 0, selected_ring, 2);
                }
            }
        }
        // Numéros : seulement s'ils tiennent dans l'objet sans toucher un autre objet
        for (size_t i = 0; i < v.count; ++i) {
            const Item &it = v.items[i];
            if (!c.touches(shown(it.rect))) {
                continue;
            }
            char number[12];
            snprintf(number, sizeof(number), "%d", int(i + 1));
            const int16_t tw = int16_t(text::width(number)), th = style::line_h(style::font_body);
            if (it.rect.w < tw + 6 || it.rect.h < th + 4) {
                continue;
            }
            const om::Px label { int16_t(it.rect.x + (it.rect.w - tw) / 2), int16_t(it.rect.y + (it.rect.h - th) / 2), tw, th };
            const bool alone = std::none_of(v.items.begin(), v.items.begin() + v.count, [&](const Item &o) {
                return &o != &it && o.rect.w > 0 && o.rect.x < label.x + label.w && label.x < o.rect.x + o.rect.w && o.rect.y < label.y + label.h && label.y < o.rect.y + o.rect.h;
            });
            if (alone) {
                c.fill(shown(label), object_fill(it.state));
                c.text(shown(label), ui::raw(number), style::font_body, it.state == ObjectState::printing ? style::on_accent : style::text_strong);
            }
        }
        // style-fin
    }
} // namespace

void ObjectMap::unconditionalDraw() {
    ui::render(map_rect, ui::paint<View, draw_plan>, &view, ui::screen_sink);
    covered = true;
}

// ---- Écran ----

ScreenObjects::ScreenObjects()
    : ScreenObjects(std::make_index_sequence<ObjectsModel::tags>()) {}

template <size_t... I>
ScreenObjects::ScreenObjects(std::index_sequence<I...>)
    : ui::PageScreen(true, ui::paint<ObjectsModel, draw_objects>, &model, &model.chrome, style::page_area)
    , header(this, _("Cancel objects"), true)
    , map(this)
    , zones { ui::Zone(this, objects::target(map_rect, I), I)... }
    , tabs(this, section_tab()) {
    ClrMenuTimeoutClose(); // comme la liste de Prusa : l'écran reste ouvert pendant l'impression
    model.bed_x = bed_x;
    model.bed_y = bed_y;
    model.label = ui::raw(label.data());
    selected = -1; // l'objet en cours, au premier relevé
    update();
    zones[ObjectsModel::tag_next].SetFocus(); // pas sur « Annuler » : un clic de molette par mégarde n'annule rien
}

void ScreenObjects::update() {
    updated_ms = ticks_ms();
    refresh = false;
    const auto &cancel = buddy::cancel_object();
    const int16_t count = cancel.object_count();
    const int16_t current = cancel.current_object();
    if (selected >= count) {
        selected = int16_t(count - 1);
    }
    if (selected < 0 && count > 0) {
        selected = current >= 0 && current < count ? current : 0;
    }

    ObjectMap::View plan;
    plan.count = uint8_t(std::min<int>(count, om::max_objects));
    plan.selected = selected;
    for (int16_t i = 0; i < plan.count; ++i) {
        ObjectMap::Item &item = plan.items[i];
        item.state = state_of(i, current);
        if (const uint32_t b = om::box(i); b != om::unknown) {
            item.rect = om::to_screen(om::unpack(b), plan_w, plan_h, bed_x, bed_y, min_side);
        }
    }
    map.set(plan);

    // L'objet choisi : la colonne n'est recomposée que s'il change
    std::array<char, 40> text {};
    const bool chosen = selected >= 0;
    const ObjectState state = chosen ? state_of(selected, current) : ObjectState::waiting;
    const bool placed = chosen && om::box(selected) != om::unknown;
    if (chosen) {
        write_label(selected, text);
    }
    if (chosen != model.chosen || state != model.state || placed != model.placed || text != label) {
        label = text;
        model.chosen = chosen;
        model.state = state;
        model.placed = placed;
        mark(objects::info(map_rect));
    }
    model.can_step = count > 1;
    model.can_cancel = chosen && state != ObjectState::canceled;
    zones[ObjectsModel::tag_previous].enable(model.can_step, ui::why::one_object);
    zones[ObjectsModel::tag_next].enable(model.can_step, ui::why::one_object);
    zones[ObjectsModel::tag_cancel].enable(model.can_cancel, chosen ? ui::why::object_cancelled : ui::why::choose_object);
}

void ScreenObjects::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::TOUCH_CLICK:
        // Le plan n'est pas une cible (hors de la molette) : son toucher est lu ici
        if (const point_ui16_t p = event_conversion_union { .pvoid = param }.point; map_rect.Contain(p)) {
            if (const int i = map.hit(p); i >= 0) {
                selected = int16_t(i);
                update();
            }
            return;
        }
        break;
    case GUI_event_t::CHILD_CLICK:
        switch (reinterpret_cast<uintptr_t>(param)) {
        case ObjectsModel::tag_previous:
            select_previous();
            return;
        case ObjectsModel::tag_next:
            select_next();
            return;
        case ObjectsModel::tag_cancel:
            cancel_selected();
            return;
        default:
            break;
        }
        break;
    case GUI_event_t::LOOP:
        // Places et états relevés 4 fois par seconde ; tout de suite après un choix
        if (refresh || ticks_ms() - updated_ms >= 250) {
            update();
        }
        break;
    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

} // namespace od3d
