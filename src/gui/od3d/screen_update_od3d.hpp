/// @file
/// OneDrop3D (19/12) : Réglages › Système › « Mise à jour » : mise à jour automatique, versions bêta, et l'état de la
/// recherche (feature/od3d/update_od3d.hpp), qui se relance ou installe d'un appui.
#pragma once

#include "menu_od3d.hpp"

#include <array>
#include <optional>

#include <basic_screen_menu.hpp>
#include <feature/od3d/update_od3d.hpp>
#include <WindowMenuItems.hpp>
#include <WindowMenuSwitch.hpp>

namespace od3d {

class MI_UPDATE_AUTO final : public WI_ICON_SWITCH_OFF_ON_t {
public:
    MI_UPDATE_AUTO();
    void OnChange(size_t) override;
};

class MI_UPDATE_BETA final : public WI_ICON_SWITCH_OFF_ON_t {
public:
    MI_UPDATE_BETA();
    void OnChange(size_t) override;
};

/// « Chercher maintenant » et où en est la recherche ; une version prête : « Installer »
class MI_UPDATE_NOW final : public IWindowMenuItem {
public:
    MI_UPDATE_NOW();
    void click(IWindowMenu &) override;

protected:
    void Loop() override;

private:
    std::optional<update::Status> shown;
    std::array<char, 96> text {};
};

class ScreenUpdate final : public BasicScreenMenu<MI_UPDATE_AUTO, MI_UPDATE_BETA, MI_SECTION<N_("Now")>, MI_UPDATE_NOW> {
public:
    ScreenUpdate();
};

} // namespace od3d
