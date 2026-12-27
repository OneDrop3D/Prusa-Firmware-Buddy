/// @file
#include "screen_printer_model_od3d.hpp"

#if HAS_PRINTER_VARIANT()

    #include "confirm_od3d.hpp"
    #include "menu_od3d.hpp" // section_tab
    #include "why_od3d.hpp"

    #include <common/data_exchange.hpp>
    #include <common/marlin_vars.hpp>
    #include <common/sys.hpp>
    #include <config_store/store_instance.hpp>
    #include <feature/od3d/calib_assistant_od3d.hpp>
    #include <feature/od3d/led_bar_math_od3d.hpp>
    #if HAS_NOZZLE_CLEANER_LITE()
        #include <feature/od3d/wiper_od3d.hpp>
    #endif
    #include <leds/side_strip_handler.hpp>
    #include <leds/status_leds_handler.hpp>
    #include <marlin_client.hpp>
    #include <option/has_leds.h>
    #include <option/has_side_leds.h>
    #include <ScreenHandler.hpp>
    #include <timing.h>

    #include <bit>

namespace od3d {

namespace {
    using Tag = PrinterModelModel::Tag;
    constexpr uint8_t edition_count = uint8_t(PrinterVariant::_cnt);
    static_assert(edition_count <= PrinterModelModel::max_editions);

    constexpr uint8_t mask(MachinePart part) { return uint8_t(1 << uint8_t(part)); }

    struct Setting {
        MachinePart part;
        bool (*get)();
        bool (*set)(bool); ///< vrai : l'imprimante doit redémarrer
    };
    constexpr Setting settings[] {
    #if HAS_15GT_BELTS()
        { MachinePart::belts, [] { return config_store().belts_15gt_installed.get(); }, [](bool on) {
             calib_assistant::belts_changed();
             return config_store().set_belts_15gt(on); } },
    #endif
    #if HAS_EXPANSION_JOINTS_GEN_2()
            { MachinePart::joints, [] { return config_store().ejg2_installed.get(); }, [](bool on) { config_store().ejg2_installed.set(on); return false; } },
    #endif
    #if HAS_NOZZLE_CLEANER_LITE()
            { MachinePart::brush, [] { return config_store().nozzle_cleaner_lite_installed.get(); }, [](bool on) { config_store().nozzle_cleaner_lite_installed.set(on); wiper::brush_changed(); return false; } },
    #endif
    #if HAS_CHAMBER_VENTS()
            { MachinePart::vent, [] { return config_store().get_vent_control() == VentControl::automatic; }, [](bool on) { config_store().set_vent_control(on ? VentControl::automatic : VentControl::manual); return false; } },
    #endif
    };
    static_assert(std::size(settings) <= PrinterModelModel::max_parts);

    uint8_t fitted() {
        uint8_t parts = 0;
        for (const Setting &s : settings) {
            parts |= s.get() ? mask(s.part) : 0;
        }
        return parts;
    }

    /// Les pièces d'un modèle, comme variant_features (printer_variant) : aucune, l'aération seule (CORE One+), toutes
    constexpr uint8_t parts_of(uint8_t edition) {
        uint8_t all = 0;
        for (const Setting &s : settings) {
            all |= mask(s.part);
        }
        return edition == 0 ? 0 : edition + 1 == edition_count ? all
                                                               : mask(MachinePart::vent);
    }

    constexpr uint8_t edition_of(uint8_t parts) {
        uint8_t e = 0;
        while (e + 1 < edition_count && (parts & ~parts_of(e))) {
            ++e;
        }
        return e;
    }

    /// Une pièce, puis la suivante : on les voit s'ajouter
    constexpr int32_t next_part_ms = 110;

