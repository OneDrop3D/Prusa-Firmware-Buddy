// OneDrop3D : plantages et écrans d'erreur (doc/od3d/ERREURS.md), la logique pure de crash_math_od3d.hpp
#include <feature/od3d/crash_math_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <error_list.hpp> // celle de la CORE One (CMakeLists.txt)

#include <cstring>
#include <string>
#include <string_view>

using namespace od3d;
using crash_dump::MsgType;

namespace {

/// Ce que la flash externe garde d'un démarrage à l'autre, et les démarrages de main.cpp et gui_error_run()
struct Printer {
    bool dump_valid = false, dump_displayed = false;
    bool msg_valid = false, msg_displayed = false;
    MsgType type = MsgType::EMPTY;
    std::string title;
    int resets = 0; ///< réinitialisations d'usine commencées

    bool dump_fresh() const { return dump_valid && !dump_displayed; }
    bool msg_fresh() const { return crash::message_fresh(msg_valid, msg_displayed); }

    void write_message(MsgType t, const char *new_title) {
        msg_valid = true;
        msg_displayed = false;
        type = t;
        title = new_title;
    }
    void write_dump() {
        dump_valid = true;
        dump_displayed = false;
    }
    void firmware_crash() {
        write_message(MsgType::BSOD, "a.cpp:1");
        write_dump();
    }
    void processor_fault() { write_dump(); } // aucun message : c'est le défaut D1

    /// @return le titre de l'erreur affichée, « reset » (réinitialisation, la carte redémarre) ou « normal »
    std::string boot() {
        if (!dump_fresh() && !(msg_fresh() && type != MsgType::EMPTY)) {
            return "normal";
        }
        if (crash::message_missing(dump_fresh(), msg_fresh())) {
            write_message(MsgType::BSOD, crash::fault_title);
        }
        if (type == MsgType::FACTORY_RESET && msg_fresh()) {
            msg_displayed = true; // FactoryReset::perform_internal() le marque avant d'effacer
            ++resets;
            return "reset";
        }
        msg_displayed = dump_displayed = true;
        return title;
    }
};

} // namespace

TEST_CASE("crash: a processor fault gets its own message, never the previous one") {
    Printer p;
    p.firmware_crash();
    CHECK(p.boot() == "a.cpp:1");
    CHECK(p.boot() == "normal");
    p.processor_fault();
    CHECK(p.boot() == crash::fault_title); // avant : « a.cpp:1 », le plantage d'avant
    CHECK(p.boot() == "normal");

    Printer blank; // jamais planté : aucun message en flash
    blank.processor_fault();
    CHECK(blank.boot() == crash::fault_title);
    CHECK(blank.boot() == "normal");
}

TEST_CASE("crash: a fresh message is kept") {
    Printer p;
    p.firmware_crash();
    CHECK(!crash::message_missing(p.dump_fresh(), p.msg_fresh()));
    p.write_message(MsgType::RSOD, "MAXTEMP"); // message sans vidage : courant coupé pendant la copie de la RAM
    p.dump_valid = false;
    CHECK(p.boot() == "MAXTEMP");
    CHECK(p.boot() == "normal");
}

TEST_CASE("crash: a factory reset runs once, a later fault does not run it again") {
    Printer p;
    p.write_message(MsgType::FACTORY_RESET, "");
    CHECK(p.boot() == "reset");
    CHECK(p.resets == 1);
    // Fin normale, ou courant coupé au milieu : même état (message marqué avant d'effacer), donc un démarrage normal
    CHECK(p.boot() == "normal");
    for (int i = 0; i < 3; ++i) {
        p.processor_fault();
        CHECK(p.boot() == crash::fault_title); // avant : réinitialisation, puis en boucle (vidage jamais marqué)
        CHECK(p.boot() == "normal");
    }
    CHECK(p.resets == 1);
    p.write_message(MsgType::FACTORY_RESET, ""); // une nouvelle demande marche toujours
    CHECK(p.boot() == "reset");
    CHECK(p.resets == 2);
}

