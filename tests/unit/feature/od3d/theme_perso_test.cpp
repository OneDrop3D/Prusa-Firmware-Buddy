// OneDrop3D : thèmes personnels (theme_perso_od3d.hpp, doc/od3d/THEME_PERSO.md). Les deux exemples sont fabriqués par
// l'outil de référence utils/od3d/theme_perso.py (utils/od3d/themes_perso/) : le lecteur C++ doit les accepter tels
// quels, et refuser sans planter tout fichier abîmé ou hostile.
#include <catch2/catch_test_macros.hpp>

#include <gui/od3d/theme_perso_od3d.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <unistd.h>
#include <vector>

using namespace od3d;
namespace tp = od3d::theme_perso;

namespace {

const std::string examples = OD3D_THEMES_PERSO_DIR;

std::vector<uint8_t> load_file(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
}

void save_file(const std::string &path, const std::vector<uint8_t> &data) {
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char *>(data.data()), std::streamsize(data.size()));
}

uint32_t get32(const std::vector<uint8_t> &d, size_t at) {
    return d[at] | d[at + 1] << 8 | d[at + 2] << 16 | uint32_t(d[at + 3]) << 24;
}

void put32(std::vector<uint8_t> &d, size_t at, uint32_t v) {
    for (int i = 0; i < 4; ++i) {
        d[at + i] = uint8_t(v >> (8 * i));
    }
}

/// La somme refaite après une retouche : le refus doit venir du contrôle visé, pas de la somme
void reseal(std::vector<uint8_t> &d) {
    put32(d, 12, tp::crc32(0, d.data() + 16, d.size() - 16));
}

struct TempDir {
    // un dossier par processus : ctest lance les cas en parallèle
    std::string path = (std::filesystem::temp_directory_path() / ("od3d_theme_perso_" + std::to_string(::getpid()))).string();
    TempDir() {
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
        tp::dir = path.c_str();
    }
    ~TempDir() {
        tp::dir = "/system";
        theme::apply(theme::Id::classic);
    }
    std::string file(const char *name) const {
        return path + "/" + name;
    }
};

tp::Error check(const std::vector<uint8_t> &d) {
    TempDir dir;
    save_file(dir.file("t.od3t"), d);
    tp::Header h;
    return tp::check_file(dir.file("t.od3t").c_str(), h);
}

} // namespace

TEST_CASE("od3d theme perso: les exemples de theme_perso.py sont acceptés", "[od3d][theme_perso]") {
    tp::Header h;
    REQUIRE(tp::check_file((examples + "/aube.od3t").c_str(), h) == tp::Error::ok);
    CHECK(std::string(h.name.data()) == "Aube");
    CHECK(std::string(h.category.data()) == "Paysages");
    CHECK(h.colors[tp::accent] == Color::from_raw(0xFFB36B));
    CHECK(h.colors[tp::surface] == Color::from_raw(0x3C3247));
    REQUIRE(h.led.has_value());
    CHECK(*h.led == Color::from_raw(0xFF8A3C));
    CHECK(h.art.size > 0);
    CHECK(h.tile.size > 0);
    CHECK(h.boot.size > 0);
    CHECK(h.sounds.size > 0);
    CHECK(tp::id_of(h) == 0x19cc98a3); // comme le « id » de theme_perso.py read

    tp::Header c;
    REQUIRE(tp::check_file((examples + "/circuit.od3t").c_str(), c) == tp::Error::ok);
    CHECK(std::string(c.name.data()) == "Circuit de nuit");
    CHECK(c.category[0] == '\0'); // « Mes thèmes »
    CHECK_FALSE(c.led.has_value());
    CHECK(c.boot.size == 0);
    CHECK(c.sounds.size == 0);
}

