// OneDrop3D : plantages et écrans d'erreur (doc/od3d/ERREURS.md), la logique pure de crash_math_od3d.hpp
#include <feature/od3d/crash_math_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <string>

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
    void bsod() {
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
    p.bsod();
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
    p.bsod();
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
    char text[] = "task:\x01\xff" "ab\n";
    crash::keep_printable(text);
    CHECK(std::string(text) == "task:??ab");
    char full[] = { 'a', '\n' }; // sans zéro final
    crash::keep_printable(full);
    CHECK(full[1] == '\0');
}
