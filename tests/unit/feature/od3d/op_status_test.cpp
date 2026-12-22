// OneDrop3D (T113) : l'état des opérations sur le filament (feature/od3d/op_status_od3d.hpp) — l'action en cours gardée
// toute l'opération, la dernière action échouée retenue puis effacée seulement quand il le faut, et la règle de notre
// « Annuler » (T95), la même que ScreenLoadUnload::own_cancel_here().
#include <feature/od3d/op_status_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d::op_status;

namespace {

// Phases quelconques : la partie pure les garde telles quelles
constexpr uint16_t heating = 4, feeding = 50, loading = 26, mmu_error = 62;

Sample step(Action action, uint16_t phase, uint8_t slot = no_slot, uint8_t progress = 0) {
    Sample s;
    s.active = true;
    s.action = action;
    s.slot = slot;
    s.phase = phase;
    s.progress = progress;
    return s;
}

/// Erreur du MMU : ses données sont l'erreur, pas le mode (action inconnue)
Sample mmu_err(uint16_t code) {
    Sample s;
    s.active = true;
    s.phase = mmu_error;
    s.need = Need::fix;
    s.error = code;
    return s;
}

const Sample ended {};

/// Un chargement de l'emplacement 2 qui échoue sur une erreur du MMU, arrêté depuis l'erreur
void failed_load(Tracker &t, uint32_t at) {
    t.feed(step(Action::load, heating, 2), at);
    t.feed(step(Action::load, feeding, 2), at + 100);
    t.feed(mmu_err(4101), at + 200);
    t.feed(ended, at + 300);
}

} // namespace

TEST_CASE("op_status : un chargement qui réussit", "[od3d][op_status]") {
    Tracker t;
    CHECK_FALSE(t.now().active);
    CHECK(t.feed(step(Action::load, heating, 1, 10), 0));
    CHECK(t.now().active);
    CHECK(t.now().action == Action::load);
    CHECK(t.now().slot == 1);
    CHECK(t.now().progress == 10);
    CHECK(t.feed(step(Action::load, loading, 1, 60), 100));
    CHECK(t.now().phase == loading);
    CHECK(t.feed(ended, 200));
    CHECK_FALSE(t.now().active);
    CHECK(t.now().action == Action::none);
    CHECK_FALSE(t.failure().shown());
}

TEST_CASE("op_status : erreur du MMU puis « Réessayer » qui réussit : échec effacé", "[od3d][op_status]") {
    Tracker t;
    t.feed(step(Action::load, feeding, 3), 0);
    t.feed(mmu_err(4101), 100);
    CHECK(t.now().need == Need::fix);
    CHECK(t.now().action == Action::load); // gardée : l'erreur du MMU ne dit pas le mode
    REQUIRE(t.failure().shown());
    CHECK(t.failure().action == Action::load);
    CHECK(t.failure().slot == 3);
    CHECK(t.failure().step == feeding);
    CHECK(t.failure().error == 4101);
    CHECK(t.failure().at_ms == 100);
    // « Réessayer » : le MMU repart, l'échec reste affiché jusqu'à la fin
    t.feed(step(Action::load, feeding, 3), 200);
    CHECK(t.failure().shown());
    t.feed(step(Action::load, loading, 3), 300);
    t.feed(ended, 400);
    CHECK_FALSE(t.failure().shown());
}

TEST_CASE("op_status : erreur puis arrêt : échec gardé, avec la dernière étape", "[od3d][op_status]") {
    Tracker t;
    failed_load(t, 1000);
    REQUIRE(t.failure().shown());
    CHECK(t.failure().action == Action::load);
    CHECK(t.failure().slot == 2);
    CHECK(t.failure().step == feeding);
    CHECK(t.failure().error == 4101);
    CHECK(t.failure().at_ms == 1200);
    CHECK_FALSE(t.now().active);

    SECTION("une autre erreur du MMU, même phase : l'échec la suit") {
        Tracker u;
        u.feed(step(Action::cut, feeding, 0), 0);
        u.feed(mmu_err(4101), 100);
        CHECK(u.feed(mmu_err(4102), 200));
        CHECK(u.failure().error == 4102);
        CHECK(u.failure().at_ms == 200);
        CHECK_FALSE(u.feed(mmu_err(4102), 300)); // la même : rien ne change
        CHECK(u.failure().at_ms == 200);
    }
}

