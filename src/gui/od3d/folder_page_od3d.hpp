/// @file
/// OneDrop3D (22/12) : les entrées que montre une page de la grille des fichiers, prises dans la liste gardée (file_list, sans
/// lire la clé), sinon dans une fenêtre du dossier lue par tranches (au-delà de la liste, ou un sous-dossier). La page montrée a
/// ses propres entrées : elle reste, et répond, pendant que la suite se lit.
#pragma once

#include "file_list_od3d.hpp"

#include <cstdint>
#include <optional>

namespace od3d {

class FolderPage {
public:
    using Step = LazyDirViewBase::Step;
    static constexpr int places = 4;

    enum class State : uint8_t {
        ready,
        reading,
        unreadable, ///< la clé ne se lit pas : ce n'est pas un dossier vide
    };

    /// Ouvre dir (gardé par l'appelant), lu file_list::first_draw_ms au plus. reuse : la fenêtre gardée sert encore si la clé et
    /// ce que le réseau y a changé sont les mêmes (P-05, retour d'« Avant l'impression »)
    State open(const char *dir, bool reuse);

    /// La page sur l'entrée wanted (-1 : « .. ») et les suivantes ; false : le dossier se lit (busy), la page n'a pas changé.
    /// Près de la fin elle reste pleine : elle commence alors avant wanted (page().window_offset())
    bool show(int wanted);
    void show_none(); ///< « .. » seul, en attendant

    bool busy() const; ///< read() à appeler
    Step read(); ///< une tranche (~5 ms, et la demande à la clé en cours) ; done : show() de nouveau

    const LazyDirViewBase &page() const { return view; }
    bool listed() const; ///< la racine, sa liste gardée
    int total() const; ///< entrées du dossier, « .. » compris
    std::optional<FileSort::EntryRef> entry(int n) const; ///< l'entrée n si elle est en mémoire

    static void release(); ///< rend la fenêtre du dossier au tas (~5 Ko)

private:
    const char *dir = "";
    LazyDirView<places> view;

    void from_list(LazyDirViewBase &to, int start) const;
    void take_window();
};

} // namespace od3d
