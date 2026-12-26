/// @file
/// OneDrop3D (mode stylo) : ce que montre chaque étape du guide (textes, boutons, schéma, bandeau), de Vue au modèle de
/// page_stylo_od3d.hpp. Partagé par l'écran (screen_stylo_od3d.cpp) et le banc d'images, qui dessine ainsi les vraies étapes.
#pragma once

#include "page_stylo_od3d.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <feature/od3d/stylo_od3d.hpp>
#include <i18n.h>
#include <span>
#include <string_view_utf8.hpp>
#include <utility>

namespace od3d::stylo_page {

/// Ce que montre une étape : texte (msgid), boutons (msgid, nullptr : pas de bouton), schéma, ton
struct Contenu {
    const char *texte = "";
    const char *principal = nullptr;
    const char *second = nullptr; ///< sans principal (calage automatique) : à sa place, en contour
    M::Pic pic = M::Pic::none;
    style::Tone tone = style::Tone::neutral; ///< icône devant le titre, et ce que le schéma montre en défaut
    M::Layout layout = M::Layout::guide;
    bool arret = true; ///< « Arrêter » (l'impression)
    bool force = false; ///< force sur la pointe, en direct (calages)
    bool attente = false; ///< l'anneau tourne
    ui::Look look = ui::Look::primary; ///< du bouton principal : l'orange veut dire « continuer »
};

/// L'étape v ; porte_inconnue : pas de capteur de porte, l'utilisateur confirme qu'elle est ouverte
inline Contenu contenu(const stylo::Vue &v, stylo::Mode mode, bool porte_inconnue) {
    using stylo::Etape;
    using P = M::Pic;
    using style::Tone;
    // Ni « Fermer » (sur une page qui parle de la porte, on lirait « fermez la porte »), ni « OK », qui ne dit pas ce qu'il fait
    const char *const quitter = N_("Exit");
    switch (v.etape) {
    case Etape::aucune:
        break;
    case Etape::retirer:
        return { .texte = N_("Remove the pen.\nThe head then finds its home position."), .principal = N_("Pen removed"), .pic = P::pen_out };
    case Etape::refroidir:
        return { .texte = N_("Cooling down.\nNozzle: %d °C (max %d).\nBed: %d °C (max %d).\nThe next step comes by itself."), .pic = P::nozzle, .attente = true };
    case Etape::vider:
        return { .texte = N_("Remove the base and the sheet.\nThe nozzle will touch the bare bed."), .principal = N_("The bed is empty"), .pic = P::bed_out, .tone = Tone::warning };
    case Etape::mesure:
        return { .texte = N_("The printer gets its bearings.\nPosition of the head, height of the bed.\nKeep your hands away."), .pic = P::moving, .attente = true };
    case Etape::base:
        return { .texte = N_("Place the base and the sheet.\nBase on the two rear pins.\nA5 sheet against the top bar."), .principal = N_("Base and sheet in place"), .pic = P::base };
    case Etape::monter: {
        constexpr const char *texte = N_("Fit the pen: %s\nTip 15 to 25 mm below the nozzle.\nTighten the screw.");
        if (v.blanc) {
            // STY-1 : essai à blanc : rien à monter, la bague reste vide
            return { .texte = N_("Test without pen: %s\nLeave the holder empty."), .principal = N_("The holder is empty"), .pic = P::holder };
        }
        if (mode == stylo::Mode::gravite) { // le stylo se monte au-dessus de la poche
            return { .texte = N_("Take the pen: %s\nKeep it in hand: the head goes over the pocket."), .principal = N_("Pen in hand"), .second = N_("Test without pen"), .pic = P::pocket }; // là que va la tête ; le stylo se pose à l'étape d'après
        }
        return { .texte = texte, .principal = N_("Pen in place"), .second = N_("Test without pen"), .pic = P::pen };
    }
    case Etape::gravite:
        return { .texte = N_("Drop the pen in: %s\nLoosen the screw, let the tip rest on the plate, tighten."), .principal = N_("Pen in place"), .pic = P::gravity };
    case Etape::arret_porte: // STYLO-6 : valeurs[0] = 0, aucun stylo monté (origine et mesure, essai sans stylo) : rien à retirer
        if (!v.valeurs[0]) {
            return { .texte = N_("Door closed: drawing stopped.\nStart the file again to redo it."), .principal = quitter, .pic = P::door_closed, .tone = Tone::danger, .arret = false };
        }
        return { .texte = N_("Door closed: drawing stopped.\nRemove the pen, then start the file again."), .principal = N_("Pen removed"), .pic = P::door_closed, .tone = Tone::danger, .arret = false };
    case Etape::arret_choc:
        if (!v.valeurs[0]) {
            return { .texte = N_("Crash detected: drawing stopped.\nCheck that nothing blocks the head, then start the file again."), .principal = quitter, .pic = P::nozzle, .tone = Tone::danger, .arret = false };
        }
        return { .texte = N_("Crash detected: drawing stopped.\nRemove the pen.\nCheck that nothing blocks the head, then start the file again."), .principal = N_("Pen removed"), .pic = P::pen_out, .tone = Tone::danger, .arret = false };
    case Etape::arret_capteur: // audit du 22/12, n° 50
        if (!v.valeurs[0]) {
            return { .texte = N_("The sensor no longer answers: drawing stopped.\nStart the file again to redo it."), .principal = quitter, .pic = P::nozzle, .tone = Tone::danger, .arret = false };
        }
        return { .texte = N_("The sensor no longer answers: drawing stopped.\nRemove the pen, then start the file again."), .principal = N_("Pen removed"), .pic = P::pen_out, .tone = Tone::danger, .arret = false };
    case Etape::trajet: // audit du 22/12, n° 47
        return { .texte = N_("The head is moving.\nKeep your hands away."), .pic = P::moving, .attente = true };
    case Etape::decompte: // T175 : la main est encore à la porte ; « Annuler » arrête le départ
        return { .texte = N_("Starting in %d s.\nKeep your hands away."), .principal = N_("Cancel start"), .pic = P::moving, .arret = false, .attente = true, .look = ui::Look::outline };
    case Etape::retenu: // T175 : départ annulé ; R7 : la porte est ouverte, le texte le dit (« Ouvrez la porte » avant)
        return { .texte = N_("Door open: nothing moves.\nResume when your hands are out of the way."), .principal = N_("Resume print"), .pic = P::door_open };
    case Etape::auto_feuille: // T176 : « Arrêter » arrête d'abord la descente (relecture R7), puis « Stylo i sur n » (STYLO-2)
        return { .texte = N_("Setting the height.\nThe tip touches the sheet.\nKeep your hands away."), .pic = P::sheet, .force = true, .attente = true };
    case Etape::retirer_vis: { // T179 : impression 3D ; la porte peut rester fermée ensuite
        // R-b : au départ, avant toute chauffe (M2020 S4) ; valeurs[0] = 1 : dans G28, en repli, après la chauffe du
        // G-code de départ : la buse est chaude, le texte le dit
        const char *const froide = N_("Remove the pen screw.\nIt would hit the door glass.");
        const char *const chaude = N_("Remove the pen screw.\nHot nozzle.\nThe screw would hit the door glass.");
        return { .texte = v.valeurs[0] ? chaude : froide, .principal = N_("Screw removed"), .pic = P::screw_door, .tone = Tone::warning };
    }
    case Etape::arret_vis:
        return { .texte = N_("Pen screw not removed: print stopped.\nRemove it, then start again."), .principal = quitter, .pic = P::screw_door, .tone = Tone::danger, .arret = false };
    case Etape::refus_feuille: { // A6 : le calage revient à « Stylo i sur n » ; T185 : « rien senti » dit sa borne (valeurs[1])
        const char *const haute = N_("The sheet is %d mm higher than expected.\nIs it flat? Check it, then try again.");
        const char *const rien = N_("Sheet not felt.\nThe tip went %d mm lower than expected.\nCheck that the pen has not moved, then try again.");
        return { .texte = v.valeurs[0] > 0 ? haute : rien, .principal = N_("Try again"), .pic = P::sheet, .tone = Tone::warning };
    }
    case Etape::refus_impression: // B1 : le texte de STY-10, d'avant T175
        return { .texte = N_("Pen holder mounted: printing refused.\nRemove it, then start again."), .principal = quitter, .second = N_("I removed it"), .pic = P::holder, .tone = Tone::warning, .arret = false };
    case Etape::meme_base: { // valeurs[0] = 0 : X et Y ont perdu leur origine, elle se refait (audit du 22/12, n° 46)
        const char *const rien = N_("Same base, new sheet?\nIf the base has not moved, the drawing starts without measuring.");
        const char *const origine = N_("Same base, new sheet?\nIf the base has not moved, the head finds its home again, but the bed is not measured.");
        return { .texte = v.valeurs[0] ? rien : origine, .principal = N_("Same base"), .second = N_("Base moved"), .pic = P::sheet };
    }
    case Etape::essai_vide:
        return { .texte = N_("Test without pen.\nThe holder must be empty: the nozzle runs 65 mm above the sheet."), .principal = N_("The holder is empty"), .second = N_("Back"), .pic = P::pen_out, .tone = Tone::warning };
    case Etape::vider_bague:
        return { .texte = N_("Remove the pen from the holder.\nThe head goes over the pocket."), .principal = N_("Pen removed"), .pic = P::pen_out };
    case Etape::calage_xy:
        return { .texte = N_("Bring the tip to the center of the disc."), .principal = N_("The tip is centered"), .layout = M::Layout::cross, .force = true };
    case Etape::placer_rond: { // T182c : à vue, au-dessus du rond ; la recherche par le capteur repart de là. R5 : valeurs[0]
        // = 1, le rond a été trouvé, mais loin de sa place prévue (« introuvable » aurait été faux)
        const char *const absent = N_("Disc not found.\nBring the tip above the disc: the search starts again.");
        const char *const loin = N_("Disc far from its usual place.\nBring the tip above it.");
        return { .texte = v.valeurs[0] ? loin : absent, .principal = N_("The tip is above it"), .layout = M::Layout::cross, .force = true };
    }
    case Etape::garder_xy:
        return { .texte = N_("Keep the same centering?\nYes if both pens are the same model."), .principal = N_("Keep"), .second = N_("Redo"), .pic = P::disc };
    case Etape::calage_z:
        return { .texte = N_("Raise the bed up to the tip.\nAs soon as they touch, press \"It touches\"."), .principal = N_("It touches"), .pic = P::plate, .layout = M::Layout::depth, .force = true };
    case Etape::retirer_n:
        return { .texte = N_("Remove pen %d.\nPut its cap back on."), .principal = N_("Pen removed"), .pic = P::pen_out };
    case Etape::fin:
        if (!v.valeurs[0]) { // essai sans stylo (audit du 22/12, n° 121)
            return { .texte = N_("Drawing finished.\nRemove the pen screw."), .principal = N_("Screw removed"), .pic = P::screw, .tone = Tone::ok, .arret = false };
        }
        // C3 : un seul bouton remet stylo et vis à « retirés » (T179) : il nomme les deux
        return { .texte = N_("Drawing finished.\nRemove the pen and its screw.\nPut its cap back on."), .principal = N_("Pen and screw removed"), .pic = P::pen_out, .tone = Tone::ok, .arret = false };
    case Etape::monte:
        return { .texte = N_("A pen may still be mounted.\nRemove it before doing anything else."), .principal = N_("Pen removed"), .pic = P::pen_out, .tone = Tone::warning, .arret = false };
    case Etape::refus_haut:
        // Le bouton dit ce qu'il fait : « Ok » arrêtait l'impression sans prévenir (audit du 22/12, n° 126)
        return { .texte = N_("The drawing is %d mm too high for the pen.\nMove it on the computer, then start again."), .principal = N_("Stop print"), .pic = P::sheet, .tone = Tone::danger, .arret = false, .look = ui::Look::danger };
    case Etape::refus_atteinte:
        return { .texte = N_("The drawing is %d mm out of the pen's reach.\nMove it on the computer, then start again."), .principal = N_("Stop print"), .pic = P::sheet, .tone = Tone::danger, .arret = false, .look = ui::Look::danger };
    case Etape::refus_rond:
        return { .texte = N_("The disc is not where expected. Check the base, then try again."), .principal = N_("Try again"), .pic = P::disc, .tone = Tone::warning };
    case Etape::refus_court:
        return { .texte = N_("The pen does not stick out enough. Pull it out 10 mm, then try again."), .principal = N_("Try again"), .pic = P::pen, .tone = Tone::warning };
    case Etape::refus_degagement:
        // Sans la cote « 15-25 mm » du schéma P::pen : elle contredirait les deux nombres du texte
        return { .texte = N_("The pen sticks out %d mm.\nThis drawing needs %d mm.\nPull it out further."), .principal = N_("Try again"), .pic = P::tip, .tone = Tone::warning };
    case Etape::refus_long:
        return { .texte = N_("The pen sticks out too far. Push it back up."), .principal = N_("Try again"), .pic = P::pen, .tone = Tone::warning };
    case Etape::auto_z: { // T178 : valeurs[0] = 1, premier calage, sans dépassement connu (la descente part de haut)
        const char *const premier = N_("Setting the height.\nThe tip goes down into the pocket.\nFirst time: it takes longer.\nKeep your hands away.");
        const char *const connu = N_("Setting the height.\nThe tip goes down into the pocket.\nKeep your hands away.");
        return { .texte = v.valeurs[0] ? premier : connu, .second = N_("Set by hand"), .pic = P::pocket, .force = true, .attente = true };
    }
    case Etape::auto_xy:
        return { .texte = N_("Centering the tip.\nIt touches the disc for about one minute.\nA felt tip may mark it: that is normal.\nKeep your hands away."), .second = N_("Set by hand"), .pic = P::disc, .force = true, .attente = true };
    case Etape::refus_capteur: { // T182c : valeurs[0] = 0 : le rond reste introuvable (R5 : valeurs[1], trouvé trop loin) ;
        // sinon (T185) la borne Z atteinte
        const char *const rond = N_("Disc not found.\nThe rest is done by hand.");
        const char *const loin = N_("Disc far from its usual place.\nThe rest is done by hand.");
        const char *const capteur = N_("The sensor does not feel the pen.\nThe bed went up as far as it can (Z %d).");
        return { .texte = v.valeurs[0] ? capteur : v.valeurs[1] ? loin
                                                                : rond,
            .principal = N_("Set by hand"),
            .pic = v.valeurs[0] ? P::pocket : P::disc,
            .tone = Tone::warning };
    }
    case Etape::refus_refaire:
        return { .texte = N_("Disc badly measured.\nThe printer measures it again."), .principal = N_("Try again"), .pic = P::disc, .tone = Tone::warning };
    case Etape::porte_ouvrir: {
        // Capteur de porte absent : l'utilisateur confirme ; sinon, la porte ouverte suffit
        const char *const ouverte = N_("It is open"); // N_() n'est pas un const char * : pas dans un « ? : »
        return { .texte = N_("Open the door.\nKeep it open for the whole job: the pen screw would hit it."), .principal = porte_inconnue ? ouverte : nullptr, .pic = P::door_open };
    }
    case Etape::porte_fermee:
        return { .texte = N_("Open the door again.\nThe pen screw would hit it.\nThe rest then follows by itself."), .pic = P::door_open, .tone = Tone::warning };
    case Etape::porte_stylo:
        // Le bouton nomme ce qu'il déclare : porte ouverte puis « C'est fait » notait la vis retirée (audit du 22/12, n° 45). Aucun
        // en orange, pour la même raison : le bon dépend de ce que l'utilisateur vient de faire
        return { .texte = N_("Refused: the pen screw would hit the door.\nOpen the door or remove the screw, then start again."), .principal = quitter, .second = N_("Screw removed"), .pic = P::screw_door, .tone = Tone::warning, .arret = false, .look = ui::Look::raised };
    case Etape::garder_porte_stylo:
        return { .texte = N_("Is the pen holder staying on?"), .principal = N_("It stays"), .second = N_("I removed it"), .pic = P::holder, .arret = false };
    case Etape::detecte:
        return { .texte = N_("Pen detected: %d g.\nKeep your hands away."), .pic = P::tip, .tone = Tone::ok };
    case Etape::doigt: {
        // T181 : valeurs[0] = 0 pendant le zéro (la main loin du stylo), sinon la poussée à atteindre [g] ; valeurs[1] :
        // poussée vue, il faut lâcher (C1 : rien ne part avant). La cellule ne distingue pas une poussée sur la buse
        // d'une poussée sur la pointe (même force, même sens) : le texte le dit
        const char *const zero = N_("Do not touch the pen.\nSensor test: first the pen alone.");
        const char *const pousser = N_("Push the pen tip up.\nSensor test: up to %d g, then let go. The tip, not the nozzle.");
        const char *const lacher = N_("Let go of the tip.\nSensor test: the push was felt.");
        return { .texte = !v.valeurs[0] ? zero : v.valeurs[1] ? lacher
                                                              : pousser,
            .second = N_("Set by hand"),
            .pic = v.valeurs[0] && !v.valeurs[1] ? P::push : P::tip,
            .force = true };
    }
    case Etape::trop_fort: { // valeurs[1] : le calage à la main suit, le bouton le dit ; un schéma sans stylo qui sort (audit du 22/12, n° 120)
        const char *const continuer = N_("Continue");
        const char *const a_la_main = N_("Set by hand");
        return { .texte = N_("Too much pressure: %d g.\nThe tip was raised."), .principal = v.valeurs[1] ? a_la_main : continuer, .pic = P::pocket, .tone = Tone::danger };
    }
    case Etape::trop_agite:
        return { .texte = N_("The sensor is not steady.\nIt varies by %d g, for a pressure of %d g."), .principal = N_("Set by hand"), .pic = P::tip, .tone = Tone::warning };
    case Etape::cellule_ecartee: {
        const char *const peu = N_("The sensor answers badly.\nToo few readings: %d in %d ms.");
        const char *const figee = N_("The sensor answers badly.\nIts value no longer changes.");
        return { .texte = v.valeurs[0] == 2 ? figee : peu, .principal = N_("Set by hand"), .pic = P::tip, .tone = Tone::warning };
    }
    case Etape::refus_course: { // T185 : la borne atteinte (valeurs[0] : mm sous le contact attendu ; R6 : 0, moins d'1 mm),
        // puis la recherche complète
        const char *const mm = N_("Pen not felt.\nThe tip went %d mm lower than expected.\nHas the pen moved?\nThe sensor test and the search start again.");
        const char *const moins = N_("Pen not felt.\nThe tip went a little lower than expected.\nHas the pen moved?\nThe sensor test and the search start again.");
        return { .texte = v.valeurs[0] ? mm : moins, .principal = N_("Try again"), .pic = P::pocket, .tone = Tone::warning };
    }
    case Etape::refus_pression:
        return { .texte = N_("Pressure not reached.\nEven 2 mm past the contact: is the pen screw tight?"), .principal = N_("Set by hand"), .pic = P::pocket, .tone = Tone::warning };
    }
    return {};
}

/// Le texte de l'étape v, traduit, avec ses nombres (formatted() les lit dans l'ordre des % du texte traduit : jamais
/// plus de nombres que de %)
inline void format(const Contenu &c, const stylo::Vue &v, const char *nom, std::span<char> full) {
    using stylo::Etape;
    StringViewUtf8Parameters<48> params;
    const string_view_utf8 t = *c.texte ? ui::translate(c.texte) : string_view_utf8::MakeNULLSTR(); // gettext("") : l'en-tête du .mo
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
        t.formatted(params, nom).copyToRAM(full.data(), full.size());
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

/// La partie du travail que montre v ; une porte à rouvrir, un décompte ou un trajet gardent celle d'avant
inline M::Stage stage(const stylo::Vue &v, M::Stage before, bool trace) {
    using stylo::Etape;
    using S = M::Stage;
    switch (v.etape) {
    case Etape::retirer:
    case Etape::refroidir:
    case Etape::vider:
    case Etape::mesure:
    case Etape::base:
    case Etape::porte_ouvrir:
    case Etape::meme_base:
        return S::bed;
    case Etape::monter:
    case Etape::retirer_n:
    case Etape::refus_court:
    case Etape::refus_degagement:
    case Etape::refus_long:
    case Etape::detecte:
    case Etape::vider_bague:
    case Etape::essai_vide:
        return S::pen;
    case Etape::porte_fermee:
    case Etape::decompte:
    case Etape::retenu:
    case Etape::trajet:
        return before != S::none ? before : trace ? S::drawing
            : v.stylo                             ? S::pen
                                                  : S::bed;
    case Etape::fin:
    case Etape::garder_porte_stylo:
        return S::done;
    case Etape::aucune:
    case Etape::monte:
    case Etape::refus_haut:
    case Etape::refus_atteinte:
    case Etape::porte_stylo:
    case Etape::arret_porte:
    case Etape::arret_choc:
    case Etape::arret_capteur:
    case Etape::arret_vis:
    case Etape::refus_impression:
    case Etape::retirer_vis:
        return S::none;
    default:
        return S::setting;
    }
}

/// La carte « Pression » : « 23 g », et « 23 / 40 g » quand il faut pousser jusque-là (test du capteur)
inline void pressure(const stylo::Vue &v, std::span<char> out) {
    const int g = std::abs(int(v.force)); // sans signe, comme les consignes (audit du 22/12, n° 123)
    if (v.etape == stylo::Etape::doigt && v.valeurs[0] && !v.valeurs[1]) {
        snprintf(out.data(), out.size(), "%d / %d g", g, int(v.valeurs[0]));
    } else {
        snprintf(out.data(), out.size(), "%d g", g);
    }
}

/// Le titre de l'en-tête, m rempli : « Stylo 2 sur 4 » dès qu'il y en a plusieurs, sinon « Mode stylo »
inline void head(const M &m, const stylo::Vue &v, std::span<char> out) {
    if (v.stylos > 1 && m.stage >= M::Stage::pen && m.stage <= M::Stage::drawing) {
        StringViewUtf8Parameters<8> params;
        ui::translate(N_("Pen %d of %d")).formatted(params, int(v.stylo), int(v.stylos)).copyToRAM(out.data(), out.size());
    } else {
        ui::translate(N_("Pen mode")).copyToRAM(out.data(), out.size());
    }
}

/// L'étape v dans le modèle : disposition, schéma, marqueur, bandeau, boutons (pas ses textes) ; trace : le fichier trace
inline void fill(M &m, const Contenu &c, const stylo::Vue &v, bool trace) {
    using style::Tone;
    m.stage = stage(v, m.stage, trace);
    m.layout = c.layout;
    m.pic = c.pic;
    m.tone = c.tone;
    m.phase = 0;
    const bool pastille = (v.etape == stylo::Etape::monter || v.etape == stylo::Etape::gravite) && v.couleur != stylo::sans_couleur;
    m.marker = c.attente ? M::Marker::spinner : c.tone != Tone::neutral ? M::Marker::tone
        : pastille                                                      ? M::Marker::pen
                                                                        : M::Marker::none;
    m.pen = Color::from_raw(v.couleur); // style: couleur du stylo, donnée par le fichier (M2021 C"RRGGBB")
    m.settings = v.etape == stylo::Etape::monter && !v.blanc;
    m.buttons = {};
    if (c.principal) {
        m.buttons[0] = { .label = ui::tr(c.principal), .look = c.look };
    }
    if (c.second && c.principal) {
        m.buttons[1] = { .label = ui::tr(c.second) };
    } else if (c.second) { // calage automatique : « À la main » à la place de l'action, qui l'arrête
        m.buttons[0] = { .label = ui::tr(c.second), .look = ui::Look::outline };
    }
    if (v.etape == stylo::Etape::refus_impression) { // « Je l'ai retiré » règle le refus, « Quitter » non : l'orange seulement, ni l'ordre ni la molette
        std::swap(m.buttons[0].look, m.buttons[1].look);
    }
    if (c.arret) {
        m.buttons[2] = { .label = ui::tr(N_("Stop print")), .look = ui::Look::danger };
    }
}

} // namespace od3d::stylo_page