TEST_CASE("od3d theme perso: palette dérivée comme themes_od3d.py, sons", "[od3d][theme_perso]") {
    tp::Header h;
    REQUIRE(tp::check_file((examples + "/aube.od3t").c_str(), h) == tp::Error::ok);
    theme::External t;
    REQUIRE(tp::make_theme(h, t) == tp::Error::ok);
    const style::Palette &p = t.palette;
    CHECK(p.surface == Color::from_raw(0x3C3247));
    CHECK(p.tile == Color::from_raw(0x4A4158)); // surface + (14, 15, 17)
    CHECK(p.glass == Color::from_raw(0x3C324B)); // surface, bleu + 4 : la clé du verre
    CHECK(p.on_accent == Color::from_raw(0x000000)); // l'accent est clair
    CHECK(t.page_top == Color::from_raw(0x241E2C));
    CHECK(p.screen == Color::from_raw(0x1B1622)); // milieu du dégradé
    CHECK(p.warning == Color::from_raw(0xF2C14E));
    h.colors[tp::accent] = Color::from_raw(0xFFD200); // un accent jaune : l'alerte devient orange
    REQUIRE(tp::make_theme(h, t) == tp::Error::ok);
    CHECK(p.warning == Color::from_raw(0xFF8C1A));

    std::vector<uint8_t> d = load_file(examples + "/aube.od3t");
    tp::Sounds s;
    REQUIRE(tp::parse_sounds(std::span<const uint8_t>(d.data() + h.sounds.at, h.sounds.size), s) == tp::Error::ok);
    const auto boot = s.of(ui_sounds::Cue::boot);
    REQUIRE(boot.size() == 4);
    CHECK(boot[0].hz == 659);
    CHECK(boot[3].ms == 220);
    CHECK(s.of(ui_sounds::Cue::back).empty()); // pas donné : le son d'origine
    CHECK(s.of(ui_sounds::Cue::print_done).size() == 3);
}

TEST_CASE("od3d theme perso: rangement, remplacement, budget, retrait", "[od3d][theme_perso]") {
    TempDir dir;
    const auto aube = load_file(examples + "/aube.od3t"), circuit = load_file(examples + "/circuit.od3t");
    uint8_t slot = 99;
    save_file(dir.file("in.tmp"), aube);
    REQUIRE(tp::install(dir.file("in.tmp").c_str(), &slot) == tp::Error::ok);
    CHECK(slot == 0);
    CHECK_FALSE(std::filesystem::exists(dir.file("in.tmp"))); // renommé
    save_file(dir.file("in.tmp"), circuit);
    REQUIRE(tp::install(dir.file("in.tmp").c_str(), &slot) == tp::Error::ok);
    CHECK(slot == 1);
    // Même nom, même catégorie : il remplace l'ancien, à sa place
    const uint32_t changes = tp::changes;
    save_file(dir.file("in.tmp"), aube);
    REQUIRE(tp::install(dir.file("in.tmp").c_str(), &slot) == tp::Error::ok);
    CHECK(slot == 0);
    CHECK(tp::changes == changes + 1);
    uint8_t count = 0;
    CHECK(tp::used(&count) == aube.size() + circuit.size());
    CHECK(count == 2);
    tp::Header h;
    REQUIRE(tp::check_file((examples + "/circuit.od3t").c_str(), h) == tp::Error::ok);
    CHECK(tp::find(tp::id_of(h)) == std::optional<uint8_t>(1));
    CHECK(tp::find(0x12345678) == std::nullopt);

    // Un fichier refusé est effacé, rien n'est rangé
    auto bad = aube;
    bad[200] ^= 0xFF;
    save_file(dir.file("in.tmp"), bad);
    CHECK(tp::install(dir.file("in.tmp").c_str()) == tp::Error::crc);
    CHECK_FALSE(std::filesystem::exists(dir.file("in.tmp")));
    tp::used(&count);
    CHECK(count == 2);

    // Mis en place : palette, illustration lue dans le fichier, vignette
    theme::External t;
    tp::Sounds sounds;
    std::optional<Color> led;
    REQUIRE(tp::load(0, t, &sounds, &led));
    CHECK(led == std::optional<Color>(Color::from_raw(0xFF8A3C)));
    CHECK(sounds.of(ui_sounds::Cue::boot).size() == 4);
    theme::apply(t);
    CHECK(theme::external());
    CHECK(theme::active());
    CHECK(std::string(theme::now().name) == "Aube");
    CHECK(style::accent == Color::from_raw(0xFFB36B));
    CHECK(theme::is_key(style::canvas));
    CHECK(theme::under(style::canvas, 470, 10) != style::canvas); // le ciel de l'image, pas la couleur clé
    {
        theme::Tile tile(t.path.data(), t.tile, t.tile_size);
        CHECK(tile.ok());
    }
    CHECK(theme::boot_art(true)); // l'image de démarrage du fichier
    CHECK(theme::boot_art(false)); // de nouveau l'illustration
    // GUI-1 : un thème sans image de fond ne montre pas celle du thème précédent, même après l'image de démarrage
    t.art = 0;
    theme::apply(t);
    CHECK_FALSE(theme::active());
    CHECK(theme::under(style::canvas, 470, 10) == style::canvas);
    CHECK(theme::boot_art(true));
    CHECK_FALSE(theme::boot_art(false));
    theme::release();

    CHECK(tp::stored_slots() == 0b11);
    CHECK(tp::remove(1) == tp::Error::ok);
    CHECK(tp::stored_slots() == 0b01);
    CHECK(tp::remove(1) == tp::Error::not_found);
    CHECK(tp::remove(200) == tp::Error::not_found);
    tp::used(&count);
    CHECK(count == 1);
}

