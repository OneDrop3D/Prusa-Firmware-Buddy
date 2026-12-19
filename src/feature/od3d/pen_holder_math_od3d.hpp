/// @file
/// OneDrop3D (19/12, « pour les calibrations, n'oubliez pas si le support du stylo est là : il ajoute de la masse ») : l'input
/// shaper mesuré sans le porte-stylo et celui mesuré avec, gardés chacun de leur côté et repris quand il est monté ou retiré.
/// L'imprimante ne peut pas le voir seule : la cellule de force dérive de plusieurs grammes pendant que la buse refroidit
/// (doc/od3d/STYLO.md, « Le poids du stylo »). Elle le sait par le mode stylo, ou par Réglages › Impression › « Porte-stylo
/// monté ». Partie pure (tests/unit/feature/od3d/pen_holder_test.cpp) ; l'échange est dans stylo_od3d.cpp.
#pragma once

#include "calib_registry_od3d.hpp"

#include <feature/input_shaper/input_shaper_config.hpp>

namespace od3d::pen_holder {

/// L'input shaper d'un montage de la tête. Enregistré (« OD3D Shaper Holder ») : pas de changement de disposition
struct Shaper {
    input_shaper::AxisConfig x {}, y {};
    calib_registry::Record calib {}; ///< sa calibration : faite, à faire
    bool known = false; ///< ce montage a déjà servi
    uint8_t _padding[3] {};

    bool operator==(const Shaper &) const = default;
};

/// Le montage change : ce qui sert maintenant. in_use : ce qui servait (à garder pour l'autre montage) ; other : ce qui était
/// gardé pour celui-ci. Jamais calibré avec ce montage : les valeurs d'avant restent, et la calibration est « à faire »
constexpr Shaper swapped(const Shaper &in_use, const Shaper &other) {
    Shaper next = other.known ? other : in_use;
    if (!other.known) {
        next.calib = {};
    }
    next.calib.reserved = in_use.calib.reserved; // d'autres calibrations y rangent leur état (calib_assistant::stored_record)
    return next;
}

} // namespace od3d::pen_holder
