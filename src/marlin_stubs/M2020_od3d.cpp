/// @file
/// OneDrop3D : mode stylo, codes M2020 à M2022 des fichiers de PrintForge (contrat : doc/od3d/STYLO.md ; déroulé :
/// feature/od3d/stylo_od3d.hpp). CORE One seulement : sur les autres firmwares, M2020 refuse le fichier et arrête
/// l'impression, M2021 et M2022 ne font rien.
#include "PrusaGcodeSuite.hpp"

#include "client_response.hpp"
#include <common/fsm_base_types.hpp>
#include <feature/gcode_exception/gcode_exception.hpp>
#include <gcode/gcode_parser.hpp>
#include <i18n.h>
#include <Marlin.h>
#include <marlin_server.hpp>
#include <option/has_od3d_stylo.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>

#if HAS_OD3D_STYLO()
    #include <config_store/store_instance.hpp>
    #include <feature/od3d/stylo_math_od3d.hpp>
    #include <feature/od3d/stylo_od3d.hpp>
    #include <option/has_emergency_stop.h>
    #include <str_utils.hpp>
    #include <string_view>
    #include <system_error>
#endif

namespace {

/// Message de refus (texte N_, traduit par l'écran), comme M0 avec un message, puis arrêt de l'impression
void refuser(const char *message) {
    {
        fsm::PhaseData data = {};
        memcpy(&data[0], &message, sizeof(uint32_t));
        marlin_server::FSM_Holder holder { PhasesQuickPause::QuickPaused, data };
        while (marlin_server::get_response_from_phase(PhasesQuickPause::QuickPaused) == Response::_none && !gcode_exceptions().is_unwinding()
            && !marlin_server::aborting_or_aborted()) {
            idle(true);
        }
    }
    marlin_server::print_abort();
}

} // namespace

/** \addtogroup G-Codes
 * @{
 */

/**
 *### M2020: OneDrop3D — entrée en mode stylo
 *
 * Contrôle le fichier, coupe toute chauffe, guide le retrait du stylo, l'origine, la mesure du plateau et la pose de
 * la base. Refus (R2 à R4) : message, puis arrêt de l'impression.
 *
 *#### Usage
 *
 *    M2020 V1 W<l> H<h> X<xmin> Y<ymin> I<xmax> J<ymax> P<n>
 *    M2020 S2   (interne : suite après l'origine et la mesure, jamais dans un fichier)
 *    M2020 S3   (interne : point suivant de la mesure du plateau, jamais dans un fichier)
 *    M2020 S4   (interne : impression 3D, « Retirez la vis du stylo. » avant le G-code de départ, jamais dans un fichier)
 *
 *#### Parameters
 *
 * - `V` - version du contrat (1)
 * - `W`, `H` - feuille [mm] : 148 × 210
 * - `X`, `Y`, `I`, `J` - boîte du dessin [mm de la feuille]
 * - `P` - nombre de stylos (1 à 8)
 */
void PrusaGcodeSuite::M2020() {
#if HAS_OD3D_STYLO()
    GCodeParser2 p;
    if (!p.parse_marlin_command()) {
        return;
    }
    if (p.option<uint8_t>('S') == 2) {
        od3d::stylo::m2020_suite();
        return;
    }
    if (p.option<uint8_t>('S') == 3) {
        od3d::stylo::m2020_point();
        return;
    }
    if (p.option<uint8_t>('S') == 4) {
        od3d::stylo::m2020_vis(); // R-b : impression 3D, la vis du stylo demandée avant le G-code de départ
        return;
    }
    if (!od3d::stylo::fichier()) {
        // Sans M862.6 P"OD3D Stylo", le départ n'a pas été fait pour un stylo (chauffe du MMU, sécurité collision)
        refuser(N_("Pen file not recognised.")); // R3
        return;
    }
#if HAS_EMERGENCY_STOP()
    if (config_store().emergency_stop_enable.get()) {
        // Porte ouverte, l'arrêt d'urgence de Prusa bloquerait tout mouvement (R11)
        refuser(N_("Door emergency stop is on: pen mode needs the door open. Turn it off in the settings."));
        return;
    }
#endif
    const auto v = [&](char key) {
        return p.option<float>(key).value_or(std::numeric_limits<float>::quiet_NaN());
    };
    const od3d::stylo_math::Brut brut { v('V'), v('W'), v('H'), v('X'), v('Y'), v('I'), v('J'), v('P') };
    od3d::stylo_math::Entree entree {};
    switch (od3d::stylo_math::lire(brut, entree)) {
    case od3d::stylo_math::Lecture::ok:
        od3d::stylo::m2020(entree);
        return;
    case od3d::stylo_math::Lecture::version:
        refuser(N_("File too recent. Update the firmware.")); // R2
        return;
    case od3d::stylo_math::Lecture::non_reconnu:
        refuser(N_("Pen file not recognised.")); // R3
        return;
    case od3d::stylo_math::Lecture::hors_feuille:
        refuser(N_("The drawing goes off the sheet.")); // R4
        return;
    }
#else
    refuser(N_("Pen mode: CORE One only.")); // R1
#endif
}

