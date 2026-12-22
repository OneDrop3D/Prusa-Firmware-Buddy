/// @file
/// OneDrop3D (mode stylo, PLAN_2026-12-10_stylo.md §2 et §6, fiche T129) : le guide du mode stylo dans le banc d'images,
/// avec la vraie page (page_stylo_od3d) et les vrais textes (msgid traduits par le .po français, coupés par
/// stylo_page::split comme sur l'imprimante) : chaque étape E1 à E12, chaque refus, les calages à la main et par le
/// capteur, le changement de stylo, la porte et la fin. Sur l'imprimante l'en-tête est une fenêtre : ui::header en
/// tient lieu ici (pas d'onglets : on ne quitte pas le guide).
#include "banc.hpp"

#include <gui/od3d/page_preview_od3d.hpp>
#include <gui/od3d/page_printing_od3d.hpp>
#include <gui/od3d/page_stylo_od3d.hpp>
#include <gui/od3d/page_value_editor_od3d.hpp>

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view_utf8.hpp>

using namespace od3d;

namespace {

using M = StyloModel;
using style::Tone;

/// Le modèle et les tampons qu'il montre (ui::raw garde l'adresse : ne pas le copier)
struct Example {
    M m {};
    std::array<char, 160> title {}, text {};
    std::array<char, 16> force {};
    std::array<char, 24> threshold {};
    Example() = default;
    Example(const Example &) = delete;
};

/// L'écran : le texte traduit et mis en forme, puis coupé à la place que lui laisse la page
template <class... A>
void say(Example &e, const char *msgid, A... a) {
    std::array<char, 192> full {};
    StringViewUtf8Parameters<48> params;
    ui::translate(msgid).formatted(params, a...).copyToRAM(full.data(), full.size());
    stylo_page::split(full.data(), e.title, e.text);
    e.m.title = e.title.data();
    e.m.text = e.text.data();
}

void base(Example &e, M::Pic pic, Tone tone = Tone::neutral) {
    e.m.chrome = { .title = ui::tr(N_("Pen mode")), .has_back = false, .nozzle = 24, .bed = 21, .chamber = 22, .network = &img::lan_16x16, .tab = ui::no_tab };
    std::strcpy(e.m.chrome.clock.data(), "19:43");
    e.m.pic = pic;
    e.m.tone = tone;
    e.m.marker = tone == Tone::neutral ? M::Marker::none : M::Marker::tone;
}

/// Le pied : principal, second, « Arrêter »
void foot(Example &e, const char *principal, const char *second = nullptr, bool stop = true, bool hand = false) {
    if (principal) {
        e.m.buttons[0] = { .label = ui::tr(principal), .look = ui::Look::primary };
    } else if (hand) { // calage automatique : « À la main » à la place de l'action
        e.m.buttons[0] = { .label = ui::tr(second), .look = ui::Look::outline };
        second = nullptr;
    }
    if (second) {
        e.m.buttons[1] = { .label = ui::tr(second) };
    }
    if (stop) {
        e.m.buttons[2] = { .label = ui::tr(N_("Stop print")), .look = ui::Look::danger };
    }
    e.m.chrome.focus = M::tag_foot0;
}

void force(Example &e, int g) {
    snprintf(e.force.data(), e.force.size(), "%d g", g);
    e.m.force = ui::raw(e.force.data());
}

void stylo_page_draw(ui::Canvas &c, const M &m) {
    draw_stylo(c, m);
    ui::header(c, m.chrome);
}

void show(const char *name, const Example &e) {
    banc::page(name, stylo_page_draw, e.m);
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
    say_into(m.last_line, N_("Pen %d of %d: %s"), 2, 3, "Rouge");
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
    m.amounts = ui::raw(amounts.data());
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

/// « Avant l'impression » d'un fichier stylo qui a sa vignette : le dessin (62 × 34) par-dessus le stylo couché (PreviewThumb)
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

TEST_CASE("od3d banc: pen mode guide (T129)") {
    // Le titre s'arrête au premier '\n', sinon à la fin de la première phrase
    {
        Example e;
        base(e, M::Pic::pen, Tone::warning);
        stylo_page::split("Un. Deux trois.", e.title, e.text);
        CHECK(std::strcmp(e.title.data(), "Un.") == 0);
        CHECK(std::strcmp(e.text.data(), "Deux trois.") == 0);
        stylo_page::split("Un.\nDeux. Trois.", e.title, e.text);
        CHECK(std::strcmp(e.title.data(), "Un.") == 0);
        CHECK(std::strcmp(e.text.data(), "Deux. Trois.") == 0);
        stylo_page::split("Seul", e.title, e.text);
        CHECK(std::strcmp(e.title.data(), "Seul") == 0);
        CHECK(e.text[0] == '\0');
    }
    // Les cibles ne se chevauchent pas, et le pied prend deux colonnes quand le second bouton manque
    {
        Example e;
        base(e, M::Pic::pen);
        e.m.layout = M::Layout::cross;
        foot(e, N_("Confirm"));
        for (uint8_t a = 0; a < M::tag_mode; ++a) {
            for (uint8_t b = uint8_t(a + 1); b < M::tag_count; ++b) {
                if (b < M::tag_mode || b == M::tag_foot0 || b == M::tag_foot0 + 2) { // ni réglages de E6 ni second bouton ici
                    CHECK_FALSE(style::with_ring(stylo_page::target(e.m, a)).HasIntersection(style::with_ring(stylo_page::target(e.m, b))));
                }
            }
        }
        CHECK(stylo_page::foot(e.m, 0).Width() > stylo_page::foot(e.m, 2).Width());
        // E6 : le schéma, les réglages du calage et le pied de 3 boutons
        Example g;
        base(g, M::Pic::pen);
        g.m.settings = true;
        foot(g, N_("Pen in place"), N_("Test without pen"));
        const uint8_t tags[] = { M::tag_mode, M::tag_less, M::tag_more, M::tag_foot0, M::tag_foot0 + 1, M::tag_foot0 + 2 };
        for (const uint8_t a : tags) {
            CHECK_FALSE(style::with_ring(stylo_page::target(g.m, a)).HasIntersection(style::with_ring(stylo_page::pic)));
            for (const uint8_t b : tags) {
                if (a < b) {
                    CHECK_FALSE(style::with_ring(stylo_page::target(g.m, a)).HasIntersection(style::with_ring(stylo_page::target(g.m, b))));
                }
            }
        }
        CHECK(stylo_page::text_zone(g.m).Bottom() < style::with_ring(stylo_page::mode(g.m)).Top());
    }

    { // E1
        Example e;
        base(e, M::Pic::pen_out);
        foot(e, N_("Pen removed"));
        say(e, N_("Remove the pen.\nThe printer is about to home."));
        show("stylo-e1-retirer", e);
    }
    { // E2 : rien à faire, l'anneau tourne
        Example e;
        base(e, M::Pic::none);
        e.m.marker = M::Marker::spinner;
        e.m.chrome.spin = 3;
        foot(e, nullptr);
        e.m.chrome.focus = M::tag_foot0 + 2;
        say(e, N_("Cooling down.\nNozzle: %d °C (needs %d).\nBed: %d °C (needs %d)."), 182, 50, 61, 40);
        show("stylo-e2-refroidir", e);
    }
    { // E3
        Example e;
        base(e, M::Pic::bed_out, Tone::warning);
        foot(e, N_("The bed is empty"));
        say(e, N_("Remove the base and the sheet.\nThe nozzle will touch the bare bed."));
        show("stylo-e3-vider", e);
        e.m.phase = 3;
        show("stylo-e3-vider-fleche", e);
    }
    { // E4
        Example e;
        base(e, M::Pic::bed);
        e.m.marker = M::Marker::spinner;
        e.m.chrome.spin = 5;
        foot(e, nullptr);
        e.m.chrome.focus = M::tag_foot0 + 2;
        say(e, N_("Homing and measuring the bed..."));
        show("stylo-e4-mesure", e);
    }
    { // E5 : la flèche de la feuille, en deux positions
        Example e;
        base(e, M::Pic::base);
        foot(e, N_("Done"));
        say(e, N_("Place the base and the sheet.\nBase on the two rear pins.\nA5 sheet against the top bar."));
        show("stylo-e5-base", e);
        e.m.phase = 3;
        show("stylo-e5-base-fleche", e);
    }
    { // E6 : pastille, réglages du calage
        Example e;
        base(e, M::Pic::pen);
        e.m.marker = M::Marker::pen;
        e.m.pen = Color::from_raw(0x000000); // style: couleur d'un stylo d'exemple (M2021 C"000000")
        e.m.settings = true;
        e.m.mode = ui::tr(N_("Setting: sensor"));
        StringViewUtf8Parameters<8> params;
        ui::translate(N_("Pressure %d g")).formatted(params, 80).copyToRAM(e.threshold.data(), e.threshold.size());
        e.m.threshold = ui::raw(e.threshold.data());
        foot(e, N_("Pen in place"), N_("Test without pen"));
        say(e, N_("Pen %d of %d: %s\nTip 15 to 25 mm below the nozzle.\nTighten the screw."), 1, 2, "Noir");
        show("stylo-e6-monter", e);
    }
    { // E6, second stylo, nom long, calage à la main (pas de seuil)
        Example e;
        base(e, M::Pic::pen);
        e.m.marker = M::Marker::pen;
        e.m.pen = Color::from_raw(0xE53935); // style: couleur d'un stylo d'exemple
        e.m.settings = true;
        e.m.sensor = false;
        e.m.mode = ui::tr(N_("Setting: by hand"));
        foot(e, N_("Pen in place"), N_("Test without pen"));
        e.m.chrome.focus = M::tag_mode;
        say(e, N_("Pen %d of %d: %s\nTip 15 to 25 mm below the nozzle.\nTighten the screw."), 2, 2, "Feutre rouge tr\xC3\xA8s fin");
        show("stylo-e6-monter-main", e);
    }
    { // A1 : E6 en calage par gravité (le défaut) : le stylo reste en main, la tête va au-dessus de la poche
        Example e;
        base(e, M::Pic::gravity);
        e.m.marker = M::Marker::pen;
        e.m.pen = Color::from_raw(0x1E5BD6); // style: couleur d'un stylo d'exemple
        e.m.settings = true;
        e.m.sensor = false;
        e.m.mode = ui::tr(N_("Setting: gravity"));
        foot(e, N_("Continue"), N_("Test without pen"));
        say(e, N_("Pen %d of %d: %s\nKeep it in hand: the head goes over the pocket."), 1, 2, "Bleu");
        show("stylo-e6-gravite", e);
    }
    { // A1 : au-dessus de la poche, la flèche du stylo qui glisse, en deux positions
        Example e;
        base(e, M::Pic::gravity);
        foot(e, N_("Pen in place"));
        say(e, N_("Pen %d of %d: %s\nLoosen the screw. Let the pen touch the plate. Tighten."), 1, 2, "Bleu");
        show("stylo-gravite", e);
        e.m.phase = 3;
        show("stylo-gravite-fleche", e);
    }
    { // A1 : un stylo resté dans la bague avant le calage par gravité
        Example e;
        base(e, M::Pic::pen_out);
        foot(e, N_("Pen removed"));
        say(e, N_("Remove the pen from the holder.\nThe head goes over the pocket."));
        show("stylo-vider-bague", e);
    }
    { // STY-03 : porte fermée pendant un mouvement, arrêt net
        Example e;
        base(e, M::Pic::door_closed, Tone::danger);
        foot(e, N_("Pen removed"), nullptr, false);
        say(e, N_("Door closed: drawing stopped.\nRemove the pen."));
        show("stylo-arret-porte", e);
    }
    { // STY-10 : impression normale refusée, porte-stylo monté
        Example e;
        base(e, M::Pic::door_open, Tone::warning);
        foot(e, N_("Ok"), N_("I removed it"), false);
        say(e, N_("Pen holder mounted: printing refused.\nRemove it, then start again."));
        show("stylo-refus-impression", e);
    }
    { // STY-06 : un choc arrête le tracé
        Example e;
        base(e, M::Pic::pen_out, Tone::danger);
        foot(e, N_("Pen removed"), nullptr, false);
        say(e, N_("Crash detected: drawing stopped.\nRemove the pen."));
        show("stylo-arret-choc", e);
        say(e, N_("Force sensor silent: drawing stopped.\nRemove the pen."));
        show("stylo-arret-capteur", e);
    }
    { // La tête va d'une étape à l'autre
        Example e;
        base(e, M::Pic::none);
        e.m.marker = M::Marker::spinner;
        foot(e, nullptr);
        e.m.chrome.focus = M::tag_foot0 + 2;
        say(e, N_("The head is moving.\nKeep your hands away."));
        show("stylo-trajet", e);
    }
    { // §4 du plan du 11/12 : dessins enchaînés, une seule question
        Example e;
        base(e, M::Pic::sheet);
        foot(e, N_("Same base"), N_("Base moved"));
        say(e, N_("Same base, new sheet?\nNo homing, no bed measurement."));
        show("stylo-meme-base", e);
        say(e, N_("Same base, new sheet?\nX and Y home again, no bed measurement.")); // moteurs coupés entre les deux dessins
        show("stylo-meme-base-origine", e);
    }
    { // STY-04 : l'essai à blanc, bague vide confirmée
        Example e;
        base(e, M::Pic::pen_out, Tone::warning);
        foot(e, N_("The holder is empty"), N_("Back"));
        say(e, N_("Test without pen.\nThe holder must be empty: the nozzle runs 65 mm above the sheet."));
        show("stylo-essai-vide", e);
    }
    { // E6, essai à blanc : « Continuer » seul
        Example e;
        base(e, M::Pic::pen);
        foot(e, N_("Continue"));
        say(e, N_("Pen %d of %d: %s\nTip 15 to 25 mm below the nozzle.\nTighten the screw."), 2, 2, "Rouge");
        show("stylo-e6-essai", e);
    }
    { // E7 : la croix
        Example e;
        base(e, M::Pic::none);
        e.m.layout = M::Layout::cross;
        e.m.z = "Z 51.0";
        force(e, 2);
        foot(e, N_("Confirm"));
        e.m.chrome.focus = M::tag_x_plus;
        say(e, N_("Bring the tip to the center of the disc."));
        show("stylo-e7-calage-xy", e);
        // T182c : rond introuvable par le capteur ; la pointe au-dessus du rond, à vue, puis la recherche repart de là
        say(e, N_("Disc not found.\nBring the tip above the disc, then confirm."));
        show("stylo-placer-rond", e);
        // R5 : le rond a été trouvé, mais loin de sa place prévue
        say(e, N_("Disc found far from its expected place.\nBring the tip above the disc, then confirm."));
        show("stylo-placer-rond-loin", e);
        e.m.blocked = 1u << M::tag_bed_up; // plateau au plus haut permis ici : sa touche est grisée, les autres non
        show("stylo-placer-rond-butee", e);
        CHECK_FALSE(stylo_page::lit(e.m, M::tag_bed_up));
        CHECK(stylo_page::lit(e.m, M::tag_bed_down));
        CHECK(stylo_page::lit(e.m, M::tag_foot0));
    }
    { // E7b
        Example e;
        base(e, M::Pic::disc);
        foot(e, N_("Keep"), N_("Redo"));
        say(e, N_("Keep the X/Y setting?\nYes if the pen is the same model."));
        show("stylo-e7b-garder", e);
    }
    { // E8 : la poche
        Example e;
        base(e, M::Pic::plate);
        e.m.layout = M::Layout::depth;
        e.m.z = "Z 18.4";
        e.m.step = 2;
        e.m.phase = 1;
        force(e, 41);
        foot(e, N_("It touches"));
        e.m.chrome.focus = M::tag_bed_up;
        say(e, N_("Raise the bed up to the tip.\nStop as soon as it touches."));
        show("stylo-e8-calage-z", e);
        e.m.moving = true; // un pas en cours : les touches du plateau et « Elle touche » attendent, grisées
        show("stylo-e8-pas-en-cours", e);
        CHECK_FALSE(stylo_page::lit(e.m, M::tag_bed_up));
        CHECK_FALSE(stylo_page::lit(e.m, M::tag_foot0));
        CHECK(stylo_page::lit(e.m, M::tag_foot0 + 2)); // « Arrêter » répond toujours
    }
    { // Calage par le capteur : Z dans la poche, puis X/Y sur le rond ; « À la main » toujours là
        Example e;
        base(e, M::Pic::pocket);
        e.m.marker = M::Marker::spinner;
        force(e, 12);
        foot(e, nullptr, N_("By hand"), true, true);
        say(e, N_("Automatic setting.\nThe tip goes down into the pocket."));
        show("stylo-auto-z", e);
    }
    {
        Example e;
        base(e, M::Pic::disc);
        e.m.marker = M::Marker::spinner;
        e.m.chrome.spin = 7;
        force(e, 34);
        foot(e, nullptr, N_("By hand"), true, true);
        say(e, N_("Automatic setting.\nThe tip touches the disc, about one minute.\nA felt tip may mark it: that is normal."));
        show("stylo-auto-xy", e);
    }
    { // Poids du stylo
        Example e;
        base(e, M::Pic::pen, Tone::ok);
        foot(e, nullptr);
        say(e, N_("Pen detected: %d g."), 14);
        show("stylo-poids-detecte", e);
    }
    { // STY-01, C1, T181 : le test du doigt avant tout premier calage ; la force à atteindre dans le texte, la force en
        // direct dans la carte ; avant, « Ne touchez pas le stylo » pendant le zéro ; après la poussée, « Lâchez »
        Example e;
        base(e, M::Pic::pen);
        force(e, 23);
        foot(e, nullptr, N_("By hand"), true, true);
        say(e, N_("Sensor test.\nPush the pen tip up (not the nozzle): %d g.\nThen let go."), 40);
        show("stylo-doigt", e);
        force(e, 0);
        say(e, N_("Sensor test.\nDo not touch the pen."));
        show("stylo-doigt-zero", e);
        force(e, 61);
        say(e, N_("Sensor test.\nLet go of the tip."));
        show("stylo-doigt-lacher", e);
    }
    { // §5 du plan du 11/12 : arrêt de sûreté, rien senti où on l'attendait, premier calage à la main
        Example e;
        base(e, M::Pic::pocket, Tone::danger);
        foot(e, N_("Ok"));
        say(e, N_("Too much pressure: %d g.\nThe tip was raised."), 60);
        show("stylo-trop-fort", e);
        say(e, N_("Too much pressure: %d g.\nThe tip was raised.\nSetting by hand."), 240);
        show("stylo-trop-fort-main", e);
        Example a;
        base(a, M::Pic::pen, Tone::warning);
        foot(a, N_("Ok"));
        say(a, N_("Sensor too noisy: setting by hand.\nNoise %d g for %d g."), 9, 20);
        show("stylo-trop-agite", a);
        Example q;
        base(q, M::Pic::pen, Tone::warning);
        foot(q, N_("Ok"));
        say(q, N_("Sensor ignored: setting by hand.\n%d samples in %d ms."), 12, 500);
        show("stylo-capteur-ecarte", q);
        Example c;
        base(c, M::Pic::pocket, Tone::warning);
        foot(c, N_("Ok"));
        say(c, N_("Pen not felt %d mm below the expected contact.\nFull search, sensor test first."), 3); // T185
        show("stylo-refus-course", c);
        say(c, N_("Pen not felt, less than 1 mm below the expected contact.\nFull search, sensor test first.")); // R6
        show("stylo-refus-course-moins", c);
        say(c, N_("Nothing felt down to Z %d.\nSetting by hand."), 7); // T185 : premier calage, la borne Z 7
        show("stylo-refus-z7", c);
        Example f;
        base(f, M::Pic::sheet, Tone::warning);
        foot(f, N_("Ok"));
        say(f, N_("Sheet not felt %d mm below the expected height.\nHas the pen moved?"), 1); // T185 : la borne de la feuille
        show("stylo-refus-feuille-rien", f);
        Example m;
        base(m, M::Pic::plate);
        foot(m, N_("Ok"));
        say(m, N_("First setting: it takes longer.\nThe tip goes down into the pocket."));
        show("stylo-premier-calage", m);
    }
    { // §4 du plan du 11/12 : pression visée pas atteinte 2 mm sous le contact
        Example e;
        base(e, M::Pic::pocket, Tone::warning);
        foot(e, N_("Ok"));
        say(e, N_("Pressure not reached 2 mm past the contact.\nSetting by hand."));
        show("stylo-pression-refus", e);
    }
    { // E10 : changement de stylo
        Example e;
        base(e, M::Pic::pen_out);
        foot(e, N_("Done"));
        say(e, N_("Remove pen %d.\nPut its cap back on."), 1);
        show("stylo-e10-retirer-precedent", e);
    }
    { // E11, puis la question de fin
        Example e;
        base(e, M::Pic::pen_out, Tone::ok);
        foot(e, N_("Pen and screw removed"), nullptr, false);
        say(e, N_("Drawing finished.\nRemove the pen and its screw.\nPut its cap back on."));
        show("stylo-e11-fin", e);
        Example v; // essai sans stylo : la vis seule
        base(v, M::Pic::door_closed, Tone::ok);
        foot(v, N_("Screw removed"), nullptr, false);
        say(v, N_("Drawing finished.\nRemove the pen screw."));
        show("stylo-e11-fin-vis", v);
    }
    {
        Example e;
        base(e, M::Pic::door_open);
        foot(e, N_("Yes"), N_("No"), false);
        say(e, N_("Is the pen holder staying on?"));
        show("stylo-fin-porte-stylo", e);
    }
    { // E12
        Example e;
        base(e, M::Pic::pen_out, Tone::warning);
        foot(e, N_("Pen removed"), nullptr, false);
        say(e, N_("A pen may still be mounted.\nRemove it before doing anything else."));
        show("stylo-e12-monte", e);
    }
    { // Porte
        Example e;
        base(e, M::Pic::door_open);
        foot(e, N_("It is open"));
        say(e, N_("Open the door.\nKeep it open for the whole job: the pen screw would hit it."));
        show("stylo-porte-ouvrir", e);
    }
    {
        Example e;
        base(e, M::Pic::door_closed, Tone::warning);
        foot(e, nullptr);
        e.m.chrome.focus = M::tag_foot0 + 2;
        say(e, N_("Open the door again.\nThe pen screw would hit it."));
        show("stylo-porte-rouvrir", e);
    }
    {
        Example e;
        base(e, M::Pic::door_closed, Tone::warning);
        foot(e, N_("Ok"), N_("Screw removed"), false);
        say(e, N_("Pen screw mounted: open the door, or remove the screw."));
        show("stylo-porte-stylo-monte", e);
    }
    { // T179 : impression 3D, la vis d'abord
        Example e;
        base(e, M::Pic::door_closed, Tone::warning);
        foot(e, N_("It's done"));
        say(e, N_("Remove the pen screw.\nIt would hit the door glass."));
        show("stylo-retirer-vis", e);
    }
    { // R5 : hors de portée ; la seule suite est l'arrêt, le bouton le dit
        Example e;
        base(e, M::Pic::sheet, Tone::danger);
        foot(e, N_("Stop print"), nullptr, false);
        say(e, N_("The drawing is %d mm too high for the pen.\nMove it in the slicer, then start again."), 12);
        show("stylo-r5-trop-haut", e);
        say(e, N_("The drawing is %d mm out of the pen's reach.\nMove it in the slicer, then start again."), 4);
        show("stylo-r5-hors-atteinte", e);
    }
    // Refus R6 à R9, capteur
    struct Refus {
        const char *name, *msgid;
        M::Pic pic;
        Tone tone;
        uint8_t n; ///< nombres du texte (formatted : exactement autant que de %d)
        int a, b;
    };
    const Refus refus[] = {
        { "stylo-r6-rond", N_("The disc is not where expected. Check the base, then try again."), M::Pic::disc, Tone::warning, 0, 0, 0 },
        { "stylo-r7-court", N_("The pen does not stick out enough. Pull it out 10 mm, then try again."), M::Pic::pen, Tone::warning, 0, 0, 0 },
        { "stylo-r8-degagement", N_("The pen sticks out %d mm. This drawing needs %d. Pull it out further."), M::Pic::pen, Tone::warning, 2, 9, 13 },
        { "stylo-r9-long", N_("The pen sticks out too far. Push it back up."), M::Pic::pen, Tone::warning, 0, 0, 0 },
        { "stylo-capteur", N_("Disc not found.\nSetting by hand."), M::Pic::pocket, Tone::warning, 0, 0, 0 },
        { "stylo-a-refaire", N_("Disc badly measured.\nOk tries again."), M::Pic::disc, Tone::warning, 0, 0, 0 },
    };
    for (const Refus &r : refus) {
        Example e;
        base(e, r.pic, r.tone);
        foot(e, N_("Ok"));
        r.n == 0 ? say(e, r.msgid) : r.n == 1 ? say(e, r.msgid, r.a) : say(e, r.msgid, r.a, r.b);
        show(r.name, e);
    }
}
