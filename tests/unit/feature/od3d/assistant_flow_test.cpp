/// @file
/// OneDrop3D : la règle de l'assistant après les tests à l'accéléromètre (UI-42, UI-43)
#include <gui/od3d/assistant_flow_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d::assistant_flow;

namespace {
constexpr bool declared = true, cancelled = true, rest = true, on_bed = true, bed_checked = true;
} // namespace

TEST_CASE("od3d assistant: nothing heats before the accelerometer is removed (UI-42)") {
    // « Passer » à « Fixez l'accéléromètre » : il a pu être fixé ; la suite chauffe
    CHECK(after_accel(Accel::asked, declared, !cancelled, rest, on_bed, !bed_checked) == Next::detach);
    CHECK(after_accel(Accel::asked, !declared, !cancelled, rest, !on_bed, !bed_checked) == Next::detach);
    // « Passer » sans rien d'autre à faire : le retrait quand même, avant le bilan
    CHECK(after_accel(Accel::asked, declared, !cancelled, !rest, !on_bed, !bed_checked) == Next::detach);
    // Retrait confirmé (« C'est fait », plateau vide demandé en même temps) : les tests partent
    CHECK(after_accel(Accel::removed, declared, !cancelled, rest, on_bed, bed_checked) == Next::run);
    CHECK(after_accel(Accel::removed, declared, !cancelled, rest, on_bed, !bed_checked) == Next::bed);
    CHECK(after_accel(Accel::removed, declared, !cancelled, rest, !on_bed, !bed_checked) == Next::run);
}

TEST_CASE("od3d assistant: after a restart, ask once before heating if an accelerometer is declared (UI-42)") {
    CHECK(after_accel(Accel::unknown, declared, !cancelled, rest, on_bed, !bed_checked) == Next::detach);
    CHECK(after_accel(Accel::unknown, declared, !cancelled, rest, !on_bed, !bed_checked) == Next::detach);
    // Pas d'accéléromètre déclaré : rien à retirer
    CHECK(after_accel(Accel::unknown, !declared, !cancelled, rest, on_bed, !bed_checked) == Next::bed);
    CHECK(after_accel(Accel::unknown, !declared, !cancelled, rest, !on_bed, !bed_checked) == Next::run);
    // Une session qui finit sans chauffer ne demande rien d'inconnu
    CHECK(after_accel(Accel::unknown, declared, cancelled, rest, on_bed, !bed_checked) == Next::summary);
    CHECK(after_accel(Accel::unknown, declared, !cancelled, !rest, on_bed, !bed_checked) == Next::summary);
}

TEST_CASE("od3d assistant: cancelling never skips the removal it asked for (UI-42, UI-43)") {
    // Annuler pendant le refroidissement après une origine perdue, à « Retirez la chaussette », ou quand la série est
    // déjà à l'étape de retrait sous la question « Arrêter la série ? »
    CHECK(after_accel(Accel::asked, declared, cancelled, rest, on_bed, !bed_checked) == Next::detach);
    CHECK(after_accel(Accel::asked, !declared, cancelled, !rest, !on_bed, !bed_checked) == Next::detach);
    // Retrait confirmé, ou jamais demandé : le bilan
    CHECK(after_accel(Accel::removed, declared, cancelled, rest, on_bed, !bed_checked) == Next::summary);
}
