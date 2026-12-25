/// @file
#include "screen_menu_virtual.hpp"
#include <WindowMenuItems.hpp>
#include <bsod/bsod.h>

namespace screen_menu_virtual {

void Menu::set_configuration(const Configuration *configuration) {
    configuration_ = configuration;

    // OneDrop3D (25/12) : la ligne « Retour » mise en tête est cachée, comme dans les autres listes : l'en-tête a déjà sa flèche
    if (configuration->item_count() > 0) {
        ItemVariant first;
        configuration->item_constructor(first, 0);
        skip_ = first.holds_alternative<MI_RETURN>();
    }

    setup_items();
}

int Menu::item_count() const {
    return configuration_ ? configuration_->item_count() - skip_ : 0;
}

void Menu::setup_item(ItemVariant &variant, int index) {
    debug_assert(configuration_);
    return configuration_->item_constructor(variant, index + skip_);
}

Screen::Screen(const Configuration *configuration)
    : ScreenMenuBase(nullptr, _(configuration->title), configuration->footer) {
    menu.menu.set_configuration(configuration);
}
} // namespace screen_menu_virtual
