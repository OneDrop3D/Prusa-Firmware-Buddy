/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.8, fiche T104) : la famille Imprimer dans le banc d'images, avec
/// les vraies fonctions de dessin : la grille des fichiers (page_files_od3d), « Avant l'impression »
/// (page_preview_od3d) et « Annuler des objets » (page_objects_od3d). Sur l'imprimante, l'en-tête et les onglets sont
/// des fenêtres, les vignettes et le plan du plateau des fenêtres directes peintes après le flux : ici, ui::header,
/// ui::tab_bar et des images d'exemple en tiennent lieu.
#include "banc.hpp"

#include <gui/od3d/page_files_od3d.hpp>
#include <gui/od3d/page_objects_od3d.hpp>
#include <gui/od3d/page_preview_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <deque>

using namespace od3d;

namespace {

using style::Tone;
using Kind = FileGridModel::Card::Kind;

template <size_t N>
void set(std::array<char, N> &out, const char *s) {
    size_t i = 0;
    for (; s[i] && i + 1 < N; ++i) {
        out[i] = s[i];
    }
    out[i] = '\0';
}

ui::Chrome chrome_of(ui::Text title) {
    ui::Chrome ch { .title = title, .has_back = true, .nozzle = 24, .bed = 21, .chamber = 22, .network = &img::lan_16x16, .tab = 1 };
    set(ch.clock, "19:43");
    return ch;
}

const spool::Look white { Color::from_raw(0xEDEDED), 100 };
const spool::Look blue { Color::from_raw(0x2F6FD6), 100 };
const spool::Look green { Color::from_raw(0x2E9E5B), 100 };
const spool::Look red { Color::from_raw(0xD7263D), 100 };
const spool::Look black { Color::from_raw(0x2A2A2A), 100 };

/// Une vignette d'exemple (sur l'imprimante : la fenêtre directe, peinte après le flux) : un pavé de la couleur sur le
/// fond des vignettes
void fake_image(ui::Canvas &c, Rect16 r, Color color) {
    c.fill(r, style::thumb_back);
    c.round(layout::centered(r, r.Width() / 3, r.Height() / 2), style::radius_small, color);
}

// ---- La grille ----

struct GridExample {
    FileGridModel m;
    std::array<std::optional<Color>, FileGridModel::places> images {}; ///< vignettes déjà lues
};

void grid_page(ui::Canvas &c, const GridExample &g) {
    draw_file_grid(c, g.m);
    for (uint8_t i = 0; i < FileGridModel::places; ++i) {
        if (g.images[i] && g.m.count) {
            fake_image(c, grid_image(i), *g.images[i]);
        }
    }
    ui::header(c, g.m.chrome);
    ui::tab_bar(c, g.m.chrome);
}

FileGridModel::Card card(Kind kind, const char *name, const char *info = "", uint8_t spools = 0) {
    FileGridModel::Card c { .kind = kind, .spools = spools };
    set(c.name, name);
    set(c.info, info);
    return c;
}

FileGridModel::Card file(const char *name, const char *info, uint8_t spools, const char *layer = "") {
    FileGridModel::Card c = card(Kind::file, name, info, spools);
    set(c.layer, layer);
    return c;
}

/// Les bobines de l'exemple : blanc, vert, rouge, bleu, (pas de bobine), puis 3 de l'INDX
void spools_of(FileGridModel &m) {
    m.colors = { Color::from_raw(0xEDEDED), Color::from_raw(0x2E9E5B), Color::from_raw(0xD7263D), Color::from_raw(0x2F6FD6), {}, Color::from_raw(0x2A2A2A), {}, {} };
    m.no_spool = 1 << 4;
}

GridExample example_grid() {
    GridExample g { .m = { .chrome = chrome_of(ui::raw("Fichiers 1-4/25")), .count = 25 } };
    spools_of(g.m);
    g.m.cards = { {
        file("Cube", "2 h 14 \xC2\xB7 38 g", 0b1, "0.2 mm"),
        file("Rehausseur pied bureau", "5 h 02 \xC2\xB7 112 g", 0b1000),
        file("Tour", "1 h 40 \xC2\xB7 31 g", 0b11111, "0.15 mm"),
        file("Clip cable", "25 min \xC2\xB7 6 g", 0b100, "0.2 mm"),
    } };
    g.images = { Color::from_raw(0xF28A2E), Color::from_raw(0x3D7BE0), Color::from_raw(0x46B98A), std::nullopt };
    g.m.chrome.focus = 0;
    return g;
}

/// Un sous-dossier : « .. », un dossier, un fichier ; la dernière page
GridExample example_folder() {
    GridExample g { .m = { .chrome = chrome_of(ui::raw("Outillage 20-22/22")), .count = 23, .first = 20 } };
    spools_of(g.m);
    g.m.cards = { {
        card(Kind::up, ""),
        card(Kind::folder, "Pi\xC3\xA8" "ces de rechange"),
        file("Support bobine", "3 h 05 \xC2\xB7 64 g", 0b10, "0.2 mm"),
        {},
    } };
    g.images = { std::nullopt, std::nullopt, Color::from_raw(0x46B98A), std::nullopt };
    g.m.chrome.focus = 2;
    return g;
}

/// Les images arrivent : prête, en attente (puits vide), pas de vignette (l'icône), en attente et métadonnées à lire
GridExample example_waiting() {
    GridExample g = example_grid();
    g.images = { Color::from_raw(0xF28A2E), std::nullopt, std::nullopt, std::nullopt };
    g.m.cards[0].waiting = g.m.cards[1].waiting = g.m.cards[3].waiting = true;
    g.m.cards[3].info = {};
    g.m.cards[3].spools = 0;
    return g;
}

GridExample example_empty(bool usb) {
    GridExample g { .m = { .chrome = chrome_of(ui::tr(N_("Files \xC2\xB7 USB drive"))), .usb = usb } };
    return g;
}

/// Le dossier se lit, ou ne se lit pas : jamais « aucun fichier » (dans un sous-dossier, « Retour » reste)
GridExample example_reading(bool subfolder, FileGridModel::Wait wait) {
    GridExample g = example_empty(true);
    g.m.wait = wait;
    g.m.chrome.spin = 7;
    if (subfolder) {
        g.m.subfolder = true;
        g.m.count = 1;
        g.m.cards[0] = { .kind = FileGridModel::Card::Kind::up, .name = { ".." } };
    }
    return g;
}

// ---- Avant l'impression ----

struct PreviewExample {
    PreviewModel m;
    std::optional<Color> image;
};

void preview_page(ui::Canvas &c, const PreviewExample &p) {
    draw_preview(c, p.m);
    if (p.image) {
        fake_image(c, preview::image(), *p.image);
    }
    ui::header(c, p.m.chrome);
    ui::tab_bar(c, p.m.chrome);
}

/// Une alerte coupée en lignes comme par l'écran (fill_alerts) ; le modèle se copie, son texte reste
void alert(PreviewExample &p, const char *text, bool opens = true) {
    static std::deque<std::array<char, 96>> kept;
    set(kept.emplace_back(), text);
    const uint8_t lines = text::wrap(kept.back().data(), text::balanced(kept.back().data(), preview::alert_w(opens)));
    p.m.alerts[p.m.alert_count++] = { .text = ui::raw(kept.back().data()), .lines = lines, .opens = opens, .info = !opens };
}

/// MMU, 5 emplacements, une bobine trop courte, le maillage proposé
PreviewExample example_preview() {
    PreviewExample p { .m = { .chrome = chrome_of(ui::tr(N_("Before printing"))) }, .image = Color::from_raw(0xF28A2E) };
    p.m.name = ui::raw("Tour de calibration");
    p.m.layer = ui::raw("0.2 mm");
    p.m.duration = ui::raw("1 h 40");
    p.m.grams = ui::raw("31 g");
    p.m.meters = ui::raw("10.4 m");
    const spool::Look looks[] = { white, green, red, blue, black };
    static const char *const labels[] = { "1 PLA", "2 PETG", "3 PLA", "4 PLA-CF", "5 ASA" };
    static const char *const grams[] = { "12 g", "8 g", "6 g", "3 g", "2 g" };
    const std::optional<Color> file[] = { Color::from_raw(0xFFFFFF), Color::from_raw(0x00B050), std::nullopt, Color::from_raw(0x2060E0), Color::from_raw(0x000000) }; // style: couleurs de PrusaSlicer d'exemple
    for (uint8_t k = 0; k < 5; ++k) {
        p.m.slots[k] = { .look = looks[k], .file = file[k], .label = ui::raw(labels[k]), .grams = ui::raw(grams[k]), .low = k == 1 };
    }
    p.m.slot_count = 5;
    p.m.slot_rows = 5;
    alert(p, "Bobine 2 : PETG, pas PLA");
    p.m.speed = ui::raw("Normal");
    p.m.speed_percent = ui::raw("100 %");
    p.m.plate = ui::raw("CryoGrip");
    p.m.nozzle_soak = false;
    p.m.mesh_offered = true;
    p.m.mesh_reuse = true;
    p.m.chrome.focus = PreviewModel::tag_print;
    return p;
}

/// Une bobine, pas de clé (« Imprimer » inactif), deux alertes, la vignette pas encore lue
PreviewExample example_preview_no_usb() {
    PreviewExample p { .m = { .chrome = chrome_of(ui::tr(N_("Before printing"))) } };
    p.m.name = ui::raw("Cube");
    p.m.duration = ui::raw("2 h 14");
    p.m.grams = ui::raw("38 g");
    p.m.meters = ui::raw("12.6 m");
    p.m.slots[0] = { .look = white, .label = ui::raw("1 PLA"), .grams = ui::raw("38 g") };
    p.m.slot_count = 1;
    p.m.slot_rows = 1;
    alert(p, "Bobine PLA au lieu de PETG");
    alert(p, "Plaque : 50\xC2\xB0 au lieu de 60\xC2\xB0");
    alert(p, "Pr\xC3\xA9r\xC3\xA9glage : Buse 215\xC2\xB0", false);
    p.m.speed = ui::raw("Tr\xC3\xA8s rapide");
    p.m.speed_percent = ui::raw("160 %");
    p.m.plate = ui::raw("Prusa");
    p.m.can_print = p.m.can_map = false;
    p.m.chrome.focus = PreviewModel::tag_plate;
    return p;
}

/// MMU désactivé : pas d'« Associer les couleurs », « Imprimer » et « Maillage » prennent tout le pied (PAGES-1)
PreviewExample example_preview_no_mmu() {
    PreviewExample p = example_preview_no_usb();
    p.m.can_print = true;
    p.m.map_offered = false;
    p.m.mesh_offered = true;
    p.m.chrome.focus = PreviewModel::tag_print;
    return p;
}

/// Tout va bien : trois bobines, pas d'alerte, un nom long qui garde son dernier mot, le palpage gardé refusé
PreviewExample example_preview_ready() {
    PreviewExample p = example_preview();
    p.m.name = ui::raw("Support de bobi... gauche");
    p.m.slots[1].low = false;
    p.m.slot_count = p.m.slot_rows = 3;
    p.m.alert_count = 0;
    p.m.mesh_reuse = false;
    return p;
}

/// Une seule bobine, rien à signaler : ses grammes sur sa ligne seulement ; une plaque au nom trop long pour le gras
PreviewExample example_preview_single() {
    PreviewExample p = example_preview_no_usb();
    p.m.layer = ui::raw("0.2 mm");
    p.m.plate = ui::raw("CryoGrip Frostbite");
    p.m.alert_count = 0;
    p.m.can_print = p.m.can_map = true;
    p.m.chrome.focus = PreviewModel::tag_print;
    return p;
}

/// La clé est occupée : rien de lu, des textes vides (l'écran les pose quand même), et pourquoi
PreviewExample example_preview_unread() {
    PreviewExample p = example_preview_single();
    p.m.duration = p.m.grams = p.m.meters = ui::raw("");
    p.m.slot_count = p.m.slot_rows = 0;
    p.m.can_print = p.m.can_map = p.m.can_plate = false;
    alert(p, "Cl\xC3\xA9 occup\xC3\xA9"
             "e : impression en cours",
        false);
    p.m.alerts[0].info = false;
    p.m.plate = ui::raw("Prusa");
    p.m.chrome.focus = PreviewModel::tag_speed;
    return p;
}

/// Une impression en cours : ni « Imprimer », ni « Associer les couleurs », ni « Plateau » (PAGES-6)
PreviewExample example_preview_printing() {
    PreviewExample p = example_preview();
    p.m.can_print = p.m.can_map = p.m.can_plate = false;
    p.m.why_not = ui::tr(N_("Print in progress"));
    p.m.alert_count = 0;
    alert(p, "Bobine 2 trop courte,\nreste ~120 g"); // deux lignes : ce que laissent 5 bobines
    p.m.chrome.focus = PreviewModel::tag_speed;
    return p;
}

/// INDX, 8 têtes : deux colonnes de 4, une alerte
PreviewExample example_preview_indx() {
    PreviewExample p = example_preview();
    static const char *const labels[] = { "1 PLA", "2 PETG", "3 PLA", "4 ASA", "5 PLA", "6 PCTG", "7 PETG", "8 PLA" };
    static const char *const grams[] = { "12g", "8g", "6g", "3g", "2g", "41g", "9g", "120g" };
    const spool::Look looks[] = { white, green, red, blue, black, white, green, red };
    for (uint8_t k = 0; k < 8; ++k) {
        p.m.slots[k] = { .look = looks[k], .label = ui::raw(labels[k]), .grams = ui::raw(grams[k]), .low = k == 7 };
    }
    p.m.slot_count = 8;
    p.m.slot_rows = 4;
    p.m.mesh_offered = false;
    p.m.chrome.focus = PreviewModel::tag_bed;
    return p;
}

// ---- Annuler des objets ----

struct ObjectsExample {
    ObjectsModel m;
};

/// Le plan d'exemple (sur l'imprimante : ObjectMap, fenêtre directe peinte point par point)
void objects_page(ui::Canvas &c, const ObjectsExample &o) {
    draw_objects(c, o.m);
    const Rect16 map = objects::map(o.m.bed_x, o.m.bed_y);
    const Rect16 plan = layout::inset(map, style::pad);
    const Rect16 boxes[] = { layout::cell(plan, 3, 3, 0), layout::cell(plan, 3, 3, 4), layout::cell(plan, 3, 3, 2), layout::cell(plan, 3, 3, 6) };
    const ObjectState states[] = { ObjectState::canceled, ObjectState::printing, ObjectState::waiting, ObjectState::waiting };
    for (size_t i = 0; i < std::size(boxes); ++i) {
        c.fill(layout::inset(boxes[i], style::pad), object_fill(states[i]));
        if (states[i] == ObjectState::canceled) {
            c.border(layout::inset(boxes[i], style::pad), 0, style::danger, style::line_w); // comme ObjectMap
        }
    }
    c.border(layout::inset(boxes[1], style::pad), 0, style::text_strong, style::border_w);
    ui::header(c, o.m.chrome);
    ui::tab_bar(c, o.m.chrome);
}

ObjectsExample example_objects(ObjectState state, bool placed) {
    ObjectsExample o { .m = { .chrome = chrome_of(ui::tr(N_("Cancel objects"))), .bed_x = 250, .bed_y = 220 } };
    o.m.chosen = true;
    o.m.label = ui::raw("2 \xC2\xB7 Shape-Box id:2");
    o.m.state = state;
    o.m.placed = placed;
    o.m.can_step = true;
    o.m.can_cancel = state != ObjectState::canceled;
    o.m.chrome.focus = ObjectsModel::tag_next;
    return o;
}

} // namespace

