/// @file
/// OneDrop3D (19/12) : Réglages › Système › « Mise à jour » : mise à jour automatique, versions bêta, et l'état de la
/// recherche (feature/od3d/update_od3d.hpp), qui se relance ou installe d'un appui.
#pragma once

#include "page_screen_od3d.hpp"
#include "page_update_od3d.hpp"
#include "widgets_od3d.hpp"

#include <optional>
#include <span>
#include <utility>

#include <feature/od3d/update_od3d.hpp>

namespace od3d {

/// La version de ce firmware comme la donnent les mises à jour : « 9.2.1.58 » (sans son numéro sur une version d'essai)
void own_version(std::span<char> out);

/// Une version trouvée, pas encore installée
constexpr bool to_install(update::State s) {
    return s == update::State::found || s == update::State::manual || s == update::State::no_usb || s == update::State::ready;
}

/// En page (page_update_od3d.hpp)
class ScreenUpdate final : public ui::PageScreen {
public:
    ScreenUpdate();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    explicit ScreenUpdate(std::index_sequence<I...>);

    void show(); ///< ce qui a changé depuis le dernier tour
    void act(); ///< « Chercher maintenant », « Installer » ou « Annuler »

    Header header;
    UpdateModel model;
    ui::Zone zones[UpdateModel::tag_count];
    TabBar tabs;
    std::optional<update::Status> shown;
};

} // namespace od3d
