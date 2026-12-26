#pragma once

#include <algorithm>
#include <cstdint>

#include <option/has_nextruder.h>

/// Compensation of the nozzle thermal expansion between bed leveling and printing.
///
/// The nozzle stack grows with temperature, moving the tip closer to the bed. The bed is
/// levelled well below printing temperature, so at printing temperature the tip sits lower
/// than the mesh says and the first layer comes out squished.
///
/// What matters is the elongation *difference* between probing and printing, never either
/// absolute length. The same quantity therefore serves both halves of the correction: it is
/// subtracted from each probe result as it is taken, and added to g-code Z in the
/// logical->native transform. The reference the two share cancels out, so what reaches the
/// carriage is e(printing) - e(that mesh point's own tap), whatever temperature either
/// happened at.
///
/// A mesh point therefore carries the temperature it was probed at implicitly, and each point
/// carries its own - a temperature drift across a long probing sequence corrects itself.
///
/// The correction is derived from the nozzle *target*, not from a measurement, so it only
/// changes when something commands a new target - between those points it is bit-identical
/// and cannot move Z.
///
/// The g-code half is never scaled by the leveling fade height, but the probe half rides inside
/// the mesh and does fade with it, so above the fade height the two stop cancelling and a uniform
/// residue of up to ~17 um remains, depending on how far that mesh was probed from the reference.
///
/// Known gap: toolchanger crash recovery zeroes the hotend targets before converting the stored
/// return position back to native, and restores them only afterwards, so the recovery return
/// lands uncompensated and the rest of that layer prints at the pre-feature height. Fixing it
/// means carrying the applied offset alongside the return position rather than re-deriving it
/// from a live target.
namespace buddy::nozzle_thermal_compensation {

#if HAS_NEXTRUDER()

/// Length of the nozzle stack that thermally elongates, at room temperature [mm]. Which end of
/// the working range it is specified at shifts the result by the expansion of that length itself,
/// well under a micron, so it is not worth modelling.
///
/// Here rather than in the per-printer configs because the figure is the same for every
/// HAS_NEXTRUDER() printer, and duplicating it per printer would invite them to drift.
constexpr float nozzle_expanding_length_mm = 21.0f;

/// Linear thermal expansion coefficient of the nozzle material (brass) [1/K].
constexpr float nozzle_thermal_expansion_coef = 1.95e-5f;

#else
    #error "nozzle geometry unknown for this hotend"
#endif

/// The temperature probe results are normalized to, and that g-code Z is corrected against
/// [degC].
///
/// Only an origin - it cancels out of the applied correction - so the value is chosen purely to
/// keep what gets baked into the mesh small, which bounds the above-fade-height residue. Probing
/// happens well below printing temperature and lands roughly between 140 and 210 degC across the
/// filament presets, so the middle of that range is about as close as one constant can get.
constexpr float reference_temperature_c = 170.0f;

/// Prusa's model as a slope [mm/degC]: 0.41 um/degC.
constexpr float prusa_slope_mm_per_c = nozzle_expanding_length_mm * nozzle_thermal_expansion_coef;

/// Elongation of the nozzle stack at the given temperature, measured from 0 degC [mm].
///
/// Sub-zero inputs clamp to zero - a nozzle does not get shorter than its own cold length.
///
/// OneDrop3D (M2003) : slope_mm_per_c est la pente de la buse en place (slope_mm_per_c()), mesurée ou celle de Prusa.
[[nodiscard]] constexpr float elongation_vs_0c_mm(float temperature_c, float slope_mm_per_c = prusa_slope_mm_per_c) {
    return slope_mm_per_c * std::max(temperature_c, 0.0f);
}

/// How much longer the nozzle is at `temperature_c` than at reference_temperature_c [mm].
///
/// Negative below the reference, which is correct in both directions: a colder nozzle is
/// genuinely shorter, so its tip needs the carriage lower to reach the same height.
[[nodiscard]] constexpr float elongation_vs_reference_mm(float temperature_c, float slope_mm_per_c = prusa_slope_mm_per_c) {
    return elongation_vs_0c_mm(temperature_c, slope_mm_per_c) - elongation_vs_0c_mm(reference_temperature_c, slope_mm_per_c);
}

// ---- OneDrop3D (M2003) : pente mesurée par buse (« OD3D Nozzle Expansion ») ----

/// Buses distinguées, comme réglées dans Matériel › Tête : haut débit, trempée, marque (Prusa ou E3D). Le type de hotend n'en fait pas partie : il dit
/// surtout s'il y a la chaussette en silicone, qui ne change pas la dilatation de la buse (et changer ce réglage ne doit
/// pas perdre la mesure). Les 4 premières cases sont celles des buses Prusa, comme avant la marque
inline constexpr uint8_t nozzle_keys = 8;
constexpr uint8_t nozzle_key(bool high_flow, bool hardened, bool e3d) {
    return uint8_t((high_flow ? 1u : 0u) | (hardened ? 2u : 0u) | (e3d ? 4u : 0u));
}

/// Pente gardée [nm/degC] → [mm/degC] ; 0 (jamais mesurée) : le modèle de Prusa
constexpr float slope_from_nm(uint16_t nm_per_c) {
    return nm_per_c ? float(nm_per_c) * 1e-6f : prusa_slope_mm_per_c;
}

/// [mm/degC] → [nm/degC] gardés ; 0 si la pente n'est pas un nombre positif représentable
constexpr uint16_t slope_to_nm(float slope_mm_per_c) {
    const float nm = slope_mm_per_c * 1e6f;
    return nm >= 0.5f && nm < 65535.f ? uint16_t(nm + 0.5f) : 0;
}

/// Buse réglée pour l'outil 0 (shortcut : une seule buse, la CORE One ; un cache par outil s'il en fallait plusieurs)
[[nodiscard]] uint8_t current_nozzle_key();

/// Pente gardée pour cette buse [nm/degC], 0 : jamais mesurée
[[nodiscard]] uint16_t measured_nm_per_c(uint8_t key);

/// Garde la pente de cette buse (0 : retour au modèle de Prusa) ; prise en compte aussitôt. Fil de Marlin, hors impression.
void set_measured_nm_per_c(uint8_t key, uint16_t nm_per_c);

/// Pente de la buse en place [mm/degC] : mesurée, sinon celle de Prusa. Lue une fois puis gardée (chemin du G-code) ;
/// reload() la fait relire. Tout fil.
[[nodiscard]] float slope_mm_per_c();

/// La pente sera relue au prochain usage. Appelée à chaque palpage : le maillage et le G-code qui le suit utilisent
/// la pente de la buse réglée à ce moment, même si elle a changé dans les réglages depuis.
void reload();

/// elongation_vs_reference_mm() of the active tool's target temperature. Zero when no tool is
/// selected.
///
/// Tracks the target through sequences that temporarily overwrite it - filament change, nozzle
/// cleaning, spool join and auto retract all set a different target and restore it - so the term
/// shifts for their duration and returns with it.
///
/// Marlin server thread only.
[[nodiscard]] float current_elongation_vs_reference_mm();

/// OneDrop3D (M2030) : ce que probe_at_point() retire de chaque palpage. Comme current_elongation_vs_reference_mm(), sauf
/// tant qu'un ProbeAtMeasuredTemperature vit : d'après la température mesurée de la buse, pas sa consigne (points palpés
/// pendant qu'elle chauffe : jusqu'à 0,023 mm d'écart entre 170 et 225 °C). Le Z du G-code suit toujours la consigne.
[[nodiscard]] float probe_elongation_vs_reference_mm();

/// Fil de Marlin, un seul à la fois
class ProbeAtMeasuredTemperature {
public:
    ProbeAtMeasuredTemperature();
    ~ProbeAtMeasuredTemperature();
    ProbeAtMeasuredTemperature(const ProbeAtMeasuredTemperature &) = delete;
};

/// OneDrop3D (F2) : réglage « Dilatation de la buse » (config_store, activé par défaut). Désactivée, la
/// compensation vaut 0 pour le palpage comme pour le G-code, qui restent donc cohérents entre eux.
[[nodiscard]] bool is_enabled();
void set_enabled(bool enabled);

} // namespace buddy::nozzle_thermal_compensation
