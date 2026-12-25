/// @file
#include "value_editor_od3d.hpp"

#include "frost_od3d.hpp"
#include "gesture_od3d.hpp"
#include "menu_od3d.hpp" // value_width
#include "screen_mpc_od3d.hpp" // MI_OD3D_NUMBER

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <event/knob_event.hpp>
#include <i_window_menu.hpp>
#include <dialog_numeric_input.hpp>
#include <ScreenHandler.hpp>
#include <option/has_touch.h>
#include <sound.hpp>
#include <timing.h>
#include <utility>
#if HAS_TOUCH()
    #include <gui.hpp> // gui_reset_loop_timer
    #include <hw/touchscreen/touchscreen.hpp>
#endif

namespace od3d {

// Ouvert au bout d'une longue chaîne d'événements (toucher d'une ligne WiSpin, pile de l'interface : 6 Ko) : il ne doit
// pas prendre plus de pile que le clavier numérique de Prusa qu'il remplace (UI-15)
static_assert(sizeof(ValueEditor) <= sizeof(DialogNumericInput));

namespace {
    constexpr int32_t live_idle_ms = 30'000; ///< sans réglage, la feuille en direct se ferme : le délai de l'écran de Prusa

    /// Toute la largeur de l'écran à la hauteur de la barre : un doigt posé au bord (x < 16) la règle aussi, et son
    /// balayage ne vaut jamais « Annuler »
    constexpr Rect16 drag_band() {
        return Rect16(0, value_sheet::track().Top(), style::screen_w, value_sheet::track().Height());
    }
} // namespace

Rect16 ValueEditor::row(const IWindowMenu &menu, const IWindowMenuItem &item) {
    return menu.slot_rect(menu.index_to_slot(menu.item_index(&item)).value_or(-1));
}

std::optional<float> ValueEditor::exec(const string_view_utf8 &label, float value, const NumericInputConfig &config, Apply apply, const char *unit, [[maybe_unused]] Rect16 from, float live) {
    std::optional<float> chosen;
    {
        ValueEditor editor(label, value, config, apply, unit, live); // avant que la feuille ne prenne la molette
        loop_until_closed_or_fsm(); // I-01, UI-05 : annulé si Prusa ouvre un écran ou pose une question ; pas pour une étape
        if (editor.accepted) {
            chosen = editor.value;
        } else if (apply && editor.value != value && (!live || editor.cancelled)) {
            apply(value); // annulé : on revient à la valeur de départ
        }
    } // la feuille est détruite : l'écran dessous repeint sa place
    frost::close(); // une liste, un écran non migré : sa place d'une passe, de haut en bas (un écran migré la recompose)
    return chosen;
}

ValueEditor::ValueEditor(const string_view_utf8 &label, float value, const NumericInputConfig &config, Apply apply, const char *unit, float live)
    : ui::Sheet(value_sheet::size, ui::paint<ValueModel, draw_value_editor>, &model)
    , config(config)
    , value(config.clamp(value))
    , live(live)
    , bar_min(live ? std::max(config.min_value, value - live) : config.min_value)
    , bar_max(live ? std::min(config.max_value, value + live) : config.max_value)
    , apply(apply)
    , unit(unit)
    , used_ms(ticks_ms()) {
    // Le nom seul : les libellés des listes G ont souvent une 2e ligne d'explication (« Pas\nBaisse à chaque palier ») ;
    // la feuille n'en montre que la 1re ligne
    model.label = ui::of(label);
    print(model.low, bar_min);
    print(model.high, bar_max);
    show();
}

void ValueEditor::print(std::span<char> out, float v) const {
    // Une valeur qui peut être négative montre son signe (« +0.10 » : le sens d'un décalage, comme le bloc qui l'ouvre)
    const bool signed_value = config.min_value < 0;
    if (config.max_decimal_places == 0) {
        snprintf(out.data(), out.size(), signed_value ? "%+ld" : "%ld", std::lround(v));
    } else {
        snprintf(out.data(), out.size(), signed_value ? "%+.*f" : "%.*f", config.max_decimal_places, v == 0 ? 0.0 : static_cast<double>(v)); // jamais « -0.000 »
    }
}

void ValueEditor::show() {
    const bool special = config.special_value == value;
    model.digits[0] = '\0';
    if (!special) {
        print(model.digits, value);
    }
    model.unit = special ? ui::of(_(config.special_value_str)) : unit ? ui::raw(unit)
                                                                       : ui::of(config.unit_str());
    model.permille = uint16_t(std::lround(fraction() * 1000));
    // Butées, comme step() : un pas de plus ne change plus la valeur
    model.can_lower = config.clamp(std::round(value / config.step - 1) * config.step, -1.0f) != value;
    model.can_raise = config.clamp(std::round(value / config.step + 1) * config.step, 1.0f) != value;
}

void ValueEditor::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP: {
        const auto finger = finger_on(this);
        const uint8_t key = finger ? value_sheet::key_at(*finger) : uint8_t(value_sheet::key_count);
        const uint8_t pressed = key < value_sheet::key_count ? key : ui::no_focus;
        if (const uint32_t now = ticks_ms(); pressed == value_sheet::key_minus || pressed == value_sheet::key_plus) {
            if (pressed != model.pressed) {
                next_ms = now + 500;
                repeats = 0;
            } else if (!apply && ticks_diff(now, next_ms) >= 0) { // appliquée à chaque pas (le stylo descend) : un toucher, un pas
                next_ms = now + 100;
                repeats = uint8_t(std::min(repeats + 1, 20));
                step((pressed == value_sheet::key_plus ? 1 : -1) * (repeats == 20 ? 5 : 1), true); // sans son : en butée, il sonnerait sans fin
            }
        } else if (!finger && model.pressed == ui::no_focus) {
            repeats = 0; // le doigt est levé depuis un tour : son toucher est déjà passé
        }
        if (const uint8_t was = std::exchange(model.pressed, pressed); was != pressed) {
            for (const uint8_t i : { was, pressed }) {
                mark(i < value_sheet::key_count ? value_sheet::key(i) : Rect16()); // vide : rien
            }
        }
        follow_finger();
        if (live && ticks_diff(ticks_ms(), used_ms) > live_idle_ms) {
            close_dialog(); // oubliée ouverte, la molette bougerait la buse pendant toute l'impression ; la valeur reste
            return;
        }
        break;
    }
    case GUI_event_t::KNOB: {
        auto &ctx = *static_cast<GuiEventContext *>(param);
        step(ctx.event.value<gui_event::KnobEvent>().diff);
        ctx.accept();
        return;
    }
    case GUI_event_t::CLICK:
        accepted = true;
        close_dialog();
        return;
    case GUI_event_t::TOUCH_CLICK: {
        if (std::exchange(repeats, uint8_t(0))) {
            return; // le doigt levé après un défilement : pas un pas de plus
        }
        const point_ui16_t at = event_conversion_union { .pvoid = param }.point;
        const uint8_t key = value_sheet::key_at(at);
        if (key == value_sheet::key_minus) {
            step(-1);
        } else if (key == value_sheet::key_plus) {
            step(1);
        } else if (value_sheet::track().Contain(at)) {
            if (!live) { // la bande touche les boutons : à côté d'« Appliquer », le plateau aurait bougé d'un coup
                const Rect16 bar = value_sheet::bar();
                const float f = std::clamp((at.x - bar.Left()) / float(bar.Width()), 0.0f, 1.0f);
                set(bar_min + f * (bar_max - bar_min));
            }
        } else if (key == value_sheet::key_ok) {
            accepted = true;
            close_dialog();
        } else if (key == value_sheet::key_cancel) {
            cancelled = true;
            close_dialog();
        } else {
            break; // au-dessus de la feuille : Annuler (ui::Sheet)
        }
        return;
    }
    default:
        break;
    }
    ui::Sheet::windowEvent(sender, event, param); // appui long : Annuler
}

