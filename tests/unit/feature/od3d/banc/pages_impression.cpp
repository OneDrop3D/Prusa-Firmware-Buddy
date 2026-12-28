/// @file
/// OneDrop3D (T105, PLAN_2026-12-10_interface.md §7.9) : la famille Impression dans le banc d'images, avec les vraies
/// fonctions de dessin : l'écran Impression (page_printing_od3d) au repos, pendant un changement d'outil, en pause, à la
/// fin, avec une question et avec un échec (et leurs feuilles, page_status_od3d) ; l'en-tête avec le bandeau d'état
/// (en cours avec « Annuler », question, échec) sur l'onglet Réglages ; l'écran d'une erreur qui demande un geste. Sur
/// l'imprimante l'en-tête et les onglets sont des fenêtres, et l'image du modèle une fenêtre directe : ici ui::header,
/// ui::tab_bar et une image d'exemple en tiennent lieu.
#include "banc.hpp"

#include <gui/od3d/page_printing_od3d.hpp>
#include <gui/od3d/page_settings_od3d.hpp>
#include <gui/od3d/page_status_od3d.hpp>

#include <feature/od3d/led_bar_math_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstring>
#include <string_view_utf8.hpp>

using namespace od3d;

namespace {

using style::Tone;
using Kind = ui::Status::Kind;

template <size_t N>
void set(std::array<char, N> &out, const char *s) {
    size_t i = 0;
    for (; s[i] && i + 1 < N; ++i) {
        out[i] = s[i];
    }
    out[i] = '\0';
}

ui::Chrome chrome_of(ui::Text title, uint8_t tab) {
    ui::Chrome ch { .title = title, .has_back = true, .nozzle = 215, .bed = 60, .chamber = 31, .network = &img::lan_16x16, .tab = tab };
    set(ch.clock, "19:43");
    return ch;
}

ui::Status status_of(Kind kind, const char *text, int8_t percent = -1) {
    return { .kind = kind, .percent = percent, .spin = 7, .text = text };
}

// ---- L'image du modèle (sur l'imprimante : la vignette du G-code, fenêtre directe PrintThumb) ----

// style-debut: image d'exemple du modèle, calculée point par point (sur l'imprimante : la vignette du G-code en flash externe)
/// Un cube orange en perspective sur fond transparent, comme une vignette de PrusaSlicer
Color cube_pixel(const void *, int x, int y, Color under) {
    const Rect16 r = printing_image();
    const float cx = r.Left() + r.Width() / 2.0f, cy = r.Top() + r.Height() / 2.0f;
    const float u = (x - cx) / 30.0f, v = (y - cy) / 30.0f;
    // Trois faces : dessus (losange), gauche, droite
    const bool top = std::fabs(u) + std::fabs(v + 0.5f) * 2 <= 1 && v < 0.0f;
    const bool side = std::fabs(u) <= 1 && v >= -0.5f + std::fabs(u) * 0.5f && v <= 1.0f - std::fabs(u) * 0.5f;
    if (top) {
        return Color::from_rgb(0xFF, 0xA0, 0x40); // style: teinte du modèle d'exemple
    }
    if (side) {
        return u < 0 ? Color::from_rgb(0xE0, 0x7A, 0x1E) : Color::from_rgb(0xB8, 0x5E, 0x12); // style: teinte du modèle d'exemple
    }
    return under;
}

/// La vignette comme PrintThumb la peint : l'image, grisée au-dessus de la hauteur imprimée
void print_thumb(ui::Canvas &c, uint8_t percent) {
    const Rect16 r = printing_image();
    ui::print_image(c, r, cube_pixel, nullptr, int16_t(r.Top() + r.Height() * (100 - percent) / 100));
}
// style-fin

// ---- L'écran Impression ----

struct PrintExample {
    PrintingModel m;
    bool sheet = false; ///< une feuille ouverte par-dessus
    StatusSheetModel s {};
};

void set_hero(PrintingModel &m, const char *a, const char *b, const char *c, const char *d) {
    set(m.hero[0], a), set(m.hero[1], b), set(m.hero[2], c), set(m.hero[3], d);
}

PrintExample example_print() {
    PrintExample e;
    PrintingModel &m = e.m;
    m.chrome = chrome_of(ui::tr(N_("Printing")), 1);
    m.percent = 47;
    m.image = true;
    m.head = ui::tr(N_("Remaining"));
    set_hero(m, "", "1", "h", "23");
    set(m.share, "47 %");
    m.has_spool = true;
    m.spool = { Color::from_raw(0xEDEDED), 80 }; // style: teinte de bobine d'exemple
    set(m.spool_label, "2 \xC2\xB7 PLA");
    set(m.height, "Z 12.4 mm");
    set(m.state, "Fin 14:32");
    m.status = status_of(Kind::info, "Intervention dans 12 min");
    set(m.speed, "100 %");
    set(m.live_z, "+0.000 mm");
    m.adjust = ui::tr(N_("Adjust"));
    m.adjust_icon = &img::settings_16x16;
    m.pause = ui::tr(N_("Pause"));
    m.pause_icon = &img::pause_16x16;
    m.sleep = ui::tr(N_("Turn off the screen"));
    m.stop = ui::tr(N_("Stop print"));
    m.stop_icon = &img::stop_16x16;
    m.live_z_on = false; // au-dessus d'1 mm
    m.chrome.focus = PrintingModel::tag_pause;
    return e;
}

/// Préréglage prioritaire sur le fichier : buse, plateau et chambre (la ligne la plus longue)
PrintExample example_print_preset() {
    PrintExample e = example_print();
    set(e.m.preset[0], "215\xC2\xB0");
    set(e.m.preset[1], "55\xC2\xB0");
    set(e.m.preset[2], "30\xC2\xB0");
    return e;
}

/// Mode rapide choisi, qui attend la 2e couche : son nom au lieu de « 100 % » (n° 71) ; durées du fichier, « ~ » (n° 16), au plus long
PrintExample example_print_fast() {
    PrintExample e = example_print();
    std::array<char, 64> label {};
    ui::translate(N_("Ultra fast\n250%")).copyToRAM(label.data(), label.size());
    label[std::strcspn(label.data(), "\n")] = '\0'; // comme speed_text() de l'écran
    set(e.m.speed, label.data());
    set_hero(e.m, "~", "12", "h", "23");
    set(e.m.height, "Z 112.4 mm");
    set(e.m.state, "Fin ~lun 09:48 PM");
    e.m.status = status_of(Kind::info, "Intervention dans ~12 min");
    return e;
}

/// Un fichier sans estimation de durée : l'avancement en grand
PrintExample example_print_no_time() {
    PrintExample e = example_print();
    e.m.head = ui::tr(N_("Printed"));
    set_hero(e.m, "", "47", "%", "");
    set(e.m.share, "");
    set(e.m.state, "");
    e.m.status = status_of(Kind::info, "Cube");
    return e;
}

PrintExample example_print_busy() {
    PrintExample e = example_print();
    e.m.status = status_of(Kind::busy, "Changement \xC2\xB7 Vers la buse", 60);
    return e;
}

PrintExample example_print_paused() {
    PrintExample e = example_print();
    set(e.m.state, "En pause");
    e.m.pause = ui::tr(N_("Resume printing"));
    e.m.resume = true;
    e.m.pause_icon = &img::print_16x16;
    e.m.status = status_of(Kind::ask, "Pause \xC2\xB7 \xC3\xA0 distance (Connect, PrusaLink)"); // sa raison (17/12)
    e.m.status.opens = false;
    e.m.chrome.focus = PrintingModel::tag_pause;
    return e;
}

/// UI-53 : « Mise en pause » grisée garde le focus (la molette ne part pas sur l'onglet Accueil)
PrintExample example_print_pausing() {
    PrintExample e = example_print();
    set(e.m.state, "Mise en pause");
    e.m.pause = ui::tr(N_("Pausing"));
    e.m.pause_on = false;
    e.m.stop_on = false;
    e.m.chrome.focus = PrintingModel::tag_pause;
    return e;
}

PrintExample example_print_done() {
    PrintExample e = example_print();
    e.m.percent = 100;
    e.m.head = ui::tr(N_("Duration"));
    set_hero(e.m, "", "2", "h", "14");
    set(e.m.share, "100 %");
    set(e.m.height, "38 g");
    set(e.m.state, "Termin\xC3\xA9");
    set(e.m.last_line, "Retirez la pi\xC3\xA8" "ce");
    e.m.status = status_of(Kind::info, "Cube");
    e.m.speed_on = e.m.live_z_on = false;
    e.m.adjust_on = false;
    e.m.pause = ui::tr(N_("Print again"));
    e.m.pause_icon = &img::print_16x16;
    e.m.sleep = ui::tr(N_("Sleep"));
    e.m.stop = ui::tr(N_("Home"));
    e.m.stop_icon = &img::home_shape_16x16;
    e.m.stop_danger = false;
    e.m.chrome.focus = PrintingModel::tag_stop;
    return e;
}

/// La question de Prusa pendant un changement d'outil, sa feuille ouverte
PrintExample example_print_ask() {
    PrintExample e = example_print();
    e.m.status = status_of(Kind::ask, "Changement \xC2\xB7 Bonne couleur ?");
    e.sheet = true;
    e.s.tone = Tone::warning;
    set(e.s.title, "Changement");
    ui::translate("The nozzle has just pushed out filament.\nIs it only the new color?").copyToRAM(e.s.text);
    e.s.buttons = { ui::tr(N_("Yes, continue")), ui::tr(N_("Purge again")), ui::tr(N_("Load again")) };
    e.s.looks = { ui::Look::primary, ui::Look::raised, ui::Look::raised };
    e.s.count = 3;
    e.s.focus = 0;
    return e;
}

/// Une réponse vient d'être touchée : Prusa n'est pas encore passé à la suite
PrintExample example_print_answered() {
    PrintExample e = example_print_ask();
    e.s.enabled = {};
    return e;
}

/// 19/12 : la feuille de l'étape en cours, « Arrêter » sous la molette ; l'avancement connu ou non
PrintExample example_step(const char *step, int8_t percent, bool can_cancel) {
    PrintExample e = example_print();
    e.m.status = status_of(Kind::busy, "Pr\xC3\xA9" "chargement 3 \xC2\xB7 Avance dans le MMU", percent);
    e.sheet = true;
    e.s.busy = true;
    e.s.spin = 7;
    e.s.percent = percent;
    set(e.s.title, "Pr\xC3\xA9" "chargement 3");
    set(e.s.text, step);
    e.s.buttons = { ui::tr(N_("Stop")), ui::tr(N_("Hide")) };
    e.s.looks = { ui::Look::danger, ui::Look::raised };
    e.s.enabled = { can_cancel, true, true };
    e.s.count = 2;
    e.s.focus = can_cancel ? 0 : 1;
    return e;
}

/// « Patientez » de Prusa (origine, palpage) : la feuille d'une étape, le message d'état et un seul bouton
PrintExample example_wait() {
    PrintExample e = example_print();
    e.sheet = true;
    e.s.busy = true;
    e.s.spin = 7;
    ui::translate("Please wait").copyToRAM(e.s.title);
    set(e.s.text, "Palpage du plateau\n12/49");
    e.s.buttons[0] = ui::tr(N_("Continue in background"));
    e.s.looks[0] = ui::Look::raised;
    e.s.count = 1;
    return e;
}

/// Une action échouée, la feuille de l'échec ouverte
PrintExample example_print_failed() {
    PrintExample e = example_print();
    e.m.status = status_of(Kind::failed, "\xC3\x89" "chec : Chargement 3 \xC2\xB7 Avance dans le MMU");
    e.sheet = true;
    e.s.tone = Tone::danger;
    set(e.s.title, "\xC3\x89" "chec : Chargement 3");
    ui::translate("FINDA didn't trigger while loading the filament. Ensure the filament can move and FINDA works.").copyToRAM(e.s.text);
    std::strcat(e.s.text.data(), "\nPendant : Avance dans le MMU \xC2\xB7 prusa.io/04101\nR\xC3\xA9" "essayer \xC2\xB7 apr\xC3\xA8s l'impression");
    e.s.fit();
    e.s.buttons = { ui::tr(N_("Retry")), ui::tr(N_("Close")) };
    e.s.looks = { ui::Look::primary, ui::Look::outline };
    e.s.enabled = { false, true, true }; // pendant une impression, l'atelier attendrait sa fin
    e.s.count = 2;
    e.s.focus = 1;
    return e;
}

/// La page entière : sur l'imprimante l'en-tête, les onglets et l'image du modèle sont des fenêtres de l'écran
void print_page(ui::Canvas &c, const PrintExample &e) {
    ui::Canvas under = e.sheet ? c.within(ui::sheet_above(e.s.size)) : c;
    draw_printing(under, e.m);
    print_thumb(under, e.m.percent);
    ui::header(under, e.m.chrome);
    ui::tab_bar(under, e.m.chrome);
    if (e.sheet) {
        draw_status_sheet(c, e.s);
    }
}

// ---- Les questions « Oui » ou « Non » (confirm_od3d.hpp) ----

struct ConfirmExample {
    PrintExample under;
    ConfirmModel m;
};

ConfirmExample example_confirm(const char *question, Tone tone, uint8_t focus, ui::Text yes = ui::tr(N_("Yes")), ui::Text no = ui::tr(N_("No"))) {
    ConfirmExample e { .under = example_print() };
    ui::translate(question).copyToRAM(e.m.text);
    e.m.tone = tone;
    e.m.focus = focus;
    e.m.buttons = { yes, no };
    e.m.fit();
    return e;
}

/// Une boîte de Prusa dans la même feuille (od3d::message) : un, deux ou trois boutons
ConfirmExample example_message(const char *text, Tone tone, std::initializer_list<const char *> buttons) {
    ConfirmExample e = example_confirm(text, tone, ui::no_focus);
    e.m.message = true;
    e.m.count = uint8_t(buttons.size());
    std::ranges::transform(buttons, e.m.buttons.begin(), [](const char *b) { return ui::tr(b); });
    return e;
}

void confirm_page(ui::Canvas &c, const ConfirmExample &e) {
    ui::Canvas above = c.within(ui::sheet_above(e.m.size));
    print_page(above, e.under);
    draw_confirm(c, e.m);
}

// ---- L'en-tête et son bandeau, sur l'onglet Réglages ----

SettingsModel example_settings(ui::Status status, uint8_t focus) {
    SettingsModel m { .chrome = chrome_of(ui::tr(N_("Settings")), 3), .count = 12 };
    const ui::Text titles[] = { ui::tr(N_("Tuning")), ui::tr(N_("Printing")), ui::tr(N_("Filament")), ui::raw("MMU"), ui::tr(N_("Hardware")), ui::tr(N_("Chamber")),
        ui::tr(N_("Display")), ui::tr(N_("Sound")), ui::tr(N_("Network")), ui::tr(N_("Language")), ui::tr(N_("System")), ui::tr(N_("Info")) };
    for (uint8_t i = 0; i < m.count; ++i) {
        m.blocks[i] = { &img::settings_16x16, &style::tile, titles[i], ui::raw("") };
    }
    m.chrome.status = status;
    m.chrome.focus = focus;
    return m;
}

void settings_page(ui::Canvas &c, const SettingsModel &m) {
    draw_settings(c, m);
    ui::header(c, m.chrome);
    ui::tab_bar(c, m.chrome);
}

// ---- L'écran d'une erreur qui demande un geste ----

LoadErrorModel example_error() {
    LoadErrorModel m;
    m.tone = Tone::danger;
    m.title = ui::tr("FINDA DIDNT TRIGGER");
    ui::translate("FINDA didn't trigger while loading the filament. Ensure the filament can move and FINDA works.").copyToRAM(m.text);
    set(m.during, "Pendant : Chargement 3 \xC2\xB7 Avance dans le MMU");
    set(m.link, "prusa.io/04101");
    m.buttons = { ui::tr(N_("Retry")), ui::tr(N_("Stop the print")) }; // ceux de l'erreur, puis le nôtre
    m.looks = { ui::Look::primary, ui::Look::danger };
    m.count = 2;
    m.focus = 0;
    return m;
}

/// Le sélecteur peut s'écarter (28/12)
LoadErrorModel example_error_selector() {
    LoadErrorModel m = example_error();
    ui::copy_tr(m.selector, N_("Selector: slot %d"), 3);
    return m;
}

/// « Réessayer » vient d'être touché : le MMU n'a pas encore répondu
LoadErrorModel example_error_answered() {
    LoadErrorModel m = example_error();
    ui::translate("Starting...").copyToRAM(m.during);
    m.answered = true;
    return m;
}

void error_page(ui::Canvas &c, const LoadErrorModel &m) {
    draw_load_error(c, m);
    ui::Chrome ch = chrome_of(ui::tr(N_("Filament")), ui::no_tab);
    ch.has_back = false;
    ui::header(c, ch);
}

} // namespace

