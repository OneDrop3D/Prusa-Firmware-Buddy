// OneDrop3D (UI-10) : ce que montre la pastille « Dynamic Island » de l'en-tête, et l'hystérésis du préchauffage.
#include <gui/od3d/island_face_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <string>

using namespace od3d::island;

TEST_CASE("island: rien à montrer") {
    CHECK(choose({}).kind == Kind::none);
}

TEST_CASE("island: priorité processus > impression > attente > préchauffage") {
    Inputs in;
    in.process = Face { .kind = Kind::process, .slot = 2, .process = Process::pa, .stage = Stage::heating };
    in.wait_minimized = true;
    in.nozzle_heating = true;

    Face f = choose(in);
    CHECK(f.kind == Kind::process); // sa chauffe n'est pas un préchauffage, son chargement est le sien
    CHECK(f.process == Process::pa);
    CHECK(f.stage == Stage::heating);
    CHECK(f.slot == 2);

    in.process = {};
    in.print_fsm = true;
    in.print_percent = 60;
    CHECK(choose(in).kind == Kind::print);

    in.print_fsm = false;
    CHECK(choose(in).kind == Kind::wait); // T105 : plus de chargement dans la pastille, le bandeau d'état le montre

    in.wait_minimized = false;
    CHECK(choose(in).kind == Kind::preheat);
}

TEST_CASE("island: processus") {
    Inputs in;
    in.process = Face { .kind = Kind::process, .percent = 45, .process = Process::speed_map, .stage = Stage::percent };
    in.nozzle_heating = true;
    in.other_fsm = true; // son « Patientez » ou son chargement, réduits

    SECTION("hors de son écran") {
        CHECK(choose(in) == in.process);
    }
    SECTION("sur son écran : rien, pas même le préchauffage") {
        in.on_process_screen = true;
        CHECK(choose(in).kind == Kind::none);
    }
    SECTION("pendant une impression (PA automatique) : l'impression, qui mène à son « Arrêter » (retour du 24/11)") {
        in.print_fsm = true;
        in.print_percent = 3;
        CHECK(choose(in).kind == Kind::print);
        in.on_process_screen = true; // l'écran PA n'arrête pas l'impression
        CHECK(choose(in).kind == Kind::print);
        in.on_process_screen = false;
        in.on_print_screen = true; // sa ligne du bas montre l'étape de la mesure
        in.wait_minimized = true; // le « Patientez » réduit de son palpage n'y apparaît pas
        CHECK(choose(in).kind == Kind::none);
    }
    SECTION("après l'impression (finie : pas de pastille d'impression), le processus revient") {
        in.print_fsm = true;
        in.print_not_started = true;
        CHECK(choose(in) == in.process);
    }
}

TEST_CASE("island: changement d'outil d'une impression, l'impression cachée sous le chargement") {
    Inputs in;
    in.print_fsm = true;
    in.print_hidden_by_fsm = true; // Load_unload au-dessus : le bandeau d'état de l'en-tête le montre (T105)
    CHECK(choose(in).kind == Kind::none);
    in.wait_minimized = true;
    CHECK(choose(in).kind == Kind::wait);
}

TEST_CASE("island: impression en cours hors de l'écran Impression") {
    Inputs in;
    in.print_fsm = true;
    in.print_percent = 47;
    in.print_tone = Tone::paused;
    Face f = choose(in);
    CHECK(f.kind == Kind::print);
    CHECK(f.percent == 47);
    CHECK(f.tone == Tone::paused);

    in.print_percent = 140; // borné
    CHECK(choose(in).percent == 100);

    SECTION("cachée sur l'écran Impression") {
        in.on_print_screen = true;
        CHECK(choose(in).kind == Kind::none);
    }
    SECTION("cachée avant le départ (aperçu, questions) et après la fin") {
        in.print_not_started = true;
        CHECK(choose(in).kind == Kind::none);
    }
    SECTION("cachée sous l'écran d'une autre machine à états") {
        in.print_hidden_by_fsm = true;
        CHECK(choose(in).kind == Kind::none);
    }
    SECTION("pas de préchauffage pendant une impression, même pas commencée") {
        in.print_not_started = true;
        in.nozzle_heating = true;
        CHECK(choose(in).kind == Kind::none);
    }
}

TEST_CASE("island: préchauffage hors impression") {
    Inputs in;
    in.nozzle_heating = true;
    in.nozzle = 185;
    in.nozzle_target = 215;
    Face f = choose(in);
    CHECK(f.kind == Kind::preheat);
    CHECK(f.current == 185);
    CHECK(f.target == 215);

    SECTION("cachée sur l'aperçu des températures") {
        in.on_temperatures_screen = true;
        CHECK(choose(in).kind == Kind::none);
    }
    SECTION("cachée pendant une autre machine à états (chargement, calibration)") {
        in.other_fsm = true;
        CHECK(choose(in).kind == Kind::none);
    }
}

TEST_CASE("island: hystérésis du préchauffage") {
    PreheatLatch latch;
    CHECK_FALSE(latch.update(25, 0));
    CHECK(latch.update(25, 215)); // nouvelle cible loin au-dessus
    CHECK(latch.update(200, 215));
    CHECK(latch.update(212, 215));
    CHECK_FALSE(latch.update(213, 215)); // atteinte (2 °C)
    CHECK_FALSE(latch.update(205, 215)); // refroidit un peu : pas de retour
    CHECK_FALSE(latch.update(216, 215));

    CHECK_FALSE(latch.update(215, 218)); // cible à peine plus haute : pas de pastille
    CHECK(latch.update(215, 250)); // nouvelle cible loin au-dessus
    CHECK_FALSE(latch.update(240, 170)); // cible baissée : rien à chauffer
    CHECK_FALSE(latch.update(240, 0));
    CHECK(latch.update(100, 170)); // à nouveau une cible
}

