/// @file
/// OneDrop3D : planches des composants (ui_od3d.hpp) dans le banc d'images : chaque composant, chaque aspect, au repos,
/// ciblé et inactif, sur les deux fonds et dans les trois thèmes ; puis les trois choix de la maquette (§6.2) : ceux de
/// l'utilisateur, puis les variantes écartées.
#include "banc.hpp"

#include <gui/od3d/page_status_od3d.hpp>
#include <gui/od3d/spool_draw.hpp>
#include <gui/od3d/ui_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdio>
#include <string>

using namespace od3d;

namespace {

constexpr ui::State states[] = { {}, { .focused = true }, { .disabled = true } };
const char *const state_names[] = { "repos", "ciblé", "inactif" };
constexpr int col_w = 144; ///< 3 cases par rangée de la planche

} // namespace

TEST_CASE("od3d banc: buttons") {
    banc::Planche p("composants-boutons");
    struct Row {
        ui::Look look;
        const char *name;
        ui::Text label;
        const img::Resource *icon;
    };
    static const Row rows[] = {
        { ui::Look::card, "carte", ui::tr(N_("Files")), &img::folder_full_16x16 },
        { ui::Look::raised, "relief", ui::tr(N_("Apply")), &img::ok_16x16 },
        { ui::Look::primary, "principal", ui::tr(N_("Print now")), &img::print_16x16 },
        { ui::Look::outline, "contour", ui::tr(N_("Cancel")), &img::cancel_16x16 },
        { ui::Look::selected, "choisi", ui::raw("CryoGrip"), nullptr },
        { ui::Look::warning, "attention", ui::raw("À faire"), &img::warning_16x16 },
        { ui::Look::danger, "danger", ui::tr(N_("Stop print")), nullptr },
        { ui::Look::well, "puits", ui::raw("Aperçu"), nullptr },
    };
    for (const Row &row : rows) {
        for (int j = 0; j < 3; ++j) {
            if (row.look == ui::Look::well && j) {
                break; // un puits n'est jamais actif
            }
            p.cell(j ? state_names[j] : row.name, col_w, style::h_button, [row, j](ui::Canvas &c, Rect16 r) {
                ui::button(c, r, { .label = row.label, .icon = row.icon, .look = row.look }, states[j]);
            });
        }
    }
    // Les 5 hauteurs permises
    p.cell("h_chip 24", 72, style::h_chip, [](ui::Canvas &c, Rect16 r) { ui::button(c, r, { .label = ui::raw("Pas 10") }, {}); });
    p.cell("h_button_s 34", 104, style::h_button_s, [](ui::Canvas &c, Rect16 r) { ui::button(c, r, { .label = ui::raw("Tout") }, {}); });
    p.cell("h_button 40", 104, style::h_button, [](ui::Canvas &c, Rect16 r) { ui::button(c, r, { .label = ui::raw("Ouvrir") }, {}); });
    p.cell("h_button_l 48", 136, style::h_button_l, [](ui::Canvas &c, Rect16 r) { ui::button(c, r, { .label = ui::raw("Préchauffer"), .look = ui::Look::primary }, {}); });
    p.cell("h_key 52, disque", 112, style::h_key, [](ui::Canvas &c, Rect16 r) {
        ui::button(c, layout::left(r, style::h_key), { .label = ui::raw("-"), .disc = true, .font = style::font_value }, {});
        ui::button(c, layout::right(r, style::h_key), { .label = ui::raw("+"), .disc = true, .font = style::font_value }, { .focused = true });
    });
    // Texte trop long : icône à gauche et 2 lignes, puis « ... » ; puce : une ligne ; pastille ; bobine
    p.cell("trop long, 2 lignes", 150, style::h_button, [](ui::Canvas &c, Rect16 r) {
        ui::button(c, r, { .label = ui::raw("Préchauffer la buse et le plateau"), .icon = &img::temperature_16x16 }, {});
    });
    p.cell("trop long, « ... »", 150, style::h_button, [](ui::Canvas &c, Rect16 r) {
        ui::button(c, r, { .label = ui::raw("Préchauffer la buse, le plateau et la chambre avant"), .icon = &img::temperature_16x16 }, {});
    });
    p.cell("puce trop longue", 120, style::h_chip, [](ui::Canvas &c, Rect16 r) { ui::button(c, r, { .label = ui::raw("Vitesse de la poulie") }, {}); });
    static const spool::Look red { Color::from_raw(0xD7263D), 60 };
    p.cell("pastille, bobine", 300, style::h_chip, [](ui::Canvas &c, Rect16 r) {
        ui::button(c, layout::column(r, 2, 0), { .label = ui::raw("Retirer"), .dot = style::Tone::ok }, {});
        ui::button(c, layout::column(r, 2, 1), { .label = ui::raw("PLA rouge"), .spool = &red }, {});
    });
}