void ValueEditor::follow_finger() {
#if HAS_TOUCH()
    const auto at = touchscreen.held_point();
    if (!at) {
        dragged = false; // levé, le balayage de ce geste est traité : le suivant (« Annuler ») n'est pas avalé
        return;
    }
    // En direct, le doigt doit aussi être encore sur la barre : quand un doigt se lève et qu'un autre est posé sur un bouton, le
    // tactile donne le second pour le premier, et la valeur sautait au bout de la barre
    if (!drag_band().Contain(touchscreen.held_start()) || (live && !drag_band().Contain(*at))) {
        return;
    }
    gui_reset_loop_timer(); // le doigt est suivi à chaque tour de l'interface, pas toutes les 100 ms (comme la grille)
    const int16_t start_x = touchscreen.held_start().x;
    if (!dragged && std::abs(at->x - start_x) <= gesture::click_max) {
        return; // pas encore un glissement : un toucher reste un toucher (T169a : 9 px près)
    }
    if (live) {
        constexpr int finger_jump = 60; // en un tour : un autre doigt, posé sur la même bande pendant que le premier se levait
        if (dragged && std::abs(at->x - drag_x) > finger_jump) {
            return;
        }
        drag_x = at->x;
        drag_from = dragged ? drag_from : value;
        set(value_sheet::live_drag(drag_from, at->x - start_x, bar_min, bar_max), true);
    } else {
        const Rect16 bar = value_sheet::bar();
        const float f = std::clamp((at->x - bar.Left()) / float(bar.Width()), 0.0f, 1.0f);
        set(bar_min + f * (bar_max - bar_min), true);
    }
    dragged = true;
#endif
}

