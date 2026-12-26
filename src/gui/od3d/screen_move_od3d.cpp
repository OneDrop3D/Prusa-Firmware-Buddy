/// @file
#include "screen_move_od3d.hpp"
#include "accelerometer_guide_od3d.hpp" // accelerometer_off_nozzle
#include "confirm_od3d.hpp"
#include "atelier_od3d.hpp" // try_gcode

#include "menu_od3d.hpp"
#include "screen_mmu_od3d.hpp"

#include <algorithm>
#include <common/marlin_vars.hpp>
#include <config_store/store_c_api.h>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <gcode/inject_queue_actions.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <option/has_indx.h>
#include <utils/string_builder.hpp>

// Marlin en dernier : ses macros ne doivent pas toucher les en-têtes de l'interface
#include <inc/MarlinConfig.h>
#include <module/motion.h>

namespace od3d {

namespace {

    constexpr float bed_x = X_BED_SIZE;
    constexpr float bed_y = Y_BED_SIZE;
    static_assert(move::pixel_x(move::mm_x(400, bed_x), bed_x) == 400 && move::pixel_y(move::mm_y(100, bed_y), bed_y) == 100, "toucher -> mm -> pixel");

    // ---- Pas ----

    constexpr float step_mm[] = { 0.1f, 1.f, 10.f, 50.f };
    uint8_t step_index = 2; ///< 10 mm comme la maquette, gardé d'une ouverture à l'autre (un seul écran à la fois)
    float e_moved = 0; ///< filament poussé (+) ou tiré (-) depuis l'ouverture de l'écran [mm]

    // ---- G-codes ----

    // Vitesses du menu Prusa (MANUAL_FEEDRATE, mm/min), recopiées dans les G-codes ci-dessous
    constexpr float manual_feedrate[] = MANUAL_FEEDRATE;
    static_assert(manual_feedrate[X_AXIS] == 3000 && manual_feedrate[Y_AXIS] == 3000 && manual_feedrate[Z_AXIS] == 480 && manual_feedrate[E_AXIS] == 240);

    /// Un pas relatif puis retour en absolu, en une seule entrée de la file d'injection : rien ne s'intercale.
    /// G1 garde les butées logicielles de Marlin (axes qui ont leur origine).
    constexpr GCodeLiteral step_gcodes[] = {
        { "G91\nG1 X%.2f F3000\nG90" },
        { "G91\nG1 Y%.2f F3000\nG90" },
        { "G91\nG1 Z%.2f F480\nG90" },
        { "M83\nG1 E%.2f F240\nM82" },
    };

    /// X ou Y sans origine : comme la prise d'origine, arrêt au contact d'un bord (M1990)
    constexpr GCodeLiteral free_gcodes[] = {
        { "M1990 X%.2f" },
        { "M1990 Y%.2f" },
    };

    // Diagonales : un G1 X et Y d'une ligne (même distance sur les deux axes), une chaîne par pas et par sens, car un
    // GCodeLiteral n'a qu'un paramètre. Sens : 0 haut-gauche (X- Y+), 1 haut-droite, 2 bas-gauche, 3 bas-droite.
#define OD3D_DIAG(sx, sy, d) \
    GCodeLiteral { "G91\nG1 X" sx d " Y" sy d " F3000\nG90" }
#define OD3D_DIAG_FREE(sx, sy, d) \
    GCodeLiteral { "M1990 X" sx d " Y" sy d }
#define OD3D_DIAG_STEPS(M, sx, sy) \
    { M(sx, sy, "0.1"), M(sx, sy, "1"), M(sx, sy, "10"), M(sx, sy, "50") }
    constexpr GCodeLiteral diag_gcodes[4][4] = {
        OD3D_DIAG_STEPS(OD3D_DIAG, "-", ""), OD3D_DIAG_STEPS(OD3D_DIAG, "", ""), OD3D_DIAG_STEPS(OD3D_DIAG, "-", "-"), OD3D_DIAG_STEPS(OD3D_DIAG, "", "-")
    };
    constexpr GCodeLiteral diag_free_gcodes[4][4] = {
        OD3D_DIAG_STEPS(OD3D_DIAG_FREE, "-", ""), OD3D_DIAG_STEPS(OD3D_DIAG_FREE, "", ""), OD3D_DIAG_STEPS(OD3D_DIAG_FREE, "-", "-"), OD3D_DIAG_STEPS(OD3D_DIAG_FREE, "", "-")
    };
#undef OD3D_DIAG_STEPS
#undef OD3D_DIAG_FREE
#undef OD3D_DIAG

