/// @file
/// OneDrop3D (30/12) : Réglages › Système : réglages exportés sur la clé, ou repris d'une autre imprimante
/// (feature/od3d/config_clone_od3d.hpp).
#pragma once

#include "menu_items_od3d.hpp"
#include "menu_od3d.hpp"

namespace od3d {

class MI_CONFIG_EXPORT final : public MenuLink {
public:
    MI_CONFIG_EXPORT();
    void click(IWindowMenu &) override;
};

class MI_CONFIG_IMPORT final : public MenuLink {
public:
    MI_CONFIG_IMPORT();
    void click(IWindowMenu &) override;
};

} // namespace od3d
