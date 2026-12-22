/// @file
/// OneDrop3D (19/12, demande de l'utilisateur) : mise à jour automatique du firmware (règles : update_math_od3d.hpp).
/// Fil réseau de Prusa Connect, qui tourne même Connect coupé : il demande l'annonce signée au relais
/// (utils/od3d/relais-maj), télécharge le .bbf sur la clé USB, relit le fichier, puis envoie M997, comme PrintForge.
#pragma once

#include <array>
#include <cstdint>

namespace od3d::update {

enum class State : uint8_t {
    none, ///< pas encore cherché
    checking,
    up_to_date,
    offline, ///< pas de réponse du relais
    found, ///< version trouvée, l'imprimante sert
    manual, ///< version trouvée, installée seulement si on le demande (déjà tentée, ou version d'essai)
    no_usb, ///< version trouvée, pas de clé où la mettre
    downloading,
    ready, ///< sur la clé, attend une imprimante froide et libre
    failed, ///< fichier refusé (téléchargement ou relecture)
    refused, ///< REGL-23 : annonce refusée (signature, format) : aucune mise à jour tentée
    usb_error, ///< REGL-23 : la clé refuse l'écriture (pleine, protégée)
};

struct Status {
    State state = State::none;
    uint8_t percent = 0;
    std::array<char, 16> version {}; ///< de found à ready
    bool asked = false; ///< « Installer » confirmé : elle partira dès que l'imprimante sera libre et froide

    bool operator==(const Status &) const = default;
};
Status status();

bool automatic();
void set_automatic(bool set);
bool beta();
void set_beta(bool set);

/// Chercher maintenant, sans installer
void look();
/// Installer dès que l'imprimante est froide, sans attendre 10 minutes ; oublié si une impression démarre
void install_now();
/// Y renoncer tant qu'elle n'est pas partie (audit du 22/12, n° 160) ; l'installation automatique, elle, reste réglée à part
void forget_install();
/// L'imprimante est libre et froide : redémarrer ne coupe rien, ni les ventilateurs d'une buse chaude (aussi pour le .bbf
/// envoyé par PrusaLink ; audit du 22/12, n° 161)
bool free_and_cold();

/// Une fois au démarrage normal (pas sur l'écran d'erreur, où les réglages ne sont pas lus)
void start();

/// À chaque tour du fil réseau ; bloque le temps d'une recherche ou d'un téléchargement
void network_step();

} // namespace od3d::update
