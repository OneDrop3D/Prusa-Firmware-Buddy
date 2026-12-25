/**
 * @file WindowMenuItems.hpp
 * @author Radek Vana
 * @brief Some commonly used menu items (to be inherited)
 * @date 2020-11-09
 */

#pragma once

#include "i_window_menu_item.hpp"
#include "i_window_menu_item.hpp"
#include "WindowMenuSpin.hpp"
#include "WindowMenuSwitch.hpp"
#include "WindowMenuInfo.hpp"

class WI_ICON_SWITCH_OFF_ON_t : public IWindowMenuItem {

public:
    WI_ICON_SWITCH_OFF_ON_t(bool value, const string_view_utf8 &label, const img::Resource *id_icon = nullptr, is_enabled_t enabled = is_enabled_t::yes, is_hidden_t hidden = is_hidden_t::no);

public:
    void set_value(bool set);

    inline bool value() const {
        return value_;
    }

    /// If true, the displayed switch icon will be inverted to the actual value
    void set_invert_value(bool set);

    /// OneDrop3D: what the switch shows
    bool shown_value() const {
        return value_ != invert_value_;
    }

protected:
    virtual void OnChange([[maybe_unused]] size_t old_index) {} // TODO: Remove this ugly legacy parameter

    virtual void click(IWindowMenu &window_menu) override;
    virtual void printExtension(Rect16 extension_rect, Color color_text, Color color_back, ropfn raster_op) const override;

private:
    bool value_ : 1 = false;

    /// See @p set_invert_value
    bool invert_value_ : 1 = false;
};

class MI_RETURN : public IWindowMenuItem {
public:
    static constexpr const char *label = N_("Return");

    MI_RETURN();

protected:
    virtual void click(IWindowMenu &window_menu) override;
};

class MI_EXIT : public IWindowMenuItem {
public:
    static constexpr const char *label { N_("Exit") };
    MI_EXIT();

protected:
    void click(IWindowMenu &window_menu) override;
};
