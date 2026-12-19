/// @file
/// OneDrop3D (17/12, « les paramètres des filaments, quand on modifie les profils de Prusa, passent devant ; une case à
/// cocher pour chaque paramètre ») : quelles consignes du fichier un préréglage prioritaire remplace, et par quoi.
/// Partie pure, sans dépendance (tests/unit/feature/od3d/preset_priority_test.cpp, vrais extraits de PrusaSlicer) ; la
/// lecture du fichier, des bobines et des réglages est dans preset_priority_od3d.cpp.
///
/// Buse et plateau : seule une consigne égale à la température d'impression d'une matière du fichier (métadonnées du
/// trancheur) est remplacée ; l'écart de la première couche est gardé. Le reste passe tel quel : S0, palpage, veille d'un
/// outil, pointe et purge du MMU (sauf si leur température est aussi celle d'impression d'une autre matière du fichier),
/// tour de température (TowerGuard, ses limites). Chambre : la cible du fichier est remplacée, pas son minimum à
/// attendre (M191).
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace od3d::preset_priority {

/// Paramètres qui peuvent passer devant le fichier, dans l'ordre des mots enregistrés : ne pas renuméroter
enum Param : uint8_t {
    nozzle,
    bed,
    chamber,
    param_count,
};

/// Réglage (od3d_store « OD3D Preset Priority ») : un mot par paramètre, bit n = préréglage PresetFilamentType n
using Masks = std::array<uint32_t, param_count>;

constexpr bool wins(const Masks &m, Param p, uint8_t preset) {
    return preset < 32 && (m[p] >> preset & 1);
}
constexpr Masks with(Masks m, Param p, uint8_t preset, bool on) {
    if (preset < 32) {
        m[p] = (m[p] & ~(uint32_t(1) << preset)) | (uint32_t(on) << preset);
    }
    return m;
}

// ---- Le fichier ----

/// Températures d'un outil dans les métadonnées du trancheur [°C] ; 0 : absente. Un .bgcode n'a pas celles de la première
/// couche (bloc « printer metadata » de PrusaSlicer)
struct FileTemps {
    int16_t nozzle = 0, first_nozzle = 0, bed = 0, first_bed = 0;
};

/// Le champ que remplit une ligne « nom = valeur » ; nullptr : une autre ligne
constexpr int16_t FileTemps::*temp_field(std::string_view name) {
    return name == "temperature"                ? &FileTemps::nozzle
        : name == "first_layer_temperature"     ? &FileTemps::first_nozzle
        : name == "bed_temperature"             ? &FileTemps::bed
        : name == "first_layer_bed_temperature" ? &FileTemps::first_bed
                                                : nullptr;
}

/// Première couche d'un outil : celle des métadonnées ; absente, celle du G-code de départ (start, 0 : inconnue) pour
/// l'outil de départ et ceux de même température (start_other) ; sinon 0, inconnue
constexpr int16_t first_layer(int16_t first, int16_t other, int16_t start, int16_t start_other) {
    return first > 0 ? first : other == start_other ? start
                                                    : 0;
}

// ---- Buse et plateau ----

/// Un outil employé : ce que le fichier demande, et la valeur du préréglage si elle est prioritaire (0 : non)
struct Demand {
    int16_t other = 0; ///< hors première couche ; 0 : absente des métadonnées
    int16_t first = 0; ///< première couche ; 0 : inconnue
    int16_t preset = 0;
    uint8_t tool = 0; ///< outil du fichier (hand_temps_math_od3d.hpp)
};

/// Plus d'écart entre la première couche et les autres : métadonnées incohérentes, le fichier est gardé
inline constexpr int16_t max_first_layer_gap = 30;

/// La consigne à poser à la place de requested ; rien : celle du fichier. Plusieurs matières demandent la même température
/// sans accord sur la nouvelle : le fichier
constexpr std::optional<int16_t> target(int16_t requested, std::span<const Demand> used) {
    if (requested <= 0) {
        return std::nullopt;
    }
    std::optional<int16_t> out;
    for (const Demand &d : used) {
        if (d.other <= 0 || (requested != d.other && requested != d.first)) {
            continue; // pas la température d'impression de cette matière
        }
        const int16_t gap = requested - d.other; // l'écart de la première couche, 0 ensuite
        if (d.preset <= 0 || gap > max_first_layer_gap || gap < -max_first_layer_gap) {
            return std::nullopt;
        }
        const int16_t v = std::max<int16_t>(d.preset + gap, 1);
        if (out && *out != v) {
            return std::nullopt;
        }
        out = v;
    }
    return out;
}

/// « Avant l'impression » : ce que deviendra la température d'impression requested, seulement si c'est sûr. Une première
/// couche inconnue (.bgcode) pourrait être cette température, et laisser le fichier décider : rien
constexpr std::optional<int16_t> sure_target(int16_t requested, std::span<const Demand> used) {
    for (const Demand &d : used) {
        if (d.first <= 0 && d.other != requested) {
            return std::nullopt;
        }
    }
    return target(requested, used);
}

/// Fichier d'une seule matière : une tour de température change la buse en cours de pièce. Une fois la pièce commencée, un
/// trancheur ne change la buse qu'une fois, de la première couche aux suivantes ; toute autre consigne vient de
/// l'utilisateur (G-code ajouté à une hauteur), même égale à la température d'impression : le fichier garde la main jusqu'à
/// la fin. Plusieurs objets : imprimés l'un après l'autre, chacun refait sa première couche ; seule une température inconnue
/// du fichier est alors à l'utilisateur. Plusieurs matières : PrusaSlicer remet lui-même la température à chaque changement,
/// rien à guetter
struct TowerGuard {
    bool switched = false; ///< le passage aux couches suivantes a eu lieu
    bool custom = false; ///< consigne de l'utilisateur vue

    /// Vrai : la consigne requested peut être remplacée ; printing : la pièce a commencé ; alone : un seul objet
    constexpr bool allows(int16_t requested, const Demand &d, bool printing, bool alone) {
        if (printing && requested > 0 && !custom) {
            const bool known = requested == d.first || requested == d.other;
            custom = alone ? switched || d.first <= 0 || d.first == d.other || requested != d.other : !known;
            switched = true;
        }
        return !custom;
    }
};

// ---- Chambre ----

/// Un outil employé : la cible du préréglage si elle est prioritaire, et le maximum de sa matière (0 : aucun)
struct ChamberDemand {
    int16_t preset = 0;
    int16_t max = 0;
};

/// Cible de la chambre ; 0 : celle du fichier. Plusieurs matières : la plus basse des cibles prioritaires (trop chaude,
/// une matière ramollit dans l'extrudeur ; trop froide, rien ne casse), jamais au-dessus du maximum d'aucune
constexpr int16_t chamber_target(std::span<const ChamberDemand> used) {
    const auto lowest = [&](int16_t ChamberDemand::*field) {
        int16_t v = 0;
        for (const ChamberDemand &d : used) {
            v = d.*field > 0 && (v == 0 || d.*field < v) ? d.*field : v;
        }
        return v;
    };
    const int16_t preset = lowest(&ChamberDemand::preset), max = lowest(&ChamberDemand::max);
    return max > 0 ? std::min(preset, max) : preset;
}

/// Chaque matière a sa cible prioritaire
constexpr bool all_have_target(std::span<const ChamberDemand> used) {
    return !used.empty() && std::ranges::all_of(used, [](const ChamberDemand &d) { return d.preset > 0; });
}

/// Ce que devient un M141 ou M191 du fichier
struct ChamberOrder {
    int16_t target; ///< consigne posée ; 0 : aucune
    int16_t wait; ///< température attendue (M191)
};

/// file : S, R ou C du fichier ; target : la cible à la place (préréglage, ou choisie à la main pendant l'impression ; 0 :
/// coupée à la main) ; heat, cool : M191 attend que ça chauffe, que ça refroidisse ; current : mesure ; bed_on : le plateau
/// a une consigne. Rien : la commande du fichier telle quelle (M141 S0 de la fin, plateau coupé). L'attente n'est jamais
/// plus longue que celle du fichier, ni sans fin : pas au-dessus de la cible en chauffant, pas au-dessous en refroidissant
constexpr std::optional<ChamberOrder> chamber_order(int16_t file, int16_t target, bool heat, bool cool, float current, bool bed_on) {
    if (file <= 0) {
        return bed_on ? std::optional(ChamberOrder { target, target }) : std::nullopt; // S0 au départ : pas de cible dans le fichier
    }
    const bool warming = heat && (!cool || current < float(file));
    return ChamberOrder { target, warming ? std::min(file, target) : std::max(file, target) };
}

} // namespace od3d::preset_priority