/**
 *### M2021: OneDrop3D — stylo i sur n
 *
 * Lève, va à la position d'échange, fait changer le stylo, refait le calage Z (X/Y au choix), puis laisse la pointe
 * 14 mm au-dessus du coin (xmin ; ymin) de la boîte.
 *
 *#### Usage
 *
 *    M2021 S<i> P<n> N"<nom>" C"<RRGGBB>" [Q<g>] [X<x> Y<y>]
 *
 * - `Q` - pression visée au calage Z par le capteur [g], 20 à 200 ; absent : le réglage de l'écran (80 g par défaut)
 * - `X`, `Y` - point de calage de la hauteur sur la feuille [mm de la feuille] : le premier point du premier trait de ce
 *   stylo (T176) ; absent, ou hors de la boîte du dessin : calage dans la poche
 */
void PrusaGcodeSuite::M2021() {
#if HAS_OD3D_STYLO()
    GCodeParser2 p;
    if (!p.parse_marlin_command()) {
        return;
    }
    std::array<char, 64> buffer {};
    std::string_view nom;
    std::array<char, od3d::stylo_math::nom_max + 1> texte {};
    if (p.store_option_if_present('N', nom, buffer)) {
        memcpy(texte.data(), nom.data(), od3d::stylo_math::couper_utf8(nom.data(), nom.size())); // 23 octets au plus
    }
    // C"RRGGBB" : la pastille de l'écran seulement ; mal écrite, pas de pastille
    uint32_t couleur = od3d::stylo::sans_couleur;
    std::string_view c;
    std::array<char, 8> buffer_c {};
    if (p.store_option_if_present('C', c, buffer_c) && c.size() == 6) {
        uint32_t rgb = 0;
        if (const auto r = from_chars_light(c.data(), c.data() + c.size(), rgb, 16); r.ec == std::errc {} && r.ptr == c.data() + c.size()) {
            couleur = rgb;
        }
    }
    // X Y (T176) : point de calage de la hauteur sur la feuille ; absent ou faux : la poche (stylo_math::lieu_calage_z)
    constexpr float absent = std::numeric_limits<float>::quiet_NaN();
    od3d::stylo::m2021(p.option<uint8_t>('S').value_or(1), p.option<uint8_t>('P').value_or(1), texte.data(), couleur, p.option<int32_t>('Q').value_or(-1),
        p.option<float>('X').value_or(absent), p.option<float>('Y').value_or(absent));
#endif
}

/**
 *### M2022: OneDrop3D — fin du tracé
 *
 * Levée, position d'échange, « Retirez le stylo », tout est remis comme avant.
 *
 *#### Usage
 *
 *    M2022 [H1]
 *
 * - `H` - 1 : ce travail a poussé les limites (essais de vitesse et d'accélération de PrintForge) : la feuille suivante
 *   refait l'origine X/Y, même base gardée (T187f). Un firmware sans T187f ne lit pas H
 */
void PrusaGcodeSuite::M2022() {
#if HAS_OD3D_STYLO()
    GCodeParser2 p;
    const bool limites = p.parse_marlin_command() && p.option<uint8_t>('H').value_or(0) != 0; // mal écrit : fin comme avant
    od3d::stylo::m2022(limites);
#endif
}

/** @}*/
