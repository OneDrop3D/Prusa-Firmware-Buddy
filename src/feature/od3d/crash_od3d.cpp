/// @file
#include "crash_od3d.hpp"

#include "crash_math_od3d.hpp"
#include "ui_sounds_od3d.hpp"

#include <bsod_gui.hpp>
#include <common/error_code_mangle.hpp>
#include <common/printer_model.hpp>
#include <common/timing.h>
#include <common/w25x.hpp>
#include <config_store/store_instance.hpp>
#include <crash_dump/dump.hpp>
#include <crash_dump/dump_parse.hpp>
#include <device/hal.h>
#include <error_codes.hpp>
#include <gui/time_tools.hpp>
#include <random/random.h>
#include <sound.hpp>
#include <version/version.hpp>

#include <array>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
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

    /// Après le message de Prusa (188 octets), dans son bloc de 4 Ko : un nouveau message efface le tout ensemble
    struct Note {
        uint32_t time;
        char version[sizeof(Report::version)];
        uint32_t magic; ///< écrit en dernier
        // Au démarrage normal qui suit
        uint32_t id;
        uint32_t on_usb; ///< 0 : déjà écrit sur la clé
    };
    constexpr uint32_t note_address = W25xFlash::error_start_address + 256;
    constexpr uint32_t note_magic = 0x0D3DE44A;
    constexpr uint32_t blank = 0xffffffff; ///< flash effacée
    static_assert(crash_dump::MSG_TITLE_MAX_LEN + crash_dump::MSG_MAX_LEN + 8 <= 256, "la note chevauche le message");

    bool read_note(Note &note) {
        W25xFlash &flash = W25xFlash::instance();
        flash.read(note_address, reinterpret_cast<uint8_t *>(&note), sizeof(note));
        return !flash.fetch_error() && note.magic == note_magic;
    }

    void program_note(size_t offset, const void *data, size_t size) {
        W25xFlash &flash = W25xFlash::instance();
        flash.program(note_address + offset, static_cast<const uint8_t *>(data), size);
        flash.fetch_error();
    }

    void write_note() {
        Note note {};
        if (const time_t now = time(nullptr); now != time_tools::invalid_time) {
            note.time = static_cast<uint32_t>(now);
        }
        strlcpy(note.version, version::project_version_full, sizeof(note.version));
        program_note(0, &note, offsetof(Note, magic));
        program_note(offsetof(Note, magic), &note_magic, sizeof(note_magic));
    }

    constexpr const char *usb_path = "/usb/OD3D_ERR.TXT";
    constexpr off_t usb_max_size = 64 * 1024; ///< au-delà, le fichier repart de zéro

    // Écrits par init() avant les tâches ; usb_pending ensuite par la tâche d'affichage seulement
    bool report_available = false;
    bool usb_pending = false;

    static_assert(text_size <= 512, "écriture directe depuis la pile : pas de DMA en CCMRAM");
    bool write_usb(const Report &report) {
        std::array<char, text_size> text;
        StringBuilder sb(text);
        write_text(sb, report, static_cast<time_t>(report.time) + time_tools::calculate_total_timezone_offset_minutes() * 60);

        struct stat st;
        const bool restart = stat(usb_path, &st) == 0 && st.st_size > usb_max_size;
        const int fd = open(usb_path, O_WRONLY | O_CREAT | (restart ? O_TRUNC : O_APPEND), 0666);
        if (fd < 0) {
            return false;
        }
        const ssize_t size = sb.char_count();
        const bool written = write(fd, text.data(), size) == size;
        return (close(fd) == 0) && written;
    }

    ErrorSound error_sound;

    void run(ErrorSound::Do action) {
        switch (action) {
        case ErrorSound::Do::nothing:
            return;
        case ErrorSound::Do::crash:
            ui_sounds::play(ui_sounds::ErrorCue::crash);
            return;
        case ErrorSound::Do::alarm:
            sound::play(SoundType::critical_alert);
            return;
        case ErrorSound::Do::alarm_stop:
            sound::stop();
            return;
        case ErrorSound::Do::reminder:
            ui_sounds::play(ui_sounds::ErrorCue::reminder);
            return;
        }
    }

} // namespace

void prepare_message() {
    if (message_missing(crash_dump::dump_is_valid() && !crash_dump::dump_is_displayed(), message_fresh())) {
        write_fault_message();
    }
    if (Note note; message_fresh() && reportable(crash_dump::message_get_type()) && !read_note(note)) {
        write_note();
    }
}

void init() {
    Note note;
    if (!crash_dump::message_is_valid() || !reportable(crash_dump::message_get_type()) || !read_note(note)) {
        return; // rien, ou un message d'un firmware d'avant : ni date ni version, et peut-être pas le bon (ERREURS.md)
    }
    if (note.id == blank) {
        const uint32_t id = (rand_u() >> 1) | 1; // ni 0, ni l'état effacé
        program_note(offsetof(Note, id), &id, sizeof(id));
    }
    report_available = true;
    usb_pending = note.on_usb == blank;
}

bool has_report() {
    return report_available;
}

bool load_report(Report &report) {
    Note note;
    if (!report_available || !read_note(note) || !crash_dump::load_message(report.message, sizeof(report.message), report.title, sizeof(report.title))) {
        return false;
    }
    keep_printable(report.title);
    keep_printable(report.message);
    report.id = note.id;
    report.time = note.time;
    strlcpy(report.version, note.version, sizeof(report.version));
    report.type = crash_dump::message_get_type();
    const uint16_t code = shown_code(report.type, crash_dump::load_message_error_code(), report.title, report.message);
    report.code = is_our_code(code) ? code : map_error_code(ErrCode(code));
    report.model = PrinterModelInfo::current().display_str();
    return true;
}

void usb_step(uint16_t mount) {
    static uint16_t tried_mount = 0; // 0 : clé pas encore montée
    if (!usb_pending || mount == tried_mount || mount == 0) {
        return;
    }
    tried_mount = mount; // clé pleine ou protégée : nouvel essai à la prochaine clé, pas toutes les 100 ms
    if (Report report; load_report(report) && write_usb(report)) {
        usb_pending = false;
        constexpr uint32_t done = 0;
        program_note(offsetof(Note, on_usb), &done, sizeof(done));
    }
}

void sound_start() {
    // Le mode se lit dans l'EEPROM : Sound::restore_from_eeprom() ne passe pas par un démarrage sur l'écran d'erreur
    std::array<char, crash_dump::MSG_TITLE_MAX_LEN> title {};
    crash_dump::load_message(nullptr, 0, title.data(), title.size());
    run(error_sound.start(thermal(crash_dump::message_get_type(), crash_dump::load_message_error_code(), title.data()), config_store().sound_mode.get() == SoundMode::silent, ticks_ms()));
}

void sound_step() {
    run(error_sound.step(ticks_ms()));
}

void sound_mute() {
    error_sound.mute();
    sound::stop();
    ui_sounds::stop();
}

bool sound_on() {
    return error_sound.on();
}

} // namespace od3d::crash
