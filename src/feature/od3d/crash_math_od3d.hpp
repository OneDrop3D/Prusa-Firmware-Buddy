/// @file
/// OneDrop3D : plantages et écrans d'erreur, la logique pure (testée dans tests/unit/feature/od3d). doc/od3d/ERREURS.md
#pragma once

#include <crash_dump/dump.hpp>

#include <cstddef>
#include <span>

namespace od3d::crash {

/// Le message en flash n'a pas encore servi. Un message déjà affiché ne dit plus rien du démarrage en cours : ni l'erreur
/// à montrer, ni une réinitialisation d'usine à faire
constexpr bool message_fresh(bool valid, bool displayed) {
    return valid && !displayed;
}

/// Défaut du processeur (bus, instruction, division par zéro) : la RAM est copiée sans passer par _bsod(), donc un vidage
/// neuf sans message neuf. Il faut en écrire un, sinon l'écran montre celui du plantage d'avant
constexpr bool message_missing(bool dump_fresh, bool msg_fresh) {
    return dump_fresh && !msg_fresh;
}

/// Titre de ce message : c'est lui qui le distingue d'un bsod()
inline constexpr char fault_title[] = "HardFault";

/// Une pile abîmée donne un nom de tâche illisible : seulement de l'ASCII imprimable à l'écran et dans les rapports ; le
/// retour à la ligne de la fin (get_task_name) s'en va
constexpr void keep_printable(std::span<char> text) {
    for (size_t i = 0; i < text.size() && text[i] != '\0'; ++i) {
        if (text[i] == '\n' && (i + 1 == text.size() || text[i + 1] == '\0')) {
            text[i] = '\0';
        } else if (text[i] < 0x20 || text[i] > 0x7e) {
            text[i] = '?';
        }
    }
}

} // namespace od3d::crash