TEST_CASE("op_status : une annulation n'est pas un échec", "[od3d][op_status]") {
    SECTION("sans erreur") {
        Tracker t;
        t.feed(step(Action::preload, feeding, 0), 0);
        Sample c = step(Action::preload, feeding, 0);
        c.cancelling = true;
        t.feed(c, 100);
        CHECK(t.now().cancelling);
        t.feed(ended, 200); // la tâche Marlin a fini : « cancelling » n'est plus lu à la fin
        CHECK_FALSE(t.failure().shown());
    }
    SECTION("annulée, puis une erreur dont on sort par l'arrêt") {
        Tracker t;
        Sample c = step(Action::load, heating, 4);
        c.cancelling = true;
        t.feed(c, 0);
        t.feed(mmu_err(4101), 100);
        CHECK(t.failure().shown());
        t.feed(ended, 200);
        CHECK_FALSE(t.failure().shown());
    }
    SECTION("une annulation n'efface pas l'échec d'avant de la même action") {
        Tracker t;
        failed_load(t, 0);
        Sample c = step(Action::load, heating, 2);
        c.cancelling = true;
        t.feed(c, 1000);
        t.feed(ended, 1100);
        CHECK(t.failure().shown());
    }
}

TEST_CASE("op_status : la même action réussit plus tard : échec effacé", "[od3d][op_status]") {
    Tracker t;
    failed_load(t, 0);
    REQUIRE(t.failure().shown());
    t.feed(step(Action::load, heating, 2), 1000);
    CHECK(t.failure().shown()); // pendant l'opération, l'échec d'avant reste
    t.feed(step(Action::load, loading, 2), 1100);
    t.feed(ended, 1200);
    CHECK_FALSE(t.failure().shown());
}

TEST_CASE("op_status : « Précharger » réussit après « Précharger tout » raté : échec effacé", "[od3d][op_status]") {
    Tracker t;
    t.feed(step(Action::preload_all, feeding, 2), 0);
    t.feed(mmu_err(4101), 100);
    t.feed(ended, 200);
    REQUIRE(t.failure().action == Action::preload_all);
    t.feed(step(Action::preload, feeding, 2), 1000);
    t.feed(ended, 1100);
    CHECK_FALSE(t.failure().shown());
}

TEST_CASE("op_status : une autre action réussit : échec gardé", "[od3d][op_status]") {
    Tracker t;
    failed_load(t, 0);
    SECTION("autre action, même emplacement") {
        t.feed(step(Action::unload, heating, 2), 1000);
        t.feed(ended, 1100);
    }
    SECTION("même action, autre emplacement") {
        t.feed(step(Action::load, heating, 3), 1000);
        t.feed(ended, 1100);
    }
    SECTION("action inconnue") {
        t.feed(step(Action::none, feeding), 1000);
        t.feed(ended, 1100);
    }
    CHECK(t.failure().shown());
    CHECK(t.failure().action == Action::load);
    CHECK(t.failure().slot == 2);
}

TEST_CASE("op_status : dismiss() efface l'échec", "[od3d][op_status]") {
    Tracker t;
    failed_load(t, 0);
    const uint8_t before = t.serial();
    t.dismiss();
    CHECK_FALSE(t.failure().shown());
    CHECK(t.serial() != before);
    const uint8_t after = t.serial();
    t.dismiss(); // rien à effacer
    CHECK(t.serial() == after);

    SECTION("refermé pendant l'erreur : il ne revient pas tant que la même erreur dure") {
        Tracker u;
        u.feed(step(Action::eject, feeding, 1), 0);
        u.feed(mmu_err(4101), 100);
        u.dismiss();
        u.feed(mmu_err(4101), 200);
        CHECK_FALSE(u.failure().shown());
    }
}