TEST_CASE("crash: a fault during the factory reset is shown, the reset is not repeated") {
    Printer p;
    p.write_message(MsgType::FACTORY_RESET, "");
    CHECK(p.boot() == "reset");
    p.processor_fault();
    CHECK(p.boot() == crash::fault_title);
    CHECK(p.boot() == "normal");
    CHECK(p.resets == 1);
}

TEST_CASE("crash: an unreadable task name never reaches the screen") {
    char text[] = "task:\x01\xff"
                  "ab\n";
    crash::keep_printable(text);
    CHECK(std::string(text) == "task:??ab");
    char lines[] = "HWIO error\npin #3\n";
    crash::keep_printable(lines);
    CHECK(std::string(lines) == "HWIO error pin #3");
    char full[] = { 'a', '\n' }; // sans zéro final
    crash::keep_printable(full);
    CHECK(full[1] == '\0');
}

TEST_CASE("crash: every heating error keeps the alarm, a crash does not") {
    // Doute : toute erreur de Prusa qui parle de chauffe, de température ou de surintensité garde l'alarme
    for (const ErrDesc &e : error_list) {
        const uint16_t code = uint16_t(e.err_code);
        const std::string_view title = e.err_title;
        INFO(code << " " << title);
        bool hot = code / 100 % 10 == 2;
        for (const char *word : { "HEAT", "TEMP ", "TEMPERATURE", "THERMAL", "BURN", "NOZZLE HEATER", "BED ERROR", "AC CONTROLLER", "PUPPY", "Heater" }) {
            hot = hot || title.find(word) != title.npos;
        }
        if (hot) {
            CHECK(crash::thermal(MsgType::RSOD, code, ""));
        }
    }
    CHECK(crash::thermal(MsgType::RSOD, 0, "")); // écran rouge sans code : doute
    CHECK(crash::thermal(MsgType::RSOD, 31999, "")); // code inconnu
    CHECK(crash::thermal(MsgType::RSOD, 31042, ""));
    CHECK(crash::thermal(MsgType::EMPTY, 31538, "")); // message illisible
    CHECK(crash::thermal(MsgType(9), 0, ""));

    CHECK(!crash::thermal(MsgType::BSOD, 31538, ""));
    CHECK(!crash::thermal(MsgType::BSOD, 31538, "screen_home_od3d.cpp:120"));
    CHECK(!crash::thermal(MsgType::BSOD, 31538, crash::fault_title));
    CHECK(crash::thermal(MsgType::BSOD, 31538, "temperature.cpp:635")); // contrôleur secteur en défaut, « Temps ded »
    CHECK(crash::thermal(MsgType::BSOD, 31538, "indx_hotend.cpp:83"));
    CHECK(crash::thermal(MsgType::BSOD, 31538, "mpc_control_od3d.cpp:40"));
    CHECK(crash::thermal(MsgType::BSOD, 31538, "modular_bed.cpp:12"));
    CHECK(!crash::thermal(MsgType::IWDGW, 31538, ""));
    CHECK(!crash::thermal(MsgType::STACK_OVF, 31538, ""));
    CHECK(!crash::thermal(MsgType::RSOD, uint16_t(ErrCode::ERR_SYSTEM_EMERGENCY_STOP), ""));
    CHECK(!crash::thermal(MsgType::RSOD, uint16_t(ErrCode::ERR_ELECTRO_HOMING_ERROR_Z), ""));
    CHECK(!crash::thermal(MsgType::FATAL_WARNING, uint16_t(ErrCode::WARNING_DIFFERENT_FW_REQUIRED), ""));
}