    /// Rien pendant une impression ni un G-code : la liste de Prusa n'avance pas non plus tant que Marlin travaille. Sinon l'en-tête
    /// dit pourquoi, comme pour un bouton éteint
    /// busy : refuser aussi derrière un G-code. Pas pour un pas, une diagonale ou le plan : nos propres mouvements comptent comme occupés
    /// (planner.processing()), deux appuis rapides diraient « occupée » (relecture de MOU-1)
    bool not_printing(bool busy = true) {
        if (marlin_client::is_printing()) {
            ui::say_print_lock();
            return false;
        }
        if (busy && marlin_vars().is_processing.get()) { // MOU-1 : sinon une origine ou un M18 demandé pendant un G-code long partirait après lui
            show_notice(_(ui::why::busy), true);
            return false;
        }
        return true;
    }

    void home_all() {
        if (not_printing() && accelerometer_off_nozzle()) {
            try_gcode("G28 P I"); // comme « Prise d'origine Auto » de Prusa hors impression
        }
    }

    void home_xy() {
        if (not_printing() && accelerometer_off_nozzle()) {
            try_gcode("G28 X Y I");
        }
    }

    void disable_motors() {
        if (not_printing()) {
            try_gcode("M18"); // comme « Désactiver les moteurs » de Prusa sur la CORE One
        }
    }

    /// Lu dans les octets de Marlin (autre tâche) : au pire en retard d'un cycle
    bool known(uint8_t axes) {
        return !axes_need_homing(axes);
    }

    /// Règle du menu Prusa ; Marlin refuserait aussi l'extrusion à froid
    bool hot_enough() {
        return marlin_vars().allow_cold_extrude || marlin_vars().active_hotend().temp_nozzle >= marlin_vars().extrude_min_temp;
    }

    /// Sans origine, propose la prise d'origine (pas pendant qu'elle se fait) au lieu de bouger
    bool homed(uint8_t axes) {
        if (known(axes)) {
            return true;
        }
        if (!marlin_vars().is_processing.get() && confirm(_("The printer does not know where the head and the bed are.\nHome now? They will move."), style::Tone::neutral, ui::tr(N_("Home the axes")), ui::tr(N_("Not now")))) {
            (axes & _BV(Z_AXIS)) ? home_all() : home_xy(); // Z se prend au milieu du plateau : il faut X et Y
        }
        return false;
    }

    void move_by(AxisEnum axis, float mm) {
        // shortcut: les pas pressés pendant un G-code long restent en file (MOU-1, au plus 7) ; une vraie file bornée de l'écran à faire
        if (!not_printing(false)) {
            return;
        }
        GCodeLiteral gcode = step_gcodes[axis];
        if (axis == E_AXIS) {
            if (!hot_enough()) {
                // Le préchauffage de Prusa (liste des filaments), avec les gardes de « Préchauffer » de l'écran Températures
                if (confirm(_("The nozzle is too cold to push filament.\nPreheat it?"), style::Tone::neutral, ui::tr(N_("Preheat")), ui::tr(N_("Not now")))
                    && not_printing() && accelerometer_off_nozzle()) {
                    try_gcode("M1700 T-1");
                }
                return;
            }
        } else if (axis == Z_AXIS) {
            if (!homed(_BV(Z_AXIS))) {
                return; // Z sans origine : le plateau pourrait toucher la buse, on propose la prise d'origine
            }
        } else if (!known(_BV(axis))) {
#if HAS_INDX()
            // IG-04 : sans origine, Y est inconnu et X peut heurter une tête au dock (M1990 refusé) : prise d'origine
            (void)homed(_BV(X_AXIS) | _BV(Y_AXIS));
            return;
#else
            gcode = free_gcodes[axis]; // X ou Y sans origine : arrêt au contact d'un bord
#endif
        }
        // Comme le menu Prusa : le pas d'E par défaut pousse un peu moins que demandé, compensé ici seulement
        gcode.parameter = axis == E_AXIS ? mm * CALIBRATED_AXIS_STEPS_PER_UNIT_E0 / get_steps_per_unit_e() : mm;
        if (marlin_client::inject(gcode) && axis == E_AXIS) {
            e_moved += mm;
        }
    }

