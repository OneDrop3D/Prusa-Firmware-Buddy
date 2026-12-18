// OneDrop3D : recopié tel quel dans M1959.cpp, entre computing() et results(), par son #include, à la même place
// (socle-5, T133 : déplacement pur, sans changement de code). Il lit Context de M1959.cpp.
/// OneDrop3D : chiffres du bilan de l'assistant de calibration (calib_assistant_od3d.hpp, numbers_before()) : filtres
/// d'avant et d'après, baisse des vibrations restantes estimées sur le spectre mesuré (même calcul que l'ajustement de
/// Prusa) par rapport à sans filtre et au réglage d'avant
static_assert(od3d::shaper_curve::start_hz == frequency_range.start && od3d::shaper_curve::points == sample_count(frequency_range) && frequency_range.increment == 1);
static void od3d_note_results(const Context &context) {
    using od3d::calib_assistant::set_number;
    constexpr auto test = od3d::calib_registry::Test::input_shaper;
    constexpr int16_t none = od3d::calib_registry::no_value;
    for (uint8_t a = 0; a < 2; ++a) {
        const AxisEnum axis = a == 0 ? X_AXIS : Y_AXIS;
        const vibrate_measure::Spectrum &psd = a == 0 ? context.spectrum_x : context.spectrum_y;
        const input_shaper::AxisConfig &chosen = a == 0 ? context.axis_config_x : context.axis_config_y;
        const bool was_on = a == 0 ? config_store().input_shaper_axis_x_enabled.get() : config_store().input_shaper_axis_y_enabled.get();
        input_shaper::AxisConfig before = config_store().get_input_shaper_axis_config(axis);
        if (!was_on) {
            before.type = input_shaper::Type::null;
        }
        input_shaper::AxisConfig unshaped = chosen;
        unshaped.type = input_shaper::Type::null;
        const float remaining = vibrate_measure::remaining_vibrations_worst(chosen, psd);
        const auto drop = [&](const input_shaper::AxisConfig &reference) {
            return od3d::calib_registry::drop_percent(remaining, vibrate_measure::remaining_vibrations_worst(reference, psd)).value_or(none);
        };
        set_number(test, false, uint8_t(2 * a), int16_t(before.type));
        set_number(test, false, uint8_t(2 * a + 1), was_on ? int16_t(std::lround(before.frequency * 10.f)) : none);
        set_number(test, true, uint8_t(2 * a), int16_t(chosen.type));
        set_number(test, true, uint8_t(2 * a + 1), int16_t(std::lround(chosen.frequency * 10.f)));
        set_number(test, true, uint8_t(4 + a), drop(unshaped));
        set_number(test, true, uint8_t(6 + a), was_on ? drop(before) : none);
    }
}

