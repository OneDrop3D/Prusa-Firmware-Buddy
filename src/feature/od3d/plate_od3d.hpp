/// @file
/// OneDrop3D (08/12, « une fonction pour mettre le plateau des Bambu Lab (le 256 par 256), notamment le CryoGrip, comme
/// cela l'imprimante le sait ») : plateau posé sur le lit. Les plateaux Bambu (257 × 257 mm) tiennent dans la CORE One,
/// sans encoches de centrage ; la zone d'impression reste celle de la machine. La cellule de charge palpe le vrai plateau :
/// aucun décalage Z. Seuls les plateaux froids (CryoGrip Pro de BIQU) changent quelque chose : pendant une impression, la
/// température du lit demandée par le G-code (M140/M190, préchauffe de l'aperçu) devient celle du plateau pour la matière
/// du fichier, jamais plus haute que celle du fichier ; un fichier tranché pour la plaque « Cold » de PrusaSlicer 3 (PLA à
/// 30 °C) prend celle du plateau, même plus haute (20/12). Une température mise à la main n'est jamais touchée.
/// Lisse, satiné ou granuleux (27/12) : Prusa donne les mêmes réglages aux trois. Une seule chose suit le grain : la buse palpe
/// le haut des grains, la première couche peut donc demander d'aller un peu plus bas (Bambu : 0,02 mm sur son PEI texturé).
/// Pur (testé dans tests/unit/feature/od3d) ; le réglage et la lecture du fichier sont dans plate_od3d.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace od3d::plate {

/// Réglage « Plateau » (od3d_store « OD3D Plate ») : ne jamais renuméroter, ajouter avant count
enum class Id : uint8_t {
    prusa, ///< satiné, d'origine (par défaut) : rien ne change
    bambu_smooth, ///< Bambu PEI lisse : comme le PEI de Prusa, l'imprimante le note seulement
    bambu_textured, ///< Bambu PEI texturé : idem
    cryogrip_glacier, ///< CryoGrip Pro Glacier (lisse, froid) : BIQU, PLA 45–55 °C, PETG 60–75 °C
    cryogrip_frostbite, ///< CryoGrip Pro Frostbite (gros grain, froid) : BIQU, PLA ~30–50 °C, PETG ~50–70 °C
    prusa_smooth, ///< PEI lisse
    prusa_textured, ///< poudré, gros grain
    count,
};

/// Matières qui ont une température propre sur un plateau froid ; les autres gardent celle du fichier
enum class Material : uint8_t {
    pla,
    petg,
    other,
};

/// Températures du lit des plateaux froids [°C], modifiables (od3d_store « OD3D Plate Temps »)
struct Temps {
    uint8_t glacier_pla = 50;
    uint8_t glacier_petg = 65;
    uint8_t frostbite_pla = 50; ///< 40 jusqu'au 20/12 ; BIQU : 50 au plus
    uint8_t frostbite_petg = 60;

    constexpr bool operator==(const Temps &) const = default;
};
static_assert(sizeof(Temps) == 4, "IMP-405 : taille enregistrée, relue au démarrage (une autre taille : std::terminate)");

/// Dans l'ordre des listes
inline constexpr std::array<Id, size_t(Id::count)> listed { Id::prusa, Id::prusa_smooth, Id::prusa_textured, Id::bambu_smooth, Id::bambu_textured, Id::cryogrip_glacier, Id::cryogrip_frostbite };

constexpr int place_in_list(Id id) {
    return int(std::find(listed.begin(), listed.end(), id) - listed.begin());
}

/// Hauteur de la première couche sur chaque plateau, le « Live Z » avec lequel l'impression commence [0,01 mm] (od3d_store « OD3D
/// Plate Z »), par Id ; négatif : plus près
struct Heights {
    std::array<int8_t, 12> z { 0, 0, -2 }; ///< Bambu texturé : la valeur de Bambu

    constexpr bool operator==(const Heights &) const = default;
};
static_assert(sizeof(Heights) == 12 && size_t(Id::count) <= 12 && size_t(Id::bambu_textured) == 2);
inline constexpr int8_t height_max = 10; ///< 0,1 mm : au-delà, c'est la buse ou la plaque qui est sale

constexpr float first_layer_z(Id id, const Heights &h) {
    return std::clamp(h.z[size_t(id)], int8_t(-height_max), height_max) / 100.f;
}

