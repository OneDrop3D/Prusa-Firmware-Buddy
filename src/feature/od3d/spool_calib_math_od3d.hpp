/// @file
/// OneDrop3D (F6) : calibration de la bobine par la cellule de charge, partie pure (sans firmware), testée dans
/// tests/unit/feature/od3d avec des courbes synthétiques.
///
/// La mesure fait des paliers d'extrusion à débit constant ; chaque palier donne la force moyenne de la cellule
/// (relative à la tête au repos juste avant) et son écart type.
///
/// F6 — température minimale : à débit constant modéré, la température descend par paliers depuis celle de la
/// matière ; on garde la plus basse température essayée dont la force reste sous `max_ratio` × la force du premier
/// palier (température nominale).
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace od3d::calib {

/// Un palier mesuré
struct StepPoint {
    float x; ///< température [°C]
    float force_g; ///< force moyenne du palier, relative au repos [g] (signe selon le montage de la cellule)
    float noise_g; ///< écart type de la force sur le palier [g]
};

// ---- F6 : température minimale ----

struct MinTempThresholds {
    float max_ratio = 1.5f; ///< force acceptable jusqu'à max_ratio × la force à la température nominale
    float max_noise = 0.25f; ///< écart type relatif au-delà duquel le palier n'est pas acceptable
    float min_force_g = 3.f; ///< force à la température nominale en dessous : signal trop faible
    float min_ratio = 0.5f; ///< plus froid, la force monte : sous min_ratio × la référence, le filament ne pousse plus
};

enum class MinTempFit : uint8_t {
    found, ///< un palier dépasse le seuil : temperature est le palier précédent
    floor_reached, ///< tous acceptables jusqu'au plancher : temperature est le plancher (on pourrait descendre plus)
    not_reached, ///< série interrompue avant le plancher, sans dépassement
    too_few_points, ///< moins de 2 paliers
    weak_signal, ///< force trop faible à la température nominale, ou tombée en cours de série
};

struct MinTemp {
    MinTempFit fit = MinTempFit::too_few_points;
    float temperature = 0; ///< plus basse température essayée acceptable [°C]
    float reference_g = 0; ///< force à la température nominale (signe corrigé) [g]
    float sign = 1;
    uint8_t index = 0; ///< premier palier refusé (found), sinon nombre de paliers
};

/// Plus basse température acceptable des paliers (températures décroissantes, le premier à la température nominale) ;
/// floor : plancher de la série [°C]
MinTemp find_min_temperature(std::span<const StepPoint> points, float floor, const MinTempThresholds &th = {});

/// Températures de la série : start, start − step… jusqu'au plancher compris (ajouté s'il ne tombe pas sur un pas) ;
/// rend le nombre écrit (0 si start ≤ floor ou step ≤ 0)
size_t temperature_steps(int16_t start, int16_t floor, int16_t step, std::span<int16_t> out);

// ---- Mémoire (config_store « OD3D Spool Calib », par emplacement) ----

/// Ce qui est gardé par emplacement, effacé au changement de bobine. Taille fixe : pour changer la structure, créer un
/// nouvel élément (nouveau nom) sans réutiliser celui-ci.
struct Record {
    enum Flag : uint8_t {
        // 1 << 0 : débit maximal (F5), retiré le 19/12
        temperature_floor = 1 << 1, ///< plancher atteint sans dépassement : on pourrait descendre plus bas
    };

    uint16_t retired_flow_e1 = 0xFFFF; ///< débit maximal (F5), retiré le 19/12 : place gardée, plus lu
    int16_t retired_flow_temperature = 0; ///< idem
    int16_t min_temperature = 0; ///< température minimale [°C] ; 0 : pas mesurée
    uint8_t flags = 0;
    uint8_t key = 0; ///< M-02 : pa::make_key() des mesures (ancien octet de réserve) ; 0 : d'avant la clé

    bool has_min_temperature() const { return min_temperature > 0; }
    bool operator==(const Record &) const = default;
};
static_assert(sizeof(Record) == 8);

/// F6 : alerte avant l'impression, la température de buse du fichier (file_c ; 0 : inconnue) est sous la température
/// minimale mesurée de la bobine (r : valeurs de la même clé de validité). Plancher de la mesure atteint : la vraie
/// minimale est peut-être plus basse, pas d'alerte
inline bool below_min_temperature(int16_t file_c, const Record &r) {
    return file_c > 0 && r.has_min_temperature() && !(r.flags & Record::temperature_floor) && file_c < r.min_temperature;
}

} // namespace od3d::calib
