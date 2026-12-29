#pragma once

#include <algorithm>
#include <optional>
#include <atomic>
#include <utility>
#include <device/hal.h>
#include <device/board.h>
#include <device/peripherals.hpp>
#include <freertos/timing.hpp>
#include <Pin.hpp>
#include <utils/atomic_circular_queue.hpp>
#include <timing.h>
#include <bsod.h>
#include <lis2dh12_reg.h>
#include <accelerometer/common_structs.hpp>
#include <feature/od3d/accelerometer_od3d.hpp> // OneDrop3D: Stats, missing_samples()

#include <option/rtt_metrics_enabled.h>
#if RTT_METRICS_ENABLED()
    #include <rtt_metrics_segger/peripheries_metrics.hpp>
#endif

/**
 * LIS2DH12Poller uses a timer and SPI DMA transfer to periodically check for a
 * new samples from the LIS2DH12 accelerometer. The samples are stored in an
 * internal queue and can be read by the user.
 *
 * This class substitutes the internal accelerometer FIFO which seems to be
 * unreliable.
 */
class LIS2DH12Poller {

    enum class Request {
        none,
        status,
        sample
    };

    SPI_HandleTypeDef *spi;
    buddy::hw::OutputPin chip_select;
    TIM_HandleTypeDef *polling_timer;
    stmdev_ctx_t stlib_context = {};

    std::atomic<bool> is_running;

    std::atomic<Request> pending_request = Request::none;
    uint8_t dma_buffer[7];

    uint32_t start_time = 0;
    std::atomic<bool> hw_good_flag = false;
    std::atomic<uint32_t> lost_samples = 0; ///< OneDrop3D: counted, a flag at Prusa; only those not replaced (store_sample())
    std::atomic<uint32_t> total_sample_count = 0;
    std::atomic<uint32_t> spi_error_count = 0;

    // OneDrop3D: polling ISR and SPI ISR (same priority), except stats.timeouts, stats.read_gap_us and last_read_us (measuring task)
    od3d::accel::Stats stats;
    std::atomic<bool> measuring = false; ///< a session is running: only then is stats written
    std::atomic<uint32_t> session_samples = 0; ///< since clear()
    std::atomic<uint32_t> filled_samples = 0; ///< since clear()
    std::atomic<uint32_t> last_sample_us = 0;
    uint32_t last_poll_us = 0;
    uint32_t last_read_us = 0;
    accelerometer::RawAcceleration previous_sample = {};
    uint8_t stuck_polls = 0;
    uint8_t restarts_in_row = 0;
    bool overrun = false;
    bool restarted = false;

    /// OneDrop3D: 95 ms at 1344 Hz, 32 (24 ms) at Prusa
    AtomicCircularQueue<accelerometer::RawAcceleration, unsigned, 128> sample_queue;

    void put_sample(const accelerometer::RawAcceleration &sample) {
        if (!sample_queue.enqueue(sample)) {
            ++lost_samples;
            stats.queue_full += measuring;
        }
        ++total_sample_count;
        ++session_samples;
        stats.samples += measuring;
    }

    /// OneDrop3D: the samples missing before this one are replaced by the previous one, so that the rhythm and the sampling rate stay
    /// right; too many of them (od3d::accel::fill_allowed()) are lost and the measurement fails
    void store_sample(const accelerometer::RawAcceleration &sample) {
        const uint32_t now = ticks_us();
        if (overrun || restarted) {
            const uint32_t missing = od3d::accel::missing_samples(now - last_sample_us, overrun);
            if (od3d::accel::fill_allowed(missing, filled_samples, session_samples)) {
                for (uint32_t i = 0; i < missing; ++i) {
                    put_sample(previous_sample);
                }
                filled_samples += missing;
                if (measuring) {
                    stats.filled += missing;
                }
            } else {
                lost_samples += missing;
            }
            overrun = restarted = false;
        }
        restarts_in_row = 0;
        last_sample_us = now;
        previous_sample = sample;
        put_sample(sample);
    }

    /// OneDrop3D: a session could not talk to the chip in time
    void timed_out_session() {
        hw_good_flag = false;
        ++stats.timeouts;
    }