TEST_CASE("od3d banc: tiles and values") {
    banc::Planche p("composants-tuiles");
    static const img::Resource *const icons[] = { &img::folder_full_16x16, &img::temperature_16x16, &img::enclosure_16x16 };
    static const Color *const tints[] = { &style::tile, &style::tile_heat, &style::tile_heat };
    static const ui::Text titles[] = { ui::tr(N_("Files")), ui::tr(N_("Temperatures")), ui::tr(N_("Chamber")) };
    static const ui::Text subs[] = { ui::raw("USB"), ui::raw("24° 21° 22°"), ui::tr(N_("Air, lights")) };
    for (int j = 0; j < 3; ++j) {
        p.cell(std::string("tuile, ") + state_names[j], col_w, style::h_tile, [j](ui::Canvas &c, Rect16 r) {
            ui::tile(c, r, { .icon = icons[j], .tile = *tints[j], .title = titles[j], .subtitle = subs[j] }, states[j]);
        });
    }
    static const ui::Text labels[] = { ui::tr(N_("Speed")), ui::tr(N_("Bed")), ui::tr(N_("Live Z")) };
    static const char *const values[] = { "100 %", "60 °C", "0.000" };
    for (int j = 0; j < 3; ++j) {
        p.cell(std::string("valeur, ") + state_names[j], col_w, style::h_tile, [j](ui::Canvas &c, Rect16 r) {
            ui::value(c, r, { .label = labels[j], .value = ui::raw(values[j]), .accessory = j == 1 ? ui::Accessory::chevron : ui::Accessory::none }, states[j]);
        });
    }
    p.cell("valeur grande", col_w, 66, [](ui::Canvas &c, Rect16 r) {
        ui::value(c, r, { .label = ui::raw("zeta X"), .value = ui::raw("0.082"), .sub = ui::raw("Q 6.1 · 48 Hz"), .big = true }, {});
    });
    p.cell("valeur réussie", col_w, 66, [](ui::Canvas &c, Rect16 r) {
        ui::value(c, r, { .label = ui::raw("Mesure"), .value = ui::raw("Réussie"), .sub = ui::raw("hier, 18:02"), .tone = style::Tone::ok }, {});
    });
    p.cell("valeur attention", col_w, 66, [](ui::Canvas &c, Rect16 r) {
        ui::value(c, r, { .label = ui::raw("Bobine 5"), .value = ui::raw("~119 g"), .sub = ui::raw("bientôt vide"), .tone = style::Tone::warning }, {});
    });
    p.cell("valeur 40 px, repère", col_w, style::h_button, [](ui::Canvas &c, Rect16 r) {
        ui::value(c, r, { .label = ui::tr(N_("X-axis")), .value = ui::raw("48 Hz"), .mark = style::accent }, {});
    });
    p.cell("tuile empilée", 74, style::h_tile_l, [](ui::Canvas &c, Rect16 r) {
        ui::tile(c, r, { .icon = &img::settings_16x16, .title = ui::raw("MMU >"), .stacked = true }, {});
    });
    p.cell("tuile 40 px, trop longue", col_w, style::h_button, [](ui::Canvas &c, Rect16 r) {
        ui::tile(c, r, { .icon = &img::info_16x16, .title = ui::raw("Informations du MMU"), .accessory = ui::Accessory::chevron }, {});
    });
}

