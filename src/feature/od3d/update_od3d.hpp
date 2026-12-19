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
    no_usb, ///< version trouvée, pas de clé où la mettre
    downloading,
    ready, ///< sur la clé, attend une imprimante froide et libre
    failed, ///< annonce ou fichier refusé, ou version refusée au redémarrage
};

struct Status {
    State state = State::none;
    uint8_t percent = 0;
    std::array<char, 16> version {}; ///< de no_usb à ready

    bool operator==(const Status &) const = default;
};
Status status();

bool automatic();
void set_automatic(bool set);
bool beta();
void set_beta(bool set);

/// Chercher maintenant et installer dès que l'imprimante est libre et froide, même sans la mise à jour automatique
void ask();

/// À chaque tour du fil réseau ; bloque le temps d'une recherche ou d'un téléchargement
void network_step();

} // namespace od3d::update
