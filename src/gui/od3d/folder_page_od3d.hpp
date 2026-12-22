/// @file
/// OneDrop3D (22/12) : les entrées que montre une page de la grille des fichiers, prises dans la liste gardée (file_list), sinon
/// dans une fenêtre du dossier que la tâche de fond lit (au-delà de la liste, ou un sous-dossier). Rien ici ne lit la clé. La page
/// montrée a ses propres entrées : elle reste, et répond, pendant que la suite se lit.
#pragma once

#include "file_list_od3d.hpp"

#include <cstdint>
#include <optional>

namespace od3d {

class FolderPage {
public:
    static constexpr int places = 4;

    enum class State : uint8_t {
        ready,
        reading,
        unreadable, ///< la clé ne se lit pas : ce n'est pas un dossier vide
    };

    /// Ouvre dir (gardé par l'appelant). reuse : la fenêtre gardée sert encore si la clé et ce que le réseau y a changé sont les
    /// mêmes (P-05, retour d'« Avant l'impression »). La page n'a que « .. » jusqu'à show()
    void open(const char *dir, bool reuse);
    State state(); ///< ready : show() peut servir ; à redemander tant que reading

    /// La page sur l'entrée wanted (-1 : « .. ») et les suivantes ; false : le dossier se lit, la page n'a pas changé, à redemander.
    /// Près de la fin elle reste pleine : elle commence alors avant wanted (page().window_offset())
    bool show(int wanted);

    const LazyDirViewBase &page() const { return view; }
    bool listed() const; ///< la racine, sa liste gardée
    int total() const; ///< entrées du dossier, « .. » compris
    std::optional<FileSort::EntryRef> entry(int n) const; ///< l'entrée n si elle est en mémoire

    bool failed() const { return file_list::page.failed(); } ///< la dernière lecture n'est pas allée au bout
    static void release(); ///< rend la fenêtre du dossier au tas (~5 Ko)

private:
    const char *dir = "";
    LazyDirView<places> view;

    bool root() const;
    void from_list(LazyDirViewBase &to, int start) const;
    bool read_folder(); ///< prend une fenêtre et la donne à lire ; false : pas de place au tas
};

} // namespace od3d