TEST_CASE("od3d banc: printing family (T105)") {
    const std::vector<Rect16> thumb { printing_well() }; // PrintThumb, prête : un trou du flux (vérification 8)
    banc::page("impression", print_page, example_print(), thumb);
    banc::page("impression-preregle", print_page, example_print_preset(), thumb);
    banc::page("impression-rapide", print_page, example_print_fast(), thumb);
    banc::page("impression-sans-duree", print_page, example_print_no_time(), thumb);
    banc::page("impression-occupe", print_page, example_print_busy(), thumb);
    banc::page("impression-pause", print_page, example_print_paused(), thumb);
    banc::page("impression-mise-en-pause", print_page, example_print_pausing(), thumb);
    banc::page("impression-fin", print_page, example_print_done(), thumb);
    banc::page("impression-question", print_page, example_print_ask(), thumb);
    banc::page("impression-question-repondue", print_page, example_print_answered(), thumb);
    banc::page("feuille-etape", print_page, example_step("Avance dans le MMU", -1, true), thumb);
    banc::page("feuille-etape-avancement", print_page, example_step("Mise en chauffe", 45, true), thumb);
    banc::page("feuille-etape-annulation", print_page, example_step("Arr\xC3\xAAt...", -1, false), thumb);
    banc::page("patientez", print_page, example_wait(), thumb);
    banc::page("impression-echec", print_page, example_print_failed(), thumb);
    banc::page("message-ok", confirm_page, example_message("Let the nozzle cool below 50\xC2\xB0" "C, then start again.", Tone::warning, { "OK" }), thumb);
    banc::page("message-deux", confirm_page, example_message("Is the bed empty?\nAny print left on it would hit the head.", Tone::warning, { "Retry", "Cancel" }), thumb);
    banc::page("message-trois", confirm_page, example_message("Is the bed empty?\nAny print left on it would hit the head.", Tone::danger, { "Continue", "Retry", "Cancel" }), thumb);
    banc::page("question-arreter", confirm_page, example_confirm("Stop the print?\nIt cannot be resumed.", Tone::danger, 1, ui::tr(N_("Stop the print")), ui::tr(N_("Keep printing"))), thumb);
    banc::page("question-reimprimer", confirm_page, example_confirm("Print again?\nRemove the finished print first.", Tone::warning, 1, ui::tr(N_("Print now")), ui::tr(N_("Not now"))), thumb);
    banc::page("question-lancer", confirm_page, example_confirm("Start the measurement?\nThe sheet must be clean and the front of the bed free. The bed heats up, its front is measured, then lines are printed while the nozzle cools down step by step (8 to 12 min).", Tone::neutral, 0, ui::tr(N_("Start")), ui::tr(N_("Not now"))), thumb);
    banc::page("question-expliquee", confirm_page, example_confirm("Stop the slow cool-down?\nThe bed heater turns off.", Tone::danger, 1, ui::tr(N_("Stop it")), ui::tr(N_("Continue"))), thumb);
    banc::page("question-risque", confirm_page, example_confirm("Install the update?\nThe printer restarts as soon as it is cold.", Tone::warning, 1, ui::tr(N_("Install")), ui::tr(N_("Not now"))), thumb);
    banc::page("en-tete-repos", settings_page, example_settings({}, ui::tag_temps));
    banc::page("en-tete-occupe", settings_page, example_settings(status_of(Kind::busy, "Chargement 2 \xC2\xB7 Purge", 45), ui::tag_status));
    banc::page("en-tete-question", settings_page, example_settings(status_of(Kind::ask, "Chargement 2 \xC2\xB7 Poussez le filament"), 0));
    banc::page("en-tete-echec", settings_page, example_settings(status_of(Kind::failed, "\xC3\x89" "chec : Chargement 2 \xC2\xB7 Insertion"), ui::tag_status));
    banc::page("ecran-erreur", error_page, example_error());
    banc::page("ecran-erreur-repondu", error_page, example_error_answered());
    banc::page("ecran-erreur-selecteur", error_page, example_error_selector());
}