    // Le passage : l'ancienne machine se montre, chaque pièce neuve laisse lire son nom, la machine finie reste à l'écran
    constexpr int32_t before_ms = 600, part_ms = 900, hold_ms = 2600;
    static_assert(std::size(ui_sounds::pass_print) * ui_sounds::pass_note_ms == printer_model_page::pass_ms, "la mélodie finit quand le trait arrive en haut");
    static_assert(ui_sounds::pass_parts == PrinterModelModel::max_parts);
} // namespace

PrinterVariant fitted_printer_variant() {
    return PrinterVariant(edition_of(fitted()));
}

ScreenPrinterModel::ScreenPrinterModel()
    : ScreenPrinterModel(std::make_index_sequence<PrinterModelModel::tag_count>()) {}

template <size_t... I>
ScreenPrinterModel::ScreenPrinterModel(std::index_sequence<I...>)
    : ui::PageScreen(true, ui::paint<PrinterModelModel, draw_printer_model>, &model, &model.chrome, style::page_area)
    , header(this, _("Model"), true)
    , zones { ui::Zone(this, I == Tag::tag_apply ? printer_model_page::apply : I < Tag::tag_part ? printer_model_page::edition(I, edition_count)
                                                                                                 : printer_model_page::part(I - Tag::tag_part),
          I)... }
    , tabs(this, section_tab())
    , stored(fitted())
    , wanted(stored) {
    model.edition_count = edition_count;
    for (uint8_t i = 0; i < edition_count; ++i) {
        model.editions[i] = printer_variant_names[PrinterVariant(i)];
    }
    for (const Setting &s : settings) {
        model.parts[model.part_count++] = s.part;
    }
    model.on = stored;
    model.edition = edition_of(stored);
    for (uint8_t i = 0; i < PrinterModelModel::tag_count; ++i) {
        if ((i < Tag::tag_part && i >= edition_count) || (i >= Tag::tag_part + model.part_count && i != Tag::tag_apply)) {
            zones[i].Hide(); // un modèle à deux éditions, une pièce qui n'existe pas
        }
    }
    zones[Tag::tag_edition + model.edition].SetFocus();
}

void ScreenPrinterModel::want(uint8_t parts) {
    if (parts == wanted) {
        return;
    }
    wanted = parts;
    step_ms = ticks_ms() - next_part_ms; // la première tout de suite
    if (const uint8_t edition = edition_of(parts); edition != model.edition) {
        for (const uint8_t e : { model.edition, edition }) {
            mark(style::with_ring(printer_model_page::edition(e, edition_count)));
        }
        model.edition = edition;
        mark(printer_model_page::name);
    }
    if (const bool changed = parts != stored; changed != model.changed) {
        model.changed = changed;
        mark(style::with_ring(printer_model_page::apply));
    }
    step();
}

void ScreenPrinterModel::step() {
    if (model.on == wanted || ticks_diff(ticks_ms(), step_ms) < next_part_ms) {
        return;
    }
    step_ms = ticks_ms();
    for (uint8_t i = 0; i < model.part_count; ++i) {
        if (const uint8_t b = mask(model.parts[i]); (model.on ^ wanted) & b) {
            model.on ^= b;
            mark(printer_model_page::part(i));
            mark(printer_model_page::part_in(printer_model_page::drawing, model.parts[i]));
            return;
        }
    }
}

void ScreenPrinterModel::apply() {
    if (!model.changed) { // « Voir l'animation » : tout le chemin, rien n'est enregistré
        ScreenPrinterPass::open(0, parts_of(edition_count - 1), false);
        return;
    }
    if (marlin_vars().is_processing.get()) {
        show_notice(_(ui::why::busy), true);
        return;
    }
    if ((stored ^ wanted) & mask(MachinePart::belts)) {
        StringViewUtf8Parameters<20> params;
        if (!confirm_composed(_("Switch to %s? The belts change the X and Y scale: the printer restarts, then calibrates its homing again. Check only the parts you fitted.").formatted(params, model.editions[model.edition]), style::Tone::warning, N_("Apply"), N_("Not now"))) {
            return;
        }
    }
    bool restart = false;
    {
        const auto transaction = config_store().get_backend().transaction_guard();
        for (const Setting &s : settings) {
            if ((stored ^ wanted) & mask(s.part)) {
                restart |= s.set(wanted & mask(s.part));
            }
        }
    }
    if (restart) { // tout de suite aussi : une impression lancée du réseau pendant le passage empêcherait le redémarrage
        marlin_client::gcode_printf("M92 X%f Y%f", double(get_steps_per_unit_x()), double(get_steps_per_unit_y()));
    }
    ScreenPrinterPass::open(stored, wanted, restart);
}

void ScreenPrinterModel::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        step();
        if (const bool can = !marlin_client::is_printing(); can != model.can_apply) {
            model.can_apply = can;
            zones[Tag::tag_apply].enable(can, ui::why::printing);
        }
        break;

