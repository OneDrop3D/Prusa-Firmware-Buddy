/// @file
#include "dialog_menu_virtual.hpp"

#include <ScreenHandler.hpp>
#include <IDialog.hpp>
#include <gui/od3d/menu_od3d.hpp>
#include <WindowMenuItems.hpp>
#include <img_resources.hpp>

namespace dialog_menu_virtual {

// Size-sensitive
static_assert(sizeof(MenuItem) == 56);

// This dialog gets allocated on the stack, so we want to have the WindowMenuVirtual as small as possible
// This means ditching the default alloc buffer size for the extact MenuItem sizeof, at the cost of extra flash usage
class Menu final : public MenuBase {

public:
    Menu(window_t *parent, Rect16 rect, const Config &config)
        : WindowMenuVirtualSized(parent, rect, CloseScreenReturnBehavior::yes)
        , config(config)
        , skip(starts_with_return(config)) {
        // OneDrop3D (T102) : les lignes remplissent la liste quand elles y tiennent, comme toutes les listes G
        set_item_height(uint16_t(od3d::layout::row_pitch(item_count(), rect.Height()) - GuiDefaults::MenuItemDelimeterHeight));
        setup_items();

        if (config.focused_item >= skip) {
            move_focus_to_index(config.focused_item - skip);
        }
    }

    int item_count() const final {
        return config.item_count - skip;
    }

    void handle_item_click(IWindowMenuItem &item) {
        result = *item_index(&item) + skip;
        Screens::Access()->close_dialog();
    }

protected:
    void setup_item(ItemVariant &variant, int index) final {
        config.setup_f(index + skip, variant);
    }

    /// OneDrop3D (T102) : la ligne « Retour » que l'appelant met en tête est cachée (la flèche de l'en-tête, le balayage
    /// et l'appui long ferment le dialogue) ; les numéros rendus restent ceux de l'appelant
    static uint8_t starts_with_return(const Config &config) {
        if (config.item_count <= 0) {
            return 0;
        }
        ItemVariant probe;
        config.setup_f(0, probe);
        return probe.holds_alternative<MI_RETURN>() ? 1 : 0;
    }

public:
    const Config &config;
    const uint8_t skip; ///< OneDrop3D : 1 si la 1re ligne de l'appelant est « Retour »
    std::optional<int> result;
};

class Dialog final : public IDialog {

public:
    Dialog(const Config &config)
        : IDialog(GuiDefaults::RectScreen)
        , header_(this, config.title)
        , menu_(this, od3d::layout::list_tall, config) //
    {
        SetBackColor(od3d::style::screen); // OneDrop3D (interface G) : en-tête et liste G
        CaptureNormalWindow(menu_);
    }

    std::optional<int> result() const {
        return menu_.menu.result;
    }

protected:
    /// OneDrop3D (T102) : l'appui long ferme le dialogue, comme la flèche et le balayage
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override {
        if (event == GUI_event_t::HELD_RELEASED) {
            Screens::Access()->close_dialog();
            return;
        }
        IDialog::windowEvent(sender, event, param);
    }

private:
    od3d::MenuHeader header_; ///< OneDrop3D (T102) : avec la flèche de retour, qui ferme le dialogue (od3d::menu_back)
    od3d::MenuList<Menu> menu_; ///< OneDrop3D : liste G jusqu'en bas de l'écran (pas d'onglets), sans ligne « Retour »
};

// OneDrop3D : le dialogue est sur la pile de l'interface (6 Ko). En G (en-tête et liste od3d), 1 064 octets mesurés le
// 22/11, contre 1 248 pour celui de Prusa (window_header_t + WindowExtendedMenu) : il ne doit pas dépasser l'original
static_assert(sizeof(Dialog) <= 1248, "dialogue de liste de choix plus gros que celui de Prusa : pile de l'interface");

void MenuItem::click(IWindowMenu &menu) {
    handle_click(*this, menu);
}

std::optional<int> execute(const Config &config) {
    Dialog dlg(config);
    Screens::Access()->gui_loop_until_dialog_closed();
    return dlg.result();
}

void MenuItem::handle_click(IWindowMenuItem &item, IWindowMenu &menu) {
    static_cast<Menu &>(menu).handle_item_click(item);
}

} // namespace dialog_menu_virtual