TEST_CASE("od3d banc: rows, section, notes") {
    banc::Planche p("composants-lignes");
    p.cell("section, puis lignes : 1re, milieu, ciblée, en réglage, inactive, dernière", 464, style::h_row + 6 * style::h_row, [](ui::Canvas &c, Rect16 r) {
        ui::section(c, layout::top(r, style::h_row), ui::raw("Lignes de réglage"));
        struct R {
            ui::RowSpec spec;
            ui::State state;
        };
        const R rows[] = {
            { { .icon = &img::heatbed_16x16, .tile = style::tile_heat, .label = ui::raw("Plateau\nPrusa, Bambu 257 mm, CryoGrip"), .accessory = ui::Accessory::chevron }, {} },
            { { .icon = &img::fan_16x16, .tile = style::tile_heat, .label = ui::raw("Ventilateur en avance\nAllumé avant la couche"), .accessory = ui::Accessory::toggle_on }, {} },
            { { .icon = &img::nozzle_16x16, .tile = style::tile_heat, .label = ui::raw("Stabilisation de la buse"), .accessory = ui::Accessory::toggle_off }, { .focused = true } },
            { { .icon = &img::speed_16x16, .tile = style::tile_motion, .label = ui::raw("Vitesse du ventilateur"), .value = ui::raw("70 %"), .edited = true }, {} },
            { { .icon = &img::lan_16x16, .tile = style::tile_network, .label = ui::raw("Réseau\nPas pendant une impression"), .value = ui::raw("Ethernet") }, { .disabled = true } },
            { { .icon = &img::spool_16x16, .tile = style::tile_filament, .label = ui::raw("Filaments\n14 préréglages"), .accessory = ui::Accessory::check }, {} },
        };
        for (int i = 0; i < 6; ++i) {
            const ui::Edge edge = i == 0 ? ui::Edge::first : i == 5 ? ui::Edge::last
                                                                   : ui::Edge::middle;
            ui::row(c, layout::top(layout::below(r, style::h_row * (i + 1), 0), style::h_row), rows[i].spec, rows[i].state, edge);
        }
    });
    p.cell("libellé trop long : coupé aux mots sur deux lignes (valeurs de Prusa : 198 px réservés)", 464, 5 * style::h_row, [](ui::Canvas &c, Rect16 r) {
        const char *labels[] = { "Température de la buse", "Température de la Barrière Thermique", "Valeur du Capteur de Force", "Ventilateur de la Barrière Thermique", "Anticonstitutionnellement long" };
        for (int i = 0; i < 5; ++i) {
            const ui::Edge edge = i == 0 ? ui::Edge::first : i == 4 ? ui::Edge::last
                                                                   : ui::Edge::middle;
            ui::row(c, layout::top(layout::below(r, style::h_row * i, 0), style::h_row), { .icon = &img::settings_16x16, .tile = style::tile, .label = ui::raw(labels[i]), .value_w = 198 }, {}, edge);
        }
    });
    p.cell("ligne seule coupée en bas (clip)", 464, style::h_row / 2, [](ui::Canvas &c, Rect16 r) {
        ui::Canvas cut = c.within(r);
        ui::row(cut, Rect16(r.Left(), r.Top(), r.Width(), style::h_row), { .icon = &img::heatbed_16x16, .tile = style::tile_heat, .label = ui::raw("Refaire le maillage\nPalpage complet") }, {}, ui::Edge::single);
    });
    p.cell("notes", 464, 2 * style::h_row, [](ui::Canvas &c, Rect16 r) {
        ui::note(c, layout::top(r, 2 * style::line_h(style::font_body)), ui::raw("Une note : une phrase en texte doux,\nsur une ou deux lignes."));
        ui::note(c, layout::bottom(r, style::line_h(style::font_body)), ui::raw("Silencieux : les alertes ne sonnent pas."), style::Tone::warning, 1);
    });
    p.cell("note d'avancement", 464, 2 * style::line_h(style::font_body), [](ui::Canvas &c, Rect16 r) {
        ui::progress_note(c, r, ui::raw("Mesure de l'axe X... 45 %"), 45, 0);
    });
}

