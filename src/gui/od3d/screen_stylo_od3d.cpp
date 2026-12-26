/// @file
#include "screen_stylo_od3d.hpp"
#include "confirm_od3d.hpp"
#include "gesture_od3d.hpp"
#include "screen_printing_od3d.hpp"
#include "sleep_gui_od3d.hpp"
#include "spinner_od3d.hpp"
#include "stylo_steps_od3d.hpp"
#include "value_editor_od3d.hpp"

#include <algorithm>
#include <buddy/door_sensor.hpp>
#include <common/marlin_vars.hpp>
#include <cstdio>
#include <cstring>
#include <feature/od3d/stylo_math_od3d.hpp>
#include <gui.hpp>
#include <i18n.h>
#include <marlin_client.hpp>
#include <ScreenHandler.hpp>
#include <timing.h>

namespace od3d {

namespace {

    using stylo::Demande;
    using stylo::Etape;
    using M = StyloModel;
    using style::Tone;
    using stylo_page::Contenu;

    constexpr int16_t pas_centiemes[] = { 500, 100, 10 }; ///< les puces de la page : 5, 1, 0.1 mm
    uint8_t pas_index = 1; ///< 1 mm, gardé d'une ouverture à l'autre
    constexpr uint32_t tick_ms = 250; ///< force en direct et flèche du schéma : 4 fois par seconde
    /// C5 (seconde relecture du 13/12) : après une nouvelle étape, les boutons du pied ne répondent qu'au bout de ce temps
    /// (toucher et molette) : E1 « Stylo retiré » enchaîne sur E3 « Le plateau est vide » en quelques ms, bouton au même
    /// endroit ; un double appui comptait pour E3 (mesure du plateau sur la base et la feuille), E5 → E6 de même
    constexpr uint32_t foot_guard_ms = 400;

    Contenu contenu(const stylo::Vue &v) {
        return stylo_page::contenu(v, stylo::mode(), buddy::door_sensor().state() == buddy::DoorSensor::State::sensor_detached);
    }

    /// « 21.3 mm » : la hauteur (calages à la main)
    void height(std::span<char> out) {
        snprintf(out.data(), out.size(), "%.1f mm", static_cast<double>(marlin_vars().native_pos[Z_AXIS].get()));
    }