/// Le PETG se soude au PEI lisse et l'arrache : de la colle en bâton d'abord
constexpr bool tears(Id id, Material m) {
    return m == Material::petg && (id == Id::prusa_smooth || id == Id::bambu_smooth);
}

/// Bornes du réglage : au-dessus de 80 °C, ce n'est plus un plateau froid
inline constexpr uint8_t temp_min = 20;
inline constexpr uint8_t temp_max = 80;

constexpr Id id_of(uint8_t raw) {
    return raw < uint8_t(Id::count) ? Id(raw) : Id::prusa;
}

constexpr bool cold(Id id) {
    return id == Id::cryogrip_glacier || id == Id::cryogrip_frostbite;
}

/// Matière du fichier (filament_type du trancheur), sans tenir compte de la casse ; « PETG-CF », « PLA+ »… : other
constexpr Material material_of(std::string_view name) {
    const auto same = [](std::string_view a, std::string_view b) {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
            const auto low = [](char c) { return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c; };
            return low(x) == low(y);
        });
    };
    return same(name, "PLA") ? Material::pla : same(name, "PETG") ? Material::petg : Material::other;
}

/// Température du plateau pour une matière ; rien : celle du fichier
constexpr std::optional<int16_t> plate_temp(Id id, Material m, const Temps &t) {
    if (m == Material::other) {
        return std::nullopt;
    }
    switch (id) {
    case Id::cryogrip_glacier:
        return m == Material::pla ? t.glacier_pla : t.glacier_petg;
    case Id::cryogrip_frostbite:
        return m == Material::pla ? t.frostbite_pla : t.frostbite_petg;
    default:
        return std::nullopt;
    }
}

/// Température du lit pour une consigne du fichier pendant une impression. Matières du fichier : une seule autre que
/// PLA/PETG, ou aucune connue (impression par le port série), et c'est celle du fichier ; sinon la plus haute du
/// plateau pour ces matières (PLA + PETG : celle du PETG). Jamais plus haute que celle du fichier (M140 S0 reste 0), sauf
/// cold_file : file_temp est la température d'impression d'un fichier fait pour une plaque froide (is_cold_sheet), celle du
/// plateau posé est la bonne.
constexpr int16_t bed_target(int16_t file_temp, Id id, std::span<const Material> used, const Temps &t, bool cold_file = false) {
    if (!cold(id) || used.empty() || file_temp <= 0) {
        return file_temp;
    }
    int16_t plate = 0;
    for (const Material m : used) {
        const auto pt = plate_temp(id, m, t);
        if (!pt) {
            return file_temp;
        }
        plate = std::max(plate, *pt);
    }
    return cold_file ? plate : std::min(file_temp, plate);
}

/// Ligne du bloc JSON de fin où PrusaSlicer 3 note la plaque choisie : « ;  "sheet": {"id": "cold", "name": "Cold", "type":
/// "cold", … ». GcodeBuffer n'en garde que 80 caractères : « "features": {"cold": true} » est coupé, pas le type
constexpr bool is_cold_sheet(std::string_view line) {
    const size_t at = line.find_first_not_of("; ");
    return at != line.npos && line.substr(at).starts_with("\"sheet\": {") && line.find("\"type\": \"cold\"") != line.npos;
}

/// IMP-102 : consigne du lit d'une de nos mesures (PA, débit, température minimale, assistant) pour la matière de
/// l'emplacement : la règle d'une impression de cette seule matière, jamais plus chaude que temp
constexpr int16_t measure_target(int16_t temp, Id id, std::string_view material, const Temps &t) {
    const Material m = material_of(material);
    return bed_target(temp, id, std::span(&m, 1), t);
}

// ---- Firmware (plate_od3d.cpp) ----

Id current();
void set_current(Id id); ///< oublie aussi le maillage gardé (F44) : il a été palpé sur l'autre plateau
Temps temps();
void set_temps(const Temps &t);
float first_layer_z(); ///< du plateau posé [mm]
void set_first_layer_z(float mm);

/// Consigne du lit d'un G-code de l'impression (M140/M190, préchauffe de l'aperçu) : celle du plateau froid pour les
/// matières du fichier (GCodeInfo), sinon celle du fichier. À n'appeler que pour une impression.
int16_t for_print(int16_t file_temp);

/// measure_target() avec le plateau posé : à passer à chaque consigne du lit d'une de nos mesures
int16_t for_measure(int16_t temp, std::string_view material);

} // namespace od3d::plate