TEST_CASE("od3d banc: panels, steps, bars, small signs") {
    banc::Planche p("composants-reperes");
    p.cell("panneau", 224, 88, [](ui::Canvas &c, Rect16 r) {
        const Rect16 in = ui::panel(c, r, { .title = ui::raw("Panneau"), .note = ui::raw("à jour"), .note_tone = style::Tone::ok });
        ui::label(c, layout::top(in, style::line_h(style::font_value)), ui::raw("0.041"), style::font_value, style::text_strong);
        ui::label(c, layout::bottom(in, style::line_h(style::font_body)), ui::raw("avance de pression"), style::font_body, style::text_soft);
    });
    p.cell("puits, seuil plein", 224, 88, [](ui::Canvas &c, Rect16 r) {
        const Rect16 in = ui::panel(c, r, { .title = ui::raw("Puits"), .look = ui::Look::well });
        static const ui::Legend items[] = { { style::curve_green, ui::raw("débit") } };
        ui::legend(c, ui::panel_head(r), items);
        // Un seuil : un trait plein de 1 px, de la couleur de sa légende, jamais de pointillés
        const int16_t y = in.Top() + in.Height() / 3;
        c.fill(Rect16(in.Left(), y, in.Width(), style::line_w), style::text_muted);
        ui::label(c, Rect16(in.Left(), y + 2, in.Width(), style::line_h(style::font_body)), ui::raw("seuil 90 %"), style::font_body, style::text_muted, Align_t::RightTop());
        c.pixels(in, [](const void *p, int x, int py, Color under) {
            const Rect16 &k = *static_cast<const Rect16 *>(p);
            const auto curve = [&](int xx) { return k.Top() + k.Height() - 1 - int((k.Height() - 2) * (0.15 + 0.75 * (1 - std::exp(-4.0 * (xx - k.Left()) / k.Width())))); };
            const int a = curve(x), b = x > k.Left() ? curve(x - 1) : a;
            return py >= std::min(a, b) && py <= std::max(a, b) + 1 ? style::curve_green : under;
        }, &in);
    });
    static const ui::StepSpec list[] = {
        { ui::raw("Chauffe"), ui::StepSpec::Mark::done },
        { ui::raw("Insertion"), ui::StepSpec::Mark::current },
        { ui::raw("Purge"), ui::StepSpec::Mark::todo },
        { ui::raw("Coupe"), ui::StepSpec::Mark::failed },
        { ui::raw("Vérification"), ui::StepSpec::Mark::skipped },
    };
    p.cell("étapes", 224, 5 * 19, [](ui::Canvas &c, Rect16 r) { ui::steps(c, r, list); });
    p.cell("barres", 224, 5 * 2 * style::h_bar, [](ui::Canvas &c, Rect16 r) {
        const style::Tone tones[] = { style::Tone::accent, style::Tone::ok, style::Tone::warning, style::Tone::danger, style::Tone::accent };
        const uint8_t pct[] = { 45, 100, 70, 30, 0 };
        for (int i = 0; i < 5; ++i) {
            ui::bar(c, Rect16(r.Left(), r.Top() + 2 * style::h_bar * i, r.Width(), style::h_bar), pct[i], tones[i]);
        }
    });
    p.cell("bandeau d'étapes", 464, style::h_chip, [](ui::Canvas &c, Rect16 r) { ui::step_band(c, r, std::span(list, 3)); });
    p.cell("anneaux", 64, style::icon, [](ui::Canvas &c, Rect16 r) {
        ui::spinner(c, layout::left(r, style::icon), 5);
        ui::spinner(c, layout::right(r, style::icon), 0, 45);
    });
    p.cell("pastilles", 5 * 16, style::dot, [](ui::Canvas &c, Rect16 r) {
        for (int i = 0; i < 5; ++i) {
            ui::dot(c, point_i16_t { int16_t(r.Left() + 16 * i), r.Top() }, style::Tone(i));
        }
    });
    p.cell("défilement", 40, 48, [](ui::Canvas &c, Rect16 r) { ui::scrollbar(c, layout::left(r, 4), 4, 10, 3); });
    p.cell("accessoires", 4 * 44 + 16, 18, [](ui::Canvas &c, Rect16 r) {
        const ui::Accessory a[] = { ui::Accessory::toggle_on, ui::Accessory::toggle_off, ui::Accessory::toggle_mid, ui::Accessory::chevron, ui::Accessory::check };
        for (int i = 0; i < 5; ++i) {
            ui::accessory(c, point_i16_t { int16_t(r.Left() + 44 * i), int16_t(r.Top() + r.Height() / 2) }, a[i], {});
        }
    });
    p.cell("icônes teintées", 5 * 24, 16, [](ui::Canvas &c, Rect16 r) {
        for (int i = 0; i < 5; ++i) {
            ui::tone_icon(c, point_i16_t { int16_t(r.Left() + 24 * i), r.Top() }, style::Tone(i));
        }
    });
}