    template <AxisEnum axis, int dir>
    void step() {
        move_by(axis, dir * step_mm[step_index]);
    }

    /// X et Y ensemble ; un seul des deux sans origine : l'un après l'autre
    template <uint8_t direction>
    void step_diagonal() {
        if (!not_printing(false)) { // comme un pas : deux appuis rapides ouvraient « occupée » (audit du 22/12, n° 55)
            return;
        }
        if (HAS_INDX() && !homed(_BV(X_AXIS) | _BV(Y_AXIS))) {
            return; // IG-04 : pas de diagonale sans origine près des docks
        }
        const bool x_known = known(_BV(X_AXIS)), y_known = known(_BV(Y_AXIS));
        if (x_known == y_known) {
            (void)marlin_client::inject((x_known ? diag_gcodes : diag_free_gcodes)[direction][step_index]);
            return;
        }
        const float d = step_mm[step_index];
        move_by(X_AXIS, (direction == 0 || direction == 2) ? -d : d);
        move_by(Y_AXIS, direction < 2 ? d : -d);
    }

    /// Va au point touché comme la liste de Prusa (G123 : vitesse manuelle, arrêté par l'ordre suivant) ;
    /// la carte ne couvre que le plateau, à l'intérieur des butées
    void go_to(float x, float y) {
        if (!not_printing(false) || !homed(_BV(X_AXIS) | _BV(Y_AXIS))) { // n° 55 : toucher un 2e point en route
            return;
        }
        ArrayStringBuilder<32> gcode;
        gcode.append_printf("G123 X%.1f Y%.1f", static_cast<double>(x), static_cast<double>(y));
        (void)marlin_client::gcode_try(gcode.str()); // file pleine : le toucher est perdu, comme un clic de trop chez Prusa
    }

    /// « X 125.0 », « X -- » tant que l'axe n'a pas d'origine
    void axis_text(char (&out)[12], char axis, float mm, bool is_known) {
        if (is_known) {
            snprintf(out, sizeof(out), "%c %.1f", axis, static_cast<double>(mm));
        } else {
            snprintf(out, sizeof(out), "%c --", axis);
        }
    }

    using Action = void (*)();
    /// L'action de chaque touche, dans l'ordre des Tag (les pas sont choisis par l'écran)
    constexpr Action actions[] = {
        step<X_AXIS, -1>, step<X_AXIS, 1>, step<Y_AXIS, 1>, step<Y_AXIS, -1>, home_xy,
        step_diagonal<0>, step_diagonal<1>, step_diagonal<2>, step_diagonal<3>,
        step<Z_AXIS, -1>, step<Z_AXIS, 1>, step<E_AXIS, 1>, step<E_AXIS, -1> // Z : en haut le plateau monte (Z −)
    };
    static_assert(std::size(actions) == MoveModel::tag_step0);

