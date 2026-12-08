/// @file
#include "screen_collision_od3d.hpp"

#include "menu_od3d.hpp"
#include "widgets_od3d.hpp"

#include <common/marlin_vars.hpp>
#include <cstdio>
#include <cstring>
#include <display.hpp>
#include <feature/od3d/collision_od3d.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <ScreenHandler.hpp>
#include <timing.h>
#include <window_msgbox.hpp>

namespace od3d {

namespace co = collision;

namespace {

    constexpr const char *sensitivity_items[] = {
        N_("Low"),
        N_("Normal"),
        N_("High"),
    };
    static_assert(uint8_t(co::Sensitivity::low) == 0 && uint8_t(co::Sensitivity::high) == 2, "ordre des éléments");

    constexpr const char *action_items[] = {
        N_("Pause the print"),
        N_("Warn only"),
    };
    static_assert(uint8_t(co::Action::pause) == 0 && uint8_t(co::Action::warn) == 1, "ordre des éléments");

    constexpr float max_test_nozzle_c = 50;

    // Écran de l'essai (zone des éléments : y 46 à 274)
    constexpr Rect16 info_rect = Rect16(style::margin, style::top + 2, 464, 3 * height(Font::small));
    constexpr Rect16 card_rect = Rect16(style::margin, 100, 464, 80);
    constexpr uint16_t column_w = card_rect.Width() / 3;
    constexpr Rect16 value_rect(int column) {
        return Rect16(card_rect.Left() + 12 + column * column_w, card_rect.Top() + 28, column_w - 24, height(Font::big));
    }
    constexpr Rect16 message_rect = Rect16(style::margin, 186, 464, 2 * height(Font::normal));
    constexpr Rect16 again_body = Rect16(336, 228, 136, 44);
    static_assert(info_rect.Bottom() < card_rect.Top() && card_rect.Bottom() < message_rect.Top());
    static_assert(message_rect.Bottom() < style::with_ring(again_body).Top() && style::inside(style::content, style::with_ring(again_body)));
    static_assert(card_rect.Top() + 56 + height(Font::small) <= card_rect.Bottom(), "seuil sous la force, dans la carte");
    constexpr uint32_t force_period_ms = 250; ///< force en direct : la plus forte de ce temps, un coup sec reste lisible

    enum class Tone : int8_t {
        running,
        passed,
        failed,
    };

    /// Change le texte d'une ligne seulement s'il a changé (pas de dessin à chaque tour)
    template <size_t N>
    void show(window_text_t &window, std::array<char, N> &shown, const char *text) {
        if (strncmp(shown.data(), text, N) != 0) {
            strlcpy(shown.data(), text, N);
            window.SetText(string_view_utf8::MakeRAM(shown.data()));
        }
    }

    void setup_text(window_text_t &text, Font font, Color color, Color back, Align_t align) {
        text.set_font(font);
        text.SetAlignment(align);
        text.SetTextColor(color);
        text.SetBackColor(back);
        text.SetPadding({ 0, 0, 0, 0 });
    }

