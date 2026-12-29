/// @file
#include "accelerometer_od3d.hpp"
#include "force_probe_od3d.hpp" // csv_printf

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <Marlin/src/Marlin.h>
#include <Marlin/src/module/planner.h>
#include <Marlin/src/module/prusa/accelerometer.h>
#include <Marlin/src/module/motion.h>
#include <Marlin/src/module/temperature.h>
#include <mapi/parking.hpp>
#include <timing.h>
#include <async_job/async_job.hpp>
#include <version/version.hpp>
#include <tool_index.hpp>

#include <option/has_local_accelerometer.h>
#include <option/has_remote_accelerometer.h>
#include <option/has_toolchanger.h>
#if HAS_REMOTE_ACCELEROMETER() && HAS_TOOLCHANGER()
    #include <Marlin/src/module/prusa/toolchanger.h>
    #include <variant>
#endif

namespace od3d::accel {

bool take_head() {
#if HAS_REMOTE_ACCELEROMETER() && HAS_TOOLCHANGER()
    // Comme mapi::ensure_tool_with_accelerometer_picked (la première tête au dock calibré, sans levée : Z est déjà
    // monté), mais un échec arrête la mesure au lieu d'un écran rouge
    if (!PhysicalToolIndex::currently_selected_opt()) {
        return prusa_toolchanger.pick_any_tool(tool_return_t::no_return, {}, tool_change_lift_t::no_lift, false);
    }
#endif
    return true;
}

bool move_to(float x, float y, [[maybe_unused]] float speed) {
#if HAS_TOOLCHANGER()
    return mapi::park({ .x = x, .y = y });
#else
    do_blocking_move_to_xy(x, y, speed);
    return !planner.draining();
#endif
}

float measure_height() {
    return std::max(current_position.z, std::min(std::max(Z_SIZE / 2.f, planner.max_printed_z + 5.f), mapi::max_park_z(current_position.z)));
}

bool head_available() {
#if HAS_REMOTE_ACCELEROMETER() && HAS_TOOLCHANGER()
    // pick_any_tool ne prend que les têtes au dock calibré (is_tool_enabled) : sans aucune, Prusa ferait un écran rouge
    return PhysicalToolIndex::currently_selected_opt().has_value() || prusa_toolchanger.get_num_enabled_tools() > 0;
#else
    return true;
#endif
}

bool nozzle_hot(float max_c) {
    const auto hot = [max_c](PhysicalToolIndex tool) {
        return Temperature::degHotend(tool) > max_c || Temperature::degTargetHotend(tool) > max_c;
    };
    if (const auto tool = PhysicalToolIndex::currently_selected_opt()) {
        return hot(*tool);
    }
    for (const PhysicalToolIndex tool : PhysicalToolIndex::all()) {
        if (hot(tool)) {
            return true;
        }
    }
    return false;
}

bool ready() {
#if HAS_REMOTE_ACCELEROMETER() && HAS_TOOLCHANGER()
    // INDX sans tête prise : l'accéléromètre de la tête ne peut pas répondre. Il est dans chaque tête : la mesure en
    // prend une après l'origine (take_head) et le lit alors ; son échec y est signalé comme une mesure ratée
    if (std::holds_alternative<NoTool>(PhysicalToolIndex::currently_selected())) {
        return true;
    }
#endif
    planner.synchronize(); // tête à l'arrêt : seule la pesanteur est mesurée

    // Comme l'assistant input shaper de Prusa (M1959, info_proceed) : la construction recherche la puce si elle
    // n'était pas déjà vue
    PrusaAccelerometer accelerometer;
    if (accelerometer.get_error() != accelerometer::Error::none) {
        return false;
    }

    // Puis quelques échantillons (1 344 par seconde) : une puce débranchée depuis la dernière session passe le
    // contrôle de Prusa, pas celui de la pesanteur
    constexpr uint32_t samples = 64;
    constexpr uint32_t timeout_ms = 300;
    float sum[3] = {};
    uint32_t count = 0;
    accelerometer.clear();
    const uint32_t start = ticks_ms();
    while (count < samples && ticks_ms() - start < timeout_ms) {
        accelerometer::RawAcceleration raw;
        switch (accelerometer.get_sample(raw)) {
        case PrusaAccelerometer::GetSampleResult::ok: {
            const accelerometer::Acceleration a = raw.to_acceleration();
            for (int i = 0; i < 3; ++i) {
                sum[i] += a.val[i];
            }
            ++count;
            break;
        }
        case PrusaAccelerometer::GetSampleResult::error:
            if (accelerometer.get_error() == accelerometer::Error::communication) {
                return false;
            }
            accelerometer.clear(); // file pleine : on continue
            break;
        case PrusaAccelerometer::GetSampleResult::buffer_empty:
            idle(true);
            break;
        }
    }
    return count == samples && gravity_plausible(sum[0] / count, sum[1] / count, sum[2] / count);
}

#if HAS_LOCAL_ACCELEROMETER()
namespace {
    /// Le dernier échec, écrit sur la clé par une autre tâche : une clé muette bloque 25 s, le chien de garde coupe à 4 s
    struct Failure {
        char from[16];
        uint32_t time_ms;
        uint16_t answers;
        Stats stats;
    } failure;
    AsyncJob writer;

    void write_failure() {
        FILE *f = fopen("/usb/OD3D_ACCEL.TXT", "a");
        if (!f) {
            return; // pas de clé
        }
        const Stats &s = failure.stats;
        const auto n = [](uint32_t v) { return static_cast<unsigned long>(v); };
        // Deux appels : 255 caractères au plus chacun
        force_probe::csv_printf(f, "%s %s t=%lums answers=%u/%u samples=%lu overruns=%lu queue_full=%lu restarts=%lu filled=%lu", version::project_version_full,
            failure.from, n(failure.time_ms), unsigned(failure.answers), unsigned(link_reads), n(s.samples), n(s.overruns), n(s.queue_full), n(s.restarts), n(s.filled));
        force_probe::csv_printf(f, " spi_errors=%lu timeouts=%lu poll_gap=%luus pc=0x%08lx read_gap=%luus\n", n(s.spi_errors), n(s.timeouts), n(s.poll_gap_us),
            n(s.poll_gap_pc), n(s.read_gap_us));
        fclose(f);
    }
} // namespace
#endif

void diagnose([[maybe_unused]] const char *from) {
#if HAS_LOCAL_ACCELEROMETER()
    planner.synchronize(); // la suite se fait tête arrêtée
    const Stats stats = PrusaAccelerometer::take_stats(); // avant la session qui suit
    PrusaAccelerometer accelerometer;
    uint16_t good = accelerometer.count_answers(link_reads / 2);
    for (uint16_t i = 0; i < link_reads / 2; ++i) { // étalées : un faux contact tient parfois plusieurs ms
        for (const uint32_t start = ticks_ms(); ticks_ms() - start < 3;) {
            idle(true);
        }
        good += accelerometer.count_answers(1);
    }
    answers = good;
    SERIAL_ECHOLNPAIR("accelerometer: right answers out of 200: ", good);
    if (!writer.is_active()) {
        failure = { .from = {}, .time_ms = ticks_ms(), .answers = good, .stats = stats };
        strlcpy(failure.from, from, sizeof(failure.from));
        writer.issue([](AsyncJobExecutionControl &) { write_failure(); });
    }
#endif
}

} // namespace od3d::accel
