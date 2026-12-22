/// @file
#include "usb_ahead_od3d.hpp"

#include <FreeRTOS.h>
#include <task.h>
#include <buddy/fatfs.h>
#include <diskio.h>
#include <common/heap.h>
#include <marlin_client.hpp>
#include <timing.h>
#include <transfers/monitor.hpp>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdlib>
#include <cstring>

namespace od3d::usb_ahead {

namespace {

    constexpr size_t bytes = 4 * FF_MAX_SS; ///< 8 secteurs : deux fois plus de tas pour ~15 % de mieux (estimé)
    constexpr uint32_t most = 8;
    constexpr size_t reserve = 8 * 1024; ///< bloc rendu en quelques dizaines de ms, jamais pris pendant un envoi

    std::atomic<TaskHandle_t> owner { nullptr };
    std::atomic<uint32_t> changes { 0 };

    // Le reste n'est lu et écrit que par owner
    uint8_t *data = nullptr;
    uint32_t packet = 0; ///< secteurs dans data : une puissance de deux
    uint32_t first = 0;
    uint32_t held = 0; ///< secteurs lus dans data, à partir de first
    uint32_t held_changes = 0; ///< changes avant leur lecture
    uint32_t last = 0; ///< dernier secteur demandé

    std::atomic<TaskHandle_t> sliced { nullptr }; ///< tâche du Slice
    uint32_t slice_start_us = 0, slice_us = 0;

    /// Fin de la partition : au-delà, la clé refuserait la demande et son pilote la redémarrerait
    uint32_t volume_end() {
        const FATFS &fs = USBHFatFS;
        return fs.fs_type ? fs.database + (fs.n_fatent - 2) * fs.csize : 0; // 0 : montage en cours, ses mesures sont fausses
    }

} // namespace

Scope::Scope(std::span<uint8_t> buffer) {
    own = buffer.size() < 2 * FF_MAX_SS;
    if (marlin_client::is_printing() || transfers::Monitor::instance.id().has_value() || (own && xPortGetFreeHeapSize() < bytes + reserve)) {
        return;
    }
    TaskHandle_t nobody = nullptr;
    if (!owner.compare_exchange_strong(nobody, xTaskGetCurrentTaskHandle())) {
        return;
    }
    data = own ? static_cast<uint8_t *>(malloc_fallible(bytes)) : buffer.data();
    packet = std::bit_floor(std::min<uint32_t>(most, (own ? bytes : buffer.size()) / FF_MAX_SS));
    held = 0;
    last = 0;
    active = data != nullptr;
    if (!active) {
        owner = nullptr;
    }
}

Scope::~Scope() {
    if (active) {
        if (own) {
            free(data);
        }
        data = nullptr;
        owner = nullptr; // en dernier : une autre tâche peut prendre la place aussitôt
    }
}

Slice::Slice(uint32_t us) {
    slice_start_us = ticks_us();
    slice_us = us;
    sliced = xTaskGetCurrentTaskHandle();
}

Slice::~Slice() {
    sliced = nullptr;
}

std::optional<int> read(uint8_t *buff, uint32_t sector, uint32_t count, Fetch fetch) {
    if (count != 1 || buff != USBHFatFS.win || owner.load() != xTaskGetCurrentTaskHandle()) {
        return std::nullopt;
    }
    const bool follows = sector == last + 1;
    last = sector;
    const uint32_t now = changes.load(); // avant la lecture : une écriture pendant qu'elle dure la rend caduque
    if (held_changes != now || sector < first || sector - first >= held) {
        held = 0;
        const uint32_t end = volume_end();
        const uint32_t n = sector < end ? std::min(packet - sector % packet, end - sector) : 0;
        if (!follows || n < 2) {
            return std::nullopt;
        }
        if (const int res = fetch(data, sector, n); res != RES_OK) {
            return res;
        }
        first = sector;
        held = n;
        held_changes = now;
    }
    memcpy(buff, data + (sector - first) * FF_MAX_SS, FF_MAX_SS);
    return RES_OK;
}

void forget() {
    ++changes;
}

} // namespace od3d::usb_ahead

/// ff.c, dir_read() : une autre tâche (f_unlink vérifie qu'un dossier est vide) n'est jamais arrêtée
extern "C" int ff_dir_pause() {
    using namespace od3d::usb_ahead;
    return sliced.load() == xTaskGetCurrentTaskHandle() && ticks_us() - slice_start_us >= slice_us;
}
