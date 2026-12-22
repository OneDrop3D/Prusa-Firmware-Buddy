// OneDrop3D (retour du 26/11) : modes de vitesse et bridage des ventilateurs en Silencieux.
#include <feature/od3d/speed_mode_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d::speed_mode;

TEST_CASE("speed_mode: the user's speeds, never decreasing, within the manual range") {
    CHECK(percent(Mode::quiet) == 80);
    CHECK(percent(Mode::careful) == 100);
    CHECK(percent(Mode::normal) == 100);
    CHECK(percent(Mode::fast) == 130);
    CHECK(percent(Mode::faster) == 160);
    CHECK(percent(Mode::fastest) == 250);
    for (size_t i = 1; i < percents.size(); ++i) {
        CHECK(percents[i] >= percents[i - 1]);
    }
    CHECK(percents.back() <= 300); // MI_SPEED, le réglage à la main, va jusqu'à 300 %
}

TEST_CASE("speed_mode: T233, a fast mode raises the acceleration, never above Prusa's limit") {
    CHECK(boosted_acceleration(4000, 100) == 4000);
    CHECK(boosted_acceleration(4000, 80) == 4000); // Silencieux : la vitesse seule baisse
    CHECK(boosted_acceleration(4000, 130) == 5200);
    CHECK(boosted_acceleration(7000, 160) == boost_ceiling);
    CHECK(boosted_acceleration(14000, 250) == 14000); // le fichier demande déjà plus : sa valeur
}

TEST_CASE("speed_mode: T234, Careful and Normal share a speed, the screen tells them apart") {
    CHECK(current(100) == Mode::normal);
    careful = true;
    CHECK(current(100) == Mode::careful);
    CHECK(current(130) == Mode::fast);
    CHECK_FALSE(current(110)); // à la main
    careful = false;
}

TEST_CASE("speed_mode: quiet caps the part fan, never raises it") {
    CHECK(print_fan_pwm(255, true) == quiet_print_fan_pwm);
    CHECK(print_fan_pwm(100, true) == 100);
    CHECK(print_fan_pwm(0, true) == 0);
    CHECK(print_fan_pwm(255, false) == 255);
}

TEST_CASE("speed_mode: quiet lowers the chamber fans limit, keeps a lower one") {
    CHECK(chamber_fans_max_pwm(255, true) == quiet_chamber_fans_pwm);
    CHECK(chamber_fans_max_pwm(60, true) == 60);
    CHECK(chamber_fans_max_pwm(255, false) == 255);
}

TEST_CASE("speed modes: « Avant l'impression » sets the mode of the next print only (08/12)") {
    CHECK(next(Mode::normal) == Mode::fast);
    CHECK(next(Mode::fastest) == Mode::quiet); // Ultra → Silencieux
    CHECK(next(Mode::quiet) == Mode::careful);
    on_print_request(); // une demande sans choix (Connect, réimpression)
    CHECK_FALSE(take_print_choice());
    choose_for_next_print(Mode::faster);
    on_print_request();
    CHECK(take_print_choice() == Mode::faster);
    CHECK_FALSE(take_print_choice()); // une seule fois
    on_print_request(); // l'impression suivante : 100 % de Prusa
    CHECK_FALSE(take_print_choice());
}

TEST_CASE("speed modes: IMP-202, a fast mode waits for the end of the first layer") {
    CHECK(start(Mode::fastest) == 100); // purge et première couche à 100 %
    CHECK_FALSE(step_waiting(100, 0.2f)); // première couche
    CHECK_FALSE(step_waiting(100, 0.39f));
    CHECK(step_waiting(100, 0.4f) == 250); // 2e couche : le mode choisi
    CHECK_FALSE(step_waiting(250, 0.6f)); // une seule fois

    CHECK(start(Mode::quiet) == 80); // plus lent que Normal : tout de suite
    CHECK_FALSE(step_waiting(80, 1.f));
    CHECK(start(Mode::normal) == 100);
    CHECK_FALSE(step_waiting(100, 1.f));

    CHECK(start(Mode::fast) == 100);
    CHECK_FALSE(step_waiting(80, 0.2f)); // vitesse changée par un G-code (M220) : elle prime
    CHECK_FALSE(step_waiting(100, 1.f));

    CHECK(start(Mode::faster) == 100);
    waiting = -1; // vitesse choisie à l'écran (marlin_server) ou fin de l'impression
    CHECK_FALSE(step_waiting(100, 1.f));
}

TEST_CASE("speed modes: SECU-3, quiet and a waiting mode survive a power loss") {
    const auto reboot = [] { // comme au démarrage
        quiet = false;
        waiting = -1;
        careful = false;
    };
    quiet = true;
    State saved = save();
    reboot();
    restore(saved);
    CHECK(quiet);
    CHECK_FALSE(step_waiting(80, 1.f));

    reboot();
    careful = true;
    saved = save();
    reboot();
    restore(saved);
    CHECK(careful);
    CHECK_FALSE(quiet);

    reboot();
    start(Mode::faster); // coupure pendant la première couche
    saved = save();
    reboot();
    restore(saved);
    CHECK_FALSE(quiet);
    CHECK_FALSE(step_waiting(100, 0.f)); // avant que la hauteur imprimée ne revienne
    CHECK(step_waiting(100, 0.4f) == 160);

    reboot();
    restore(State { .quiet = false, .waiting = 99, .careful = false }); // octet abîmé : aucun mode
    CHECK_FALSE(step_waiting(100, 1.f));
    reboot();
}

TEST_CASE("od3d speed mode: shown duration is never shorter than the file's in a fast mode (audit 22/12, 16)") {
    CHECK(shown_seconds(3840, 100) == 3840);
    CHECK(shown_seconds(3840, 130) == 3840); // la division annonçait 49 min pour 64
    CHECK(shown_seconds(3840, 250) == 3840);
    CHECK(shown_seconds(3840, 80) == 4800); // Silencieux : plus long, comme chez Prusa
    CHECK(shown_seconds(4'000'000, 10) == 40'000'000);
    CHECK(shown_seconds(60, 0) == 60);
}

TEST_CASE("od3d speed mode: a speed asked during the first layer waits, and survives a filament change (audit 22/12, 14 and 15)") {
    careful = false;
    CHECK(ask(250, 0.2f) == 100); // Ultra touché pendant la chauffe : il attend, comme avant l'impression
    CHECK(shown(100) == Mode::fastest); // l'écran le nomme
    CHECK(step_waiting(100, 0.4f) == 250);
    CHECK(shown(250) == Mode::fastest);

    CHECK(ask(120, 0.2f) == 120); // réglée à la main : tout de suite
    CHECK(ask(80, 0.f) == 80);
    CHECK_FALSE(step_waiting(80, 1.f));
    CHECK(ask(160, 5.f) == 160); // plus haut : tout de suite

    const SavedSpeed before { 160 }; // M600, G28
    CHECK(before.restored() == 160);
    CHECK(ask(80, 5.f) == 80);
    CHECK(before.restored() == 80); // choisie pendant : gardée
    CHECK(SavedSpeed { 70 }.restored() == 70);

    waiting = 99; // octet abîmé : pas de mode hors de la table
    CHECK(shown(100) == Mode::normal);
    waiting = -1;
}