    void note_read() {
        const uint32_t now = ticks_us();
        if (measuring) {
            stats.read_gap_us = std::max(stats.read_gap_us, now - last_read_us);
        }
        last_read_us = now;
    }

    static int32_t write_reg(void *handle, uint8_t reg, const uint8_t *bufp, uint16_t len) {
        auto poller = static_cast<LIS2DH12Poller *>(handle);
        reg &= ~0b10000000; // Clear RW bit to force write command
        reg |= 0b01000000; // Set MS bit to force multiple command
        poller->chip_select.write(buddy::hw::Pin::State::low);
        HAL_StatusTypeDef reg_stat = HAL_SPI_Transmit(poller->spi, &reg, 1, 1000);
        HAL_StatusTypeDef data_stat = HAL_SPI_Transmit(poller->spi, (uint8_t *)bufp, len, 1000);
        poller->chip_select.write(buddy::hw::Pin::State::high);
        return reg_stat == HAL_OK && data_stat == HAL_OK ? 0 : -1;
    }

    static int32_t read_reg(void *handle, uint8_t reg, uint8_t *bufp, uint16_t len) {
        auto poller = static_cast<LIS2DH12Poller *>(handle);
        reg |= 0b11000000; // Set RW and MS bit to force read command and multiple command
        poller->chip_select.write(buddy::hw::Pin::State::low);
        HAL_StatusTypeDef reg_stat = HAL_SPI_Transmit(poller->spi, &reg, 1, 1000);
        HAL_StatusTypeDef data_stat = HAL_SPI_Receive(poller->spi, bufp, len, 1000);
        poller->chip_select.write(buddy::hw::Pin::State::high);
        return reg_stat == HAL_OK && data_stat == HAL_OK ? 0 : -1;
    }

    [[nodiscard]] bool async_read_reg_start(uint8_t reg, uint16_t len) {
        reg |= 0b11000000; // Set RW and MS bit to force read command and multiple command
        dma_buffer[0] = reg;
        chip_select.write(buddy::hw::Pin::State::low);
        if (HAL_SPI_TransmitReceive_DMA(spi, dma_buffer, dma_buffer, len + 1) != HAL_OK) {
            chip_select.write(buddy::hw::Pin::State::high);
            hw_good_flag = false;
            ++spi_error_count; // OneDrop3D
            stats.spi_errors += measuring;
            return false;
        }
        return true;
    }

    // A request must only be recorded once the transfer is actually running.
    // Recording one that never started leaves the chain latched forever: no
    // completion interrupt will arrive to clear it, and polling_routine() only
    // issues a new request when the chain is idle.
    void request_status_async() {
        pending_request = async_read_reg_start(LIS2DH12_STATUS_REG, 1) ? Request::status : Request::none;
    }

    void request_sample_async() {
        pending_request = async_read_reg_start(LIS2DH12_OUT_X_L, 6) ? Request::sample : Request::none;
    }

    void finalize_async_request_chain() {
        pending_request = Request::none;
    }

    // Suspends the polling ISR for its lifetime so that the owner can talk to
    // the chip synchronously. Restoring on every exit path matters: leaving
    // is_running false keeps the poller stopped even once the hardware is
    // healthy again. The previous state is restored rather than forced on,
    // because setup also runs before hw_start() first enables polling.
    class PollingSuspendGuard {
        LIS2DH12Poller &poller;
        const bool was_running;

    public:
        explicit PollingSuspendGuard(LIS2DH12Poller &poller)
            : poller { poller }
            , was_running { poller.is_running } {
            poller.is_running = false;
        }

        ~PollingSuspendGuard() {
            poller.is_running = was_running;
        }

        PollingSuspendGuard(const PollingSuspendGuard &) = delete;
        PollingSuspendGuard &operator=(const PollingSuspendGuard &) = delete;
    };