void ValueEditor::screenEvent(window_t *sender, GUI_event_t event, void *param) {
    const bool swipe = event == GUI_event_t::TOUCH_SWIPE_LEFT || event == GUI_event_t::TOUCH_SWIPE_RIGHT
        || event == GUI_event_t::TOUCH_SWIPE_UP || event == GUI_event_t::TOUCH_SWIPE_DOWN;
    if (swipe && dragged) {
        dragged = false; // fin du glissement sur la barre : la valeur reste
        sound::play(SoundType::encoder_move);
        return;
    }
#if HAS_TOUCH()
    // Un coup rapide parti de la barre finit avant que le doigt soit suivi : un réglage manqué, jamais « Annuler »
    if (swipe && drag_band().Contain(event_conversion_union { .pvoid = param }.point)) {
        return;
    }
#endif
    ui::Sheet::screenEvent(sender, event, param); // balayage à gauche ou à droite : Annuler (ui::Sheet)
}

void ValueEditor::step(int steps, bool quiet) {
    // Comme WiSpin::change() : pas, puis limites de Prusa (et valeur spéciale « Arrêt »/« Auto » au-delà du minimum)
    set(config.clamp(std::round(value / config.step + float(steps)) * config.step, float(steps)), quiet);
}

void ValueEditor::set(float set, bool quiet) {
    used_ms = ticks_ms();
    const float previous = value;
    // audit du 22/12, n° 51 : « Auto » (-1) ne s'arrondit pas au pas, il devenait 0
    value = config.clamp(set == config.special_value ? set : std::round(set / config.step) * config.step);
    if (value == previous) {
        if (!quiet) {
            // Butée : audible aussi hors du mode « Assistance », le seul où blind_alert sonne
            sound::play(sound::get_mode() == SoundMode::assist ? SoundType::blind_alert : SoundType::button_echo);
        }
        return;
    }
    if (!quiet) {
        sound::play(SoundType::encoder_move);
    }
    show();
    mark(value_sheet::keys()); // les chiffres, et « - » ou « + » qui changent d'état en butée
    mark(value_sheet::bar());
    if (apply) {
        apply(value);
    }
}

float ValueEditor::fraction() const {
    if (config.special_value == value || bar_max <= bar_min) {
        return 0;
    }
    return std::clamp((value - bar_min) / (bar_max - bar_min), 0.0f, 1.0f);
}

// ---- Réglage entier (MI_OD3D_NUMBER) : ici, compilé partout ; l'écran du MPC (pas sur l'INDX) et la veille s'en servent ----

MI_OD3D_NUMBER::MI_OD3D_NUMBER(const string_view_utf8 &label, const img::Resource *icon, const char *editor_label, const NumericInputConfig &config, const char *unit, Get get, Set set)
    // Sans icône au constructeur : WI_LAMBDA_LABEL_t réserverait alors à la valeur la place d'une icône
    : WI_LAMBDA_LABEL_t(label, nullptr, is_enabled_t::yes, is_hidden_t::no, [this](const std::span<char> &buffer) {
        snprintf(buffer.data(), buffer.size(), "%u %s", unsigned(shown), this->unit);
    })
    , editor_label(editor_label)
    , config(config)
    , unit(unit)
    , get(get)
    , set(set)
    , shown(uint8_t(~get())) { // différente exprès : Loop() la lit et mesure sa largeur
    SetIconId(icon);
    MI_OD3D_NUMBER::Loop();
}

void MI_OD3D_NUMBER::click(IWindowMenu &menu) {
    if (const auto v = ValueEditor::exec(_(editor_label), get(), config, nullptr, unit, ValueEditor::row(menu, *this))) {
        set(static_cast<uint8_t>(std::lround(config.clamp(*v))));
        Loop();
    }
}

void MI_OD3D_NUMBER::Loop() {
    if (const uint8_t now = get(); now != shown) {
        shown = now;
        std::array<char, GuiDefaults::infoDefaultLen> text;
        printAs(text);
        extension_width = value_width(text.data()); // audit du 22/12, n° 52
        Invalidate(); // toute la ligne : la 2e ligne suit la place de la valeur
    }
}

} // namespace od3d
