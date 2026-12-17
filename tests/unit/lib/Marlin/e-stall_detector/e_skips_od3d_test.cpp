// OneDrop3D (S2) : sauts de l'extrudeur comptés derrière le détecteur de Prusa, sans changer ce qu'il décide
#include <catch2/catch_test_macros.hpp>

#include "e-stall_detector.h"
#include <feature/od3d/e_skips_od3d.hpp>

namespace {

/// Un saut : la force tombe d'un coup (relevé de Prusa, e-stall_detector_test.cpp), puis revient
void one_skip(EMotorStallDetector &d, uint32_t &us) {
    for (const int32_t v : { 1997572, 2054684, 2096993, 2125882, 2072601, 585962, 1976478, 1997572, 1997572, 1997572, 1997572, 1997572 }) {
        d.ProcessSample(v, us += 3000);
    }
}

} // namespace

TEST_CASE("e_skips : un saut isolé, sans alerte de Prusa, est compté une fois") {
    auto &j = od3d::e_skips::journal;
    EMotorStallDetector d;
    d.SetEnabled();
    uint32_t us = 0;

    for (int i = 0; i < 12; ++i) {
        d.ProcessSample(2000000, us += 3000); // filtre établi
    }
    d.Evaluate(false, true);
    j.reset();

    one_skip(d, us);
    CHECK_FALSE(d.Evaluate(true, true)); // Prusa n'alerte pas
    CHECK(j.count() == 1);
    CHECK(j.highest_front() > d.DetectionThreshold());

    // Extrudeur arrêté ou qui recule : oublié
    one_skip(d, us);
    d.Evaluate(false, true);
    one_skip(d, us);
    d.Evaluate(true, false);
    CHECK(j.count() == 1);

    // Changement d'outil (détection bloquée) : oublié
    {
        BlockEStallDetection block;
        auto &shared = EMotorStallDetector::Instance();
        one_skip(shared, us);
        shared.Evaluate(true, true);
    }
    CHECK(j.count() == 1);

    // Force régulière : le front le plus fort reste celui du saut
    const float before = j.highest_front();
    for (int i = 0; i < 12; ++i) {
        d.ProcessSample(2000000 + i * 1000, us += 3000);
    }
    d.Evaluate(true, true);
    CHECK(j.count() == 1);
    CHECK(j.highest_front() == before);

    // Impression suivante
    j.reset();
    CHECK(j.count() == 0);
    CHECK(j.highest_front() == 0.f);
}