    /// Copie s dans out ; vrai s'il a changé
    template <size_t N>
    bool set_text(std::array<char, N> &out, const char *s) {
        if (strncmp(out.data(), s, N) == 0) {
            return false;
        }
        strlcpy(out.data(), s, N);
        return true;
    }

} // namespace

ScreenStylo::ScreenStylo()
    : ScreenStylo(std::make_index_sequence<StyloModel::tag_count>()) {}

template <size_t... I>
ScreenStylo::ScreenStylo(std::index_sequence<I...>)
    : ui::PageScreen(false, ui::paint<StyloModel, draw_stylo>, &model, &model.chrome, stylo_page::area)
    , header(this, _("Pen mode"), false)
    , zones { ui::Zone(this, stylo_page::target(model, I), I)... } {
    ClrMenuTimeoutClose(); // l'écran attend l'utilisateur aussi longtemps qu'il faut
    model.step = pas_index;
    update();
}

void ScreenStylo::show_settings() {
    const stylo::Mode mode = stylo::mode();
    model.sensor = mode == stylo::Mode::capteur; // la pression visée ne sert qu'au capteur
    constexpr const char *labels[] = { N_("Setting: sensor"), N_("Setting: by hand"), N_("Setting: gravity") };
    model.mode = ui::tr(labels[uint8_t(mode)]);
    StringViewUtf8Parameters<8> params;
    _("Pressure %d g").formatted(params, int(stylo::pression())).copyToRAM(threshold.data(), threshold.size());
    model.threshold = ui::raw(threshold.data());
}

void ScreenStylo::show(const stylo::Vue &v, bool nouvelle) {
    const Contenu c = contenu(v);
    if (nouvelle) {
        step_shown_ms = ticks_ms(); // C5
        od3d::gesture::screen_epoch.changed(); // C5 : un toucher posé avant ne vise pas cette étape
        stylo_page::fill(model, c, v, stylo::trace());
        stylo_page::head(model, v, head);
        header.set_title(string_view_utf8::MakeRAM(head.data()));
        stylo_page::pressure(v, force);
        model.force = c.force ? ui::raw(force.data()) : ui::Text {};
        height(z);
        model.z = z.data();
        if (model.settings) {
            show_settings();
        }
        // Un second bouton sans principal (calage automatique) est à la place du principal
        foot_demand = { c.principal ? Demande::valider : c.second ? Demande::second
                                                                  : Demande::aucune,
            c.principal && c.second ? Demande::second : Demande::aucune };
    }

    std::array<char, 192> full {};
    stylo_page::format(c, v, stylo::nom(), full);
    stylo_page::split(full.data(), title, text);
    stylo_page::even(model, title, text);
    model.title = title.data();
    model.text = text.data();
    if (!nouvelle) {
        mark(stylo_page::text_zone(model)); // seules les valeurs ont changé (températures)
        if (c.pic != model.pic) { // test du capteur : ne pas toucher, pousser, lâcher
            model.pic = c.pic;
            mark(stylo_page::pic(model));
        }
        return;
    }

    // Les cibles de l'étape, à leur place ; le focus sur le bouton principal
    for (ui::Zone &zone : zones) {
        const uint8_t tag = zone.tag;
        const bool shown_now = tag <= M::tag_y_minus ? model.layout == M::Layout::cross
            : tag < M::tag_mode                      ? model.layout != M::Layout::guide
            : tag == M::tag_mode                     ? model.settings
            : tag < M::tag_foot0                     ? model.settings && model.sensor
                                                     : !model.buttons[tag - M::tag_foot0].label.empty();
        zone.move(stylo_page::target(model, tag));
        shown_now ? zone.Show() : zone.Hide();
    }
    for (uint8_t i = 0; i < model.buttons.size(); ++i) {
        if (!model.buttons[i].label.empty()) {
            zones[M::tag_foot0 + i].SetFocus();
            break;
        }
    }
    mark(stylo_page::area);
}

void ScreenStylo::show_moving(const stylo::Vue &v) {
    if (model.layout == M::Layout::guide) {
        return;
    }
    // Les touches et le bouton principal attendent la fin d'un pas (bêta .49 : les appuis faits pendant un pas étaient perdus ;
    // « Elle touche », audit du 22/12, n° 119), ou restent grisées au bout de leur course (n° 124)
    if (v.bouge != model.moving || v.bouts != model.blocked) {
        model.moving = v.bouge;
        model.blocked = v.bouts;
        for (uint8_t tag = 0; tag <= M::tag_bed_down; ++tag) {
            mark(style::with_ring(stylo_page::target(model, tag)));
        }
        mark(style::with_ring(stylo_page::foot(model, 0)));
    }
}

void ScreenStylo::update() {
    const stylo::Vue v = stylo::vue();
    const bool nouvelle = first || v.etape != shown.etape || v.blanc != shown.blanc || v.stylo != shown.stylo || v.stylos != shown.stylos || v.couleur != shown.couleur;
    if (nouvelle || !std::equal(std::begin(v.valeurs), std::end(v.valeurs), std::begin(shown.valeurs))) {
        first = false;
        shown = v;
        show(v, nouvelle);
    }
    show_moving(v);
    // A2 : le décompte est à l'écran depuis un tour au moins (un dessin est passé), rien par-dessus, écran allumé : Marlin
    // peut compter ; sinon il attend (une boîte de message, une machine à états de Prusa, la veille cachent le décompte)
    if (shown.etape == Etape::decompte && !nouvelle && !GetFirstDialog() && !sleep::screen_off()) {
        stylo::decompte_vu();
    }

    // L'anneau suit l'heure ; la force, la hauteur et la flèche du schéma, 4 fois par seconde
    const uint32_t now = ticks_ms();
    if (model.marker == M::Marker::spinner) {
        if (const uint8_t s = spinner::step_at(now); s != model.chrome.spin) {
            model.chrome.spin = s;
            mark(stylo_page::marker(model));
        }
    }
    if (now / tick_ms == tick) {
        return;
    }
    tick = now / tick_ms;
    if (const Rect16 a = stylo_page::arrow(model); !a.IsEmpty()) {
        model.phase = uint8_t((model.phase + 1) % 4);
        mark(a);
    }
    char s[sizeof(force)];
    if (!model.force.empty()) {
        stylo_page::pressure(v, s);
        if (set_text(force, s)) {
            mark(stylo_page::force(model));
        }
    }
    if (model.layout != M::Layout::guide) {
        height(s);
        if (set_text(z, s)) {
            mark(stylo_page::force(model));
        }
    }
}

void ScreenStylo::click(uint8_t tag) {
    if (tag >= M::tag_foot0 && ticks_ms() - step_shown_ms < foot_guard_ms) {
        return; // C5 : étape nouvelle depuis moins de 400 ms : un second appui à l'aveugle ne la valide pas
    }
    if (!stylo_page::lit(model, tag)) {
        return; // un pas en cours (rien ne s'ajoute derrière lui), ou touche au bout de sa course : grisée
    }
    if (tag <= M::tag_bed_down) { // un pas, fait par le fil de Marlin dans les bornes du calage
        constexpr Demande axe[] = { Demande::pas_y, Demande::pas_x, Demande::pas_x, Demande::pas_y, Demande::pas_z, Demande::pas_z };
        constexpr bool plus[] = { true, false, true, false, false, true }; // plateau qui monte : Z machine −
        const int16_t p = pas_centiemes[pas_index];
        stylo::demander(shown.etape, axe[tag], plus[tag] ? p : int16_t(-p));
    } else if (tag < M::tag_mode) { // un pas choisi : seules l'ancienne et la nouvelle puce changent
        mark(style::with_ring(stylo_page::step(model.step)));
        pas_index = model.step = uint8_t(tag - M::tag_step0);
        mark(style::with_ring(stylo_page::step(model.step)));
    } else if (tag == M::tag_mode) { // capteur, à la main, gravité, pour ce travail (T170) ; la pression apparaît ou part
        stylo::changer_mode();
        show(shown, true);
        zones[M::tag_mode].SetFocus();
    } else if (tag == M::tag_less || tag == M::tag_more) { // pression visée de ce stylo, et le réglage
        stylo::regler_pression(tag == M::tag_more ? 1 : -1);
        show_settings();
        mark(stylo_page::threshold);
    } else if (tag == M::tag_foot0 + 2) {
        const Etape e = shown.etape;
        if (e == Etape::auto_z || e == Etape::auto_xy || e == Etape::auto_feuille || e == Etape::porte_ouvrir || e == Etape::porte_fermee || e == Etape::retenu || e == Etape::detecte || e == Etape::trajet) {
            // relecture R7 : la descente s'arrête pendant la question ; A2 : une porte qui s'ouvre pendant la question ne
            // fait rien partir (départ retenu, puis « Reprendre » si on n'arrête pas) ; STYLO-5 : « Stylo détecté » ne part
            // pas vers la poche (retour à « Stylo i sur n »). Le test du doigt n'en a pas besoin : rien ne part sans la poussée
            stylo::demander(e, Demande::second);
        }
        if (confirm(_("Stop the print?\nIt cannot be resumed."), style::Tone::danger, ui::tr(N_("Stop the print")), ui::tr(N_("Keep printing")))) {
            marlin_client::print_abort();
            stylo::arreter(); // STYLO-3 : retenu, si une mise en pause demandée à distance est en cours
        } else if (e == Etape::auto_feuille || e == Etape::detecte || e == Etape::trajet) {
            stylo::demander(e, Demande::valider); // STYLO-2, STYLO-5 : Marlin attend la réponse sur place (sans bouton à elles : valider est libre)
        }
    } else if (tag >= M::tag_foot0 && foot_demand[tag - M::tag_foot0] != Demande::aucune) {
        stylo::demander(shown.etape, foot_demand[tag - M::tag_foot0]);
    }
}

void ScreenStylo::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        update();
        break;