TEST_CASE("od3d theme perso: pendant une impression, le thème en place ne change pas (UI-28)", "[od3d][theme_perso]") {
    TempDir dir;
    const auto aube = load_file(examples + "/aube.od3t"), circuit = load_file(examples + "/circuit.od3t");
    uint8_t slot = 99;
    save_file(dir.file("in.tmp"), aube);
    REQUIRE(tp::install(dir.file("in.tmp").c_str(), &slot) == tp::Error::ok);
    REQUIRE(slot == 0);
    const uint32_t changes = tp::changes;
    // Aube est en place (emplacement 0) : la remplacer est refusé, le fichier envoyé effacé, l'ancien gardé
    save_file(dir.file("in.tmp"), aube);
    CHECK(tp::install(dir.file("in.tmp").c_str(), &slot, std::optional<uint8_t>(0)) == tp::Error::busy);
    CHECK_FALSE(std::filesystem::exists(dir.file("in.tmp")));
    CHECK(tp::changes == changes);
    tp::Header h;
    CHECK(tp::read_slot(0, h));
    // Un autre thème est rangé
    save_file(dir.file("in.tmp"), circuit);
    CHECK(tp::install(dir.file("in.tmp").c_str(), &slot, std::optional<uint8_t>(0)) == tp::Error::ok);
    CHECK(slot == 1);
    CHECK(tp::changes == changes + 1);
}

TEST_CASE("od3d theme perso: nombre et budget atteints", "[od3d][theme_perso]") {
    TempDir dir;
    auto aube = load_file(examples + "/aube.od3t");
    // 32 thèmes : des noms différents, le 33e est refusé
    for (int i = 0; i <= tp::slots; ++i) {
        auto d = aube;
        char name[32] = {};
        snprintf(name, sizeof name, "Aube %d", i);
        memcpy(d.data() + 16, name, sizeof name);
        reseal(d);
        save_file(dir.file("in.tmp"), d);
        const tp::Error e = tp::install(dir.file("in.tmp").c_str());
        CHECK(e == (i < tp::slots ? tp::Error::ok : tp::Error::full_count));
    }
    // Remplacer un thème rangé reste possible quand c'est plein
    {
        auto d = aube;
        memcpy(d.data() + 16, "Aube 3\0", 7);
        reseal(d);
        save_file(dir.file("in.tmp"), d);
        CHECK(tp::install(dir.file("in.tmp").c_str()) == tp::Error::ok);
    }
    CHECK(tp::room() <= tp::budget);
}