TEST_CASE("op_status : serial() ne change que quand quelque chose change", "[od3d][op_status]") {
    Tracker t;
    CHECK_FALSE(t.feed(ended, 0)); // rien en cours, rien ne change
    CHECK(t.serial() == 0);
    CHECK(t.feed(step(Action::load, heating, 1, 5), 50));
    const uint8_t s = t.serial();
    CHECK_FALSE(t.feed(step(Action::load, heating, 1, 5), 100));
    CHECK_FALSE(t.feed(step(Action::load, heating, 1, 5), 150));
    CHECK(t.serial() == s);
    CHECK(t.feed(step(Action::load, heating, 1, 6), 200)); // l'avancement
    CHECK(t.serial() != s);
    // Un échantillon suivant sans emplacement ni action ne change rien : ils sont gardés
    const uint8_t s2 = t.serial();
    CHECK_FALSE(t.feed(step(Action::none, heating, no_slot, 6), 250));
    CHECK(t.serial() == s2);
    CHECK(t.now().slot == 1);
}

TEST_CASE("op_status : l'action se précise pendant l'opération, jamais l'inverse", "[od3d][op_status]") {
    Tracker t;
    t.feed(step(Action::none, 0), 0); // début d'une commande du MMU : rien de lisible
    CHECK(t.now().action == Action::none);
    t.feed(step(Action::load, feeding), 50); // le mode de Prusa
    CHECK(t.now().action == Action::load);
    t.feed(step(Action::preload, feeding, 2), 100); // la demande de l'atelier, un passage plus tard
    CHECK(t.now().action == Action::preload);
    CHECK(t.now().slot == 2);
    t.feed(step(Action::load, feeding), 150); // la demande a expiré : on garde la plus précise
    CHECK(t.now().action == Action::preload);
    CHECK(t.now().slot == 2);
    t.feed(step(Action::cut, feeding, 4), 200); // une autre demande : la première reste
    CHECK(t.now().action == Action::preload);
    CHECK(t.now().slot == 2);
    t.feed(ended, 250);
    // L'opération suivante repart de zéro
    t.feed(step(Action::unload, heating), 300);
    CHECK(t.now().action == Action::unload);
    CHECK(t.now().slot == no_slot);
}

TEST_CASE("op_status : erreur du MMU hors d'une opération connue : retenue par son code", "[od3d][op_status]") {
    Tracker t;
    t.feed(step(Action::none, 0), 0);
    t.feed(mmu_err(4105), 100);
    t.feed(ended, 200);
    REQUIRE(t.failure().shown());
    CHECK(t.failure().action == Action::none);
    CHECK(t.failure().error == 4105);
}

TEST_CASE("op_status : notre « Annuler », la règle de own_cancel_here()", "[od3d][op_status]") {
    // need, réponses de Prusa, opération annulable en cours, déchargement, chauffe
    CHECK(own_cancel_allowed(Need::none, false, true, false, false)); // chargement, préchargement
    CHECK(own_cancel_allowed(Need::none, false, true, true, true)); // chauffe d'un déchargement
    CHECK_FALSE(own_cancel_allowed(Need::none, false, true, true, false)); // déchargement commencé
    CHECK_FALSE(own_cancel_allowed(Need::none, true, true, false, false)); // le « Stop » de Prusa vaut
    CHECK_FALSE(own_cancel_allowed(Need::answer, false, true, false, false)); // une question
    CHECK_FALSE(own_cancel_allowed(Need::fix, false, true, false, false)); // une erreur
    CHECK_FALSE(own_cancel_allowed(Need::none, false, false, false, false)); // la tâche Marlin ne sait pas l'arrêter
    CHECK_FALSE(own_cancel_allowed(Need::none, false, false, true, true));
}

