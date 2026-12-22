/// @file
/// OneDrop3D (22/12, « l'onglet USB est très lent ») : les premiers fichiers de la racine de la clé, lus dès qu'elle est
/// branchée, puis gardés serrés (~80 octets par entrée au lieu de 208). L'onglet Imprimer et l'accueil s'ouvrent sans lire la clé.
/// La clé se lit sur la tâche de fond de thumb_prep, par tranches ; l'interface ne lit jamais un dossier elle-même : sur une clé où
/// l'on a beaucoup effacé, un seul readdir() dure ~0,25 s (banc). Tout le reste : tâche de l'interface seulement.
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
bool fresh(); ///< rien n'a changé sur la clé depuis sa lecture
bool busy(); ///< un dossier se lit

std::optional<Item> at(int i); ///< dossiers d'abord, puis du plus récent au plus ancien ; valable jusqu'à la version suivante
FileSort::EntryRef entry(const Item &item); ///< pour une LazyDirView
int kept(); ///< entrées gardées (0 à max_kept)
int total(); ///< entrées du dossier

/// Un fichier de la racine (date, taille), sans stat ; nullopt : pas dans la liste, ou un envoi l'a peut-être changé (sauf maybe_old :
/// pour son nom)
std::optional<Item> find(const char *path, bool maybe_old = false);

/// Le dernier fichier imprimable : son chemin et son nom affiché (avec extension)
bool latest(std::span<char> path, std::span<char> name);

/// Montage de la clé : FatFS les numérote (0 : pas encore montée). Un autre numéro : une autre clé, ou la même rebranchée
uint16_t usb_mount();
/// Change à chaque fichier envoyé ou effacé par le réseau ou par un G-code
uint32_t usb_changes();

/// Écran bleu « Out of heap memory » du 25/11, juste après un envoi de PrusaSlicer : les caches de l'interface ne
/// prennent le tas ni pendant un transfert réseau (TLS de Connect, PrusaLink, fichier qui s'écrit ; sauf la petite fenêtre du
/// dossier que l'on ouvre, s'il reste 16 Ko), ni s'il n'en resterait pas heap_reserve. Prusa dimensionne son réseau pour son tas d'origine (~76 Ko libres) ; le TLS de Connect
/// (poignée de main, certificats) et un transfert en prennent une vingtaine de Ko, plus les fichiers ouverts (~1 Ko
/// chacun, pris sans repli) : 32 Ko leur restent toujours.
inline constexpr size_t heap_reserve = 32 * 1024;
inline constexpr size_t few_reserve = 8 * 1024; ///< pour moins de 2 Ko : sans la liste, plus rien n'est prêt d'avance

/// Fenêtre de dossier prise au tas
class Window final : public LazyDirViewBase {
public:
    struct Free {
        void operator()(Window *w) const;
    };
    using Ptr = std::unique_ptr<Window, Free>;
    /// La plus grande des deux tailles qui laisse sa réserve au tas ; nul sinon. Pendant un envoi : la petite, s'il reste 16 Ko
    static Ptr take(int entries, size_t reserve, int fewer, size_t fewer_reserve);

    Step read(uint32_t us); ///< tâche de fond : des entrées pendant us
    const Entry &last_file() const { return latest; } ///< le fichier le plus récent lu, même hors de la fenêtre

private:
    Window(Entry *entries, Index *indices, int n);
    Entry latest;
};

/// Un dossier à lire. De queue() à la fin (busy), sa fenêtre est à la tâche de fond : l'interface ne la voit plus
class Reading {
public:
    bool put(Window::Ptr window); ///< false : l'ancienne fenêtre est encore à la tâche
    void queue(); ///< après begin() ou begin_move()
    void drop(); ///< rend la fenêtre au tas, tout de suite ou à la fin de la tranche en cours
    bool busy() const { return pending; }
    Window *window() const { return pending || dropped ? nullptr : view.get(); }
    bool failed() const { return error; } ///< la dernière lecture n'est pas allée au bout
    uint16_t mount() const { return read_mount; } ///< montage de la clé lue
    uint32_t changes() const { return read_changes; } ///< usb_changes() avant la lecture

private:
    friend void collect();
    friend bool next(bool printing);
    friend void slice();
    Window::Ptr view;
    bool pending = false, dropped = false, error = false;
    Window::Step step = Window::Step::done; ///< écrit par la tâche de fond
    uint16_t read_mount = 0; ///< idem
    uint32_t read_changes = 0;
    uint32_t start_ms = 0;
};

inline Reading page; ///< le dossier que montre la grille (FolderPage), lu avant la liste

/// Un écran attend un dossier : à rappeler tant que c'est vrai. Lu alors même pendant une impression ou un envoi, plus doucement
void want();

// ---- Pour thumb_prep::gui_step(), quand sa tâche de fond ne fait rien

void collect(); ///< la tranche finie : une liste entière est publiée
void suspend(); ///< départ, pause, arrêt d'une impression : rend les fenêtres, et n'en donne plus jusqu'à next()
bool next(bool printing); ///< y a-t-il une tranche à lire ?
void slice(); ///< tâche de fond, seulement après next()

} // namespace od3d::file_list
