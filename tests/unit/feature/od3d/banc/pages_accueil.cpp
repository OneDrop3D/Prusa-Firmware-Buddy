/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.7, fiche T103) : l'accueil dans le banc d'images, avec la vraie
/// fonction de dessin (page_home_od3d). Sur l'imprimante, l'en-tête et les onglets sont des fenêtres et la vignette du
/// dernier fichier une fenêtre directe posée sur sa case : ici ui::header et ui::tab_bar en tiennent lieu, et la case
/// reste en attente (l'aplat sur lequel la vignette arrive).
#include <catch2/catch_test_macros.hpp> // avant nos en-têtes : les macros d'i18n.h cassent le libintl.h de Linux
#include "banc.hpp"

#include <gui/od3d/why_od3d.hpp>
#include <gui/od3d/page_home_od3d.hpp>

#include <string>

using namespace od3d;

namespace {

using style::Tone;

template <size_t N>
void set(std::array<char, N> &out, const char *s) {
    size_t i = 0;
    for (; s[i] && i + 1 < N; ++i) {
        out[i] = s[i];
    }
    out[i] = '\0';
}

HomeModel::Spool spool(std::optional<Color> color, uint8_t percent, const char *label, const char *state, Tone tone = Tone::neutral) {
    HomeModel::Spool s { .look = { color, percent }, .tone = tone, .loaded = tone == Tone::accent, .low = tone == Tone::warning };
    set(s.label, label);
    set(s.state, state);
    return s;
}

HomeModel base() {
    HomeModel m {};
    m.chrome = { .title = ui::tr(N_("Home")), .nozzle = 215, .bed = 60, .chamber = 35, .network = &img::lan_16x16, .tab = 0 };
    set(m.chrome.clock, "19:43");
    m.temps_icon = &img::temperature_16x16;
    set(m.temps_sub, "Stables");
    m.files_sub = ui::tr(N_("USB drive"));
    m.file = HomeModel::File::file;
    m.name = ui::raw("Cube");
    set(m.facts[0], "2 h 14");
    set(m.facts[1], "35 g");
    m.scene = true;
    return m;
}

/// MMU3 : 5 bobines, la 2e chargée, la 5e bientôt vide ; un fichier, sa vignette en attente
HomeModel example_mmu() {
    HomeModel m = base();
    m.mmu = m.mmu_label = true;
    m.spool_count = 5;
    m.spools[0] = spool(std::nullopt, 100, "1 Vide", "Vide");
    m.spools[1] = spool(Color::from_raw(0xEDEDED), 80, "2 PLA", "Charg\xC3\xA9", Tone::accent); // style: teinte de bobine d'exemple
    m.spools[2] = spool(Color::from_raw(0x2F6FD6), 60, "3 PLA", "~523 g"); // style: teinte de bobine d'exemple
    m.spools[3] = spool(Color::from_raw(0x2E9E5B), 35, "4 PETG", "~309 g"); // style: teinte de bobine d'exemple
    m.spools[4] = spool(Color::from_raw(0xD7263D), 2, "5 PLA", "~21 g", Tone::warning); // style: teinte de bobine d'exemple
    m.chrome.focus = HomeModel::tag_print;
    return m;
}

/// Sans MMU (firmware avec MMU, MMU désactivé) : une seule bobine large, la case du MMU sans libellé ; pas de fichier
HomeModel example_single() {
    HomeModel m = base();
    m.mmu = true;
    m.spool_count = 1;
    m.spools[0] = spool(Color::from_raw(0xD7263D), 70, "PETG", "Charg\xC3\xA9 \xC2\xB7 ~640 g", Tone::accent); // style: teinte de bobine d'exemple
    m.file = HomeModel::File::no_file;
    m.facts = {};
    m.chrome.focus = HomeModel::tag_spool0;
    return m;
}

/// INDX 8 têtes (pas de case du MMU) : deux rangées de cartes basses ; pas de clé USB
HomeModel example_indx() {
    HomeModel m = base();
    m.spool_count = 8;
    const char *const names[] = { "1 PLA", "2 PLA", "3 PETG", "4 ASA", "5 PLA", "6 Vide", "7 PETG", "8 PLA" };
    const uint32_t tints[] = { 0xEDEDED, 0x2F6FD6, 0x2E9E5B, 0xF2C14E, 0xD7263D, 0, 0x8E44AD, 0x1B1C1E }; // style: teintes de bobine d'exemple
    for (size_t i = 0; i < 8; ++i) {
        m.spools[i] = spool(tints[i] ? std::optional<Color>(Color::from_raw(tints[i])) : std::nullopt, 90, names[i], "", i == 2 ? Tone::accent : Tone::neutral); // style: teinte de bobine d'exemple
    }
    m.file = HomeModel::File::no_usb;
    m.facts = {};
    m.files_sub = ui::tr(N_("No USB drive"));
    set(m.temps_sub, "Encore chaud");
    m.chrome.focus = HomeModel::tag_temps;
    return m;
}

/// INDX 3 têtes : trois cartes larges (matière et état) ; le MMU qui démarre n'existe pas ici, une tête est inactive
HomeModel example_indx3() {
    HomeModel m = base();
    m.spool_count = 3;
    m.spools[0] = spool(Color::from_raw(0xEDEDED), 80, "1 PLA", "Charg\xC3\xA9", Tone::accent); // style: teinte de bobine d'exemple
    m.spools[1] = spool(Color::from_raw(0x2F6FD6), 2, "2 PLA", "~21 g", Tone::warning); // style: teinte de bobine d'exemple
    m.spools[2] = spool(std::nullopt, 100, "3", "Vide");
    m.spools[2].enabled = false;
    m.chrome.focus = HomeModel::tag_spool0 + 1;
    return m;
}

/// MMU qui démarre : bobines et « MMU » inactifs ; pas de fichier sur la clé, Classique : l'icône du dossier
HomeModel example_mmu_starting() {
    HomeModel m = example_mmu();
    for (HomeModel::Spool &s : m.spools) {
        s.enabled = false;
    }
    m.mmu_enabled = false;
    m.temps_icon = &img::heatbed_16x16; // le plateau chauffe
    set(m.temps_sub, "100/110\xC2\xB0");
    m.file = HomeModel::File::reading; // à l'allumage, la clé déjà là
    m.facts = {};
    m.scene = false;
    m.chrome.focus = HomeModel::tag_control;
    return m;
}

/// La page entière : sur l'imprimante l'en-tête et les onglets sont des fenêtres de l'écran
void home_page(ui::Canvas &c, const HomeModel &m) {
    draw_home(c, m);
    ui::header(c, m.chrome);
    ui::tab_bar(c, m.chrome);
}

/// L'image du dernier fichier est là (Thumb, un trou du flux) : un objet opaque sur le fond des vignettes, coins carrés
void home_page_image(ui::Canvas &c, const HomeModel &m) {
    home_page(c, m);
    c.fill(home_image, style::thumb_back);
    c.round(layout::centered(home_image, home_image.Width() / 3, home_image.Height() / 2), style::radius_small, m.spools[4].look.filament.value_or(style::accent));
}

} // namespace

