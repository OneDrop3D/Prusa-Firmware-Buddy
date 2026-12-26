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
    #include <marlin_client.hpp>
    #include <ScreenHandler.hpp>
    #include <timing.h>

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
        { MachinePart::belts, [] { return config_store().belts_15gt_installed.get(); }, [](bool on) { return config_store().set_belts_15gt(on); } },
    #endif
    #if HAS_EXPANSION_JOINTS_GEN_2()
            { MachinePart::joints, [] { return config_store().ejg2_installed.get(); }, [](bool on) { config_store().ejg2_installed.set(on); return false; } },
    #endif
    #if HAS_NOZZLE_CLEANER_LITE()
            { MachinePart::brush, [] { return config_store().nozzle_cleaner_lite_installed.get(); }, [](bool on) { config_store().nozzle_cleaner_lite_installed.set(on); return false; } },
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
    /// La machine finie reste à l'écran
    constexpr int32_t hold_ms = 1200;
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
        if ((i < Tag::tag_part && i >= edition_count) || (i >= Tag::tag_part + model.part_count)) {
            zones[i].Hide(); // un modèle à deux éditions, une pièce qui n'existe pas ; « Appliquer » attend un changement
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
        ui::Zone &button = zones[Tag::tag_apply];
        if (!changed && button.IsFocused()) {
            zones[Tag::tag_edition + model.edition].SetFocus();
        }
        changed ? button.Show() : button.Hide();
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
    if (marlin_vars().is_processing.get()) {
        show_notice(_(ui::why::busy), true);
        return;
    }
    if ((stored ^ wanted) & mask(MachinePart::belts)) {
        StringViewUtf8Parameters<20> params;
        if (!confirm(_("Switch to %s? The belts change the X and Y scale: the printer restarts, then calibrates its homing again. Check only the parts you fitted.").formatted(params, model.editions[model.edition]), style::Tone::warning, ui::tr(N_("Apply")), ui::tr(N_("Cancel")))) {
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
    , zone(this, printer_model_page::pass_name, 0)
    , since_ms(ticks_ms()) {
    ClrMenuTimeoutClose();
    model.before = printer_variant_names[PrinterVariant(edition_of(before))];
    model.after = printer_variant_names[PrinterVariant(edition_of(after))];
    model.on_before = before;
    model.on_after = after;
    zone.SetFocus();
}

void ScreenPrinterPass::windowEvent(window_t *, GUI_event_t event, void *) {
    // Ni retour, ni balayage : deux secondes, puis il se ferme seul
    if (event != GUI_event_t::LOOP || IsInvalid()) {
        return;
    }
    if (!model.rising) {
        model.rising = true;
        since_ms = ticks_ms();
        mark(printer_model_page::pass_area);
    } else if (!model.done) {
        if (ticks_diff(ticks_ms(), since_ms) > motion::slow && !motion::moving(moves().who, printer_model_page::pass_area)) { // parti, puis arrivé
            model.done = true;
            since_ms = ticks_ms();
            mark(printer_model_page::pass_name);
        }
    } else if (ticks_diff(ticks_ms(), since_ms) >= hold_ms) {
        if (restart) {
            data_exchange::set_thumb_guard(false); // redémarrage voulu, pas un plantage (audit du 25/12, B10)
            sys_reset();
        }
        Screens::Access()->close_screen();
    }
}

} // namespace od3d

#endif