namespace {
std::string text_of(const Face &f, const char *name = "", const char *word = "", const char *short_name = "") {
    char buf[32];
    format_text(f, buf, sizeof(buf), name, word, short_name);
    return buf;
}
} // namespace

TEST_CASE("island: texte de la pastille") {
    CHECK(text_of({}).empty());
    CHECK(text_of({ .kind = Kind::preheat, .current = 185, .target = 215 }) == "185/215\xC2\xB0");

    SECTION("impression : avancement et temps restant") {
        CHECK(text_of({ .kind = Kind::print, .percent = 47, .minutes = 83 }) == "47 % 1 h 23");
        CHECK(text_of({ .kind = Kind::print, .percent = 47, .minutes = 25 }) == "47 % 25 min");
        CHECK(text_of({ .kind = Kind::print, .percent = 3, .minutes = 725 }) == "3 % 12 h 05");
        CHECK(text_of({ .kind = Kind::print, .percent = 3, .minutes = 6100 }) == "3 % 101 h");
        CHECK(text_of({ .kind = Kind::print, .percent = 47 }) == "47 %"); // temps inconnu
        CHECK(text_of({ .kind = Kind::print, .percent = 100, .minutes = 59 }) == "100 % 59 min");
    }
    SECTION("impression : pause, attente, erreur sans le temps") {
        CHECK(text_of({ .kind = Kind::print, .tone = Tone::paused, .percent = 47, .minutes = 83 }) == "II 47 %");
        CHECK(text_of({ .kind = Kind::print, .tone = Tone::waiting, .percent = 47, .minutes = 83 }) == "47 %");
        CHECK(text_of({ .kind = Kind::print, .tone = Tone::error, .percent = 47, .minutes = 83 }) == "! 47 %");
    }
    SECTION("12 caractères au plus (la place de la pastille, l'heure sur 12 h)") {
        for (uint16_t m : { 0, 1, 59, 60, 61, 599, 600, 5999, 6000, 65000 }) {
            for (uint8_t p : { 0, 9, 10, 99, 100 }) {
                CHECK(text_of({ .kind = Kind::print, .percent = p, .minutes = m }).size() <= 12);
            }
        }
    }
    SECTION("processus : nom, puis étape") {
        CHECK(text_of({ .kind = Kind::process, .stage = Stage::step, .step = 2, .steps = 5 }, "PA") == "PA 2/5");
        CHECK(text_of({ .kind = Kind::process, .stage = Stage::heating }, "PA", "chauffe") == "PA chauffe");
        CHECK(text_of({ .kind = Kind::process, .stage = Stage::probing }, "PA", "palpage") == "PA palpage");
        CHECK(text_of({ .kind = Kind::process, .percent = 45, .stage = Stage::percent }, "Vitesses") == "Vitesses 45 %");
        CHECK(text_of({ .kind = Kind::process, .stage = Stage::busy }, "Musique") == "Musique");
        CHECK(text_of({ .kind = Kind::process, .stage = Stage::busy }, "PA", "") == "PA");
    }
    SECTION("test de l'assistant : son nom s'il laisse la place de l'étape, sinon le nom court (GUI-4)") {
        const Face step { .kind = Kind::process, .process = Process::calibration, .stage = Stage::step, .step = 3, .steps = 9 };
        CHECK(text_of(step, "PA", "", "Calib.") == "PA 3/9");
        CHECK(text_of(step, "Vitesses", "", "Calib.") == "Vitesses 3/9");
        CHECK(text_of(step, "Amortissement", "", "Calib.") == "Calib. 3/9");
        CHECK(text_of(step, "Input Shaper", "", "Calib.") == "Calib. 3/9");
        const Face two { .kind = Kind::process, .process = Process::calibration, .stage = Stage::step, .step = 12, .steps = 15 };
        CHECK(text_of(two, "Input Shaper", "", "Calib.") == "Calib. 12/15");
        // Comptés en caractères, pas en octets : 13 tiennent
        CHECK(text_of(step, "\xC3\x89qu\xC3\xA9rrage", "", "Calib.") == "\xC3\x89qu\xC3\xA9rrage 3/9");
        CHECK(text_of({ .kind = Kind::process, .process = Process::calibration }, "Calibration", "", "Calib.") == "Calibration"); // pas d'étape
    }
    SECTION("« Patientez » réduit") {
        CHECK(text_of({ .kind = Kind::wait }, "Patientez") == "Patientez");
    }
}

TEST_CASE("island: l'anneau tourne sans avancement lisible") {
    CHECK(spins(Kind::process));
    CHECK(spins(Kind::wait));
    CHECK_FALSE(spins(Kind::print));
    CHECK_FALSE(spins(Kind::preheat));
    CHECK_FALSE(spins(Kind::none));
}

TEST_CASE("island: temps restant passé à la pastille") {
    Inputs in;
    in.print_fsm = true;
    in.print_percent = 47;
    in.print_minutes = 83;
    CHECK(choose(in).minutes == 83);
}