TEST_CASE("od3d theme perso: budget presque plein, un thème rangé se remplace encore (GUI-5)", "[od3d][theme_perso]") {
    TempDir dir;
    const auto aube = load_file(examples + "/aube.od3t"), circuit = load_file(examples + "/circuit.od3t");
    save_file(dir.file("in.tmp"), aube);
    REQUIRE(tp::install(dir.file("in.tmp").c_str()) == tp::Error::ok);
    // Le reste du budget pris par d'autres fichiers, à 1 Ko près
    uint32_t left = tp::budget - uint32_t(aube.size()) - 1024;
    for (uint8_t s = 1; left; ++s) {
        char path[96];
        tp::slot_path(s, path);
        const uint32_t n = std::min(left, tp::max_file_size);
        save_file(path, std::vector<uint8_t>(n));
        left -= n;
    }
    CHECK(tp::room() < aube.size()); // ce qu'un nouveau thème peut prendre
    CHECK(tp::disk_room() >= aube.size()); // mais le fichier peut être écrit à côté
    save_file(dir.file("in.tmp"), aube);
    CHECK(tp::install(dir.file("in.tmp").c_str()) == tp::Error::ok); // l'ancien compté comme libéré
    save_file(dir.file("in.tmp"), circuit);
    CHECK(tp::install(dir.file("in.tmp").c_str()) == tp::Error::full_space); // un nouveau : refusé
}

TEST_CASE("od3d theme perso: les catégories ne dépendent pas de l'ordre d'importation (GUI-2)", "[od3d][theme_perso]") {
    const auto tiles_of = [](std::initializer_list<const char *> categories) {
        tp::Categories c;
        for (const char *name : categories) {
            std::array<char, tp::category_size> category {};
            strncpy(category.data(), name, category.size() - 1);
            c.add(category);
        }
        c.finish();
        return c;
    };
    const auto names = [](const tp::Categories &c) {
        std::vector<std::string> out;
        for (size_t i = 0; i < c.n; ++i) {
            out.push_back(c.names[i].data());
        }
        return out;
    };
    using Names = std::vector<std::string>;
    CHECK(names(tiles_of({})).empty());
    // Un thème sans catégorie (« Mes thèmes ») avant les autres ne cache plus leurs catégories
    CHECK(names(tiles_of({ "", "Paysages", "F1" })) == Names { "", "Paysages", "F1" });
    CHECK(names(tiles_of({ "Paysages", "", "F1", "Paysages" })) == Names { "Paysages", "", "F1" });
    const auto c = tiles_of({ "", "Paysages" });
    CHECK(c.tile_of("Paysages") == 1);
    CHECK(c.tile_of("") == 0);
    CHECK(c.tile_of("Inconnue") == 0); // le repli : « Mes thèmes »
    CHECK(tiles_of({ "Paysages" }).tile_of("Inconnue") == tp::category_tiles); // pas montré : nulle part

    // Plus de catégories que de tuiles : les autres vont dans « Mes thèmes », la dernière s'il manque
    const auto many = tiles_of({ "A", "B", "C", "D", "E", "F" });
    CHECK(names(many) == Names { "A", "B", "C", "D", "" });
    CHECK(many.tile_of("E") == 4);
    CHECK(many.tile_of("F") == 4);
    const auto mine = tiles_of({ "A", "", "C", "D", "E", "F" });
    CHECK(names(mine) == Names { "A", "", "C", "D", "E" });
    CHECK(mine.tile_of("F") == 1);
}

