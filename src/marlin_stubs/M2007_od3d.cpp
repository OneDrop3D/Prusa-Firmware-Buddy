/// @file
/// OneDrop3D (T188) : M2007, test de frottement du MMU (feature/od3d/mmu_rub_od3d.hpp).
#include "PrusaGcodeSuite.hpp"

#include <option/has_mmu2.h>
#if HAS_MMU2()

    #include <algorithm>
    #include <feature/od3d/mmu_rub_od3d.hpp>
    #include <gcode/parser.h>
    #include <core/serial.h>

/** \addtogroup G-Codes
 * @{
 */

/**
 *### M2007: OneDrop3D — test de frottement du MMU
 *
 * Internal GCode (Atelier › Réglages du MMU › Test de frottement).
 *
 *#### Usage
 *
 *    M2007 [P<0-4> [N<5-100>]]
 *
 *#### Parameters
 *
 * - `P` - avec la bobine préchargée de cet emplacement : N fois le test de chargement de Prusa (M1704, buse froide
 *         permise : jusqu'aux engrenages de l'extrudeur, puis retour au MMU), à la vitesse de poulie en service. Par
 *         cycle : erreur, réessais cachés, temps de trois phases du MMU, « J'entends frotter » de l'écran. Arrêt à la
 *         première erreur ou si le filament n'est pas revenu au MMU. Refusé pendant une impression, MMU pas prêt,
 *         capteur de l'extrudeur absent ou en panne, filament dans l'extrudeur ou dans le sélecteur. S'arrête depuis
 *         l'écran entre deux cycles.
 * - `N` - nombre de cycles, 5 à 100 (25 d'office)
 * - sans paramètre : le dernier résultat
 */
void PrusaGcodeSuite::M2007() {
    namespace mr = od3d::mmu_rub;
    if (parser.seenval('P')) {
        mr::measure(parser.byteval('P'), uint8_t(std::clamp<int>(parser.intval('N', mr::default_cycles), mr::min_cycles, mr::max_cycles)));
    }
    const mr::Measurement &m = mr::last();
    const mr::Report &r = m.report;
    SERIAL_ECHOLNPAIR("M2007 result:", uint8_t(m.result), " verdict:", uint8_t(r.verdict), " slot:", m.slot, " cycles:", m.done, "/", m.cycles, " errors:", m.errors, " retries:", m.retries, " measured:", r.measured);
    // Temps des cycles gardés : phases 0 entrée dans le sélecteur (P5), 1 arrivée à l'extrudeur (P28), 2 retour (P3),
    // puis 3 le cycle entier
    for (uint8_t p = 0; p < mr::columns; ++p) {
        const mr::PhaseStats &s = r.stats[p];
        SERIAL_ECHOLNPAIR("M2007 phase:", p, " ms min:", s.min, " median:", s.median, " max:", s.max, " irregular:", s.irregular);
    }
    // « J'entends frotter » : cycle/phase (phases : 0 sélecteur, 1 arrivée à l'extrudeur, 2 retour, 3 tube, 4 autre)
    SERIAL_ECHOPGM("M2007 marks:");
    for (uint8_t i = 0; i < m.marked; ++i) {
        SERIAL_ECHOPAIR(" ", m.marks[i].cycle, "/", uint8_t(m.marks[i].phase));
    }
    SERIAL_EOL();
}

/** @}*/

#endif // HAS_MMU2()