TEST_CASE("od3d banc: print family (T104)") {
    // Les vignettes de la grille (Thumb), prêtes : des trous du flux (vérification 8)
    const std::vector<Rect16> thumbs { grid_image(0), grid_image(1), grid_image(2), grid_image(3) };
    banc::page("imprimer-grille", grid_page, example_grid(), thumbs);
    banc::page("imprimer-sous-dossier", grid_page, example_folder(), thumbs);
    banc::page("imprimer-images-en-attente", grid_page, example_waiting(), thumbs);
    banc::page("imprimer-dossier-vide", grid_page, example_empty(true));
    banc::page("imprimer-sans-cle", grid_page, example_empty(false));
    banc::page("imprimer-lecture", grid_page, example_reading(false, FileGridModel::Wait::reading));
    banc::page("imprimer-lecture-sous-dossier", grid_page, example_reading(true, FileGridModel::Wait::reading));
    banc::page("imprimer-cle-illisible", grid_page, example_reading(false, FileGridModel::Wait::unreadable));
    banc::page("imprimer-envoi-en-cours", grid_page, example_reading(true, FileGridModel::Wait::upload));
    banc::page("avant-impression", preview_page, example_preview());
    PreviewExample waiting = example_preview();
    waiting.image = std::nullopt;
    banc::page("avant-impression-sans-image", preview_page, waiting); // pas de vignette : l'icône
    waiting.m.waiting = true;
    banc::page("avant-impression-image-en-attente", preview_page, waiting);
    banc::page("avant-impression-sans-cle", preview_page, example_preview_no_usb());
    banc::page("avant-impression-sans-mmu", preview_page, example_preview_no_mmu());
    banc::page("avant-impression-en-cours", preview_page, example_preview_printing());
    banc::page("avant-impression-prete", preview_page, example_preview_ready());
    banc::page("avant-impression-indx", preview_page, example_preview_indx());
    banc::page("avant-impression-une-bobine", preview_page, example_preview_single());
    banc::page("avant-impression-deux-bobines", preview_page, [] {
        PreviewExample p = example_preview_ready();
        p.m.slot_count = p.m.slot_rows = 2;
        return p;
    }());
    banc::page("avant-impression-cle-occupee", preview_page, example_preview_unread());
    banc::page("objets", objects_page, example_objects(ObjectState::printing, true));
    banc::page("objets-annule", objects_page, example_objects(ObjectState::canceled, true));
    ObjectsExample core_l = example_objects(ObjectState::waiting, false);
    core_l.m.bed_x = 301;
    core_l.m.bed_y = 275;
    banc::page("objets-core-one-l", objects_page, core_l);
}
