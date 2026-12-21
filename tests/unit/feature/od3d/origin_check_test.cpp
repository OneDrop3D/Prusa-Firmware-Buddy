// OneDrop3D (T234) : un décalage de l'origine n'est corrigé que s'il est vu deux fois.
#include <feature/od3d/origin_check_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d::origin_check;

TEST_CASE("origin_check: step rounding is not a shift, one motor cycle is") {
    CHECK(none({ 0.f, 0.f }));
    CHECK(none({ 0.0125f, -0.0125f }));
    CHECK_FALSE(none({ 0.4f, 0.4f })); // un cycle d'un seul moteur
    CHECK_FALSE(none({ 0.f, -0.8f }));
}

TEST_CASE("origin_check: a shift is corrected only when a second measure agrees") {
    const Shift lost { 0.4f, -0.4f };
    CHECK(confirmed(lost, Shift { 0.41f, -0.4f }));
    CHECK_FALSE(confirmed(lost, Shift { 0.f, 0.f })); // la première s'est trompée
    CHECK_FALSE(confirmed(lost, Shift { -0.4f, 0.4f }));
    CHECK_FALSE(confirmed(lost, std::nullopt));
    CHECK_FALSE(confirmed(std::nullopt, lost));
    CHECK_FALSE(confirmed(Shift { 0.f, 0.f }, Shift { 0.f, 0.f })); // rien à corriger
}