TEST_CASE("crash: the error screen sound over time") {
    using Sound = crash::ErrorSound;
    using Do = Sound::Do;
    // Le compteur de ms repasse par zéro au bout de 49 jours : pas de coupure de l'alarme au passage
    for (const uint32_t t0 : { uint32_t(0), uint32_t(1'000), uint32_t(0xffffff00) }) {
        Sound s;
        CHECK(s.start(true, false, t0) == Do::alarm);
        CHECK(s.step(t0 + 9'999) == Do::nothing);
        CHECK(s.step(t0 + 10'000) == Do::alarm_stop);
        CHECK(s.step(t0 + 39'999) == Do::nothing);
        CHECK(s.step(t0 + 40'000) == Do::reminder);
        CHECK(s.step(t0 + 40'100) == Do::nothing);
        CHECK(s.step(t0 + 70'000) == Do::reminder);
        CHECK(s.on());
        s.mute();
        CHECK(!s.on());
        CHECK(s.step(t0 + 1'000'000) == Do::nothing);
    }
    Sound s;
    CHECK(s.start(true, true, 0) == Do::alarm); // Silencieux : une erreur de chauffe ne se tait jamais toute seule
    CHECK(s.step(10'000) == Do::alarm_stop);
    CHECK(s.step(40'000) == Do::reminder);
    CHECK(s.on());

    CHECK(s.start(false, false, 0) == Do::crash);
    CHECK(s.on()); // la mélodie joue : la molette la coupe
    CHECK(s.step(1'899) == Do::nothing);
    CHECK(s.on());
    CHECK(s.step(1'000'000) == Do::nothing); // une fois, puis silence
    CHECK(!s.on()); // finie : rien à couper
    CHECK(s.start(false, true, 0) == Do::nothing);
    CHECK(s.step(1'000'000) == Do::nothing);

    CHECK(s.start(true, false, 0) == Do::alarm); // coupée à la molette pendant l'alarme : aucun rappel ensuite
    s.mute();
    CHECK(s.step(60'000) == Do::nothing);
}

TEST_CASE("crash: our codes, deduced from the message") {
    const auto code = [](MsgType type, uint16_t prusa, const char *title, const char *message) {
        return crash::shown_code(type, prusa, title, message);
    };
    constexpr uint16_t internal = uint16_t(ErrCode::ERR_SYSTEM_INTERNAL_ERROR);
    CHECK(code(MsgType::BSOD, internal, "screen_home_od3d.cpp:120", "bounds") == 60901);
    CHECK(code(MsgType::BSOD, internal, "marlin_server.cpp:812", "bounds") == 60902);
    CHECK(code(MsgType::BSOD, internal, crash::fault_title, "Divide By 0, PC 08012345, LR 08012347, task:marlin") == 60903);
    CHECK(code(MsgType::IWDGW, internal, "", "") == 60904);
    CHECK(code(MsgType::STACK_OVF, internal, "display", "") == 60905);
    CHECK(code(MsgType::BSOD, internal, "heap.cpp:43", "Out of heap memory") == 60906);
    CHECK(code(MsgType::RSOD, 0, "PrusaGcodeSuite", "Tool is not mapped") == 60907);

    // Les erreurs codées de Prusa gardent leur code et leur page
    for (const ErrDesc &e : error_list) {
        CHECK(code(MsgType::RSOD, uint16_t(e.err_code), e.err_title, e.err_text) == uint16_t(e.err_code));
        CHECK(!crash::is_our_code(uint16_t(e.err_code)));
    }
    CHECK(code(MsgType::FATAL_WARNING, 31701, "Firmware Update Required", "") == 31701);
    CHECK(code(MsgType::EMPTY, internal, "", "") == internal);
}

TEST_CASE("crash: our link fits in the QR code and in its buffer") {
    const std::string link = crash::link + std::to_string(crash::code_our_file);
    CHECK(link == "onedrop3d.github.io/e/#60901");
    CHECK(("https://" + link).size() <= 45); // QRErrorUrlWindow
    CHECK(link.size() < 32); // TextErrorUrlWindow
}
