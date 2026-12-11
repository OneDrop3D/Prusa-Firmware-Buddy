// OneDrop3D : recopié tel quel dans M1959.cpp, entre check_result() et computing(), par son #include, à la même place
// (socle-5, T133 : déplacement pur, sans changement de code). Il lit FrequencyRangeSpectrum et frequency_range de M1959.cpp.
/// OneDrop3D : même filtre et même fréquence que find_best_shaper de Prusa (M958.cpp), en ~0,3 s par axe au lieu de ~45 (estimation)
static input_shaper::AxisConfig od3d_find_best_shaper(const vibrate_measure::FindBestShaperProgressHook &progress_hook, const FrequencyRangeSpectrum &psd, input_shaper::AxisConfig default_config) {
    std::array<od3d::shaper_fit::Point, sample_count(frequency_range)> points;
    for (size_t i = 0; i < points.size(); ++i) {
        const vibrate_measure::FrequencyGain fg = psd.get(i);
        points[i] = { fg.frequency, fg.gain };
    }
    const auto make_pulses = [](input_shaper::Type type, float frequency, const input_shaper::AxisConfig &config) {
        const input_shaper::Shaper shaper = input_shaper::get(config.damping_ratio, frequency, config.vibration_reduction, type);
        od3d::shaper_fit::Pulses pulses;
        static_assert(INPUT_SHAPER_MAX_PULSES >= std::tuple_size_v<decltype(pulses.a)>);
        std::copy_n(shaper.a, pulses.a.size(), pulses.a.begin());
        std::copy_n(shaper.t, pulses.t.size(), pulses.t.begin());
        pulses.num_pulses = shaper.num_pulses;
        return pulses;
    };
    return od3d::shaper_fit::find_best_shaper(points, default_config, make_pulses, [&](input_shaper::Type type, float progress) {
        return progress_hook(type, progress).has_value();
    });
}