    template <typename F>
    void modify(F &&f) {
        co::Settings s = co::settings();
        f(s);
        co::set_settings(s);
    }

} // namespace

MI_COLLISION::MI_COLLISION()
    : IWindowMenuItem(_("Collision guard\nPause when the nozzle hits the part"), &img::nozzle_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_COLLISION::click(IWindowMenu &) {
    open_screen<ScreenCollision>();
}

// Vaut dès la prochaine phase d'impression armée
MI_COLLISION_ENABLE::MI_COLLISION_ENABLE()
    : WI_ICON_SWITCH_OFF_ON_t(co::settings().enabled, _("Collision guard\nLoad cell, during prints only"), &img::nozzle_16x16) {}

void MI_COLLISION_ENABLE::OnChange(size_t) {
    modify([this](co::Settings &s) { s.enabled = value(); });
}

MI_COLLISION_SENSITIVITY::MI_COLLISION_SENSITIVITY()
    : MenuItemSwitch(_("Sensitivity\nThresholds 600 / 400 / 250 g"), sensitivity_items, size_t(co::settings().sensitivity)) {
    SetIconId(&img::metrics_16x16);
}

bool MI_COLLISION_SENSITIVITY::on_item_selected(const OnItemSelectedArgs &args) {
    modify([&args](co::Settings &s) { s.sensitivity = co::Sensitivity(args.new_index); });
    return MenuItemSwitch::on_item_selected(args);
}

MI_COLLISION_ACTION::MI_COLLISION_ACTION()
    : MenuItemSwitch(_("Action\nOn repeated hits"), action_items, size_t(co::settings().action)) {
    SetIconId(&img::warning_16x16);
}

bool MI_COLLISION_ACTION::on_item_selected(const OnItemSelectedArgs &args) {
    modify([&args](co::Settings &s) { s.action = args.new_index == 1 ? co::Action::warn : co::Action::pause; });
    return MenuItemSwitch::on_item_selected(args);
}

MI_COLLISION_LAST::MI_COLLISION_LAST()
    : MenuItemAutoUpdatingLabel(_("Last hit\nPeak above the normal force"), "%d g", [](auto *) -> int {
        return co::last_peak_g();
    }) {
    SetIconId(&img::metrics_16x16);
}

MI_COLLISION_TEST::MI_COLLISION_TEST()
    : IWindowMenuItem(_("Test with a cold nozzle\nTap under the nozzle 3 times"), &img::selftest_16x16, is_enabled_t::yes, is_hidden_t::no) {}

bool start_collision_test() {
    if (marlin_client::is_printing()) {
        MsgBoxWarning(_("Not while printing."), Responses_Ok);
        return false;
    }
    auto &hotend = marlin_vars().active_hotend();
    if (hotend.temp_nozzle.get() > max_test_nozzle_c || hotend.target_nozzle.get() > max_test_nozzle_c) {
        MsgBoxWarning(_("Let the nozzle cool below 50°C, then start again."), Responses_Ok);
        return false;
    }
    co::start_test();
    return true;
}

void MI_COLLISION_TEST::click(IWindowMenu &) {
    // Retour du 08/12 : la consigne était une boîte de message, puis rien ne se voyait ; l'essai a maintenant son écran
    if (start_collision_test()) {
        open_screen<ScreenCollisionTest>();
    }
}

ScreenCollision::ScreenCollision()
    : BasicScreenMenu(_("Collision guard")) {}

// ---- Essai ----

HitTestCard::HitTestCard(window_t *parent, Rect16 rect)
    : window_t(parent, rect) {}

void HitTestCard::unconditionalDraw() {
    const Rect16 r = GetRect();
    display::draw_rounded_rect(r, style::screen, style::surface, style::radius_big, MIC_ALL_CORNERS);
    const char *titles[] = { N_("Force"), N_("Hits"), N_("Remaining time") };
    for (int i = 0; i < 3; ++i) {
        draw_text(Rect16(r.Left() + 12 + i * column_w, r.Top() + 8, column_w - 16, height(Font::small)), _(titles[i]), Font::small, style::text_muted, style::surface);
    }
    // Le seuil d'un choc, sous la force : ce qu'il faut dépasser (sensibilité choisie)
    StringViewUtf8Parameters<8> params;
    draw_text(Rect16(r.Left() + 12, r.Top() + 56, column_w - 16, height(Font::small)),
        _("Threshold %d g").formatted(params, int(co::test_status().threshold_g)), Font::small, style::text_muted, style::surface);
}

ScreenCollisionTest::ScreenCollisionTest()
    : Screen(true)
    , header(this, _("Hit test"), true)
    , info(this, info_rect, is_multiline::yes, is_closed_on_click_t::no,
          _("Bed lowered, nozzle cold: tap the nozzle tip upward %d times, sharply, 1 s apart, with a wooden stick.").formatted(info_params, int(co::test_status().needed)))
    , card(this, card_rect)
    , force(this, value_rect(0), is_multiline::no)
    , hits(this, value_rect(1), is_multiline::no)
    , time(this, value_rect(2), is_multiline::no)
    , message(this, message_rect, is_multiline::yes)
    , again(this, again_body, 0, Button::Look::primary, _("Retry"), nullptr, style::screen)
    , tabs(this, section_tab()) {
    ClrMenuTimeoutClose(); // l'écran reste ouvert pendant l'essai
    setup_text(info, Font::small, style::text_soft, style::screen, Align_t::LeftTop());
    for (window_text_t *value : { &force, &hits, &time }) {
        setup_text(*value, Font::big, style::text_strong, style::surface, Align_t::LeftCenter());
    }
    setup_text(message, Font::normal, style::text_soft, style::screen, Align_t::LeftTop());
    update();
}

void ScreenCollisionTest::update() {
    const co::TestStatus st = co::test_status();
    std::array<char, 128> text {};

    // Force : la plus forte poussée des 250 dernières ms (un coup sec dure quelques ms)
    if (ticks_diff(ticks_ms(), force_ms) >= int32_t(force_period_ms) || force_text[0] == '\0') {
        force_ms = ticks_ms();
        const int g = co::take_test_force_g();
        if (st.running) {
            snprintf(text.data(), text.size(), "%d g", g);
        } else {
            strlcpy(text.data(), "--", text.size());
        }
        show(force, force_text, text.data());
    }

    snprintf(text.data(), text.size(), "%u/%u", unsigned(st.hits), unsigned(st.needed));
    show(hits, hits_text, text.data());

    if (st.running) {
        snprintf(text.data(), text.size(), "%u s", unsigned(st.seconds_left));
    } else {
        strlcpy(text.data(), "--", text.size());
    }
    show(time, time_text, text.data());

    // Le bilan, net : réussi, trop faible (le plus fort et ce qu'il faut), ou pas assez de chocs
    Tone tone = Tone::running;
    StringViewUtf8Parameters<16> params;
    if (st.running || !st.done) {
        _("Tap under the nozzle now.").copyToRAM(text.data(), text.size());
    } else if (st.passed) {
        tone = Tone::passed;
        _("%d hits seen: the collision guard works.").formatted(params, int(st.hits)).copyToRAM(text.data(), text.size());
    } else if (st.best_g < st.threshold_g) {
        tone = Tone::failed;
        _("No hit strong enough: strongest %d g, %d g needed. Tap harder.").formatted(params, int(st.best_g), int(st.threshold_g)).copyToRAM(text.data(), text.size());
    } else {
        tone = Tone::failed;
        _("%d of %d hits seen. Retry, with taps 1 s apart.").formatted(params, int(st.hits), int(st.needed)).copyToRAM(text.data(), text.size());
    }
    if (int8_t(tone) != shown_tone) {
        shown_tone = int8_t(tone);
        message.SetTextColor(tone == Tone::passed ? style::curve_green : tone == Tone::failed ? style::warning : style::text_soft);
        message_text[0] = '\0'; // repeint dans sa nouvelle couleur
    }
    show(message, message_text, text.data());

    again.enable(!st.running);
}

void ScreenCollisionTest::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        update();
        break;
    case GUI_event_t::CHILD_CLICK:
        if (sender == &again) {
            if (start_collision_test()) {
                update();
            }
            return;
        }
        break;
    default:
        break;
    }
    Screen::windowEvent(sender, event, param);
}

} // namespace od3d