    // Force the SPI peripheral and both DMA streams back to a usable state.
    void reset_bus() {
        // HAL_DMA_Abort() cannot be used here: it rejects any handle that is not
        // exactly BUSY and returns without touching its state, so it cannot rescue
        // a stream left stranded by a transfer that never completed. Its own
        // timeout path parks the handle in HAL_DMA_STATE_TIMEOUT, which neither
        // Abort nor Start_IT will ever accept again. HAL_DMA_Init() ignores the
        // entry state and unconditionally ends in READY.
        chip_select.write(buddy::hw::Pin::State::high);
        HAL_SPI_Abort(spi);
        HAL_DMA_Init(spi->hdmarx);
        HAL_DMA_Init(spi->hdmatx);
    }

    bool is_chip_alive() {
        uint8_t who_am_i = 0; // OneDrop3D: a failed read leaves it alone
        lis2dh12_device_id_get(&stlib_context, &who_am_i);
        return who_am_i == LIS2DH12_ID;
    }

public:
    // Given an SPI handle, a chip select pin and roughly 3 kHz polling timer,
    // create a LIS2DH12Poller instance.
    LIS2DH12Poller(SPI_HandleTypeDef *spi, buddy::hw::OutputPin cs,
        TIM_HandleTypeDef *polling_timer)
        : spi { spi }
        , chip_select { cs }
        , polling_timer { polling_timer } {
        stlib_context.write_reg = write_reg;
        stlib_context.read_reg = read_reg;
        stlib_context.mdelay = nullptr;
        stlib_context.handle = this;
        chip_select.write(buddy::hw::Pin::State::high);
    }

    LIS2DH12Poller(const LIS2DH12Poller &) = delete;
    LIS2DH12Poller &operator=(const LIS2DH12Poller &) = delete;

    LIS2DH12Poller(LIS2DH12Poller &&other) = delete;
    LIS2DH12Poller &operator=(LIS2DH12Poller &&other) = delete;

    bool setup_accelerometer() {
        // The bus may still be wedged by a transfer that never completed. An
        // overrun leaves the RX DMA armed for bytes that will never arrive and
        // raises no error callback, so nothing has cleaned up after it and
        // everything below would talk over that transfer. Clear the chain only
        // once the bus is down, so that a poll which slipped through cannot
        // leave it latched.
        PollingSuspendGuard suspend { *this };
        hw_good_flag = false;
        reset_bus();
        finalize_async_request_chain();

        if (!is_chip_alive()) {
            return false;
        }

        lis2dh12_boot_set(&stlib_context, 1);
        freertos::delay(25);
        lis2dh12_boot_set(&stlib_context, 0);
        freertos::delay(5);

        lis2dh12_block_data_update_set(&stlib_context, 1);

        // switch between FIFO and Bypass to reset the accelerometer
        lis2dh12_fifo_mode_set(&stlib_context, LIS2DH12_FIFO_MODE);
        lis2dh12_fifo_mode_set(&stlib_context, LIS2DH12_BYPASS_MODE);

        lis2dh12_operating_mode_set(&stlib_context, LIS2DH12_NM_10bit);

        // Always set, BOOT does not reset it
        static_assert(accelerometer::full_scale_g == 4.f);
        lis2dh12_full_scale_set(&stlib_context, LIS2DH12_4g);

        lis2dh12_data_rate_set(&stlib_context, LIS2DH12_ODR_5kHz376_LP_1kHz344_NM_HP);

        hw_good_flag = true;
        return true;
    }

    // One-time timer start (for printers with dedicated CS)
    void hw_start() {
        pending_request = Request::none;
        is_running = true;
        if (HAL_TIM_Base_Start_IT(polling_timer) != HAL_OK) {
            bsod("Failed to start accelerometer polling timer");
        }
    }

    void begin_session() {
        static constexpr int32_t TIMEOUT_US = 5000;
        const uint32_t timeout_base = ticks_us();
        auto timed_out = [&]() { return ticks_diff(ticks_us(), timeout_base) > TIMEOUT_US; };

        // Ensure synchronous comm
        PollingSuspendGuard suspend { *this };
        while (pending_request != Request::none) {
            if (timed_out()) {
                timed_out_session();
                return;
            }
        }

        total_sample_count = 0;

        // Busy wait for the **second** sample to be ready in order to capture
        // the precise start time
        for (int i = 0; i != 2; i++) {
            lis2dh12_status_reg_t status;
            do {
                start_time = ticks_us();
                lis2dh12_status_get(&stlib_context, &status);
                if (timed_out()) {
                    timed_out_session();
                    return;
                }
            } while (!status.zyxda);

            int16_t buf[3];
            lis2dh12_acceleration_raw_get(&stlib_context, buf);
        }

        clear();
        last_sample_us = ticks_us();
        measuring = true;
    }

