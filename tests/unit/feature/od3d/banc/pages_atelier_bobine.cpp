/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.10, fiche T106) : l'assistant « Changer la bobine » (étapes 1 et
/// 3) et l'utilisation d'une bobine dans le banc d'images, avec les vraies fonctions de dessin. Sur l'imprimante l'en-tête
/// et les onglets sont des fenêtres de l'écran : ui::header et ui::tab_bar en tiennent lieu ici.
#include "banc.hpp"

#include <gui/od3d/page_mmu_speed_od3d.hpp>
#include <gui/od3d/page_spool_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <iterator>

using namespace od3d;

namespace {

using Mark = ui::StepSpec::Mark;

template <size_t N>
void set(std::array<char, N> &out, const char *s) {
    size_t i = 0;
    for (; s[i] && i + 1 < N; ++i) {
        out[i] = s[i];
    }
    out[i] = '\0';
}

ui::Chrome chrome_of(ui::Text title) {
    ui::Chrome ch { .title = title, .has_back = true, .nozzle = 24, .bed = 21, .chamber = 22, .network = &img::lan_16x16, .tab = 2 };
    set(ch.clock, "19:43");
    return ch;
}

// ---- Assistant ----

ChangeSpoolModel example_change(uint8_t step) {
    using M = ChangeSpoolModel;
    ChangeSpoolModel m { .chrome = chrome_of(ui::raw("Nouvelle bobine 2")), .step = step, .slot = 1 };
    m.steps = { {
        { ui::tr(N_("1 \xC2\xB7 Remove")), step == 1 ? Mark::current : Mark::done },
        { ui::tr(N_("2 \xC2\xB7 Insert")), step == 2 ? Mark::current : step < 2 ? Mark::todo : Mark::done },
        { ui::tr(N_("3 \xC2\xB7 Choose")), step == 3 ? Mark::current : Mark::todo },
    } };
    m.picture = { Color::from_raw(0x2F6FD6), 40 }; // style: teinte de bobine d'exemple
    set(m.title, "Retirer la bobine 2");
    set(m.text, "Tirez le filament hors de l'entr\xC3\xA9" "e 2 \xC3\xA0 l'arri\xC3\xA8re du MMU, retirez la bobine, puis appuyez.");
    text::wrap(m.text.data(), change_spool::text_w);
    static constexpr const char *materials[] = { "PLA", "PETG", "ASA", "PC", "FLEX", "PVB", "Autre" }; // MMU-4 : « Autre »
    static_assert(std::size(materials) == M::materials);
    for (uint8_t i = 0; i < M::materials; ++i) {
        m.material[i] = ui::raw(materials[i]);
    }
    const uint32_t paints[] = { 0xF2F2F2, 0x1C1C1C, 0xD7263D, 0xF39C12, 0xF2C230, 0x2E9E5B, 0x2F6FD6, 0x8E44AD, 0x8E44C9 };
    static_assert(std::size(paints) == M::paints, "une teinte d'exemple par couleur proposée (au-delà : lecture hors du tableau)");
    for (uint8_t i = 0; i < M::paints; ++i) {
        m.paint[i] = { Color::from_raw(paints[i]), 100 }; // style: teintes proposées d'exemple
    }
    static constexpr const char *weights[] = { "250 g", "500 g", "750 g", "1 kg", "2 kg", "Autre" };
    for (uint8_t i = 0; i < M::weights; ++i) {
        m.weight[i] = ui::raw(weights[i]);
    }
    m.material_chosen = 1;
    m.paint_chosen = 5;
    m.weight_chosen = 3;
    m.done = { Color::from_raw(0x2E9E5B), 100 }; // style: teinte de bobine d'exemple
    m.paint_name = ui::raw("vert");
    m.partial = step == 3;
    m.waiting = step == 2;
    m.primary_enabled = !m.waiting;
    m.primary = step == 3 ? ui::raw("Termin\xC3\xA9 \xC2\xB7 PETG vert") : ui::tr(step == 2 ? N_("Waiting for the filament") : N_("It's done"));
    if (step == 2) {
        m.picture = { spool::tint::white, 100 };
        set(m.title, "Ins\xC3\xA9rez la nouvelle bobine");
        set(m.text, "Poussez le filament dans l'entr\xC3\xA9" "e 2 : le MMU l'attrape tout seul.");
        text::wrap(m.text.data(), change_spool::text_w);
    }
    m.chrome.focus = step == 3 ? M::tag_paint0 + 2 : step == 2 ? M::tag_cancel : M::tag_primary;
    return m;
}

/// « Matière et couleur » d'une bobine suivie : pas de reste à demander ; aucune couleur de la liste
ChangeSpoolModel example_material_only() {
    ChangeSpoolModel m = example_change(3);
    m.steps[0].mark = m.steps[1].mark = Mark::skipped;
    m.paint_chosen = -1;
    m.paint_name = ui::tr(N_("No color chosen"));
    m.partial = false;
    m.primary = ui::raw("Termin\xC3\xA9 \xC2\xB7 PETG \xC2\xB7 1 kg");
    m.chrome.focus = ChangeSpoolModel::tag_primary;
    return m;
}

void change_page(ui::Canvas &c, const ChangeSpoolModel &m) {
    draw_change_spool(c, m);
    ui::header(c, m.chrome);
    ui::tab_bar(c, m.chrome);
}

// ---- Utilisation ----

SpoolUsageModel example_usage(bool low) {
    SpoolUsageModel m { .chrome = chrome_of(ui::raw("Emplacement 3")), .look = { Color::from_raw(0x2F6FD6), uint8_t(low ? 10 : 52) }, .low = low }; // style: teinte de bobine d'exemple
    set(m.weight, low ? "119 g" : "523 g");
    set(m.detail, low ? "~39 m \xC2\xB7 12 %" : "~175 m \xC2\xB7 52 %");
    set(m.name, "PLA bleu");
    set(m.values[0], "1 kg");
    set(m.values[1], low ? "119 g" : "523 g");
    set(m.values[2], "150 g");
    m.enabled = { true, true, true, true };
    set(m.note, "Utilis\xC3\xA9 depuis la pose : 477 g\nDerni\xC3\xA8re impression : 38 g");
    text::wrap(m.note.data(), spool_usage_page::note_w);
    m.chrome.focus = SpoolUsageModel::tag_remaining;
    return m;
}

/// Une bobine sans suivi ni étiquette : seul le poids net se règle
SpoolUsageModel example_usage_untracked() {
    SpoolUsageModel m = example_usage(false);
    set(m.values[2], "--");
    m.enabled = { true, false, false, false };
    set(m.note, "R\xC3\xA9glez le poids net de la bobine pour commencer son suivi.");
    text::wrap(m.note.data(), spool_usage_page::note_w);
    m.chrome.focus = SpoolUsageModel::tag_net;
    return m;
}

void usage_page(ui::Canvas &c, const SpoolUsageModel &m) {
    draw_spool_usage(c, m);
    ui::header(c, m.chrome);
    ui::tab_bar(c, m.chrome);
}

} // namespace