    case GUI_event_t::CHILD_CLICK: {
        const uint8_t tag = uint8_t(reinterpret_cast<uintptr_t>(param));
        if (tag == Tag::tag_apply) {
            apply();
        } else if (tag < Tag::tag_part) {
            want(parts_of(tag));
        } else if (tag < Tag::tag_part + model.part_count) {
            want(wanted ^ mask(model.parts[tag - Tag::tag_part]));
        }
        return;
    }

    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

// ---- Le passage ----

void ScreenPrinterPass::open(uint8_t before_, uint8_t after_, bool restart_) {
    before = before_;
    after = after_;
    restart = restart_;
    open_screen<ScreenPrinterPass>();
}

ScreenPrinterPass::ScreenPrinterPass()
    : ui::PageScreen(false, ui::paint<PrinterPassModel, draw_printer_pass>, &model, &model.chrome)
    , zone(this, printer_model_page::pass_text, 0)
    , since_ms(ticks_ms()) {
    ClrMenuTimeoutClose();
    model.before = printer_variant_names[PrinterVariant(edition_of(before))];
    model.after = printer_variant_names[PrinterVariant(edition_of(after))];
    model.on_before = before;
    model.on_after = after;
    model.restart = restart;
    zone.SetFocus();
}

ScreenPrinterPass::~ScreenPrinterPass() {
    #if HAS_LEDS()
    leds::StatusLedsHandler::instance().release();
    #endif
}

void ScreenPrinterPass::go(Rect16 changed, ui_sounds::PassCue cue, uint8_t light, uint32_t light_ms) {
    since_ms = ticks_ms();
    mark(changed);
    ui_sounds::play(cue);
    #if HAS_SIDE_LEDS()
    // L'enceinte, en pour cent de la luminosité réglée (0 : elle reste éteinte) ; une couleur provisoire de Prusa, qui revient seule
    auto &strip = leds::SideStripHandler::instance();
    strip.set_custom_color(leds::ColorRGBW(0, 0, 0, uint8_t(strip.get_max_brightness() * light / 100)), 2 * printer_model_page::pass_ms, light_ms);
    #endif
    #if HAS_LEDS()
    // La barre sous l'écran, si elle est permise et n'a rien à dire (un avertissement garde son signal)
    if (auto &bar = leds::StatusLedsHandler::instance(); bar.get_active() && bar.current_animation() == leds::StateAnimation::Idle) {
        const led_bar::Rgb tint = led_bar::led_colour((model.done ? style::tone_color(style::Tone::ok) : style::accent).raw);
        bar.set_custom_animation(leds::ColorRGBW(uint8_t(tint >> 16), uint8_t(tint >> 8), uint8_t(tint)), model.done ? leds::AnimationType::Solid : leds::AnimationType::Pulsing, part_ms);
    }
    #endif
}

void ScreenPrinterPass::windowEvent(window_t *, GUI_event_t event, void *) {
    // Ni retour, ni balayage : il se ferme seul. Un toucher finit le mouvement en cours (motion::finish) : le temps suivant part
    if (event != GUI_event_t::LOOP || IsInvalid()) {
        return;
    }
    using ui_sounds::PassCue;
    if (!started) {
        started = true;
        go({}, PassCue::start, 0, before_ms);
        return;
    }
    const int32_t spent = ticks_diff(ticks_ms(), since_ms);
    if (!model.rising) {
        if (spent >= before_ms) {
            model.rising = true;
            go(printer_model_page::pass_area, PassCue::print, 40, printer_model_page::pass_ms);
        }
        return;
    }
    if (model.done) {
        if (spent >= hold_ms) {
            if (restart && !marlin_client::is_printing()) {
                data_exchange::set_thumb_guard(false); // redémarrage voulu, pas un plantage (audit du 25/12, B10)
                sys_reset();
            }
            Screens::Access()->close_screen();
        }
        return;
    }
    if (spent < (model.lit ? part_ms : motion::slow) || motion::moving(moves().who, printer_model_page::pass_area)) { // parti, puis arrivé
        return;
    }
    for (uint8_t i = 0; i < PrinterModelModel::max_parts; ++i) {
        if (const uint8_t b = uint8_t(1 << i); model.fresh() & ~model.lit & b) {
            const auto step = uint8_t(std::popcount(model.lit));
            model.lit |= b;
            model.mounting = MachinePart(i);
            mark(printer_model_page::pass_text);
            go(printer_model_page::burst(model.mounting), PassCue(uint8_t(PassCue::part) + step), uint8_t(50 + 10 * step), 80);
            return;
        }
    }
    model.mounting = MachinePart::count;
    model.done = true;
    go(printer_model_page::pass_area, PassCue::ready, 100, motion::slow);
}

} // namespace od3d

#endif
