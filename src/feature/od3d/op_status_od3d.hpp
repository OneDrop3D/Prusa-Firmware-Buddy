/// @file
/// OneDrop3D (T113, plan du 10/12 « affichage ») : l'état des opérations sur le filament, en un seul endroit — l'action
/// en cours, son étape, et la dernière action qui a échoué. Partie pure, sans lecture de l'imprimante (testée dans
/// tests/unit/feature/od3d/op_status_test.cpp) ; la lecture de la machine Load_unload de Prusa et les commandes sont
/// dans gui/od3d/op_status_gui_od3d.hpp. C'est la source du bandeau d'état (T105, status_sheet_od3d.hpp).
#pragma once

#include <cstdint>

namespace od3d::op_status {

/// L'opération : la demande de nos écrans (atelier) si elle existe, sinon le mode de Prusa
enum class Action : uint8_t {
    none, ///< inconnue (début d'une commande du MMU, erreur du MMU sans opération connue) ou rien en cours
    load,
    unload,
    change, ///< M600, fin de bobine
    purge,
    test,
    reload, ///< filament coincé : retrait puis chargement
    preload,
    preload_all,
    eject,
    cut,
    tool_change, ///< changement d'outil du MMU pendant une impression (déduit : Prusa ne le publie pas)
};

enum class Need : uint8_t {
    none, ///< une étape : le bandeau suffit
    answer, ///< une question de Prusa : feuille courte
    fix, ///< une erreur qui demande un geste : plein écran
};

inline constexpr uint8_t no_slot = 0xff;

/// Ce que l'interface lit de l'imprimante, à chaque passage
struct Sample {
    bool active = false; ///< la machine Load_unload existe
    Action action = Action::none;
    uint8_t slot = no_slot;
    uint16_t phase = 0; ///< PhasesLoadUnload, tel quel
    uint8_t progress = 0;
    Need need = Need::none;
    bool can_stop = false; ///< « Stop » de Prusa dans cette phase
    bool cancelling = false; ///< annulation demandée : notre « Annuler » (T95) ou le « Stop » de Prusa
    bool stopped = false; ///< « Stop » répondu à une erreur (T105) : l'opération s'arrête là, son échec reste
    uint16_t error = 0; ///< code d'erreur de Prusa, 0 sans code

    constexpr bool operator==(const Sample &) const = default;
};

struct Failure {
    Action action = Action::none;
    uint8_t slot = no_slot;
    uint16_t step = 0; ///< dernière étape (phase) avant l'erreur
    uint16_t error = 0;
    uint32_t at_ms = 0;

    /// Quelque chose à montrer : l'action, ou au moins le code (erreur du MMU hors d'une opération connue)
    constexpr bool shown() const { return action != Action::none || error != 0; }

    constexpr bool operator==(const Failure &) const = default;
};

class Tracker {
public:
    /// Rend vrai si quelque chose à afficher a changé
    constexpr bool feed(Sample s, uint32_t now_ms) {
        const Sample was = cur;
        const Failure failed = fail;
        if (!s.active) {
            if (cur.active) {
                finish();
            }
            s = {};
        } else {
            if (!cur.active) { // une nouvelle opération
                errored = cancel_seen = stop_seen = false;
                step = 0;
            } else if (cur.action != Action::none && !(s.slot != no_slot && cur.slot == no_slot)) {
                // Règle 1 : gardées toute l'opération ; seule une action qui se précise (emplacement de la demande de
                // l'atelier, arrivée un passage plus tard) les remplace, jamais l'inverse
                s.action = cur.action;
                s.slot = cur.slot;
            }
            cancel_seen = cancel_seen || s.cancelling;
            stop_seen = stop_seen || s.stopped;
            if (s.need == Need::none) {
                step = s.phase;
            } else if (s.need == Need::fix && !(cur.active && cur.need == Need::fix && cur.phase == s.phase && cur.error == s.error)) {
                // Entrée dans une erreur (ou une autre erreur du MMU, même phase)
                fail = { .action = s.action, .slot = s.slot, .step = step, .error = s.error, .at_ms = now_ms };
                errored = true;
            }
        }
        cur = s;
        const bool changed = cur != was || fail != failed;
        if (changed) {
            ++count;
        }
        return changed;
    }

    /// active == false : rien en cours
    constexpr const Sample &now() const { return cur; }

    constexpr const Failure &failure() const { return fail; }

    /// L'utilisateur a refermé l'échec
    constexpr void dismiss() {
        if (fail.shown()) {
            fail = {};
            ++count;
        }
    }

    /// Change à chaque changement : un élément ne se repeint que là
    constexpr uint8_t serial() const { return count; }

private:
    /// Fin de l'opération cur (règle 4). Une annulation n'est pas un échec.
    constexpr void finish() {
        if (errored) {
            // Arrêtée depuis l'erreur (« Stop » répondu, même si Prusa range encore avant de finir) : l'échec reste ;
            // sinon annulée, ou repartie après l'erreur et finie sur une étape normale : réussie
            if (!stop_seen && (cancel_seen || cur.need != Need::fix)) {
                fail = {};
            }
        } else if (!cancel_seen && cur.action != Action::none && fail.action == cur.action && fail.slot == cur.slot) {
            fail = {}; // la même action, au même emplacement, a réussi
        }
    }

    Sample cur;
    Failure fail;
    uint16_t step = 0; ///< dernière étape de l'opération en cours
    bool errored = false; ///< l'opération en cours a connu une erreur (fail est la sienne)
    bool cancel_seen = false; ///< une annulation a été demandée pendant l'opération
    bool stop_seen = false; ///< « Stop » répondu à une erreur pendant l'opération
    uint8_t count = 0;
};

/// Notre « Annuler » (T95) vaut-il ici ? Une étape sans réponse de Prusa (sinon c'est son « Annuler »), d'une opération que
/// la tâche Marlin sait arrêter ; d'un déchargement, seulement sa chauffe (ensuite, il ramène le filament au repos)
constexpr bool own_cancel_allowed(Need need, bool prusa_answers, bool cancel_available, bool unloading, bool waiting_temp) {
    return need == Need::none && !prusa_answers && cancel_available && (!unloading || waiting_temp);
}

} // namespace od3d::op_status
