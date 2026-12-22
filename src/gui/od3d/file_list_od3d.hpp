/// @file
/// OneDrop3D (22/12, « l'onglet USB est très lent ») : les premiers fichiers de la racine de la clé, lus par tranches dès
/// qu'elle est branchée, puis gardés serrés (~75 octets par entrée au lieu de 208). L'onglet Imprimer et l'accueil s'ouvrent
/// sans lire la clé. Tâche de l'interface seulement.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace od3d::file_list {

enum class State : uint8_t {
    no_usb,
    reading, ///< pas encore lue : ne pas dire « aucun fichier »
    ready, ///< peut être d'avant un envoi : relue une fois la clé libre
    error, ///< la clé ne se lit pas ; nouvel essai chaque seconde
};

struct Item {
    const char *canonical, *display;
    uint32_t time; ///< comme st_mtime
    bool folder;
};

inline constexpr int max_kept = 24;

State state();
uint32_t version(); ///< change quand la liste change (relue, clé retirée)

/// Une tranche de lecture (~8 ms) si la liste manque ou a changé ; true : encore du travail. shown : quelqu'un l'attend à
/// l'écran, lue même pendant une impression (comme avant)
bool step(bool shown = false);

std::optional<Item> at(int i); ///< dossiers d'abord, puis du plus récent au plus ancien ; valable jusqu'au prochain step()
int kept(); ///< entrées gardées (0 à max_kept)
int total(); ///< entrées du dossier

uint32_t time_of(const char *path); ///< date d'un fichier de la racine, sans stat ; 0 : inconnue

/// Le dernier fichier imprimable : chemin, nom affiché (avec extension) et date
bool latest(std::span<char> path, std::span<char> name, uint32_t &time);

} // namespace od3d::file_list