TEST_CASE("op_status : « Stop » répondu à l'erreur, puis Prusa range : échec gardé (T105)", "[od3d][op_status]") {
    Tracker t;
    t.feed(step(Action::load, heating, 2), 0);
    t.feed(step(Action::load, feeding, 2), 100);
    t.feed(mmu_err(4101), 200);
    Sample stop = mmu_err(4101);
    stop.stopped = true; // « Stop » envoyé depuis l'écran d'erreur
    t.feed(stop, 300);
    Sample tidy = step(Action::none, heating); // Prusa décharge avant de fermer : une étape normale
    tidy.stopped = true;
    t.feed(tidy, 400);
    t.feed(ended, 500);
    REQUIRE(t.failure().shown());
    CHECK(t.failure().action == Action::load);
    CHECK(t.failure().slot == 2);
    CHECK(t.failure().step == feeding);
}

// ---- « Annuler » du bandeau (UI-01, audit du 11/12) ----

TEST_CASE("op_status : ce que fait « Annuler » selon la phase", "[od3d][op_status][cancel]") {
    // need, « Stop » de Prusa dans la phase, purge, notre annulation permise
    CHECK(cancel_by(Need::none, true, false, false) == CancelBy::stop); // Parking, WaitingTemp, Ramming, Unloading, Inserting, Loading, Ejecting (_stoppable)
    CHECK(cancel_by(Need::none, true, false, true) == CancelBy::stop); // le « Stop » de Prusa passe avant le nôtre
    CHECK(cancel_by(Need::none, true, true, false) == CancelBy::purge); // Purging_stoppable : « Arrêter », la purge seule (UI-02)
    CHECK(cancel_by(Need::none, false, false, true) == CancelBy::own); // étapes du MMU d'un chargement de l'atelier, chauffe d'un déchargement
    CHECK(cancel_by(Need::none, false, true, false) == CancelBy::none); // Purging_unstoppable (INDX)
    CHECK(cancel_by(Need::none, false, false, false) == CancelBy::none); // _unstoppable, Unparking, changement d'outil pendant l'impression
    CHECK(cancel_by(Need::answer, true, false, false) == CancelBy::none); // UserPush_stoppable, MakeSureInserted_stoppable : la feuille
    CHECK(cancel_by(Need::answer, false, false, true) == CancelBy::none); // IsColor, IsFilamentUnloaded…
    CHECK(cancel_by(Need::fix, false, false, true) == CancelBy::none); // erreur du MMU : l'écran d'erreur
}

TEST_CASE("op_status : « Stop » tenu par Marlin : « Annulation... » jusqu'à la fin", "[od3d][op_status][cancel]") {
    CancelPress p;
    REQUIRE(p.press(CancelBy::stop, loading, 0) == CancelPress::Send::stop);
    CHECK(p.cancelling());
    CHECK_FALSE(p.step(true, loading, 50)); // Marlin ne l'a pas encore lu
    CHECK(p.cancelling());
    SECTION("l'opération finit dans sa phase") {
        CHECK_FALSE(p.step(true, loading, 500));
        CHECK(p.cancelling());
    }
    SECTION("elle range puis finit (Unparking) en moins de 2 s") {
        CHECK_FALSE(p.step(true, heating, 600));
        CHECK_FALSE(p.step(true, heating, 600 + CancelPress::lost_ms - 1));
        CHECK(p.cancelling());
    }
    CHECK_FALSE(p.step(false, 0, 5000)); // finie : tout s'oublie
    CHECK_FALSE(p.cancelling());
    CHECK_FALSE(p.refused());
}

