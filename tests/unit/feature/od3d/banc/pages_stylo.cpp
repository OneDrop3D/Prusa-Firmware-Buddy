/// @file
/// OneDrop3D (mode stylo, PLAN_2026-12-10_stylo.md §2 et §6, fiche T129) : le guide du mode stylo dans le banc d'images,
/// avec la vraie page et les vrais contenus (stylo_steps_od3d : contenu, format, split, comme sur l'imprimante) : chaque étape E1 à E12, chaque refus, les calages à la main et par le
/// capteur, le changement de stylo, la porte et la fin. Sur l'imprimante l'en-tête est une fenêtre : ui::header en
/// tient lieu ici (pas d'onglets : on ne quitte pas le guide).
#include <algorithm>
#include <catch2/catch_test_macros.hpp> // avant nos en-têtes : les macros d'i18n.h cassent le libintl.h de Linux
#include <cmath>
#include <cstdio>
#include <cstring>

#include "banc.hpp"

#include <gui/od3d/page_preview_od3d.hpp>
#include <gui/od3d/page_printing_od3d.hpp>
#include <gui/od3d/page_value_editor_od3d.hpp>
#include <gui/od3d/stylo_steps_od3d.hpp>
#include <gui/od3d/text_od3d.hpp>
#include <string_view_utf8.hpp>

using namespace od3d;

namespace {

using M = StyloModel;
using stylo::Etape;

/// Une étape comme sur l'imprimante : ce que Marlin montre (Vue) et l'état de l'écran ; tout le reste vient de la page
struct Step {
    const char *name;
    Etape etape;
    std::array<int16_t, 4> valeurs {};
    int16_t force = 0;
    uint8_t stylo = 1, stylos = 2;
    const char *nom = "Noir";
    uint32_t couleur = 0x000000;
    stylo::Mode mode = stylo::Mode::capteur;
    bool blanc = false;
    bool trace = false; ///< porte refermée pendant le tracé
    bool porte_inconnue = false; ///< capteur de porte absent
    uint8_t phase = 0; ///< de la flèche
    uint8_t focus = M::tag_foot0;
    uint8_t pas = 1;
    const char *z = "51.0 mm";
    bool moving = false;
    uint8_t blocked = 0;
};

/// Le modèle et les tampons qu'il montre (ui::raw garde l'adresse : ne pas le copier)
struct Example {
    M m {};
    std::array<char, 32> head {};
    std::array<char, 160> title {}, text {};
    std::array<char, 16> force {};
    std::array<char, 24> threshold {};