TEST_CASE("od3d banc: status band") {
    banc::Planche p("composants-bandeau");
    using K = ui::Status::Kind;
    const auto status = [](K kind, const char *text, int8_t percent = -1) {
        return ui::Status { .kind = kind, .percent = percent, .spin = 3, .text = text };
    };
    struct B {
        const char *name;
        ui::Status s;
        ui::State st;
    };
    static const B bands[] = {
        { "information", status(K::info, "Prochain changement dans 12 min"), {} },
        { "en cours", status(K::busy, "Chargement 2 \xC2\xB7 Purge", 45), {} },
        { "en cours, ciblé", status(K::busy, "Chargement 2 \xC2\xB7 Purge", 45), { .focused = true } },
        { "en cours, sans avancement", status(K::busy, "Changement d'outil \xC2\xB7 Chargement"), {} },
        { "question", status(K::ask, "Chargement 2 \xC2\xB7 Couleur correcte ?"), {} },
        { "échec, ciblé", status(K::failed, "Échec : Chargement 3 \xC2\xB7 Insertion"), { .focused = true } },
        { "texte trop long", status(K::busy, "Déchargement de la bobine 4 \xC2\xB7 Retrait vers le MMU", 60), {} },
        { "purge arrêtée (UI-02)", status(K::busy, "Chargement 2 \xC2\xB7 Fin de la purge..."), {} },
        { "appui refusé (UI-01)", status(K::busy, "Chargement 2 \xC2\xB7 Impossible d'annuler"), {} },
        { "coupé aux espaces (UI-03)", status(K::busy, "Changement du filament \xC2\xB7 Le filament a-t-il \xC3\xA9t\xC3\xA9 bien d\xC3\xA9" "charg\xC3\xA9 ?", -1), {} },
        { "échec coupé aux espaces (UI-03)", status(K::failed, "\xC3\x89" "chec : D\xC3\xA9" "chargement du filament \xC2\xB7 D\xC3\xA9" "chargement vers la FINDA"), {} },
    };
    for (const B &b : bands) {
        p.cell(b.name, 464, style::h_chrome, [&b](ui::Canvas &c, Rect16 r) { ui::status_band(c, r, b.s, b.st); });
    }
    p.cell("en-tête : bandeau sans retour (x 8 à 471)", 464, style::h_chrome, [](ui::Canvas &c, Rect16 r) {
        ui::status_band(c, r, bands[3].s, {});
    });
}

// ---- Les trois choix de la maquette (§6.2) : ceux de l'utilisateur (A, B, A), puis les variantes écartées ----

namespace {
void choices_sheet(const char *name) {
    banc::Planche p(name);
    p.cell("sélection (CryoGrip), ciblée (Prusa texturée)", 228, 4 * style::h_row, [](ui::Canvas &c, Rect16 r) {
        static const char *const plates[] = { "Prusa lisse", "Prusa texturée", "Bambu 257 mm", "CryoGrip" };
        for (int i = 0; i < 4; ++i) {
            const ui::Edge edge = i == 0 ? ui::Edge::first : i == 3 ? ui::Edge::last
                                                                   : ui::Edge::middle;
            ui::row(c, layout::row(r, 4, uint8_t(i), 0), { .icon = &img::heatbed_16x16, .tile = style::tile_heat, .label = ui::raw(plates[i]), .selected = i == 3 }, { .focused = i == 1 }, edge);
        }
    });
    p.cell("bouton choisi", 228, style::h_button, [](ui::Canvas &c, Rect16 r) {
        ui::button(c, layout::column(r, 2, 0), { .label = ui::raw("CryoGrip"), .look = ui::Look::selected }, {});
        ui::button(c, layout::column(r, 2, 1), { .label = ui::raw("Lisse"), .look = ui::Look::card }, {});
    });
    p.cell("titre de section", 464, style::h_row, [](ui::Canvas &c, Rect16 r) { ui::section(c, r, ui::tr(N_("At start"))); });
    p.cell("cartes", 464, style::h_tile, [](ui::Canvas &c, Rect16 r) {
        ui::tile(c, layout::column(r, 3, 0), { .icon = &img::wizard_16x16, .tile = style::tile_motion, .title = ui::tr(N_("Tuning")), .subtitle = ui::raw("2 à faire"), .subtitle_tone = style::Tone::warning }, {});
        ui::tile(c, layout::column(r, 3, 1), { .icon = &img::print_16x16, .tile = style::tile_heat, .title = ui::tr(N_("Printing")), .subtitle = ui::tr(N_("Functions")) }, {});
        ui::value(c, layout::column(r, 3, 2), { .label = ui::tr(N_("Speed")), .value = ui::raw("100 %") }, {});
    });
}
} // namespace

TEST_CASE("od3d banc: the three choices, chosen and not chosen") {
    choices_sheet("choix-retenus");
    style::choices = { .selection_notch = true, .section_rule = true, .card_edge = true }; // B, A, B
    choices_sheet("choix-ecartes");
    style::choices = {};
}