    case GUI_event_t::HELD_RELEASED:
        return; // pas de retour : le guide décide quand l'écran se ferme

    case GUI_event_t::CHILD_CLICK:
        click(static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param)));
        return;

    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

} // namespace od3d

namespace od3d::stylo_gui {

bool is_open() {
    return Screens::Access()->IsScreenOpened<ScreenStylo>();
}

void step() {
    if (gui_get_nesting() != 1) {
        return; // sous une boîte de message : plus tard
    }
    Screens &screens = *Screens::Access();
    const bool ouvert = screens.IsScreenOpened<ScreenStylo>();
    if (screens.is_change_pending()) {
        return;
    }
    if (stylo::vue().etape == stylo::Etape::aucune) {
        if (ouvert) {
            screens.close_screen();
        }
        return;
    }
    if (ouvert) {
        return;
    }
    // Un écran de Prusa (aperçu, chargement...) passe d'abord ; l'impression et le « Patientez » de l'origine restent dessous
    const auto top = marlin_vars().peek_fsm_states([](const fsm::States &states) { return states.get_top(); });
    if (top && top->fsm_type != ClientFSM::Printing && top->fsm_type != ClientFSM::Wait) {
        return;
    }
    // L'écran Impression lit d'abord la vignette du fichier (moins d'une seconde), gardée en flash externe pour tout le
    // tracé : M2020 ouvre le guide dès le départ, qui la coupait, et le dessin ne s'affichait jamais (STYLO.md §1.3)
    if (const ScreenPrinting *printing = screens.get<ScreenPrinting>(); printing && printing->thumb_reading()) {
        return;
    }
    open_screen<ScreenStylo>();
}

bool printing(Printing &out) {
    if (!stylo::fichier()) {
        return false;
    }
    const stylo::Vue v = stylo::vue();
    out.colour = v.couleur == stylo::sans_couleur ? std::nullopt : std::optional(Color::from_raw(v.couleur)); // style: couleur du stylo (M2021 C)
    out.pen[0] = '\0';
    if (v.stylo > 0) {
        snprintf(out.pen.data(), out.pen.size(), "%d/%d \xC2\xB7 %s", int(v.stylo), int(v.stylos), stylo::nom());
    }
    out.pressure = stylo::appui_total();
    const bool trace = stylo::trace() && v.etape == Etape::aucune; // pas pendant le guide (calage, porte)
    constexpr float bord = stylo_math::appui_max - stylo_math::appui_pas / 2;
    out.less = trace && out.pressure > -bord;
    out.more = trace && out.pressure < bord;
    return true;
}

void open_pressure() {
    static constexpr NumericInputConfig config {
        .min_value = -stylo_math::appui_max,
        .max_value = stylo_math::appui_max,
        .step = stylo_math::appui_pas,
        .max_decimal_places = 2,
        .unit = Unit::millimeter,
    };
    ValueEditor::exec(_("Pen depth"), stylo::appui_total(), config, [](float total) { stylo::appui_vers(total); });
}

bool band(std::span<char> out) {
    if (!stylo::fichier()) {
        return false;
    }
    const stylo::Vue v = stylo::vue();
    if (v.etape != Etape::aucune) { // le titre de l'étape (« Retirez le stylo. »), coupé entre deux caractères
        std::array<char, 192> full {};
        std::array<char, 160> title {}, rest {};
        stylo_page::format(contenu(v), v, stylo::nom(), full);
        stylo_page::split(full.data(), title, rest);
        const size_t n = stylo_math::couper_utf8(title.data(), strlen(title.data()), out.size() - 1);
        memcpy(out.data(), title.data(), n);
        out[n] = '\0';
        return true;
    }
    if (stylo::trace()) {
        StringViewUtf8Parameters<16> params;
        _("Drawing · pen %d of %d").formatted(params, int(v.stylo), int(v.stylos)).copyToRAM(out.data(), out.size());
        return true;
    }
    return false;
}

} // namespace od3d::stylo_gui
