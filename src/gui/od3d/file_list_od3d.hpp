/// @file
/// OneDrop3D (22/12, « l'onglet USB est très lent ») : les premiers fichiers de la racine de la clé, lus par tranches dès
/// qu'elle est branchée, puis gardés serrés (~75 octets par entrée au lieu de 208). L'onglet Imprimer et l'accueil s'ouvrent
/// sans lire la clé. Tâche de l'interface seulement.
#pragma once

#include <lazyfilelist.hpp>

#include <cstdint>
#include <memory>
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
    uint32_t size; ///< octets : un fichier renvoyé sans heure réseau garde la même date
    bool folder;
};

inline constexpr int max_kept = 24;

State state();
uint32_t version(); ///< change quand la liste change (relue, clé retirée)

/// Une tranche de lecture (~8 ms) si la liste manque ou a changé ; true : encore du travail. shown : quelqu'un l'attend à
/// l'écran, lue même pendant une impression (comme avant)
bool step(bool shown = false);
/// Pour un écran qui s'ouvre : lue tout de suite si elle tient en ms (sinon une tranche) ; true : encore du travail
bool read_for(int32_t ms);
/// Lecture avant un premier dessin (~40 fichiers, estimé) : au-delà, l'écran dit qu'il attend
inline constexpr int32_t first_draw_ms = 30;

std::optional<Item> at(int i); ///< dossiers d'abord, puis du plus récent au plus ancien ; valable jusqu'au prochain step()
FileSort::EntryRef entry(const Item &item); ///< pour une LazyDirView
int kept(); ///< entrées gardées (0 à max_kept)
int total(); ///< entrées du dossier

std::optional<Item> find(const char *path); ///< un fichier de la racine (date, taille), sans stat ; nullopt : pas dans la liste, ou un envoi l'a peut-être changé

/// Le dernier fichier imprimable : son chemin et son nom affiché (avec extension)
bool latest(std::span<char> path, std::span<char> name);

/// Montage de la clé : FatFS les numérote (0 : pas encore montée). Un autre numéro : une autre clé, ou la même rebranchée
uint16_t usb_mount();
/// Change à chaque fichier envoyé ou effacé par le réseau ou par un G-code
uint32_t usb_changes();

/// Écran bleu « Out of heap memory » du 25/11, juste après un envoi de PrusaSlicer : les caches de l'interface ne
/// prennent le tas ni pendant un transfert réseau (TLS de Connect, PrusaLink, fichier qui s'écrit), ni s'il n'en
/// resterait pas heap_reserve. Prusa dimensionne son réseau pour son tas d'origine (~76 Ko libres) ; le TLS de Connect
/// (poignée de main, certificats) et un transfert en prennent une vingtaine de Ko, plus les fichiers ouverts (~1 Ko
/// chacun, pris sans repli) : 32 Ko leur restent toujours.
inline constexpr size_t heap_reserve = 32 * 1024;
inline constexpr size_t few_reserve = 24 * 1024; ///< pour les blocs de moins de 2 Ko

/// Fenêtre de dossier prise au tas : pour la liste, et pour la grille au-delà des entrées gardées ou dans un sous-dossier
class Window final : public LazyDirViewBase {
public:
    struct Free {
        void operator()(Window *w) const;
    };
    using Ptr = std::unique_ptr<Window, Free>;
    /// La plus grande des deux tailles qui laisse sa réserve au tas ; nul sinon, ou pendant un envoi
    static Ptr take(int entries, size_t reserve, int fewer, size_t fewer_reserve);

private:
    Window(Entry *entries, Index *indices, int n);
};

} // namespace od3d::file_list
