/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.10, fiche T106) : « Déplacer les axes » et l'aperçu des
/// températures dans le banc d'images, avec les vraies fonctions de dessin. Sur l'imprimante l'en-tête et les onglets
/// sont des fenêtres de l'écran : ui::header et ui::tab_bar en tiennent lieu ici.
#include "banc.hpp"

#include <gui/od3d/page_move_od3d.hpp>
#include <gui/od3d/page_temperatures_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

using namespace od3d;

namespace {

template <size_t N>
void set(std::array<char, N> &out, const char *s) {
    size_t i = 0;
    for (; s[i] && i + 1 < N; ++i) {
        out[i] = s[i];
    }
    out[i] = '\0';
}

ui::Chrome chrome_of(ui::Text title) {
    ui::Chrome ch { .title = title, .has_back = true, .nozzle = 215, .bed = 60, .chamber = 32, .network = &img::lan_16x16, .tab = 0 };
    set(ch.clock, "19:43");
    return ch;
}

template <class Model>
void whole(ui::Canvas &c, const Model &m, void (*draw)(ui::Canvas &, const Model &)) {
    draw(c, m);
    ui::header(c, m.chrome);
    ui::tab_bar(c, m.chrome);
}

// ---- Déplacer les axes ----

MoveModel example_move(bool cold) {
    MoveModel m { .chrome = chrome_of(ui::tr(N_("Move axes"))) };
    set(m.z_text, "Z 12.4");
    set(m.e_text, cold ? "Trop froid" : "E 5.0");
    m.cold = cold;
    set(m.position, "X125.0 Y110.0");
    m.head_known = true;
    m.head = { move::pixel_x(125, m.bed_x_mm), move::pixel_y(110, m.bed_y_mm) };
    m.chrome.focus = cold ? MoveModel::tag_extrude : MoveModel::tag_x_plus;
    return m;
}

/// Sans origine : « X -- », pas de réticule ; le focus sur un pas
MoveModel example_move_unknown() {
    MoveModel m = example_move(false);
    set(m.z_text, "Z --");
    set(m.position, "X-- Y--");
    m.head_known = false;
    m.step = 0;
    m.chrome.focus = MoveModel::tag_step0 + 3;
    return m;
}

void move_page(ui::Canvas &c, const MoveModel &m) {
    whole(c, m, draw_move);
}

// ---- Températures ----

TemperaturesModel example_temperatures(bool printing) {
    TemperaturesModel m { .chrome = chrome_of(ui::tr(N_("Temperatures"))), .idle = !printing };
    const int16_t current[] = { 212, 60, 31 }, target[] = { 215, 60, 0 };
    const char *values[] = { "212\xC2\xB0", "60\xC2\xB0", "31\xC2\xB0" };
    const char *targets[] = { "Cible 215 \xC2\xB0"
                              "C",
        "Cible 60 \xC2\xB0"
        "C",
        "Sans cible" };
    for (uint8_t i = 0; i < 3; ++i) {
        TemperaturesModel::Heater &h = m.heaters[i];
        set(h.value, values[i]);
        set(h.target, targets[i]);
        h.target_c = target[i];
        for (uint8_t k = 0; k < TemperaturesModel::samples; ++k) {
            // Une montée vers la cible, puis le palier
            h.history[k] = int16_t(std::min<int>(current[i], 24 + (current[i] - 24) * k / 20));
        }
    }
    m.heaters[0].state = ui::tr(N_("Heats up"));
    m.heaters[0].state_tone = style::Tone::accent;
    m.heaters[1].state = ui::tr(N_("Stable"));
    m.heaters[2].enabled = !printing; // chambre : ventilateurs en manuel
    set(m.fans[0].percent, "50 %");
    m.fans[0].value = ui::raw(m.fans[0].percent.data());
    m.fans[1].value = ui::tr(N_("Auto"));
    m.fans[2].value = ui::tr(printing ? N_("No") : N_("Auto"));
    m.fans[2].accessory = printing ? ui::Accessory::toggle_off : ui::Accessory::toggle_on;
    m.chrome.focus = printing ? TemperaturesModel::tag_presets : TemperaturesModel::tag_nozzle;
    return m;
}

/// Chauffes coupées, la buse encore chaude
TemperaturesModel example_temperatures_off() {
    TemperaturesModel m = example_temperatures(false);
    for (uint8_t i = 0; i < 2; ++i) {
        set(m.heaters[i].target, "\xC3\x80 l'arr\xC3\xAAt");
        m.heaters[i].target_c = 0;
        m.heaters[i].state = ui::tr(N_("Cools down"));
        m.heaters[i].state_tone = style::Tone::accent;
    }
    return m;
}

void temperatures_page(ui::Canvas &c, const TemperaturesModel &m) {
    whole(c, m, draw_temperatures);
}

} // namespace

TEST_CASE("od3d banc: workshop family, control screens (T106)") {
    banc::page("deplacer", move_page, example_move(false));
    banc::page("deplacer-froid", move_page, example_move(true));
    banc::page("deplacer-sans-origine", move_page, example_move_unknown());
    for (const bool known : { true, false }) { // une impression démarrée à distance, page ouverte : tout ce qui bouge est éteint
        MoveModel m = known ? example_move(false) : example_move_unknown();
        m.locked = true;
        m.chrome.focus = ui::no_focus;
        banc::page(known ? "deplacer-impression" : "deplacer-impression-sans-origine", move_page, m);
    }
    banc::page("temperatures", temperatures_page, example_temperatures(false));
    banc::page("temperatures-impression", temperatures_page, example_temperatures(true));
    banc::page("temperatures-arret", temperatures_page, example_temperatures_off());
}

TEST_CASE("od3d move: bed map round trip (T106)") {
    // Le toucher du plan donne la position que le point montre
    for (const int16_t x : { int16_t(move::head_area.Left()), int16_t(move::head_area.Left() + 40), int16_t(move::head_area.Left() + move::head_area.Width() - 1) }) {
        CHECK(move::pixel_x(move::mm_x(x, 250), 250) == x);
    }
    for (const int16_t y : { int16_t(move::head_area.Top()), int16_t(move::head_area.Top() + 30), int16_t(move::head_area.Top() + move::head_area.Height() - 1) }) {
        CHECK(move::pixel_y(move::mm_y(y, 220), 220) == y);
    }
    CHECK(move::pixel_x(0, 250) == move::head_area.Left());
    CHECK(move::pixel_y(0, 220) == move::head_area.Top() + move::head_area.Height() - 1);
    // Les touches ne se chevauchent pas et restent dans la page
    for (uint8_t a = 0; a < MoveModel::tag_count; ++a) {
        CHECK(style::inside(style::page, move::key(a)));
        for (uint8_t b = 0; b < a; ++b) {
            CHECK_FALSE(move::key(a).HasIntersection(move::key(b)));
        }
    }
    CHECK(move::key(MoveModel::tag_z_plus).Width() >= style::h_key);
}
