/// @file
/// OneDrop3D (17/12) : la bobine d'un outil changée après le départ, tant que rien n'est chargé (Paramètres › « Bobines »).
///
/// Le premier T du fichier lit l'association et charge : après lui, un autre T du même outil changerait de bobine sans
/// façonner la pointe. La fenêtre va donc du départ au premier T. L'interface ne fait que déposer une demande ; la tâche
/// de Marlin l'applique ou la refuse (step(), dans marlin_server::cycle()). Entre la lecture de l'association par T() et
/// la fin de la fenêtre (filament_memory::take_print_start_tool_change), cycle() ne passe pas : une demande arrive avant
/// les deux, et le T charge la nouvelle bobine, ou après les deux, et elle est refusée.
#pragma once

#include "spool_assign_math_od3d.hpp"

namespace od3d::spool_remap {

/// Pourquoi une demande ne passe pas
enum class Refusal : uint8_t {
    none, ///< elle passe
    too_late, ///< la bobine est chargée, ou se charge
    measuring, ///< la mesure automatique du PA a pris la bobine avant le fichier
    busy, ///< pause, arrêt, reprise, commande du MMU, MMU qui ne répond plus
    other_material,
};

/// Ce que la tâche de Marlin voit
struct View {
    bool printing = false; ///< une impression est en cours, même en pause
    bool first_tool_pending = false; ///< parti du début du fichier, le premier T n'est pas passé
    bool mmu_active = false; ///< le MMU répond
    bool pa_measuring = false; ///< la mesure automatique du PA a commencé : elle charge la bobine avant le fichier
};

/// Du départ au premier T. Une fois fermée, la fenêtre l'est jusqu'au départ suivant (open)
class Window {
public:
    constexpr void open(bool possible) { closed_by = possible ? Refusal::none : Refusal::too_late; }

    /// La première raison reste
    constexpr void close(Refusal why) {
        if (closed_by == Refusal::none) {
            closed_by = why;
        }
    }

    constexpr void step(const View &v) {
        if (!v.printing || !v.mmu_active) {
            close(Refusal::busy);
        } else if (v.pa_measuring) {
            close(Refusal::measuring);
        } else if (!v.first_tool_pending) {
            close(Refusal::too_late);
        }
    }

    /// Refusal::none : ouverte
    constexpr Refusal state() const { return closed_by; }

private:
    Refusal closed_by = Refusal::too_late;
};

/// L'outil tool sur l'emplacement slot : un échange complet, l'outil qui y était prend l'emplacement laissé. Aucun outil
/// ne perd le sien (« Tool is not mapped » : écran rouge)
constexpr spool_assign::Order exchanged(spool_assign::Order order, uint8_t tool, uint8_t slot) {
    const uint8_t from = order[tool];
    for (uint8_t &s : order) {
        if (s == slot) {
            s = from;
        }
    }
    order[tool] = slot;
    return order;
}

// ---- Interface (toute tâche) ----

/// La fenêtre n'est pas fermée pour cette impression : « Bobines » a sa ligne, même pendant une pause
bool is_possible();

/// Une demande serait acceptée maintenant (dernier passage de Marlin)
bool is_open();

/// Dépose une demande, appliquée au prochain passage de Marlin ; une nouvelle remplace celle qui attend
void request(uint8_t tool, uint8_t slot);

/// Refus décidé par l'écran lui-même, dit comme ceux de Marlin
void refuse(Refusal why);

/// Pourquoi la dernière demande n'est pas passée (rendu une fois) ; Refusal::none : rien à dire
Refusal take_refusal();

// ---- Fil de Marlin ----

/// Départ d'une impression ; from_file_start : un fichier, depuis son début. Fichier stylo, ou mono-outil (il n'a pas
/// de T : la bobine de la buse sert telle quelle) : la fenêtre ne s'ouvre pas
void on_print_start(bool from_file_start);

/// Fin de bobine avant le premier T : le relais de Prusa tient le verrou des relais et change l'association lui-même
void close();

/// À chaque tour de cycle()
void step();

} // namespace od3d::spool_remap
