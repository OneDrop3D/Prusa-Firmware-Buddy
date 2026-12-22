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
    bool cancelling = false; ///< annulation en cours : notre « Annuler » (T95), ou « Stop » parti et pas perdu (UI-01)
    bool refused = false; ///< « Annuler » touché dans une phase qui ne s'annule pas : le bandeau le dit (UI-01)
    bool ending_purge = false; ///< « Arrêter » touché pendant la purge : elle finit, ce n'est pas une annulation (UI-02)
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

    /// Le « Stop » parti a été perdu (UI-01, CancelPress::step) : l'opération ne compte plus comme annulée, son échec reste
    constexpr void cancel_lost() { cancel_seen = false; }

private:
    /// « Précharger » et « Précharger tout » : le même geste, le même texte au bandeau (audit du 22/12, n° 83)
    static constexpr Action deed(Action a) { return a == Action::preload_all ? Action::preload : a; }

    /// Fin de l'opération cur (règle 4). Une annulation n'est pas un échec.
    constexpr void finish() {
        if (errored) {
            // Arrêtée depuis l'erreur (« Stop » répondu, même si Prusa range encore avant de finir) : l'échec reste ;
            // sinon annulée, ou repartie après l'erreur et finie sur une étape normale : réussie
            if (!stop_seen && (cancel_seen || cur.need != Need::fix)) {
                fail = {};
            }
        } else if (!cancel_seen && cur.action != Action::none && deed(fail.action) == deed(cur.action) && fail.slot == cur.slot) {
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

/// Ce que fait « Annuler » du bandeau dans une phase (UI-01, UI-02)
enum class CancelBy : uint8_t {
    none, ///< rien ne s'annule ici (étape sans arrêt, question, erreur) : pas de bouton
    stop, ///< « Stop » de Prusa : l'opération s'arrête
    purge, ///< « Stop » pendant la purge (F43) : la purge seule s'arrête, le filament reste chargé (« Arrêter la purge »)
    own, ///< notre annulation (T95), tenue par la tâche Marlin à ses étapes sûres
};

constexpr CancelBy cancel_by(Need need, bool can_stop, bool purging, bool own_allowed) {
    if (need != Need::none) {
        return CancelBy::none; // une question ou une erreur : leurs propres réponses
    }
    return can_stop ? (purging ? CancelBy::purge : CancelBy::stop) : own_allowed ? CancelBy::own : CancelBy::none;
}

/// L'appui sur « Annuler » et ce qu'il devient (UI-01). Marlin ignore un « Stop » répondu pour une autre phase que la
/// sienne : l'appui part pour la phase lue à l'instant (pas celle du bandeau, vieille de 50 ms au plus) ; un appui qui ne
/// peut rien annuler le dit ; « Annulation... » ne reste écrit que tant que c'est vrai. Ne renvoie jamais rien seul.
class CancelPress {
public:
    static constexpr uint32_t lost_ms = 2000; ///< la phase a changé et l'opération continue : le « Stop » est perdu
    static constexpr uint32_t note_ms = 3000; ///< durée de « Impossible d'annuler »

    enum class Send : uint8_t {
        nothing, ///< rien à annuler : refusé, le bandeau le dit
        stop, ///< répondre « Stop » à la phase lue (annulation, ou fin de la purge)
        own, ///< notre annulation (load_cancel::State::request)
    };

    /// L'appui ; by : ce que permet la phase lue à l'instant
    constexpr Send press(CancelBy by, uint16_t phase, uint32_t now_ms) {
        switch (by) {
        case CancelBy::stop:
            sent(phase);
            return Send::stop;
        case CancelBy::purge:
            purge_phase = phase;
            purge_pending = true;
            return Send::stop;
        case CancelBy::own:
            return Send::own;
        case CancelBy::none:
            break;
        }
        refuse(now_ms);
        return Send::nothing;
    }

    /// « Stop » répondu pour phase (par press, ou par une feuille de question)
    constexpr void sent(uint16_t phase) {
        stop_phase = phase;
        stop_pending = true;
        left = false;
    }

    /// Notre annulation refusée (la tâche Marlin n'a plus rien à annuler) : comme une phase qui ne s'annule pas
    constexpr void refuse(uint32_t now_ms) {
        refused_at = now_ms;
        refusing = true;
    }

    /// À chaque lecture de la machine (active == false : l'opération est finie). Rend vrai quand le « Stop » parti est
    /// déclaré perdu : la phase a changé, l'opération dure encore lost_ms plus tard (un « Stop » tenu la finit avant)
    constexpr bool step(bool active, uint16_t phase, uint32_t now_ms) {
        if (!active) {
            *this = {};
            return false;
        }
        if (refusing && now_ms - refused_at >= note_ms) {
            refusing = false;
        }
        purge_pending = purge_pending && phase == purge_phase; // la purge est finie (arrêtée ou non) : rien de plus à dire
        if (!stop_pending || phase == stop_phase) {
            return false;
        }
        if (!left) {
            left = true;
            left_since = now_ms;
            return false;
        }
        if (now_ms - left_since < lost_ms) {
            return false;
        }
        stop_pending = false;
        return true;
    }

    /// « Stop » parti, pas encore déclaré perdu : « Annulation... »
    constexpr bool cancelling() const { return stop_pending; }

    /// « Impossible d'annuler » à l'écran
    constexpr bool refused() const { return refusing; }

    /// « Arrêter » touché pendant la purge, qui n'est pas encore finie : « Fin de la purge... »
    constexpr bool ending_purge() const { return purge_pending; }

private:
    uint32_t refused_at = 0;
    uint32_t left_since = 0;
    uint16_t stop_phase = 0;
    uint16_t purge_phase = 0;
    bool stop_pending = false;
    bool purge_pending = false;
    bool left = false;
    bool refusing = false;
};

} // namespace od3d::op_status