    /// Copie text dans out ; vrai s'il a changé
    template <size_t N>
    bool set_text(std::array<char, N> &out, const char *text) {
        if (strncmp(out.data(), text, N) == 0) {
            return false;
        }
        strlcpy(out.data(), text, N);
        return true;
    }

} // namespace

// ---- Écran ----

ScreenMove::ScreenMove()
    : ScreenMove(std::make_index_sequence<MoveModel::tag_count>()) {}

template <size_t... I>
ScreenMove::ScreenMove(std::index_sequence<I...>)
    : ui::PageScreen(true, ui::paint<MoveModel, draw_move>, &model, &model.chrome, style::page_area)
    , header(this, _("Move axes"), true)
    , zones { ui::Zone(this, move::key(I), I)... }
    , tabs(this, section_tab()) {
    ClrMenuTimeoutClose(); // comme la liste de Prusa : l'écran reste ouvert pendant les déplacements
    e_moved = 0;
    model.step = step_index;
    model.bed_x_mm = int16_t(bed_x);
    model.bed_y_mm = int16_t(bed_y);
    update();
    zones[MoveModel::tag_x_plus].SetFocus();
}

void ScreenMove::mark_head() {
    if (model.head_known) {
        mark(move::crosshair_column(model.head));
        mark(move::crosshair_row(model.head));
        mark(move::dot(model.head));
    }
}

void ScreenMove::update() {
    if (const bool locked = marlin_client::is_printing(); locked != model.locked) { // partie à distance : ce qui bouge s'éteint, un toucher dit pourquoi
        model.locked = locked;
        mark(move::map);
        for (uint8_t tag = 0; tag < MoveModel::tag_count; ++tag) {
            if (tag < MoveModel::tag_step0 || tag == MoveModel::tag_motors) {
                zones[tag].enable(!locked, ui::why::printing);
            }
        }
    }

    const bool xy_known = known(_BV(X_AXIS) | _BV(Y_AXIS));
    const float x = marlin_vars().native_pos[X_AXIS].get();
    const float y = marlin_vars().native_pos[Y_AXIS].get();

    char a[12], text[24];
    // « X125.0 Y110.0 » : 13 caractères dans la colonne du plan
    if (xy_known) {
        snprintf(text, sizeof(text), "X%.1f Y%.1f", static_cast<double>(x), static_cast<double>(y));
    } else {
        strlcpy(text, "X-- Y--", sizeof(text));
    }
    if (set_text(model.position, text)) {
        mark(move::position);
    }

    axis_text(a, 'Z', marlin_vars().native_pos[Z_AXIS].get(), known(_BV(Z_AXIS)));
    if (set_text(model.z_text, a)) {
        mark(move::value_line(0));
    }

    const bool cold = !hot_enough();
    if (cold) {
        _("too cold").copyToRAM(text, sizeof(text));
    } else {
        snprintf(text, sizeof(text), "E %.1f", static_cast<double>(e_moved)); // au-dessus d'« Extruder » : le filament poussé ; « E -100.0 » à côté de « Z 270.0 »
    }
    if (set_text(model.e_text, text) || cold != model.cold) {
        mark(move::value_line(1));
    }
    if (cold != model.cold) {
        model.cold = cold; // Extruder et Rétracter grisées, toujours ciblables : elles disent pourquoi elles refusent
        mark(style::with_ring(move::key(MoveModel::tag_extrude)));
        mark(style::with_ring(move::key(MoveModel::tag_retract)));
    }

    if (const bool busy = !xy_known && marlin_vars().is_processing.get(); busy != model.busy) {
        model.busy = busy;
        mark(move::map);
    }
    const point_i16_t head { move::pixel_x(x, bed_x), move::pixel_y(y, bed_y) };
    if (xy_known != model.head_known || (xy_known && (head.x != model.head.x || head.y != model.head.y))) {
        if (xy_known != model.head_known) {
            mark(move::map); // la grille, ou la phrase qui propose la prise d'origine
        }
        mark_head(); // l'ancienne place
        model.head_known = xy_known;
        model.head = head;
        mark_head();
    }
}

void ScreenMove::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::HELD_RELEASED:
        if (GetFirstDialog()) {
            return; // sous une boîte de dialogue, l'appui long ne referme pas l'écran
        }
        break;
    case GUI_event_t::TOUCH_CLICK:
        // Le plan n'est pas une cible (hors de la molette) : son toucher est lu ici
        if (const point_ui16_t p = event_conversion_union { .pvoid = param }.point; move::map.Contain(p)) {
            go_to(move::mm_x(int16_t(p.x), bed_x), move::mm_y(int16_t(p.y), bed_y));
            return;
        }
        break;
    case GUI_event_t::CHILD_CLICK: {
        const uint8_t tag = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param));
        if (tag < std::size(actions)) {
            actions[tag]();
        } else if (tag < MoveModel::tag_motors) {
            // Un pas choisi : seules l'ancienne et la nouvelle puce changent
            mark(style::with_ring(move::step(model.step)));
            step_index = model.step = tag - MoveModel::tag_step0;
            mark(style::with_ring(move::step(model.step)));
        } else if (tag == MoveModel::tag_motors) {
            disable_motors();
        }
        return;
    }
    case GUI_event_t::LOOP:
        update();
        break;
    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

} // namespace od3d