    explicit Example(const Step &s) {
        const stylo::Vue v { s.etape, s.stylo, s.stylos, s.blanc, { s.valeurs[0], s.valeurs[1], s.valeurs[2], s.valeurs[3] }, s.force, s.couleur, s.moving, s.blocked };
        const stylo_page::Contenu c = stylo_page::contenu(v, s.mode, s.porte_inconnue);
        stylo_page::fill(m, c, v, s.trace);
        stylo_page::head(m, v, head);
        std::array<char, 192> full {};
        stylo_page::format(c, v, s.nom, full);
        stylo_page::split(full.data(), title, text);
        stylo_page::even(m, title, text);
        CHECK(std::strlen(full.data()) + 1 < full.size()); // les tampons de l'écran ont la même taille
        CHECK(std::strlen(text.data()) + 1 < text.size());
        m.title = title.data();
        m.text = text.data();
        if (c.force) {
            stylo_page::pressure(v, force);
            m.force = ui::raw(force.data());
        }
        m.sensor = s.mode == stylo::Mode::capteur;
        constexpr const char *modes[] = { N_("Setting: sensor"), N_("Setting: by hand"), N_("Setting: gravity") };
        m.mode = ui::tr(modes[uint8_t(s.mode)]);
        StringViewUtf8Parameters<8> params;
        ui::translate(N_("Pressure %d g")).formatted(params, 80).copyToRAM(threshold.data(), threshold.size());
        m.threshold = ui::raw(threshold.data());
        m.z = s.z;
        m.step = s.pas;
        m.phase = s.phase;
        m.moving = s.moving;
        m.blocked = s.blocked;
        m.chrome = { .title = ui::raw(head.data()), .has_back = false, .nozzle = 24, .bed = 21, .chamber = 22, .network = &img::lan_16x16, .tab = ui::no_tab };
        std::strcpy(m.chrome.clock.data(), "19:43");
        m.chrome.spin = 3;
        m.chrome.focus = s.focus;
        while (m.chrome.focus >= M::tag_foot0 && m.buttons[m.chrome.focus - M::tag_foot0].label.empty() && m.chrome.focus < M::tag_count - 1) {
            ++m.chrome.focus; // comme l'écran : le premier bouton du pied
        }
    }
    Example(const Example &) = delete;
};

void stylo_page_draw(ui::Canvas &c, const M &m) {
    draw_stylo(c, m);
    ui::header(c, m.chrome);
}

void show(const Step &s) {
    const Example e(s);
    banc::page(s.name, stylo_page_draw, e.m);
    // Aucune consigne coupée par « ... » : la dernière ligne est souvent « Éloignez les mains »
    const Rect16 zone = stylo_page::lines_zone(e.m);
    const auto lines = [&](const auto &t, style::FontRole f) {
        auto copy = t;
        return *t.data() ? int(text::wrap(copy.data(), zone.Width(), UINT8_MAX, '\n', f)) : 0;
    };
    const int title = lines(e.title, style::font_title), text = lines(e.text, style::font_body);
    INFO(s.name << " : " << title << " + " << text << " lignes");
    CHECK(title <= stylo_page::title_lines);
    CHECK(title * style::line_h(style::font_title) + (text ? style::gap_s : 0) + text * style::line_h(style::font_body) <= zone.Height());
    // La flèche avance sans sortir de ce que l'écran repeint
    if (const Rect16 arrow = stylo_page::arrow(e.m); !arrow.IsEmpty() && !s.phase) {
        M last = e.m;
        last.phase = 3;
        banc::only_changes(stylo_page_draw, e.m, last, { arrow });
    }
}

// ---- « Essuyeur de buse » et « Climat de la chambre » : leurs lignes (des menus de Prusa, dessinés par ui::list) ----

struct Lines {
    ui::Chrome chrome {};
    std::vector<ui::ListItem> items {};
};

ui::ListItem row_of(const img::Resource &icon, const char *label, const char *value, bool enabled = true, ui::Accessory accessory = ui::Accessory::none) {
    ui::ListItem it;
    it.kind = ui::ListItem::Kind::row;
    it.row = { .icon = &icon, .tile = style::tile_motion, .label = ui::tr(label), .value = value ? ui::tr(value) : ui::Text {}, .accessory = accessory };
    it.state.disabled = !enabled;
    return it;
}

ui::ListItem section_of(const char *label) {
    ui::ListItem it;
    it.kind = ui::ListItem::Kind::section;
    it.row.label = ui::tr(label);
    return it;
}

void lines_page(ui::Canvas &c, const Lines &l) {
    c.background(ui::Ground::page);
    const uint8_t n = uint8_t(l.items.size());
    // Une carte par section : seuls ses bouts sont arrondis
    const auto item = [](const void *ctx, uint8_t i, ui::ListItem &out) {
        const auto &items = static_cast<const Lines *>(ctx)->items;
        const auto edge = [&](size_t k) { return k >= items.size() || items[k].kind == ui::ListItem::Kind::section; };
        out = items[i];
        out.edge = edge(size_t(i) - 1) ? (edge(i + 1u) ? ui::Edge::single : ui::Edge::first) : edge(i + 1u) ? ui::Edge::last
                                                                                                            : ui::Edge::middle;
    };
    ui::list(c, { .rect = layout::list, .pitch = layout::row_pitch(n, layout::list.Height()), .places = n, .count = n, .shown = n, .item = item, .ctx = &l });
    ui::header(c, l.chrome);
    ui::tab_bar(c, l.chrome);
}

// ---- Partie 2 : l'écran Impression et « Avant l'impression » d'un fichier stylo ----

template <size_t N, class... A>
void say_into(std::array<char, N> &out, const char *msgid, A... a) {
    StringViewUtf8Parameters<48> params;
    ui::translate(msgid).formatted(params, a...).copyToRAM(out.data(), out.size());
}

template <size_t N>
void put(std::array<char, N> &out, const char *s) {
    std::strncpy(out.data(), s, N - 1);
}

ui::Chrome chrome_tab(const char *title, uint8_t tab) {
    ui::Chrome ch { .title = ui::tr(title), .has_back = true, .nozzle = 24, .bed = 21, .chamber = 22, .network = &img::lan_16x16, .tab = tab };
    std::strcpy(ch.clock.data(), "19:43");
    return ch;
}

/// Le tracé du stylo 2 sur 3, rouge, appui réglé à pressure
/// tracing : pendant le tracé (« Appui » permis) ; sinon en pause ou pendant le guide
PrintingModel pen_printing(const char *pressure, bool tracing) {
    PrintingModel m;
    m.chrome = chrome_tab(N_("Printing"), 1);
    m.percent = 47;
    m.head = ui::tr(N_("Remaining"));
    put(m.hero[1], "4");
    put(m.hero[2], "min");
    put(m.share, "47 %");
    say_into(m.state, N_("Ends %s"), "14:32");
    m.status.kind = ui::Status::Kind::info;
    static std::array<char, 48> band; // le bandeau montre un tampon par son adresse (UI-03)
    say_into(band, N_("Drawing · pen %d of %d"), 2, 3);
    m.status.text = band.data();
    m.pause = ui::tr(N_("Pause"));
    m.pause_icon = &img::pause_16x16;
    m.sleep = ui::tr(N_("Turn off the screen"));
    m.stop = ui::tr(N_("Stop print"));
    m.stop_icon = &img::stop_16x16;
    m.pen = true;
    m.pen_colour = Color::from_raw(0xE53935); // style: couleur d'un stylo d'exemple
    put(m.last_line, "2/3 \xC2\xB7 Rouge");
    put(m.pressure, pressure);
    put(m.speed, "100 %");
    m.speed_on = true; // essai du 11/12 : la vitesse revient, comme pour une impression
    m.adjust_on = tracing; // « Appui » : sa feuille, − et +
    m.live_z_on = false;
    m.chrome.focus = tracing ? PrintingModel::tag_adjust : PrintingModel::tag_speed;
    return m;
}

void printing_page(ui::Canvas &c, const PrintingModel &m) {
    draw_printing(c, m);
    ui::header(c, m.chrome);
    ui::tab_bar(c, m.chrome);
}

/// « Appui » : sa feuille (l'éditeur de valeur) sur l'écran Impression
struct PressureSheet {
    PrintingModel under;
    ValueModel value;
};

void pressure_sheet(ui::Canvas &c, const PressureSheet &s) {
    ui::Canvas above = c.within(ui::sheet_above(value_sheet::size));
    printing_page(above, s.under);
    draw_value_editor(c, s.value);
}

PreviewModel pen_preview(uint8_t pens, std::array<std::array<char, 32>, 8> &labels, std::array<char, 24> &amounts) {
    PreviewModel m;
    m.chrome = chrome_tab(N_("Before printing"), 1);
    m.name = ui::raw("Carte de voeux");
    m.duration = ui::raw("12 min");
    say_into(amounts, N_("Pens: %d"), int(pens));
    m.grams = ui::raw(amounts.data());
    constexpr const char *names[] = { "Noir", "Rouge", "Feutre bleu fin", "Vert", "Or", "Violet", "Gris", "Rose" };
    constexpr uint32_t colours[] = { 0x000000, 0xE53935, 0x1E5BD6, 0x2E9E5B, 0xD4A017, 0x7B3FB0, 0x8A8E94, 0xF06292 };
    for (uint8_t k = 0; k < pens; ++k) {
        snprintf(labels[k].data(), labels[k].size(), "%d \xC2\xB7 %s", k + 1, names[k]);
        m.slots[k] = { .look = { Color::from_raw(colours[k]), 100 }, .label = ui::raw(labels[k].data()) }; // style: couleurs de stylos d'exemple
    }
    m.slot_count = pens;
    m.slot_rows = pens > 5 ? 4 : pens;
    m.pen = true;
    m.chrome.focus = PreviewModel::tag_print;
    return m;
}

void preview_page(ui::Canvas &c, const PreviewModel &m) {
    draw_preview(c, m);
    ui::header(c, m.chrome);
    ui::tab_bar(c, m.chrome);
}

// style-debut: dessin d'exemple d'un fichier stylo, calculé point par point (sur l'imprimante : la vignette 313 × 173 que
// PrintForge écrit dans le fichier, doc/od3d/STYLO.md §1.3, réduite au décodage)
/// Dans la case *ctx (Rect16) : les traits du fichier d'essai de PrintForge (un cadre noir, un cercle bleu, une vague rouge à
/// la place de « Bonjour »), cadrés comme PrintForge (la boîte du dessin, 8 % de chaque côté : 142 mm de haut, autour du
/// point (74 ; 100,5) de la feuille), encres multipliées, bords lissés sur un pixel ; la feuille blanche, et au-delà le fond
/// des vignettes (l'image est transparente hors de la feuille)
Color drawing_pixel(const void *ctx, int x, int y, Color) {
    const Rect16 &r = *static_cast<const Rect16 *>(ctx);
    const float k = r.Height() / 142.f; // pixels par mm
    const float u = 74 + (x + 0.5f - r.Left() - r.Width() / 2.f) / k, v = 100.5f - (y + 0.5f - r.Top() - r.Height() / 2.f) / k; // mm sur la feuille, y vers le fond
    if (u < 0 || u > 148 || v < 0 || v > 210) {
        return style::thumb_back;
    }
    // part du pixel couverte par un trait de w mm (un pixel au moins) dont l'axe est à d mm
    const auto cover = [k](float d, float w) { return std::clamp(std::max(w * k, 1.f) / 2 + 0.5f - d * k, 0.f, 1.f); };
    const float dx = std::max({ 20 - u, 0.f, u - 128 }), dy = std::max({ 40 - v, 0.f, v - 140 });
    const float frame = dx > 0 || dy > 0 ? std::hypot(dx, dy) : std::min({ u - 20, 128 - u, v - 40, 140 - v });
    const float ring = std::fabs(std::hypot(u - 74, v - 90) - 38);
    const float wave = u < 22 || u > 126 ? 1000.f : std::fabs(v - 157 - 4 * std::sin((u - 22) / 5));
    float rgb[3] = { 1, 1, 1 };
    const auto ink = [&rgb](float a, uint32_t c) {
        for (int i = 0; i < 3; ++i) {
            rgb[i] *= 1 - a * (1 - float((c >> (16 - 8 * i)) & 0xFF) / 255);
        }
    };
    ink(cover(frame, 0.5f), 0x000000);
    ink(cover(wave, 2), 0xE53935);
    ink(cover(ring, 1.2f), 0x1E5BD6);
    return Color::from_rgb(uint8_t(rgb[0] * 255 + 0.5f), uint8_t(rgb[1] * 255 + 0.5f), uint8_t(rgb[2] * 255 + 0.5f)); // style: encres d'exemple
}

/// L'écran Impression d'un fichier stylo qui a sa vignette : le dessin entier à la place du stylo couché, sans gris ni trait
/// d'avancement (PrintThumb, whole)
void printing_drawing_page(ui::Canvas &c, const PrintingModel &m) {
    draw_printing(c, m);
    const Rect16 r = printing_image();
    c.pixels(r, drawing_pixel, &r);
    ui::header(c, m.chrome);
    ui::tab_bar(c, m.chrome);
}

/// « Avant l'impression » d'un fichier stylo qui a sa vignette : le dessin (62 × 34) par-dessus le stylo couché (Thumb)
void preview_drawing_page(ui::Canvas &c, const PreviewModel &m) {
    draw_preview(c, m);
    const Rect16 r = preview::image();
    c.pixels(r, drawing_pixel, &r);
    ui::header(c, m.chrome);
    ui::tab_bar(c, m.chrome);
}
// style-fin

} // namespace

