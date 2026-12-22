/// @file
#include "led_bar_od3d.hpp"
#include "menu_items_od3d.hpp"
#include "op_status_gui_od3d.hpp"
#include "spool_draw.hpp"
#include "widgets_od3d.hpp"

#include <common/filament_to_load.hpp>
#include <common/gcode/gcode_info.hpp>
#include <common/marlin_vars.hpp>
#include <feature/od3d/led_bar_math_od3d.hpp>
#include <feature/od3d/pause_reason_od3d.hpp>
#include <feature/od3d/store_od3d.hpp>
#include <filament.hpp>
#include <i18n.h>
#include <leds/status_leds_handler.hpp>
#include <option/has_light_dimming.h>
#include <option/has_mmu2.h>
#include <timing.h>
#include <tool_index.hpp>
#if HAS_LIGHT_DIMMING()
    #include <feature/light_dimming/light_dimmer.hpp>
#endif
#if HAS_MMU2()
    #include <feature/prusa/MMU2/mmu2_mk4.h>
#endif

#include <algorithm>

namespace od3d::led_bar {

namespace {

    using Phase = PhasesLoadUnload;
    using op_status::no_slot;

    Path path; ///< l'opération en cours
    bool busy = false;
    uint8_t leaving = no_slot; ///< la bobine dans la buse au début de l'opération : Prusa l'oublie pendant
    bool nozzle_heats = false, bed_heats = false;
    Bar shown {};
    uint32_t ours_ms = 0; ///< dernière image d'une scène à nous

    Rgb rgb_of(FilamentType type) {
        if (!type) {
            return led_colour(spool::tint::grey.raw); // pas de matière connue : un blanc neutre
        }
        const FilamentTypeParameters params = type.parameters();
        // La couleur que l'écran donne à cette bobine (Slot::read) : la sienne, sinon celle de sa matière
        return led_colour((params.color.has_value() ? *params.color : spool::default_color(params.name.data())).raw);
    }

    /// La couleur de la bobine slot, relue une fois par seconde : les réglages passent par un verrou
    Rgb slot_rgb(uint8_t slot, uint32_t now_ms) {
        static uint8_t read_slot = no_slot;
        static uint32_t read_ms = 0;
        static Rgb rgb = 0;
        if (slot != read_slot || now_ms - read_ms >= 1000) {
            read_slot = slot;
            read_ms = now_ms;
            rgb = rgb_of(slot < VirtualToolIndex::count ? FilamentType::for_tool(VirtualToolIndex::from_raw(slot)) : filament::get_type_to_load());
        }
        return rgb;
    }

    uint8_t slot_in_nozzle() {
        const auto tool = VirtualToolIndex::currently_selected_opt();
        return tool ? tool->to_raw() : no_slot;
    }

    /// La bobine qui entre : celle de la demande de nos écrans, sinon celle que le MMU va chercher (un T du fichier)
    uint8_t arriving(const op_status::Sample &op) {
        if (op.slot != no_slot && op.action != op_status::Action::unload) {
            return op.slot;
        }
#if HAS_MMU2()
        if (MMU2::mmu2.Enabled()) {
            return MMU2::mmu2.get_tool_change_tool();
        }
#endif
        return no_slot; // la matière choisie au début du chargement
    }

    struct Step {
        Move move;
        uint8_t percent;
    };

    Step step_of(Phase phase, uint8_t progress) {
#if HAS_MMU2()
        const bool mmu = MMU2::mmu2.Enabled();
#else
        constexpr bool mmu = false;
#endif
        switch (phase) {
        case Phase::WaitingTemp_stoppable:
        case Phase::WaitingTemp_unstoppable:
            return { Move::heat, 0 };
        case Phase::Ramming_stoppable:
        case Phase::Ramming_unstoppable:
            return mmu ? Step { Move::ram, step_percent(progress, 1, 4) } : Step { Move::out, progress }; // 2e étape des 4 du déchargement
        case Phase::Unloading_stoppable:
        case Phase::Unloading_unstoppable:
            return { mmu ? Move::to_finda_back : Move::out, progress };
        case Phase::Inserting_stoppable:
        case Phase::Inserting_unstoppable:
        case Phase::LoadingToGears_stoppable:
        case Phase::LoadingToGears_unstoppable:
            return { Move::in, progress };
        case Phase::Loading_stoppable:
        case Phase::Loading_unstoppable:
            return mmu ? Step { Move::to_nozzle, step_percent(progress, 5, 6) } : Step { Move::in, progress }; // la dernière des 6 du chargement
        case Phase::Purging_stoppable:
        case Phase::Purging_unstoppable:
            return { Move::purge, progress };
#if HAS_MMU2()
        case Phase::MMU_UnloadingToFinda:
        case Phase::MMU_UnloadingFilament:
            return { Move::to_finda_back, 0 };
        case Phase::MMU_UnloadingToPulley:
        case Phase::MMU_RetractingFromFinda:
            return { Move::to_pulley_back, 0 };
        case Phase::MMU_FeedingToFinda:
            return { Move::to_finda, 0 };
        case Phase::MMU_FeedingToBondtech:
        case Phase::MMU_LoadingFilament:
            return { Move::to_gears, 0 };
        case Phase::MMU_FeedingToFSensor:
        case Phase::MMU_FeedingToNozzle:
            return { Move::to_sensor, 0 };
#endif
        default:
            return { Move::hold, 0 };
        }
    }