TEST_CASE("od3d banc: spool wizard and usage (T106)") {
    // La coupure des phrases de l'écran
    char s[] = "ab \xC3\xA9\xC3\xA9 cd ef";
    text::wrap(s, text::width("ab \xC3\xA9\xC3\xA9"));
    CHECK(std::strcmp(s, "ab \xC3\xA9\xC3\xA9\ncd ef") == 0);
    char word[] = "abcdefgh ij";
    text::wrap(word, text::width("abcd"));
    CHECK(std::strcmp(word, "abcdefgh\nij") == 0);

    // MMU-4 : une matière hors de la liste reste celle de la bobine (ABS devenait PLA) ; la case « Autre » est choisie
    using namespace change_spool;
    CHECK(material_index("PETG") == 1);
    CHECK(material_index("PVB") == 5);
    CHECK(material_index("") == 0);
    CHECK(material_index("ABS") == kept_material);
    CHECK(material_index("PLA+") == kept_material);
    CHECK(kept_material + 1 == ChangeSpoolModel::materials); // la dernière case

    banc::page("assistant-bobine-retirer", change_page, example_change(1));
    banc::page("assistant-bobine-inserer", change_page, example_change(2));
    banc::page("assistant-bobine-choisir", change_page, example_change(3));
    banc::page("assistant-bobine-matiere", change_page, example_material_only());
    banc::page("utilisation-bobine", usage_page, example_usage(false));
    banc::page("utilisation-bobine-basse", usage_page, example_usage(true));
    banc::page("utilisation-bobine-sans-suivi", usage_page, example_usage_untracked());
}