TEST_CASE("od3d banc: pen file on the Printing and Before printing screens (T129)") {
    banc::page("impression-stylo", printing_page, pen_printing("+0.10 mm", true));
    PressureSheet sheet { .under = pen_printing("+0.10 mm", true) };
    sheet.value.label = ui::tr(N_("Pen depth"));
    sheet.value.unit = ui::raw("mm");
    std::snprintf(sheet.value.digits.data(), sheet.value.digits.size(), "+0.10"); // le signe, comme le bloc
    sheet.value.permille = 600;
    banc::page("impression-stylo-appui", pressure_sheet, sheet);
    PrintingModel paused = pen_printing("-0.05 mm", false); // en pause : l'appui attend la reprise
    put(paused.state, "en pause");
    paused.pause = ui::tr(N_("Resume printing"));
    paused.pause_icon = &img::print_16x16;
    paused.chrome.focus = PrintingModel::tag_pause;
    banc::page("impression-stylo-pause", printing_page, paused);
    PrintingModel guide = pen_printing("+0.00 mm", false); // le guide du stylo suivant : son étape dans le bandeau
    static std::array<char, 48> guide_band;
    say_into(guide_band, N_("Remove pen %d.\nPut its cap back on."), 2);
    *std::strchr(guide_band.data(), '\n') = '\0';
    guide.status.text = guide_band.data();
    guide.pen_colour = std::nullopt; // couleur absente du fichier : pas de pastille
    guide.chrome.focus = PrintingModel::tag_pause;
    banc::page("impression-stylo-guide", printing_page, guide);
    PrintingModel drawing = pen_printing("+0.10 mm", true);
    drawing.image = true; // le fichier a sa vignette (STYLO.md §1.3) : le dessin à la place du stylo couché
    banc::page("impression-stylo-vignette", printing_drawing_page, drawing, { printing_well() });

    std::array<std::array<char, 32>, 8> labels {};
    std::array<char, 24> amounts {};
    banc::page("avant-stylo", preview_page, pen_preview(2, labels, amounts));
    banc::page("avant-stylo-vignette", preview_drawing_page, pen_preview(3, labels, amounts));
    banc::page("avant-stylo-8", preview_page, pen_preview(8, labels, amounts));
    PreviewModel busy = pen_preview(3, labels, amounts);
    busy.can_print = false; // une impression en cours, ou pas de clé
    busy.chrome.focus = ui::no_focus;
    banc::page("avant-stylo-inactif", preview_page, busy);
}

