/// @file
#include "screen_stylo_od3d.hpp"
#include "confirm_od3d.hpp"
#include "gesture_od3d.hpp"
#include "screen_printing_od3d.hpp"
#include "sleep_gui_od3d.hpp"
#include "spinner_od3d.hpp"
#include "value_editor_od3d.hpp"

#include <algorithm>
#include <buddy/door_sensor.hpp>
#include <common/marlin_vars.hpp>
#include <cstdio>
#include <cstdlib>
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
    using P = StyloModel::Pic;
    using style::Tone;

    constexpr int16_t pas_centiemes[] = { 500, 100, 10 }; ///< les puces de la page : 5, 1, 0.1 mm
    uint8_t pas_index = 1; ///< 1 mm, gardé d'une ouverture à l'autre
    constexpr uint32_t tick_ms = 250; ///< force en direct et flèche du schéma : 4 fois par seconde
    /// C5 (seconde relecture du 13/12) : après une nouvelle étape, les boutons du pied ne répondent qu'au bout de ce temps
    /// (toucher et molette) : E1 « Stylo retiré » enchaîne sur E3 « Le plateau est vide » en quelques ms, bouton au même
    /// endroit ; un double appui comptait pour E3 (mesure du plateau sur la base et la feuille), E5 → E6 de même
    constexpr uint32_t foot_guard_ms = 400;

    /// Ce que montre une étape : texte (msgid), boutons (msgid, nullptr : pas de bouton), schéma, ton
    struct Contenu {
        const char *texte = "";
        const char *principal = nullptr;
        const char *second = nullptr; ///< sans principal (calage automatique) : à sa place, en contour
        P pic = P::none;
        Tone tone = Tone::neutral; ///< icône devant le titre, et ce que le schéma montre en défaut
        M::Layout layout = M::Layout::guide;
        bool arret = true; ///< « Arrêter » (l'impression)
        bool force = false; ///< force sur la pointe, en direct (calages)
        bool attente = false; ///< l'anneau tourne
    };

    Contenu contenu(const stylo::Vue &v) {
        switch (v.etape) {
        case Etape::aucune:
            break;
        case Etape::retirer:
            return { .texte = N_("Remove the pen.\nThe printer is about to home."), .principal = N_("Pen removed"), .pic = P::pen_out };
        case Etape::refroidir:
            return { .texte = N_("Cooling down.\nNozzle: %d °C (needs %d).\nBed: %d °C (needs %d)."), .attente = true };
        case Etape::vider:
            return { .texte = N_("Remove the base and the sheet.\nThe nozzle will touch the bare bed."), .principal = N_("The bed is empty"), .pic = P::bed_out, .tone = Tone::warning };
        case Etape::mesure:
            return { .texte = N_("Homing and measuring the bed..."), .pic = P::bed, .attente = true };
        case Etape::base:
            return { .texte = N_("Place the base and the sheet.\nBase on the two rear pins.\nA5 sheet against the top bar."), .principal = N_("Done"), .pic = P::base };
        case Etape::monter: {
            constexpr const char *texte = N_("Pen %d of %d: %s\nTip 15 to 25 mm below the nozzle.\nTighten the screw.");
            if (v.blanc) {
                // STY-1 : essai à blanc : rien à monter, la bague reste vide
                return { .texte = N_("Pen %d of %d: %s\nTest without pen: leave the holder empty."), .principal = N_("Continue"), .pic = P::pen_out };
            }
            if (stylo::mode() == stylo::Mode::gravite) { // le stylo se monte au-dessus de la poche
                return { .texte = N_("Pen %d of %d: %s\nKeep it in hand: the head goes over the pocket."), .principal = N_("Continue"), .second = N_("Test without pen"), .pic = P::gravity };
            }
            return { .texte = texte, .principal = N_("Pen in place"), .second = N_("Test without pen"), .pic = P::pen };
        }
        case Etape::gravite:
            return { .texte = N_("Pen %d of %d: %s\nLoosen the screw. Let the pen touch the plate. Tighten."), .principal = N_("Pen in place"), .pic = P::gravity };
        case Etape::arret_porte: // STYLO-6 : valeurs[0] = 0, aucun stylo monté (origine et mesure, essai sans stylo) : rien à retirer
            if (!v.valeurs[0]) {
                return { .texte = N_("Door closed: drawing stopped."), .principal = N_("Ok"), .pic = P::door_closed, .tone = Tone::danger, .arret = false };
            }
            return { .texte = N_("Door closed: drawing stopped.\nRemove the pen."), .principal = N_("Pen removed"), .pic = P::door_closed, .tone = Tone::danger, .arret = false };
        case Etape::arret_choc:
            if (!v.valeurs[0]) {
                return { .texte = N_("Crash detected: drawing stopped."), .principal = N_("Ok"), .tone = Tone::danger, .arret = false };
            }
            return { .texte = N_("Crash detected: drawing stopped.\nRemove the pen."), .principal = N_("Pen removed"), .pic = P::pen_out, .tone = Tone::danger, .arret = false };
        case Etape::arret_capteur: // audit du 22/12, n° 50
            if (!v.valeurs[0]) {
                return { .texte = N_("Force sensor silent: drawing stopped."), .principal = N_("Ok"), .tone = Tone::danger, .arret = false };
            }
            return { .texte = N_("Force sensor silent: drawing stopped.\nRemove the pen."), .principal = N_("Pen removed"), .pic = P::pen_out, .tone = Tone::danger, .arret = false };
        case Etape::trajet: // audit du 22/12, n° 47
            return { .texte = N_("The head is moving.\nKeep your hands away."), .attente = true };
        case Etape::decompte: // T175 : la main est encore à la porte ; « Annuler » arrête le départ
            return { .texte = N_("Starting in %d s."), .principal = N_("Cancel"), .pic = P::door_open, .arret = false, .attente = true };
        case Etape::retenu: // T175 : départ annulé ; R7 : la porte est ouverte, le texte le dit (« Ouvrez la porte » avant)
            return { .texte = N_("Door open.\nResume?"), .principal = N_("Resume print"), .pic = P::door_open };
        case Etape::auto_feuille: // T176 : « Arrêter » arrête d'abord la descente (relecture R7), puis « Stylo i sur n » (STYLO-2)
            return { .texte = N_("Automatic setting.\nThe tip touches the sheet."), .pic = P::sheet, .force = true, .attente = true };
        case Etape::retirer_vis: { // T179 : impression 3D ; la porte peut rester fermée ensuite
            // R-b : au départ, avant toute chauffe (M2020 S4) ; valeurs[0] = 1 : dans G28, en repli, après la chauffe du
            // G-code de départ : la buse est chaude, le texte le dit
            const char *const froide = N_("Remove the pen screw.\nIt would hit the door glass.");
            const char *const chaude = N_("Remove the pen screw.\nHot nozzle.\nThe screw would hit the door glass.");
            return { .texte = v.valeurs[0] ? chaude : froide, .principal = N_("It's done"), .pic = P::door_closed, .tone = Tone::warning };
        }
        case Etape::arret_vis:
            return { .texte = N_("Pen screw not removed: print stopped."), .principal = N_("Ok"), .pic = P::door_closed, .tone = Tone::danger, .arret = false };
        case Etape::refus_feuille: { // A6 : le calage revient à « Stylo i sur n » ; T185 : « rien senti » dit sa borne (valeurs[1])
            const char *const haute = N_("The sheet is %d mm higher than expected.\nIs it flat?");
            const char *const rien = N_("Sheet not felt %d mm below the expected height.\nHas the pen moved?");
            return { .texte = v.valeurs[0] > 0 ? haute : rien, .principal = N_("Ok"), .pic = P::sheet, .tone = Tone::warning };
        }
        case Etape::refus_impression: // B1 : le texte de STY-10, d'avant T175
            return { .texte = N_("Pen holder mounted: printing refused.\nRemove it, then start again."), .principal = N_("Ok"), .second = N_("I removed it"), .pic = P::door_open, .tone = Tone::warning, .arret = false };
        case Etape::meme_base: { // valeurs[0] = 0 : X et Y ont perdu leur origine, elle se refait (audit du 22/12, n° 46)
            const char *const rien = N_("Same base, new sheet?\nNo homing, no bed measurement.");
            const char *const origine = N_("Same base, new sheet?\nX and Y home again, no bed measurement.");
            return { .texte = v.valeurs[0] ? rien : origine, .principal = N_("Same base"), .second = N_("Base moved"), .pic = P::sheet };
        }
        case Etape::essai_vide:
            return { .texte = N_("Test without pen.\nThe holder must be empty: the nozzle runs 65 mm above the sheet."), .principal = N_("The holder is empty"), .second = N_("Back"), .pic = P::pen_out, .tone = Tone::warning };
        case Etape::vider_bague:
            return { .texte = N_("Remove the pen from the holder.\nThe head goes over the pocket."), .principal = N_("Pen removed"), .pic = P::pen_out };
        case Etape::calage_xy:
            return { .texte = N_("Bring the tip to the center of the disc."), .principal = N_("Confirm"), .layout = M::Layout::cross, .force = true };
        case Etape::placer_rond: { // T182c : à vue, au-dessus du rond ; la recherche par le capteur repart de là. R5 : valeurs[0]
            // = 1, le rond a été trouvé, mais loin de sa place prévue (« introuvable » aurait été faux)
            const char *const absent = N_("Disc not found.\nBring the tip above the disc, then confirm.");
            const char *const loin = N_("Disc found far from its expected place.\nBring the tip above the disc, then confirm.");
            return { .texte = v.valeurs[0] ? loin : absent, .principal = N_("Confirm"), .layout = M::Layout::cross, .force = true };
        }
        case Etape::garder_xy:
            return { .texte = N_("Keep the X/Y setting?\nYes if the pen is the same model."), .principal = N_("Keep"), .second = N_("Redo"), .pic = P::disc };
        case Etape::calage_z:
            return { .texte = N_("Raise the bed up to the tip.\nStop as soon as it touches."), .principal = N_("It touches"), .pic = P::plate, .layout = M::Layout::depth, .force = true };
        case Etape::retirer_n:
            return { .texte = N_("Remove pen %d.\nPut its cap back on."), .principal = N_("Done"), .pic = P::pen_out };
        case Etape::fin:
            if (!v.valeurs[0]) { // essai sans stylo (audit du 22/12, n° 121)
                return { .texte = N_("Drawing finished.\nRemove the pen screw."), .principal = N_("Screw removed"), .pic = P::door_closed, .tone = Tone::ok, .arret = false };
            }
            // C3 : un seul bouton remet stylo et vis à « retirés » (T179) : il nomme les deux
            return { .texte = N_("Drawing finished.\nRemove the pen and its screw.\nPut its cap back on."), .principal = N_("Pen and screw removed"), .pic = P::pen_out, .tone = Tone::ok, .arret = false };
        case Etape::monte:
            return { .texte = N_("A pen may still be mounted.\nRemove it before doing anything else."), .principal = N_("Pen removed"), .pic = P::pen_out, .tone = Tone::warning, .arret = false };
        case Etape::refus_haut:
            // Le bouton dit ce qu'il fait : « Ok » arrêtait l'impression sans prévenir (audit du 22/12, n° 126)
            return { .texte = N_("The drawing is %d mm too high for the pen.\nMove it in the slicer, then start again."), .principal = N_("Stop print"), .pic = P::sheet, .tone = Tone::danger, .arret = false };
        case Etape::refus_atteinte:
            return { .texte = N_("The drawing is %d mm out of the pen's reach.\nMove it in the slicer, then start again."), .principal = N_("Stop print"), .pic = P::sheet, .tone = Tone::danger, .arret = false };
        case Etape::refus_rond:
            return { .texte = N_("The disc is not where expected. Check the base, then try again."), .principal = N_("Ok"), .pic = P::disc, .tone = Tone::warning };
        case Etape::refus_court:
            return { .texte = N_("The pen does not stick out enough. Pull it out 10 mm, then try again."), .principal = N_("Ok"), .pic = P::pen, .tone = Tone::warning };
        case Etape::refus_degagement:
            return { .texte = N_("The pen sticks out %d mm. This drawing needs %d. Pull it out further."), .principal = N_("Ok"), .pic = P::pen, .tone = Tone::warning };
        case Etape::refus_long:
            return { .texte = N_("The pen sticks out too far. Push it back up."), .principal = N_("Ok"), .pic = P::pen, .tone = Tone::warning };
        case Etape::auto_z: { // T178 : valeurs[0] = 1, premier calage, sans dépassement connu (la descente part de haut)
            const char *const premier = N_("First setting: it takes longer.\nThe tip goes down into the pocket.");
            const char *const connu = N_("Automatic setting.\nThe tip goes down into the pocket.");
            return { .texte = v.valeurs[0] ? premier : connu, .second = N_("By hand"), .pic = P::pocket, .force = true, .attente = true };
        }
        case Etape::auto_xy:
            return { .texte = N_("Automatic setting.\nThe tip touches the disc, about one minute.\nA felt tip may mark it: that is normal."), .second = N_("By hand"), .pic = P::disc, .force = true, .attente = true };
        case Etape::refus_capteur: { // T182c : valeurs[0] = 0 : le rond reste introuvable (R5 : valeurs[1], trouvé trop loin) ;
            // sinon (T185) la borne Z atteinte
            const char *const rond = N_("Disc not found.\nSetting by hand.");
            const char *const loin = N_("Disc found far from its expected place.\nSetting by hand.");
            const char *const capteur = N_("Nothing felt down to Z %d.\nSetting by hand.");
            return { .texte = v.valeurs[0] ? capteur : v.valeurs[1] ? loin : rond, .principal = N_("Ok"), .pic = v.valeurs[0] ? P::pocket : P::disc, .tone = Tone::warning };
        }
        case Etape::refus_refaire:
            return { .texte = N_("Disc badly measured.\nOk tries again."), .principal = N_("Ok"), .pic = P::disc, .tone = Tone::warning };
        case Etape::porte_ouvrir: {
            // Capteur de porte absent : l'utilisateur confirme ; sinon, la porte ouverte suffit
            const bool confirmer = buddy::door_sensor().state() == buddy::DoorSensor::State::sensor_detached;
            const char *const ouverte = N_("It is open"); // N_() n'est pas un const char * : pas dans un « ? : »
            return { .texte = N_("Open the door.\nKeep it open for the whole job: the pen screw would hit it."), .principal = confirmer ? ouverte : nullptr, .pic = P::door_open };
        }
        case Etape::porte_fermee:
            return { .texte = N_("Open the door again.\nThe pen screw would hit it."), .pic = P::door_closed, .tone = Tone::warning };
        case Etape::porte_stylo:
            // Le bouton nomme ce qu'il déclare : porte ouverte puis « C'est fait » notait la vis retirée (audit du 22/12, n° 45)
            return { .texte = N_("Pen screw mounted: open the door, or remove the screw."), .principal = N_("Ok"), .second = N_("Screw removed"), .pic = P::door_closed, .tone = Tone::warning, .arret = false };
        case Etape::garder_porte_stylo:
            return { .texte = N_("Is the pen holder staying on?"), .principal = N_("Yes"), .second = N_("No"), .pic = P::door_open, .arret = false };
        case Etape::detecte:
            return { .texte = N_("Pen detected: %d g."), .pic = P::pen, .tone = Tone::ok };
        case Etape::doigt: {
            // T181 : valeurs[0] = 0 pendant le zéro (la main loin du stylo), sinon la poussée à atteindre [g] ; valeurs[1] :
            // poussée vue, il faut lâcher (C1 : rien ne part avant). La cellule ne distingue pas une poussée sur la buse
            // d'une poussée sur la pointe (même force, même sens) : le texte le dit
            const char *const zero = N_("Sensor test.\nDo not touch the pen.");
            const char *const pousser = N_("Sensor test.\nPush the pen tip up (not the nozzle): %d g.\nThen let go.");
            const char *const lacher = N_("Sensor test.\nLet go of the tip.");
            return { .texte = !v.valeurs[0] ? zero : v.valeurs[1] ? lacher : pousser, .second = N_("By hand"), .pic = P::pen, .force = true };
        }
        case Etape::trop_fort: { // valeurs[1] : le calage à la main suit ; un schéma sans stylo qui sort (audit du 22/12, n° 120)
            const char *const relevee = N_("Too much pressure: %d g.\nThe tip was raised.");
            const char *const a_la_main = N_("Too much pressure: %d g.\nThe tip was raised.\nSetting by hand.");
            return { .texte = v.valeurs[1] ? a_la_main : relevee, .principal = N_("Ok"), .pic = P::pocket, .tone = Tone::danger };
        }
        case Etape::trop_agite:
            return { .texte = N_("Sensor too noisy: setting by hand.\nNoise %d g for %d g."), .principal = N_("Ok"), .pic = P::pen, .tone = Tone::warning };
        case Etape::cellule_ecartee: {
            const char *const peu = N_("Sensor ignored: setting by hand.\n%d samples in %d ms.");
            const char *const figee = N_("Sensor ignored: setting by hand.\nFrozen value.");
            return { .texte = v.valeurs[0] == 2 ? figee : peu, .principal = N_("Ok"), .pic = P::pen, .tone = Tone::warning };
        }
        case Etape::refus_course: { // T185 : la borne atteinte (valeurs[0] : mm sous le contact attendu ; R6 : 0, moins d'1 mm),
            // puis la recherche complète
            const char *const mm = N_("Pen not felt %d mm below the expected contact.\nFull search, sensor test first.");
            const char *const moins = N_("Pen not felt, less than 1 mm below the expected contact.\nFull search, sensor test first.");
            return { .texte = v.valeurs[0] ? mm : moins, .principal = N_("Ok"), .pic = P::pocket, .tone = Tone::warning };
        }
        case Etape::refus_pression:
            return { .texte = N_("Pressure not reached 2 mm past the contact.\nSetting by hand."), .principal = N_("Ok"), .pic = P::pocket, .tone = Tone::warning };
        }
        return {};
    }

    /// Le texte de l'étape v, traduit, avec ses nombres (formatted() les lit dans l'ordre des % du texte traduit : jamais
    /// plus de nombres que de %)
    void format(const stylo::Vue &v, std::span<char> full) {
        StringViewUtf8Parameters<48> params;
        const Contenu c = contenu(v);
        const string_view_utf8 t = *c.texte ? _(c.texte) : string_view_utf8::MakeNULLSTR(); // gettext("") : l'en-tête du .mo
        if (!strchr(c.texte, '%')) { // formatted() arrête le firmware (std::terminate) sur un paramètre de trop
            t.copyToRAM(full.data(), full.size());
            return;
        }
        const int16_t *n = v.valeurs;
        switch (v.etape) {
        case Etape::refroidir:
            t.formatted(params, int(n[0]), int(n[1]), int(n[2]), int(n[3])).copyToRAM(full.data(), full.size());
            break;
        case Etape::monter:
        case Etape::gravite:
            t.formatted(params, int(v.stylo), int(v.stylos), stylo::nom()).copyToRAM(full.data(), full.size());
            break;
        case Etape::retirer_n:
            t.formatted(params, int(v.stylo) - 1).copyToRAM(full.data(), full.size());
            break;
        case Etape::refus_haut:
        case Etape::refus_atteinte:
        case Etape::detecte:
        case Etape::trop_fort:
        case Etape::decompte:
        case Etape::doigt: // T181 : seul le texte « Poussez… » a un %d
        case Etape::refus_course: // T185
        case Etape::refus_capteur: // T185 : « Rond introuvable » n'a pas de %d
            t.formatted(params, int(n[0])).copyToRAM(full.data(), full.size());
            break;
        case Etape::refus_feuille: // T185 : « plus haute » lit valeurs[0], « rien senti » sa borne, valeurs[1]
            t.formatted(params, int(n[0] > 0 ? n[0] : n[1])).copyToRAM(full.data(), full.size());
            break;
        case Etape::refus_degagement:
        case Etape::trop_agite:
            t.formatted(params, int(n[0]), int(n[1])).copyToRAM(full.data(), full.size());
            break;
        case Etape::cellule_ecartee:
            t.formatted(params, int(n[1]), int(n[2])).copyToRAM(full.data(), full.size());
            break;
        default:
            t.copyToRAM(full.data(), full.size());
            break;
        }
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
    : ui::PageScreen(false, ui::paint<StyloModel, draw_stylo>, &model, &model.chrome, style::page_area)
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
        model.layout = c.layout;
        model.pic = c.pic;
        model.tone = c.tone;
        model.phase = 0;
        const bool pastille = v.etape == Etape::monter && v.couleur != stylo::sans_couleur;
        model.marker = c.attente ? M::Marker::spinner : c.tone != Tone::neutral ? M::Marker::tone : pastille ? M::Marker::pen : M::Marker::none;
        model.pen = Color::from_raw(v.couleur); // style: couleur du stylo, donnée par le fichier (M2021 C"RRGGBB")
        snprintf(force.data(), force.size(), "%d g", std::abs(int(v.force))); // sans signe, comme les consignes (audit du 22/12, n° 123)
        model.force = c.force ? ui::raw(force.data()) : ui::Text {};
        snprintf(z.data(), z.size(), "Z %.1f", static_cast<double>(marlin_vars().native_pos[Z_AXIS].get()));
        model.z = z.data();
        model.settings = v.etape == Etape::monter && !v.blanc;
        if (model.settings) {
            show_settings();
        }
        model.buttons = {};
        foot_demand = { Demande::aucune, Demande::aucune };
        if (c.principal) {
            model.buttons[0] = { .label = ui::tr(c.principal), .look = ui::Look::primary };
            foot_demand[0] = Demande::valider;
        }
        if (c.second && c.principal) {
            model.buttons[1] = { .label = ui::tr(c.second) };
            foot_demand[1] = Demande::second;
        } else if (c.second) { // calage automatique : « À la main » à la place de l'action, qui l'arrête
            model.buttons[0] = { .label = ui::tr(c.second), .look = ui::Look::outline };
            foot_demand[0] = Demande::second;
        }
        if (c.arret) {
            model.buttons[2] = { .label = ui::tr(N_("Stop print")), .look = ui::Look::danger };
        }
    }

    std::array<char, 192> full {};
    format(v, full);
    stylo_page::split(full.data(), title, text);
    model.title = title.data();
    model.text = text.data();
    if (!nouvelle) {
        mark(stylo_page::text_zone(model)); // seules les valeurs ont changé (températures)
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
    mark(style::page_area);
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
        snprintf(s, sizeof(s), "%d g", std::abs(int(v.force)));
        if (set_text(force, s)) {
            mark(stylo_page::force(model));
        }
    }
    if (model.layout != M::Layout::guide) {
        snprintf(s, sizeof(s), "Z %.1f", static_cast<double>(marlin_vars().native_pos[Z_AXIS].get()));
        if (set_text(z, s)) {
            mark(move::value_line(0));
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
        if (confirm(_("Are you sure to stop this printing?"), style::Tone::danger)) {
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
        StringViewUtf8Parameters<32> params;
        _("Pen %d of %d: %s").formatted(params, int(v.stylo), int(v.stylos), stylo::nom()).copyToRAM(out.pen.data(), out.pen.size());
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
        format(v, full);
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