    /// OneDrop3D: what happens between two measurements is not theirs
    void end_session() {
        measuring = false;
    }

    /// OneDrop3D: what the sessions saw since the last call; no session may be running
    od3d::accel::Stats take_stats() {
        return std::exchange(stats, {});
    }

    void stop() {
        is_running = false;
        HAL_TIM_Base_Stop_IT(polling_timer);
        HAL_SPI_Abort(spi);
        chip_select.write(buddy::hw::Pin::State::high);

        lis2dh12_data_rate_set(&stlib_context, LIS2DH12_POWER_DOWN);
    }

    int available() {
        return sample_queue.count();
    }

    std::optional<accelerometer::RawAcceleration> get_sample() {
        note_read();
        if (sample_queue.isEmpty()) {
            return std::nullopt;
        }
        return sample_queue.dequeue();
    }

    float get_sampling_rate() {
        if (start_time == 0 || !hw_good_flag) {
            return 0;
        }

        uint32_t timeout_base = ticks_us();
        auto handle_timeout = [&]() {
            static constexpr int32_t TIMEOUT_US = 5000;
            if (ticks_diff(ticks_us(), timeout_base) > TIMEOUT_US) {
                timed_out_session();
                return false;
            }
            return true;
        };

        // In order to increase precision of the frequency measurement (as we
        // are limited by the frequency of the polling timer), we busy-poll for
        // two samples to get the precise end time.
        PollingSuspendGuard suspend { *this };
        timeout_base = ticks_us();
        while (pending_request != Request::none) {
            if (!handle_timeout()) {
                return 0;
            }
        }

        uint32_t end_time = 0;
        timeout_base = ticks_us();
        for (int i = 0; i != 2; i++) {
            lis2dh12_status_reg_t status;
            do {
                end_time = ticks_us();
                lis2dh12_status_get(&stlib_context, &status);
                if (!handle_timeout()) {
                    return 0;
                }
            } while (!status.zyxda);

            int16_t buf[3];
            lis2dh12_acceleration_raw_get(&stlib_context, buf);
            store_sample({ buf[0], buf[1], buf[2] }); // OneDrop3D: polling is suspended, the ISR is not in there
        }

        return total_sample_count / ((end_time - start_time) / 1'000'000.0f);
    }

    bool hw_good() const {
        return hw_good_flag;
    }

    bool overflow() const {
        return lost_samples > 0;
    }

    void clear_overflow() {
        lost_samples = 0;
    }

    /// OneDrop3D: samples lost since the last call or clear(); the queue is kept, unlike with clear()
    uint32_t take_lost() {
        return lost_samples.exchange(0);
    }

    /// OneDrop3D: how many of \p reads WHO_AM_I reads get the right answer. Only this tells a bad contact from lost samples: a line
    /// left floating reads 0xFF, the STATUS of an overwritten sample. The next session sets the chip up again
    uint32_t count_answers(uint32_t reads) {
        PollingSuspendGuard suspend { *this };
        hw_good_flag = false;
        reset_bus();
        finalize_async_request_chain();
        uint32_t good = 0;
        while (reads--) {
            good += is_chip_alive();
        }
        return good;
    }

    // Typically called at the start of a measurement to ensure fresh samples.
    void clear() {
        note_read();
        sample_queue.clear();
        clear_overflow();
        session_samples = 0;
        filled_samples = 0;
    }