TEST_CASE("od3d banc: pen, nozzle wiper and chamber climate lists") {
    using A = ui::Accessory;
    Lines l { .chrome = chrome_tab(N_("Nozzle wiper"), 3) };
    l.items = {
        row_of(img::nozzle_16x16, N_("Wiper type"), N_("Silicone pad")),
        row_of(img::print_16x16, N_("While printing\nEvery N layers, if there is room"), "20"),
        row_of(img::ok_color_16x16, N_("Clean now\nStay near the power switch"), nullptr, false),
        row_of(img::info_16x16, N_("Last cleaning"), N_("In progress...")),
        section_of(N_("Wiper position")),
    };
    banc::page("essuyeur", lines_page, l);
    l.items = {
        row_of(img::move_16x16, N_("Place by hand\nMotors off, then measured"), nullptr),
        row_of(img::move_16x16, N_("Save corner 1\nWhere the nozzle arrives"), "124.5 208.0"),
        row_of(img::move_16x16, N_("Save corner 2\nThe opposite corner"), N_("To do")),
        row_of(img::move_16x16, N_("Save height\nNozzle just touching the top"), N_("To do")),
        row_of(img::nozzle_16x16, N_("Depth\nBelow the saved height"), "0.5 mm"),
    };
    banc::page("essuyeur-place", lines_page, l);
    l.chrome = chrome_tab(N_("Chamber climate"), 3);
    l.items = {
        row_of(img::spool_16x16, N_("Material recipes\nChamber ceiling or slow cool-down"), nullptr, true, A::chevron),
        section_of(N_("Bed")),
        row_of(img::heatbed_16x16, N_("Slow cool-down\nBed drops in steps"), N_("Not running"), false),
        row_of(img::heatbed_16x16, N_("Start now\nFrom the current bed temperature"), nullptr),
        row_of(img::heatbed_16x16, N_("Step length\nMinutes between two steps"), "10 min"),
    };
    banc::page("climat", lines_page, l);
    l.items[2] = row_of(img::heatbed_16x16, N_("Slow cool-down\nTouch to stop it"), "80 \xC2\xB0"
                                                                                    "C, 3 min");
    banc::page("climat-en-cours", lines_page, l);
}