// Les composants livrés par socle-2 (T108a) : paragraphe, note coupée aux espaces, bouton étroit, valeur à accessoire sur
// sa ligne, valeurs à icônes, étape sautée, note d'avancement sur 3 lignes
TEST_CASE("od3d banc: socle-2 components") {
    banc::Planche p("socle2");
    p.cell("paragraphe, 3 lignes puis ...", 220, 3 * style::line_h(style::font_body), [](ui::Canvas &c, Rect16 r) {
        ui::paragraph(c, r, ui::raw("Chargez la bobine dans l'emplacement 2, puis appuyez sur Continuer pour lancer la purge et la mesure."), style::font_body, style::text, 3);
    });
    p.cell("note sur 2 lignes", 300, 2 * style::line_h(style::font_body), [](ui::Canvas &c, Rect16 r) {
        ui::note(c, r, ui::raw("La buse doit refroidir sous 50 degres avant le nettoyage : patientez."), style::Tone::warning, 2);
    });
    p.cell("boutons de 86 px", 3 * 86 + 2 * style::gap, style::h_button, [](ui::Canvas &c, Rect16 r) {
        const char *labels[] = { "Reprendre", "Imprimer \xC3\xA0 nouveau", "In pausa" };
        for (uint8_t i = 0; i < 3; ++i) {
            ui::button(c, layout::column(r, 3, i), { .label = ui::raw(labels[i]), .look = ui::Look::card }, ui::State { .focused = i == 1 });
        }
    });
    p.cell("valeur, interrupteur sur la valeur", 220, style::h_tile, [](ui::Canvas &c, Rect16 r) {
        ui::value(c, r, { .label = ui::raw("Absorption de chaleur du plateau"), .value = ui::raw("Oui"), .accessory = ui::Accessory::toggle_on, .accessory_on_value = true }, {});
    });
    p.cell("valeurs a icones", 220, style::line_h(style::font_body), [](ui::Canvas &c, Rect16 r) {
        const ui::IconValue items[] = { { &img::nozzle_16x16, ui::raw("215\xC2\xB0") }, { &img::heatbed_16x16, ui::raw("60\xC2\xB0") }, { &img::enclosure_16x16, ui::raw("--\xC2\xB0") } };
        ui::icon_values(c, r, items, style::text_soft, Align_t::CenterTop());
    });
    p.cell("etape sautee eteinte", 300, style::h_chip, [](ui::Canvas &c, Rect16 r) {
        const ui::StepSpec steps[] = { { ui::raw("Retirer"), ui::StepSpec::Mark::done }, { ui::raw("Peser"), ui::StepSpec::Mark::skipped }, { ui::raw("Couleur"), ui::StepSpec::Mark::current } };
        ui::step_band(c, r, steps);
    });
    p.cell("note d'avancement, 3 lignes", 300, 3 * style::line_h(style::font_body), [](ui::Canvas &c, Rect16 r) {
        ui::progress_note(c, r, ui::raw("Cycle 4 sur 6 a 110 mm/s : arret apres ce cycle si une erreur revient."), 45, 0, 3);
    });
}

TEST_CASE("od3d banc: a question fits its sheet") {
    const auto fit = [](const char *text) {
        ConfirmModel m;
        snprintf(m.text.data(), m.text.size(), "%s", text);
        m.fit();
        return m;
    };
    const std::string word(30, 'a'); // une ligne par mot
    const auto lines = [&word](int n) {
        std::string s = word;
        for (int i = 1; i < n; ++i) {
            s += " " + word;
        }
        return s;
    };
    CHECK(fit("Stop?").body == 5); // un titre seul : rien après
    CHECK(fit("Stop?\nIt is lost.").body == 6);
    CHECK(fit(lines(2).c_str()).body == 0); // trop long pour un titre : un paragraphe
    CHECK(fit("Stop?").size < fit("Stop?\nIt is lost.").size);
    CHECK(fit(lines(3).c_str()).size < ui::SheetSize::small);
    CHECK(fit(lines(5).c_str()).size == ui::SheetSize::small);
    for (const std::string &s : { lines(1), lines(2), lines(3), lines(5), "Stop?\n" + lines(1), "Stop?\n" + lines(2), "Stop?\n" + lines(4) }) {
        const ConfirmModel m = fit(s.c_str());
        const int body = ui::line_count(m.text.data() + m.body, confirm_text().Width()) * style::line_h(style::font_body);
        CHECK(confirm_text(m.size).Height() >= body + (m.body ? style::line_h(style::font_title) + (body ? style::gap_s : 0) : 0));
        CHECK((m.size == ui::SheetSize::small || ui::sheet_rect(m.size).Top() >= 184)); // jamais le bandeau d'état coupé en deux
    }
}
