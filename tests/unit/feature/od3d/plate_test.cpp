// OneDrop3D (08/12) : plateau posé ; la consigne du lit d'une impression sur un plateau froid (CryoGrip).
#include <feature/od3d/plate_od3d.hpp>

#include <array>
#include <catch2/catch_test_macros.hpp>

using namespace od3d::plate;

namespace {
constexpr Temps t {};
constexpr std::array<Material, 1> pla { Material::pla };
constexpr std::array<Material, 1> petg { Material::petg };
constexpr std::array<Material, 2> pla_petg { Material::pla, Material::petg };
constexpr std::array<Material, 2> pla_asa { Material::pla, Material::other };
} // namespace

TEST_CASE("plate: non-cold plates keep the file's bed temperature") {
    for (Id id : { Id::prusa, Id::bambu_smooth, Id::bambu_textured }) {
        CHECK(bed_target(60, id, pla, t) == 60);
        CHECK(bed_target(80, id, petg, t) == 80);
    }
}

TEST_CASE("plate: cold plates use their own temperature per material") {
    CHECK(bed_target(60, Id::cryogrip_glacier, pla, t) == 50);
    CHECK(bed_target(80, Id::cryogrip_glacier, petg, t) == 65);
    CHECK(bed_target(60, Id::cryogrip_frostbite, pla, t) == 50);
    CHECK(bed_target(85, Id::cryogrip_frostbite, petg, t) == 60);
    CHECK(bed_target(85, Id::cryogrip_frostbite, pla_petg, t) == 60); // PLA + PETG : celle du PETG
}

TEST_CASE("plate: never above the file, never for other materials or unknown files") {
    CHECK(bed_target(35, Id::cryogrip_glacier, pla, t) == 35); // le fichier demande moins : il gagne
    CHECK(bed_target(0, Id::cryogrip_glacier, pla, t) == 0); // M140 S0 de fin : lit coupé
    CHECK(bed_target(100, Id::cryogrip_glacier, pla_asa, t) == 100); // une autre matière : rien ne change
    CHECK(bed_target(115, Id::cryogrip_frostbite, std::span<const Material> {}, t) == 115); // port série : matières inconnues
    Temps custom = t;
    custom.frostbite_pla = 30;
    CHECK(bed_target(60, Id::cryogrip_frostbite, pla, custom) == 30);
}

TEST_CASE("plate: PrusaSlicer 3 cold sheet, the plate's own temperature even above the file") {
    CHECK(bed_target(30, Id::cryogrip_glacier, pla, t, true) == 50); // PLA de PrusaSlicer sur « Cold » : 30 °C
    CHECK(bed_target(30, Id::cryogrip_frostbite, pla, t, true) == 50);
    CHECK(bed_target(70, Id::cryogrip_glacier, pla, t, true) == 50);
    CHECK(bed_target(0, Id::cryogrip_glacier, pla, t, true) == 0); // M140 S0 de fin
    CHECK(bed_target(30, Id::prusa, pla, t, true) == 30); // pas de plateau froid déclaré : le fichier
    CHECK(bed_target(65, Id::cryogrip_glacier, pla_asa, t, true) == 65);

    // Vraies lignes de PrusaSlicer 3.0.0-alpha15, coupées à 80 caractères comme GcodeBuffer
    constexpr std::string_view cold_line = R"(;       "sheet": {"id": "cold", "name": "Cold", "type": "cold", "features": {"cold": true}},)";
    constexpr std::string_view satin_line = R"(;       "sheet": {"id": "satin", "name": "Satin", "type": "satin", "features": {"cold": false}},)";
    CHECK(is_cold_sheet(cold_line.substr(0, 80)));
    CHECK_FALSE(is_cold_sheet(satin_line.substr(0, 80)));
    CHECK_FALSE(is_cold_sheet(""));
    CHECK_FALSE(is_cold_sheet("; "));
    CHECK_FALSE(is_cold_sheet("; filament_type = PLA"));
}

TEST_CASE("plate: material names and stored ids") {
    CHECK(material_of("PLA") == Material::pla);
    CHECK(material_of("pla") == Material::pla);
    CHECK(material_of("PETG") == Material::petg);
    CHECK(material_of("PETG-CF") == Material::other);
    CHECK(material_of("PLA+") == Material::other);
    CHECK(material_of("") == Material::other);
    CHECK(id_of(uint8_t(Id::cryogrip_frostbite)) == Id::cryogrip_frostbite);
    CHECK(id_of(200) == Id::prusa); // valeur abîmée : plateau d'origine
    CHECK(cold(Id::cryogrip_glacier));
    CHECK_FALSE(cold(Id::bambu_textured));
}

TEST_CASE("plate: IMP-102, our measures heat the bed like a print of their single material") {
    CHECK(measure_target(85, Id::cryogrip_glacier, "PETG", t) == 65); // l'assistant chauffait à 85 °C
    CHECK(measure_target(60, Id::cryogrip_frostbite, "PLA", t) == 50);
    CHECK(measure_target(85, Id::cryogrip_frostbite, "petg", t) == 60);
    CHECK(measure_target(85, Id::prusa, "PETG", t) == 85); // plateau d'origine : rien ne change
    CHECK(measure_target(60, Id::bambu_textured, "PLA", t) == 60);
    CHECK(measure_target(35, Id::cryogrip_glacier, "PLA", t) == 35); // jamais plus chaud que demandé
    CHECK(measure_target(0, Id::cryogrip_glacier, "PLA", t) == 0);
    CHECK(measure_target(100, Id::cryogrip_glacier, "ASA", t) == 100); // autre matière : comme une impression
}

TEST_CASE("plate: lisse, satiné, granuleux (27/12)") {
    for (int i = 0; i < int(Id::count); ++i) {
        CHECK(listed[size_t(place_in_list(id_of(uint8_t(i))))] == id_of(uint8_t(i))); // toutes dans la liste, une fois
    }
    constexpr Heights stock {};
    CHECK(first_layer_z(Id::prusa, stock) == 0.f);
    CHECK(first_layer_z(Id::bambu_textured, stock) == -0.02f);
    Heights odd = stock;
    odd.z[size_t(Id::prusa_textured)] = -100; // fichier de réglages abîmé : jamais plus de 0,1 mm
    CHECK(first_layer_z(Id::prusa_textured, odd) == -0.1f);
    CHECK((tears(Id::prusa_smooth, Material::petg) && tears(Id::bambu_smooth, Material::petg)));
    CHECK_FALSE((tears(Id::prusa, Material::petg) || tears(Id::prusa_smooth, Material::pla)));
}