/// Les 3 LED de la barre, à un instant de chaque scène (feature/od3d/led_bar_math_od3d.hpp). Sur la machine, la lumière
/// est plus vive et se diffuse d'une LED à l'autre
TEST_CASE("od3d banc: LED bar scenes") {
    using namespace led_bar;
    struct Cell {
        const char *name;
        Scene scene;
        Color spool;
        uint32_t ms = 0;
    };
    const Color orange = spool::tint::orange, blue = spool::tint::blue;
    static const Cell cells[] = {
        { "d\xC3\xA9" "chargement : pointe", { Show::filament, 220, true }, blue, 400 },
        { "vers le FINDA", { Show::filament, one_led, true }, blue, 400 },
        { "vers la poulie", { Show::filament, 0, true }, blue, 400 },
        { "chargement : vers le FINDA", { Show::filament, 0, true }, orange, 400 },
        { "vers les roues", { Show::filament, one_led, true }, orange, 400 },
        { "vers le capteur", { Show::filament, 2 * one_led, true }, orange, 400 },
        { "vers la buse, 50 %", { Show::filament, 2 * one_led + 42, true }, orange, 0 },
        { "purge", { Show::purging, 255 }, orange, 300 },
        { "chauffe 10 %", { Show::heating, 25 }, orange },
        { "chauffe 50 %", { Show::heating, 127 }, orange },
        { "chauffe 95 %", { Show::heating, 242 }, orange },
        { "impression 47 %", { Show::printing, 120 }, orange },
        { "bobine noire, charg\xC3\xA9" "e", { Show::filament, 255 }, spool::tint::black },
        { "bobine verte, charg\xC3\xA9" "e", { Show::filament, 255 }, spool::tint::green },
    };
    banc::Planche p("barre-led");
    for (const Cell &cell : cells) {
        p.cell(cell.name, 200, 24, [&cell](ui::Canvas &c, Rect16 r) {
            const Bar bar = paint(cell.scene, led_colour(cell.spool.raw), cell.ms);
            for (uint8_t i = 0; i < led_count; ++i) {
                c.round(layout::column(r, led_count, i), style::radius_small, Color::from_raw(bar[i])); // style: couleur d'une LED
            }
        });
    }
}
