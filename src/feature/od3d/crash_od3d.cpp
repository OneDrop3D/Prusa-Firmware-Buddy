/// @file
#include "crash_od3d.hpp"

#include "crash_math_od3d.hpp"

#include <bsod_gui.hpp>
#include <crash_dump/dump.hpp>
#include <crash_dump/dump_parse.hpp>
#include <device/hal.h>
#include <error_codes.hpp>

#include <array>
#include <cstdio>
#include <utility>

namespace od3d::crash {

bool message_fresh() {
    return message_fresh(crash_dump::message_is_valid(), crash_dump::message_is_displayed());
}

namespace {

    /// Message d'un défaut du processeur, lu dans le vidage : cause, adresses, tâche
    void write_fault_message() {
        crash_dump::CrashCatcherDumpParser parser;
        crash_dump::CrashCatcherDumpParser::Registers_t regs {};
        parser.load_registers(regs);
        const auto scb = [&parser](const volatile uint32_t &reg) {
            uint32_t value;
            parser.load_data(reinterpret_cast<uint8_t *>(&value), reinterpret_cast<uintptr_t>(&reg), sizeof(value));
            return static_cast<unsigned>(value);
        };
        const unsigned cfsr = scb(SCB->CFSR);

        std::array<char, crash_dump::MSG_MAX_LEN> msg;
        size_t used = snprintf(msg.data(), msg.size(), "%s, PC %08x, LR %08x, ", bsod_details::get_hardfault_reason(), static_cast<unsigned>(regs.PC), static_cast<unsigned>(regs.LR));
        if (cfsr & (SCB_CFSR_BFARVALID_Msk | SCB_CFSR_MMARVALID_Msk)) { // l'adresse lue ou écrite, quand le processeur la connaît
            used += snprintf(msg.data() + used, msg.size() - used, "address %08x, ", scb(cfsr & SCB_CFSR_BFARVALID_Msk ? SCB->BFAR : SCB->MMFAR));
        }
        bsod_details::get_task_name(msg.data() + used, msg.size() - used); // 82 octets au plus avant lui
        keep_printable(msg);
        crash_dump::force_save_message_without_dump(crash_dump::MsgType::BSOD, std::to_underlying(ErrCode::ERR_SYSTEM_INTERNAL_ERROR), msg.data(), fault_title);
    }

} // namespace

void prepare_message() {
    if (message_missing(crash_dump::dump_is_valid() && !crash_dump::dump_is_displayed(), message_fresh())) {
        write_fault_message();
    }
}

} // namespace od3d::crash
