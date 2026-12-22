/// @file
#include <gui/screen_menu_network.hpp>

#include <config_store/store_instance.hpp>
#include <cstring>
#include <lwip/ip4_addr.h>
#include <netdev.h>
#include <netif_settings.h>
#include <wui_api.h>
#include <gui/img_resources.hpp>
#include <lang/i18n.h>

ScreenMenuNetwork::ScreenMenuNetwork()
    : ScreenMenuNetworkBase {
        _("NETWORK"),
        &img::settings_16x16,
    } {
#if HAS_OD3D_UI()
    Item<MI_NET_INTERFACE_t>().SetIconId(&img::transfer_icon_16x16);
    #if BUDDY_ENABLE_CONNECT()
    Item<MI_PRUSA_CONNECT>().SetLabel(config_store().connect_enabled.get() ? _("Prusa Connect\nOn: follow it over the internet") : _("Prusa Connect\nOff: follow it over the internet"));
    #endif
    Item<MI_PRUSALINK>().SetLabel(config_store().prusalink_enabled.get() ? _("PrusaLink\nOn: web page on your network") : _("PrusaLink\nOff: web page on your network"));
    show_state();
#endif
}

#if HAS_OD3D_UI()
void ScreenMenuNetwork::show_state() {
    lan_t config {};
    const uint32_t id = netdev_get_active_id();
    std::array<char, 64> now;
    if (netdev_get_status(id) == NETDEV_NETIF_UP) {
        netdev_get_ipv4_addresses(id, &config);
        std::array<char, IP4ADDR_STRLEN_MAX> ip;
        StringViewUtf8Parameters<IP4ADDR_STRLEN_MAX> params;
        _("Network status\nAddress %s").formatted(params, ip4addr_ntoa_r(&config.addr_ip4, ip.data(), ip.size())).copyToRAM(now);
    } else {
        _("Network status\nNot connected").copyToRAM(now);
    }
    if (strcmp(now.data(), address.data()) != 0) {
        address = now;
        Item<MI_NETWORK_STATUS>().SetLabel(string_view_utf8::MakeRAM(address.data()));
        Item<MI_NETWORK_STATUS>().InValidateLabel(); // SetLabel ne voit pas un même tampon réécrit
    }
}

void ScreenMenuNetwork::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP) {
        show_state();
    }
    ScreenMenuNetworkBase::windowEvent(sender, event, param);
}
#endif
