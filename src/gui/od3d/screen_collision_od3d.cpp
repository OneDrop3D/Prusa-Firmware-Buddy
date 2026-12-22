/// @file
#include "screen_collision_od3d.hpp"

#include "accelerometer_guide_od3d.hpp" // measure_running, why_off
#include "menu_od3d.hpp"
#include "screen_calib_assistant_od3d.hpp" // calibration_assistant_active
#include "widgets_od3d.hpp"

#include <common/marlin_vars.hpp>
#include <cstdio>
#include <cstring>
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

    constexpr uint32_t force_period_ms = 250; ///< force en direct : la plus forte de ce temps, un coup sec reste lisible

    enum class Verdict : uint8_t {
        running,
        passed,
        failed,
    };

    /// Change le texte d'une valeur seulement s'il a changé ; vrai s'il a changé
    template <size_t N>
    bool show(std::array<char, N> &shown, const char *text) {
        if (strncmp(shown.data(), text, N) == 0) {
            return false;
        }
        strlcpy(shown.data(), text, N);
        return true;
    }

    template <typename F>
    void modify(F &&f) {
        co::Settings s = co::settings();
        f(s);
        co::set_settings(s);
    }

} // namespace

MI_COLLISION::MI_COLLISION()
    : IWindowMenuItem(_("Collision guard\nRepeated hits at the same spot"), &img::nozzle_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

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
    : MenuItemSwitch(_("Sensitivity\nThresholds 1000 / 600 / 400 g"), sensitivity_items, size_t(co::settings().sensitivity)) {
    SetIconId(&img::metrics_16x16);
}

bool MI_COLLISION_SENSITIVITY::on_item_selected(const OnItemSelectedArgs &args) {
    modify([&args](co::Settings &s) { s.sensitivity = co::Sensitivity(args.new_index); });
    return MenuItemSwitch::on_item_selected(args);
}

MI_COLLISION_ACTION::MI_COLLISION_ACTION()
    : MenuItemSwitch(_("Action\nOn repeated hits"), action_items, size_t(co::settings().action)) {
    SetIconId(&img::warning_16x16);
    Loop();
}

// Sécurité coupée : l'action ne sert à rien. La sensibilité reste réglable, l'essai la lit (audit du 22/12, n° 130)
void MI_COLLISION_ACTION::Loop() {
    enable_or_say(*this, co::settings().enabled, turn_on_above);
}

bool MI_COLLISION_ACTION::on_item_selected(const OnItemSelectedArgs &args) {
    modify([&args](co::Settings &s) { s.action = args.new_index == 1 ? co::Action::warn : co::Action::pause; });
    return MenuItemSwitch::on_item_selected(args);
}

MI_COLLISION_LAST::MI_COLLISION_LAST()
    : MenuItemAutoUpdatingLabel(_("Last pulse\nPeak above the normal force"), "%d g", [](auto *) -> int {
        return co::last_peak_g();
    }) {
    SetIconId(&img::metrics_16x16);
}

MI_COLLISION_TEST::MI_COLLISION_TEST()
    : IWindowMenuItem(_("Hit test, cold nozzle\nTap under the nozzle a few times"), &img::selftest_16x16, is_enabled_t::yes, is_hidden_t::no) {}

bool start_collision_test() {
    if (!may_start_measure(max_test_nozzle_c)) {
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

ScreenCollisionTest::ScreenCollisionTest()
    : ui::PageScreen(true, ui::paint<HitModel, draw_hit>, &model, &model.chrome, style::page_area)
    , header(this, _("Hit test"), true)
    , again(this, foot_button(0), tag_foot)
    , tabs(this, section_tab()) {
    ClrMenuTimeoutClose(); // l'écran reste ouvert pendant l'essai
    _("Bed lowered, nozzle cold: tap the nozzle tip upward %d times, sharply, 1 s apart, with a wooden stick.")
        .formatted(info_params, int(co::test_status().needed))
        .copyToRAM(info_text.data(), info_text.size());
    text::wrap(info_text.data(), note_chars, hit_info_lines);
    model.info = ui::raw(info_text.data());
    model.foot.lines = hit_lines;
    model.foot.buttons[0] = action_button(false, N_("Start"), &img::print_16x16); // le mot des autres mesures
    model.values = { {
        { .label = ui::tr(N_("Force")), .value = ui::raw(force_text.data()), .sub = ui::raw(threshold_text.data()), .big = true },
        { .label = ui::tr(N_("Hits")), .value = ui::raw(hits_text.data()), .big = true },
        { .label = ui::tr(N_("Time left")), .value = ui::raw(time_text.data()), .big = true },
    } };
    // Le seuil d'un choc, sous la force : ce qu'il faut dépasser (sensibilité choisie)
    StringViewUtf8Parameters<8> params;
    _("needs %d g").formatted(params, int(co::test_status().threshold_g)).copyToRAM(threshold_text.data(), threshold_text.size());
    update();
    if (again.IsEnabled()) {
        again.SetFocus(); // essai déjà fini (rouvert par la pastille) : « Démarrer » sous la molette
    }
}

void ScreenCollisionTest::update() {
    const co::TestStatus st = co::test_status();
    std::array<char, 128> text {};
    bool values = false;

    // Force : la plus forte poussée des 250 dernières ms (un coup sec dure quelques ms)
    if (ticks_diff(ticks_ms(), force_ms) >= int32_t(force_period_ms) || force_text[0] == '\0') {
        force_ms = ticks_ms();
        const int g = co::take_test_force_g();
        if (st.running) {
            snprintf(text.data(), text.size(), "%d g", g);
        } else {
            strlcpy(text.data(), "--", text.size());
        }
        values |= show(force_text, text.data());
    }

    snprintf(text.data(), text.size(), "%u/%u", unsigned(st.hits), unsigned(st.needed));
    values |= show(hits_text, text.data());

    if (st.running) {
        snprintf(text.data(), text.size(), "%u s", unsigned(st.seconds_left));
    } else {
        strlcpy(text.data(), "--", text.size());
    }
    values |= show(time_text, text.data());
    if (values) {
        mark(hit_card());
    }

    // Le bilan, net : réussi, trop faible (le plus fort et ce qu'il faut), ou pas assez de chocs ; refait s'il change
    Verdict verdict = Verdict::running;
    if (!(st.running || !st.done)) {
        verdict = st.passed ? Verdict::passed : Verdict::failed;
    }
    const uint32_t key = uint32_t(verdict) | uint32_t(st.hits) << 2 | uint32_t(st.needed) << 7 | uint32_t(std::min<int>(st.best_g, 0xffff)) << 12
        | uint32_t(st.best_g < st.threshold_g) << 28;
    if (key != shown_key) {
        shown_key = key;
        StringViewUtf8Parameters<16> params;
        string_view_utf8 message;
        style::Tone tone = style::Tone::warning;
        if (verdict == Verdict::running) {
            message = _("Tap under the nozzle now.");
            tone = style::Tone::neutral;
        } else if (verdict == Verdict::passed) {
            message = _("Good: the collision guard works.\nHits seen: %d.").formatted(params, int(st.hits));
            tone = style::Tone::ok;
        } else if (st.best_g < st.threshold_g) {
            message = _("No hit strong enough.\nStrongest %d g, %d g needed: start again, tap harder.").formatted(params, int(st.best_g), int(st.threshold_g));
        } else {
            message = _("Not enough hits: %d of %d.\nStart again, tapping 1 s apart.").formatted(params, int(st.hits), int(st.needed));
        }
        show_note(*this, model.foot, message_text, message, tone);
    }

    // « Démarrer » : grisé pendant l'essai (rien ne l'arrête) mais il garde la molette (éteint, elle partait sur l'onglet
    // Accueil) ; son clic n'agit pas. Elle le reprend dès qu'il redevient possible. Impression, autre mesure ou assistant
    // (essai fini) : éteint, son toucher dit pourquoi (audit du 22/12, n° 111)
    const bool blocked = marlin_client::is_printing() || measure_running() || calibration_assistant_active();
    again.enable(st.running || !blocked, why_off(measure_running()));
    const bool on = !st.running && !blocked;
    const bool was = model.foot.enabled & 1u;
    if (was != on) {
        model.foot.enabled = on ? uint8_t(model.foot.enabled | 1u) : uint8_t(model.foot.enabled & ~1u);
        mark(foot_button(0));
    }
    if (on && !was) {
        again.SetFocus();
    }
}

void ScreenCollisionTest::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        update();
        break;
    case GUI_event_t::CHILD_CLICK:
        if (reinterpret_cast<uintptr_t>(param) == tag_foot) {
            if (!co::test_status().running && start_collision_test()) {
                update();
            }
            return;
        }
        break;
    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

} // namespace od3d