TEST_CASE("op_status : « Stop » perdu (la phase a changé avant que Marlin le lise)", "[od3d][op_status][cancel]") {
    CancelPress p;
    REQUIRE(p.press(CancelBy::stop, heating, 1000) == CancelPress::Send::stop);
    CHECK_FALSE(p.step(true, loading, 1050)); // l'étape suivante : peut-être le rangement d'un « Stop » tenu
    CHECK(p.cancelling());
    CHECK_FALSE(p.step(true, feeding, 1050 + CancelPress::lost_ms - 1));
    CHECK(p.step(true, feeding, 1050 + CancelPress::lost_ms)); // l'opération continue : perdu, dit une fois
    CHECK_FALSE(p.cancelling()); // « Annulation... » ne reste pas écrit ; le bouton revient si la phase s'annule
    CHECK_FALSE(p.step(true, feeding, 9000));

    // Le Tracker : l'opération ne compte plus comme annulée, son échec reste
    Tracker t;
    Sample c = step(Action::load, heating, 2);
    c.cancelling = true;
    t.feed(c, 1000);
    t.feed(step(Action::load, feeding, 2), 3100);
    t.cancel_lost();
    t.feed(mmu_err(4101), 3200);
    t.feed(ended, 3300); // fini sur l'erreur, sans « Stop » répondu
    CHECK(t.failure().shown());
}

TEST_CASE("op_status : un appui qui ne peut rien annuler le dit, 3 s", "[od3d][op_status][cancel]") {
    CancelPress p;
    CHECK(p.press(CancelBy::none, loading, 100) == CancelPress::Send::nothing); // la phase a changé sous le doigt
    CHECK(p.refused());
    CHECK_FALSE(p.cancelling());
    p.step(true, loading, 100 + CancelPress::note_ms - 1);
    CHECK(p.refused());
    p.step(true, loading, 100 + CancelPress::note_ms);
    CHECK_FALSE(p.refused());

    SECTION("notre annulation : envoyée ; refusée si la tâche Marlin n'a plus rien à annuler") {
        CHECK(p.press(CancelBy::own, feeding, 5000) == CancelPress::Send::own);
        CHECK_FALSE(p.cancelling()); // c'est load_cancel qui dit « Annulation... »
        p.refuse(5000);
        CHECK(p.refused());
    }
    SECTION("fin de l'opération : la note part avec elle") {
        p.press(CancelBy::none, loading, 6000);
        p.step(false, 0, 6100);
        CHECK_FALSE(p.refused());
    }
}

TEST_CASE("op_status : « Stop » d'une question, même suivi", "[od3d][op_status][cancel]") {
    CancelPress p;
    p.sent(loading); // « Annuler » de la feuille de « Poussez le filament »
    CHECK(p.cancelling());
    CHECK_FALSE(p.step(true, loading, 0));
    CHECK(p.cancelling());
}

TEST_CASE("op_status : « Arrêter » pendant la purge n'est pas une annulation (UI-02)", "[od3d][op_status][cancel]") {
    constexpr uint16_t purging = 33, is_color = 35;
    CancelPress p;
    REQUIRE(p.press(CancelBy::purge, purging, 0) == CancelPress::Send::stop); // la même réponse que « Arrêter la purge »
    CHECK(p.ending_purge());
    CHECK_FALSE(p.cancelling()); // jamais « Annulation... » : le filament reste chargé
    CHECK_FALSE(p.step(true, purging, 50));
    CHECK(p.ending_purge());
    CHECK_FALSE(p.step(true, is_color, 300)); // la purge est finie : la question de la couleur
    CHECK_FALSE(p.ending_purge());
    CHECK_FALSE(p.cancelling());
    CHECK_FALSE(p.step(true, is_color, 5000)); // jamais déclaré perdu

    // Le Tracker : la fin de la purge ne compte pas comme une annulation (l'échec d'avant s'efface à la réussite)
    Tracker t;
    failed_load(t, 0);
    Sample e = step(Action::load, purging, 2);
    e.ending_purge = true;
    t.feed(e, 1000);
    t.feed(step(Action::load, is_color, 2), 1100);
    t.feed(ended, 1200);
    CHECK_FALSE(t.failure().shown());
}