    /// La chauffe la moins avancée, de la buse et du plateau ; faux : rien à attendre
    bool read_heat(uint8_t &part) {
        auto &vars = marlin_vars();
        const auto nozzle = nozzle_shown();
        const int temp = int(nozzle.temp), bed = int(vars.temp_bed.get()), bed_target = int(vars.target_bed.get());
        const int target = int(nozzle.target);
        nozzle_heats = heats(nozzle_heats, temp, target);
        bed_heats = heats(bed_heats, bed, bed_target);
        part = std::min(nozzle_heats ? heat_part(temp, target) : uint8_t(255), bed_heats ? heat_part(bed, bed_target) : uint8_t(255));
        return nozzle_heats || bed_heats;
    }

    bool enabled() {
        return od3d_store().od3d_led_bar.get();
    }

    leds::ColorRGBW to_led(Rgb c) {
        return { uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c) };
    }

} // namespace

bool shows(PhasesLoadUnload phase) {
    return enabled() && op_status::need_of(phase) == op_status::Need::none;
}

bool waits(std::optional<PhasesLoadUnload> phase) {
    const bool asks = phase && op_status::need_of(*phase) != op_status::Need::none;
    return (asks || pause_reason::shown() == pause_reason::Reason::mmu_silent) && enabled();
}

Frame frame(std::span<const leds::ColorRGBW, 3> prusa) {
    using State = leds::StateAnimation;
    Frame out { .bar = { prusa[0], prusa[1], prusa[2] }, .bed = prusa[1] };
    auto &handler = leds::StatusLedsHandler::instance();

    const op_status::Sample &op = op_status::now();
    if (op.active && !busy) {
        path = {};
    } else if (!op.active) {
        leaving = slot_in_nozzle();
    }
    busy = op.active;

    Scene scene;
    if (enabled() && handler.get_active() && !from_gcode) {
        const State state = handler.current_animation();
        Facts f {
            .signal = state == State::Warning || state == State::Error || state == State::PowerPanic || state == State::PowerUp,
            .busy = busy && op.need == op_status::Need::none,
            .printing = state == State::Printing && !GCodeInfo::getInstance().is_od3d_stylo(), // un stylo : le bleu de Prusa
            .percent = marlin_vars().sd_percent_done.get(),
        };
        if (f.busy) {
            const Step step = step_of(Phase(op.phase), op.progress);
            f.op = path.feed(step.move, step.percent);
        }
        f.heating = read_heat(f.heat);
        scene = choose(f);
    }
    const uint32_t now_ms = ticks_ms();
    if (scene.show == Show::none) {
        Bar theirs {};
        for (uint8_t i = 0; i < theirs.size(); ++i) {
            theirs[i] = Rgb(prusa[i].r) << 16 | Rgb(prusa[i].g) << 8 | prusa[i].b;
        }
        shown = leave(shown, theirs, now_ms - ours_ms); // la prochaine scène part de ce qu'on voit
        for (uint8_t i = 0; i < shown.size(); ++i) {
            out.bar[i] = to_led(shown[i]);
        }
        out.bed = out.bar[1];
        return out;
    }
    ours_ms = now_ms;

    const Rgb filament = slot_rgb(busy && path.way() == Path::Way::in ? arriving(op) : leaving, now_ms);
    uint8_t level = 255;
#if HAS_LIGHT_DIMMING()
    level = buddy::LightDimmer::instance().brightness(255, buddy::DimDuringAlerts::yes);
#endif
    shown = ease(shown, paint(scene, filament, now_ms));
    for (uint8_t i = 0; i < shown.size(); ++i) {
        out.bar[i] = to_led(scale(shown[i], level));
    }
    const Rgb bed = scale(scene_colour(scene, filament), scene.show == Show::printing ? uint8_t(print_level * level / 255) : level);
    const uint8_t white = white_of(bed);
    out.bed = to_led(white ? scale(bed, 170) : bed); // deux tiers et la voie blanche : le même total qu'avant
    out.bed.w = white;
    return out;
}

} // namespace od3d::led_bar

namespace od3d {

namespace {
    constexpr const char *led_bar_items[] = { N_("Filament color"), N_("Like Prusa") };
}

MI_LED_BAR::MI_LED_BAR()
    : MenuItemSwitch(_("Bar animations\nBelow the display"), led_bar_items, od3d_store().od3d_led_bar.get() ? 0 : 1) {}

bool MI_LED_BAR::on_item_selected(const OnItemSelectedArgs &args) {
    od3d_store().od3d_led_bar.set(args.new_index == 0);
    return MenuItemSwitch::on_item_selected(args);
}

} // namespace od3d