TEST_CASE("od3d banc: pen mode guide (T129)") {
    // Le titre s'arrête au premier '\n', sinon à la fin de la première phrase
    {
        Example e({ .etape = Etape::refus_long });
        stylo_page::split("Un. Deux trois.", e.title, e.text);
        CHECK(std::strcmp(e.title.data(), "Un") == 0); // comme tous nos titres : sans point
        CHECK(std::strcmp(e.text.data(), "Deux trois.") == 0);
        stylo_page::split("Un.\nDeux. Trois.", e.title, e.text);
        CHECK(std::strcmp(e.title.data(), "Un") == 0); // comme tous nos titres : sans point
        CHECK(std::strcmp(e.text.data(), "Deux. Trois.") == 0);
        stylo_page::split("Seul", e.title, e.text);
        CHECK(std::strcmp(e.title.data(), "Seul") == 0);
        CHECK(e.text[0] == '\0');
    }
    // Une phrase par ligne quand elle y tient, sinon des lignes de longueurs proches
    {
        Example e({ .etape = Etape::doigt, .valeurs = { 40 } });
        put(e.title, "Poussez la pointe du stylo vers le haut.");
        put(e.text, "Test du capteur : jusqu'\xC3\xA0 40 g, puis l\xC3\xA2"
                    "chez. La pointe, pas la buse.");
        stylo_page::even(e.m, e.title, e.text);
        CHECK(std::string(e.title.data()) == "Poussez la pointe du\nstylo vers le haut.");
        CHECK(std::string(e.text.data()) == "Test du capteur :\njusqu'\xC3\xA0 40 g, puis l\xC3\xA2"
                                            "chez.\nLa pointe, pas la buse.");
    }
    // Ce que l'écran repeint quand la hauteur change : sa carte, rien d'autre
    {
        const Example e({ .etape = Etape::calage_z });
        M higher = e.m;
        higher.z = "50.0 mm";
        banc::only_changes(stylo_page_draw, e.m, higher, { stylo_page::force(e.m) });
    }
    // Les cibles ne se chevauchent pas, et le pied prend deux colonnes quand le second bouton manque
    {
        Example e({ .etape = Etape::calage_xy });
        for (uint8_t a = 0; a < M::tag_mode; ++a) {
            for (uint8_t b = uint8_t(a + 1); b < M::tag_count; ++b) {
                if (b < M::tag_mode || b == M::tag_foot0 || b == M::tag_foot0 + 2) { // ni réglages de E6 ni second bouton ici
                    CHECK_FALSE(style::with_ring(stylo_page::target(e.m, a)).HasIntersection(style::with_ring(stylo_page::target(e.m, b))));
                }
            }
        }
        CHECK(stylo_page::foot(e.m, 0).Width() > stylo_page::foot(e.m, 2).Width());
        // E6 : le schéma, les réglages du calage et le pied de 3 boutons
        Example g({ .etape = Etape::monter });
        const uint8_t tags[] = { M::tag_mode, M::tag_less, M::tag_more, M::tag_foot0, M::tag_foot0 + 1, M::tag_foot0 + 2 };
        for (const uint8_t a : tags) {
            CHECK_FALSE(style::with_ring(stylo_page::target(g.m, a)).HasIntersection(style::with_ring(stylo_page::pic(g.m))));
            for (const uint8_t b : tags) {
                if (a < b) {
                    CHECK_FALSE(style::with_ring(stylo_page::target(g.m, a)).HasIntersection(style::with_ring(stylo_page::target(g.m, b))));
                }
            }
        }
        CHECK(stylo_page::text_zone(g.m).Bottom() < style::with_ring(stylo_page::mode(g.m)).Top());
    }

    { // Les touches grisées pendant un pas, ou au bout de leur course ; « Arrêter » répond toujours
        const Example e({ .etape = Etape::calage_z, .moving = true });
        CHECK_FALSE(stylo_page::lit(e.m, M::tag_bed_up));
        CHECK_FALSE(stylo_page::lit(e.m, M::tag_foot0));
        CHECK(stylo_page::lit(e.m, M::tag_foot0 + 2));
        const Example b({ .etape = Etape::placer_rond, .blocked = 1u << M::tag_bed_up });
        CHECK_FALSE(stylo_page::lit(b.m, M::tag_bed_up));
        CHECK(stylo_page::lit(b.m, M::tag_bed_down));
        CHECK(stylo_page::lit(b.m, M::tag_foot0));
    }

    using stylo::Mode;
    const Step steps[] = {
        // Préparation
        { .name = "stylo-meme-base", .etape = Etape::meme_base, .valeurs = { 1 }, .stylo = 0 },
        { .name = "stylo-meme-base-origine", .etape = Etape::meme_base, .stylo = 0 },
        { .name = "stylo-e1-retirer", .etape = Etape::retirer, .stylo = 0 },
        { .name = "stylo-porte-ouvrir", .etape = Etape::porte_ouvrir, .stylo = 0 },
        { .name = "stylo-porte-ouvrir-sans-capteur", .etape = Etape::porte_ouvrir, .stylo = 0, .porte_inconnue = true },
        { .name = "stylo-decompte", .etape = Etape::decompte, .valeurs = { 3 }, .stylo = 0 },
        { .name = "stylo-retenu", .etape = Etape::retenu, .stylo = 0 },
        { .name = "stylo-e2-refroidir", .etape = Etape::refroidir, .valeurs = { 182, 50, 61, 40 }, .stylo = 0 },
        { .name = "stylo-e3-vider", .etape = Etape::vider, .stylo = 0 },
        { .name = "stylo-e3-vider-fleche", .etape = Etape::vider, .stylo = 0, .phase = 3 },
        { .name = "stylo-e4-mesure", .etape = Etape::mesure, .stylo = 0 },
        { .name = "stylo-trajet", .etape = Etape::trajet, .stylo = 0 },
        { .name = "stylo-e5-base", .etape = Etape::base, .stylo = 0 },
        { .name = "stylo-e5-base-fleche", .etape = Etape::base, .stylo = 0, .phase = 3 },
        // Stylo
        { .name = "stylo-e10-retirer-precedent", .etape = Etape::retirer_n, .stylo = 2 },
        { .name = "stylo-e6-monter", .etape = Etape::monter },
        { .name = "stylo-e6-monter-main", .etape = Etape::monter, .stylo = 2, .nom = "Feutre rouge tr\xC3\xA8s fin", .couleur = 0xE53935, .mode = Mode::main, .focus = M::tag_mode }, // style: couleur d'un stylo d'exemple
        { .name = "stylo-e6-gravite", .etape = Etape::monter, .nom = "Bleu", .couleur = 0x1E5BD6, .mode = Mode::gravite }, // style: couleur d'un stylo d'exemple
        { .name = "stylo-e6-essai", .etape = Etape::monter, .stylo = 2, .nom = "Rouge", .couleur = 0xE53935, .blanc = true }, // style: couleur d'un stylo d'exemple
        { .name = "stylo-essai-vide", .etape = Etape::essai_vide },
        { .name = "stylo-vider-bague", .etape = Etape::vider_bague },
        { .name = "stylo-poids-detecte", .etape = Etape::detecte, .valeurs = { 14 } },
        { .name = "stylo-r7-court", .etape = Etape::refus_court },
        { .name = "stylo-r8-degagement", .etape = Etape::refus_degagement, .valeurs = { 9, 13 } },
        { .name = "stylo-r9-long", .etape = Etape::refus_long },
        // Test du capteur
        { .name = "stylo-doigt-zero", .etape = Etape::doigt },
        { .name = "stylo-doigt", .etape = Etape::doigt, .valeurs = { 40 }, .force = 23 },
        { .name = "stylo-doigt-lacher", .etape = Etape::doigt, .valeurs = { 40, 1 }, .force = 61 },
        // Calage
        { .name = "stylo-auto-z", .etape = Etape::auto_z, .force = 12 },
        { .name = "stylo-premier-calage", .etape = Etape::auto_z, .valeurs = { 1 }, .force = 12 },
        { .name = "stylo-auto-xy", .etape = Etape::auto_xy, .force = 34 },
        { .name = "stylo-auto-feuille", .etape = Etape::auto_feuille, .force = 8 },
        { .name = "stylo-gravite", .etape = Etape::gravite, .nom = "Bleu", .couleur = 0x1E5BD6 }, // style: couleur d'un stylo d'exemple
        { .name = "stylo-gravite-fleche", .etape = Etape::gravite, .nom = "Bleu", .couleur = 0x1E5BD6, .phase = 3 }, // style: couleur d'un stylo d'exemple
        { .name = "stylo-e7-calage-xy", .etape = Etape::calage_xy, .force = 2, .focus = M::tag_x_plus },
        { .name = "stylo-placer-rond", .etape = Etape::placer_rond, .force = 2, .focus = M::tag_x_plus },
        { .name = "stylo-placer-rond-loin", .etape = Etape::placer_rond, .valeurs = { 1 }, .force = 2, .focus = M::tag_x_plus },
        { .name = "stylo-placer-rond-butee", .etape = Etape::placer_rond, .valeurs = { 1 }, .force = 2, .focus = M::tag_x_plus, .blocked = 1u << M::tag_bed_up },
        { .name = "stylo-e7b-garder", .etape = Etape::garder_xy },
        { .name = "stylo-e8-calage-z", .etape = Etape::calage_z, .force = 41, .phase = 1, .focus = M::tag_bed_up, .pas = 2, .z = "18.4 mm" },
        { .name = "stylo-e8-pas-en-cours", .etape = Etape::calage_z, .force = 41, .phase = 1, .focus = M::tag_bed_up, .pas = 2, .z = "18.4 mm", .moving = true },
        { .name = "stylo-r6-rond", .etape = Etape::refus_rond },
        { .name = "stylo-capteur", .etape = Etape::refus_capteur },
        { .name = "stylo-capteur-loin", .etape = Etape::refus_capteur, .valeurs = { 0, 1 } },
        { .name = "stylo-refus-z7", .etape = Etape::refus_capteur, .valeurs = { 7 } },
        { .name = "stylo-a-refaire", .etape = Etape::refus_refaire },
        { .name = "stylo-refus-course", .etape = Etape::refus_course, .valeurs = { 3 } },
        { .name = "stylo-refus-course-moins", .etape = Etape::refus_course },
        { .name = "stylo-refus-feuille-haute", .etape = Etape::refus_feuille, .valeurs = { 2 } },
        { .name = "stylo-refus-feuille-rien", .etape = Etape::refus_feuille, .valeurs = { 0, 1 } },
        { .name = "stylo-pression-refus", .etape = Etape::refus_pression },
        { .name = "stylo-trop-fort", .etape = Etape::trop_fort, .valeurs = { 60 } },
        { .name = "stylo-trop-fort-main", .etape = Etape::trop_fort, .valeurs = { 240, 1 } },
        { .name = "stylo-trop-agite", .etape = Etape::trop_agite, .valeurs = { 9, 20 } },
        { .name = "stylo-capteur-ecarte", .etape = Etape::cellule_ecartee, .valeurs = { 1, 12, 500 } },
        { .name = "stylo-capteur-fige", .etape = Etape::cellule_ecartee, .valeurs = { 2 } },
        // Porte pendant le travail, dessin hors de portée
        { .name = "stylo-porte-rouvrir", .etape = Etape::porte_fermee, .stylo = 2, .trace = true },
        { .name = "stylo-r5-trop-haut", .etape = Etape::refus_haut, .valeurs = { 12 } },
        { .name = "stylo-r5-hors-atteinte", .etape = Etape::refus_atteinte, .valeurs = { 4 } },
        // Fin
        { .name = "stylo-e11-fin", .etape = Etape::fin, .valeurs = { 1 }, .stylo = 2 },
        { .name = "stylo-e11-fin-vis", .etape = Etape::fin, .stylo = 2 },
        { .name = "stylo-fin-porte-stylo", .etape = Etape::garder_porte_stylo, .stylo = 2 },
        // Hors du travail : arrêts, et ce qui reste monté
        { .name = "stylo-arret-porte", .etape = Etape::arret_porte, .valeurs = { 1 } },
        { .name = "stylo-arret-porte-vide", .etape = Etape::arret_porte },
        { .name = "stylo-arret-choc", .etape = Etape::arret_choc, .valeurs = { 1 } },
        { .name = "stylo-arret-choc-vide", .etape = Etape::arret_choc },
        { .name = "stylo-arret-capteur", .etape = Etape::arret_capteur, .valeurs = { 1 } },
        { .name = "stylo-arret-capteur-vide", .etape = Etape::arret_capteur },
        { .name = "stylo-e12-monte", .etape = Etape::monte },
        { .name = "stylo-porte-stylo-monte", .etape = Etape::porte_stylo },
        { .name = "stylo-refus-impression", .etape = Etape::refus_impression },
        { .name = "stylo-retirer-vis", .etape = Etape::retirer_vis },
        { .name = "stylo-retirer-vis-chaude", .etape = Etape::retirer_vis, .valeurs = { 1 } },
        { .name = "stylo-arret-vis", .etape = Etape::arret_vis },
    };
    uint64_t seen = 0;
    for (const Step &s : steps) {
        seen |= uint64_t(1) << uint8_t(s.etape);
        show(s);
    }
    CHECK(seen == ((uint64_t(1) << (uint8_t(Etape::arret_capteur) + 1)) - 2)); // chaque étape a son image (« aucune » : pas d'écran)
}