TEST_CASE("od3d theme perso: un fichier abîmé ou hostile est refusé, jamais un plantage", "[od3d][theme_perso]") {
    const auto good = load_file(examples + "/aube.od3t");
    REQUIRE(check(good) == tp::Error::ok);
    tp::Header h;
    REQUIRE(tp::check_file((examples + "/aube.od3t").c_str(), h) == tp::Error::ok);

    auto d = good;
    d.resize(100);
    CHECK(check(d) == tp::Error::too_small);
    d = good;
    d.resize(tp::max_file_size + 1);
    CHECK(check(d) == tp::Error::too_big);
    d = good;
    d[0] = 'X';
    CHECK(check(d) == tp::Error::magic);
    d = good;
    d[4] = 2;
    CHECK(check(d) == tp::Error::version);
    d = good;
    d.resize(good.size() - 1); // coupé en route : la taille annoncée ne correspond plus
    CHECK(check(d) == tp::Error::size);
    d = good;
    d[d.size() - 1] ^= 1;
    CHECK(check(d) == tp::Error::crc);

    // Retouches resscellées : chaque contrôle doit voir le défaut lui-même
    const auto sealed = [&](auto &&edit) {
        auto e = good;
        edit(e);
        reseal(e);
        return check(e);
    };
    CHECK(sealed([](auto &e) { memset(e.data() + 16, 'A', 32); }) == tp::Error::name); // pas de 0 final
    CHECK(sealed([](auto &e) { e[16] = 0; }) == tp::Error::name); // vide
    CHECK(sealed([](auto &e) { e[17] = 0xC3; e[18] = 0x28; }) == tp::Error::name); // UTF-8 faux
    CHECK(sealed([](auto &e) { e[17] = '\n'; }) == tp::Error::name);
    CHECK(sealed([](auto &e) { e[48] = 'x'; memset(e.data() + 49, 'y', 23); }) == tp::Error::category);
    CHECK(sealed([](auto &e) { e[92] = 1; }) == tp::Error::layout); // réservé
    CHECK(sealed([&](auto &e) { put32(e, 96, 64); }) == tp::Error::layout); // image dans l'en-tête
    CHECK(sealed([&](auto &e) { put32(e, 100, uint32_t(good.size())); }) == tp::Error::layout); // au-delà du fichier
    CHECK(sealed([&](auto &e) { put32(e, 100, 0xFFFFFFF0u); }) == tp::Error::layout); // débordement de at + size
    CHECK(sealed([&](auto &e) { put32(e, 104, get32(e, 96)); }) == tp::Error::layout); // vignette sur le fond
    // Couleurs : cartes claires (texte illisible), fond = cartes (clés confondues)
    CHECK(sealed([](auto &e) { e[81] = 0xE0, e[82] = 0xE0, e[83] = 0xE0; }) == tp::Error::contrast);
    CHECK(sealed([](auto &e) { memcpy(e.data() + 81, e.data() + 75, 3); memcpy(e.data() + 78, e.data() + 75, 3); }) == tp::Error::colors);
    // Image : table des lignes, dimensions, nombre de couleurs
    CHECK(sealed([&](auto &e) { put32(e, h.art.at + 12 + 3 * (e[h.art.at + 10] | e[h.art.at + 11] << 8) + 40, 0x7FFFFFFF); }) == tp::Error::art);
    CHECK(sealed([&](auto &e) { e[h.art.at + 6] = 0x10; }) == tp::Error::art);
    CHECK(sealed([&](auto &e) { e[h.art.at + 10] = 0, e[h.art.at + 11] = 2; }) == tp::Error::art); // 512 couleurs
    CHECK(sealed([&](auto &e) { e[h.tile.at + 6] = 0x10; }) == tp::Error::tile);
    CHECK(sealed([&](auto &e) { e[h.boot.at + 4] = 1; }) == tp::Error::boot);
    // Image trop claire sous les textes de l'accueil : toute la palette de l'image au blanc
    CHECK(sealed([&](auto &e) { memset(e.data() + h.art.at + 12, 0xFF, 3 * (e[h.art.at + 10] | e[h.art.at + 11] << 8)); }) == tp::Error::text_zone);
    // Sons : trop de notes, note hors bornes, octets en trop
    CHECK(sealed([&](auto &e) { e[h.sounds.at] = 200; }) == tp::Error::sounds);
    CHECK(sealed([&](auto &e) { e[h.sounds.at + 1] = 5, e[h.sounds.at + 2] = 0; }) == tp::Error::sounds); // 5 Hz
}

TEST_CASE("od3d theme perso: sons, bornes", "[od3d][theme_perso]") {
    tp::Sounds s;
    std::vector<uint8_t> in(tp::cues, 0);
    CHECK(tp::parse_sounds(in, s) == tp::Error::ok); // aucun son : ceux d'origine
    in.push_back(0);
    CHECK(tp::parse_sounds(in, s) == tp::Error::sounds); // un octet de trop
    in.assign(tp::cues - 1, 0);
    CHECK(tp::parse_sounds(in, s) == tp::Error::sounds); // trop court
    // 16 notes de 300 ms : plus de 4 s
    in.assign(1, 16);
    for (int k = 0; k < 16; ++k) {
        in.insert(in.end(), { 0xE8, 0x03, 0x2C, 0x01 });
    }
    in.resize(in.size() + tp::cues - 1, 0);
    CHECK(tp::parse_sounds(in, s) == tp::Error::sounds);
    CHECK(tp::crc32(0, reinterpret_cast<const uint8_t *>("123456789"), 9) == 0xCBF43926); // CRC-32 de zlib
}