    // This routine should be called periodically from the polling timer ISR
    void polling_routine() {
        const uint32_t now = ticks_us();
        if (measuring && now - last_poll_us > stats.poll_gap_us) {
            stats.poll_gap_us = now - last_poll_us;
            stats.poll_gap_pc = reinterpret_cast<const uint32_t *>(__get_PSP())[6]; // PC stacked by the interrupted task
        }
        last_poll_us = now;

        if (pending_request == Request::none) {
            stuck_polls = 0;
        } else if (hw_good_flag && ++stuck_polls >= 2) {
            // OneDrop3D: a transfer lasts 14 us and its interrupt is served before this one: 330 us later, it will never end. Sampling
            // used to stop here for good, without any error
            stuck_polls = 0;
            reset_bus();
            finalize_async_request_chain();
            restarted = true;
            stats.restarts += measuring;
            if (++restarts_in_row > 8) { // the bus itself is dead
                hw_good_flag = false;
            }
        }
        if (hw_good_flag && pending_request == Request::none && is_running) {
            request_status_async();
        }
    }

    // This routine should be called from the SPI error ISR.
    //
    // It completes the failed transfer synchronously. There is nothing to wait
    // for: HAL has already cleared TXDMAEN/RXDMAEN by the time it calls us, so
    // an asynchronous HAL_SPI_Abort_IT() would find nothing to abort and invoke
    // its completion callback inline anyway.
    //
    // The chip is left marked as bad so that ensure_setup() reconfigures it
    // before the next measurement session. Recovering the bus without that
    // would only latch the chain again on the very next poll.
    void spi_error_routine() {
        reset_bus();
        finalize_async_request_chain();
        hw_good_flag = false;
        ++spi_error_count;
        stats.spi_errors += measuring;
    }

    // Number of SPI errors observed since boot. Sampling is silently lossy
    // otherwise - HAL_SPI_Abort() in spi_finish_routine() resets the HAL error
    // code on every successful transfer, so nothing else records that an error
    // ever happened.
    uint32_t error_count() const {
        return spi_error_count;
    }

    // This routine should be called from the SPI TXRX ISR
    void spi_finish_routine() {
        chip_select.write(buddy::hw::Pin::State::high);

        if (pending_request == Request::none) {
            return;
        }

        // There is a slight problem with STM32 HAL SPI driver. This callback is
        // invoked from the DMA RX ISR. However, as DMA TX and RX share the same
        // priority, it is possible that the DMA RX ISR is invoked before the TX
        // ISR. Hence the handle of TX DMA is in busy state preventing further
        // DMA transactions. We know that all bits are shifted out, hence, it is
        // safe to clean it up manually:
        //
        // Only a busy stream may be aborted. Aborting an idle one leaves
        // HAL_DMA_ERROR_NO_XFER in its handle, and HAL_DMA_IRQHandler() reports
        // any leftover error code through the transfer error callback once
        // this callback returns - a spurious SPI error that kills the session.
        HAL_SPI_Abort(spi);
        if (spi->hdmarx->State == HAL_DMA_STATE_BUSY) {
            HAL_DMA_Abort(spi->hdmarx);
        }
        if (spi->hdmatx->State == HAL_DMA_STATE_BUSY) {
            HAL_DMA_Abort(spi->hdmatx);
        }

        if (HAL_SPI_GetState(spi) != HAL_SPI_STATE_READY) {
            bsod("Accelerometer SPI not ready");
        }

        if (pending_request == Request::status) {
            auto status = std::bit_cast<lis2dh12_status_reg_t>(dma_buffer[1]);
            if (status.zyxda) {
                request_sample_async();
            } else {
                finalize_async_request_chain();
            }

            if (status.zyxor) {
                overrun = true; // OneDrop3D: counted by store_sample()
                stats.overruns += measuring;
            }

            return;
        }

        if (pending_request == Request::sample) {
            const int16_t x = (int16_t(dma_buffer[2]) << 8) | dma_buffer[1];
            const int16_t y = (int16_t(dma_buffer[4]) << 8) | dma_buffer[3];
            const int16_t z = (int16_t(dma_buffer[6]) << 8) | dma_buffer[5];
#if RTT_METRICS_ENABLED()
            rtt_metrics::sample_accelerometer({ x, y, z });
#endif
            store_sample({ x, y, z });
            finalize_async_request_chain();
            return;
        }
    }
};