TEST_CASE("od3d banc: home family (T103)") {
    const std::vector<Rect16> thumb { home_image }; // Thumb, prête : un trou du flux (vérification 8)
    banc::page("accueil-image", home_page_image, example_mmu(), thumb);
    HomeModel no_image = example_mmu();
    no_image.no_thumb = true;
    banc::page("accueil-sans-vignette", home_page, no_image, thumb);
    banc::page("accueil-mmu", home_page, example_mmu(), thumb);
    banc::page("accueil-sans-mmu", home_page, example_single(), thumb);
    banc::page("accueil-indx-8", home_page, example_indx(), thumb);
    banc::page("accueil-indx-3", home_page, example_indx3(), thumb);
    banc::page("accueil-mmu-demarre", home_page, example_mmu_starting(), thumb);
}

/// Impression en cours : la carte du fichier la montre, « Contrôle » éteint (origine, moteurs coupés)
HomeModel example_printing() {
    HomeModel m = example_mmu();
    m.printing = true;
    m.no_thumb = true; // la clé est à l'impression
    m.control_enabled = false;
    set(m.print_line, "Reste 1 h 23 \xC2\xB7 fin 14:32");
    set(m.print_percent, "47 %");
    m.percent = 47;
    return m;
}

TEST_CASE("od3d banc: home while printing (UI-49)") {
    HomeModel touched = example_printing(); // Contrôle touché : la phrase dans l'en-tête, 8 s
    ui::translate(ui::why::printing).copyToRAM(touched.chrome.notice.data(), touched.chrome.notice.size());
    banc::page("accueil-impression", home_page, touched);
    HomeModel paused = example_printing();
    paused.scene = false; // Classique : l'aplat et l'icône
    paused.name = ui::raw("Support ecran v3");
    set(paused.print_line, "Reste 1 h 23 \xC2\xB7 en pause");
    banc::page("accueil-impression-pause", home_page, paused);
    banc::only_changes(home_page, example_mmu(), example_printing(), { style::with_ring(home_file), style::with_ring(home_bottom(2)) });
}

TEST_CASE("od3d banc: home long file name") {
    HomeModel m = example_mmu();
    std::array<char, 64> name {};
    set(name, "Support ecran de bureau tres haut avec passe cable gauche");
    split_name(name, home_name.Width());
    CHECK(std::string(name.data()) == "Support ecran de bureau tres\nhaut avec passe cable gauche");
    m.name = ui::raw(name.data());
    set(m.facts[0], "12 h 40");
    set(m.facts[1], "1.2 kg");
    banc::page("accueil-nom-long", home_page, m);

    set(name, "court");
    split_name(name, home_name.Width());
    CHECK(std::string(name.data()) == "court");
    set(name, "un nom avec des espaces partout ici");
    split_name(name, home_name.Width());
    CHECK(std::string(name.data()) == "un nom avec des espaces\npartout ici");
    set(name, "a-bcdefghijklmnopqrstuvwxyz0123456"); // pas de coupure possible dans la 2e moitié
    split_name(name, home_name.Width());
    CHECK(std::string(name.data()) == "a-bcdefghijklmnopqrstuvwxyz01\n23456");
    std::fill(name.begin(), name.end() - 2, '\xC3'); // « é » × 31 : jamais coupé au milieu, le tampon tient
    for (size_t i = 1; i < 62; i += 2) {
        name[i] = '\xA9';
    }
    name[62] = '\0';
    split_name(name, home_name.Width());
    const size_t cut = std::string(name.data()).find('\n');
    CHECK((cut % 2 == 0 && cut > 40 && cut < 62));
    CHECK(name[63] == '\0');
}
