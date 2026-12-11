/// OneDrop3D (interface G) : bobines selon le nombre d'outils et défilement de la grille des fichiers (layout_od3d.hpp)
#include <gui/od3d/layout_od3d.hpp>
#include <gui/od3d/spool_draw.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>

using namespace od3d;

TEST_CASE("od3d layout: tool count gives the spool grid") {
    const auto check = [](uint8_t tools, uint8_t cols, uint8_t rows) {
        const layout::Grid g = layout::spool_grid(tools);
        INFO("tools " << int(tools));
        CHECK(g.cols == cols);
        CHECK(g.rows == rows);
    };
    check(0, 1, 1); // sans outil activé : la case de la bobine reste
    check(1, 1, 1); // sans MMU
    check(3, 3, 1); // INDX 3 têtes
    check(5, 5, 1); // MMU3
    check(6, 3, 2);
    check(8, 4, 2); // INDX 8 têtes : 2 rangées de 4
}

TEST_CASE("od3d layout: spool cells fill the area without overlap") {
    // La bande de l'accueil (x 8 à 397) et l'étagère de l'Atelier (x 8 à 471)
    for (const Rect16 area : { Rect16(8, 46, 390, 56), Rect16(8, 46, 464, 133) }) {
        for (uint8_t tools = 1; tools <= 8; ++tools) {
            const layout::Grid g = layout::spool_grid(tools);
            for (uint8_t i = 0; i < tools; ++i) {
                const Rect16 c = layout::spool_cell(area, tools, 5, i);
                INFO("tools " << int(tools) << " cell " << int(i));
                CHECK(c.Left() >= area.Left());
                CHECK(c.Right() <= area.Right());
                CHECK(c.Top() >= area.Top());
                CHECK(c.Bottom() <= area.Bottom());
                if (i % g.cols != 0) {
                    CHECK(c.Left() == layout::spool_cell(area, tools, 5, i - 1).Right() + 1 + 5); // écart régulier
                }
                if (i >= g.cols) {
                    CHECK(c.Top() == layout::spool_cell(area, tools, 5, i - g.cols).Bottom() + 1 + 5);
                }
            }
            // La dernière colonne et la dernière rangée touchent le bord : toute la place est prise
            const Rect16 last = layout::spool_cell(area, tools, 5, g.cols * g.rows - 1);
            CHECK(last.Right() == area.Right());
            CHECK(last.Bottom() == area.Bottom());
        }
    }
    // Les 5 bobines du MMU gardent la géométrie de la maquette (SPEC_G.md §3.1, §3.2)
    CHECK(layout::spool_cell(Rect16(8, 46, 390, 56), 5, 5, 4) == Rect16(324, 46, 74, 56));
    CHECK(layout::spool_cell(Rect16(8, 46, 464, 133), 5, 6, 4) == Rect16(384, 46, 88, 133));
}

TEST_CASE("od3d grid: the knob moves one file, the grid one row") {
    constexpr int cols = 2, rows = 2;
    using grid::View;
    // 7 fichiers : rangées 0-1, 2-3, 4-5, 6
    CHECK(grid::step(7, cols, rows, View { 0, 0 }, 1) == View { 0, 1 });
    CHECK(grid::step(7, cols, rows, View { 0, 3 }, 1) == View { 2, 4 }); // sort en bas : une rangée de plus
    CHECK(grid::step(7, cols, rows, View { 2, 5 }, 1) == View { 4, 6 });
    CHECK_FALSE(grid::step(7, cols, rows, View { 4, 6 }, 1).has_value()); // fin : vers les onglets
    CHECK(grid::step(7, cols, rows, View { 4, 4 }, -1) == View { 2, 3 }); // sort en haut : une rangée de moins
    CHECK(grid::step(7, cols, rows, View { 2, 2 }, -1) == View { 0, 1 });
    CHECK_FALSE(grid::step(7, cols, rows, View { 0, 0 }, -1).has_value()); // début : vers l'en-tête
    CHECK_FALSE(grid::step(0, cols, rows, View { 0, 0 }, 1).has_value());
}

TEST_CASE("od3d grid: the last page keeps its last row at the bottom") {
    CHECK(grid::max_first(0, 2, 2) == 0);
    CHECK(grid::max_first(4, 2, 2) == 0);
    CHECK(grid::max_first(5, 2, 2) == 2);
    CHECK(grid::max_first(7, 2, 2) == 4);
    CHECK(grid::max_first(8, 2, 2) == 4);
    CHECK(grid::clamp_first(7, 2, 2, 5) == 4); // début de rangée
    CHECK(grid::clamp_first(7, 2, 2, 40) == 4);
    CHECK(grid::clamp_first(7, 2, 2, -3) == 0);
}

TEST_CASE("od3d grid: the content follows the finger row by row") {
    constexpr int pitch = 116;
    CHECK(grid::drag(20, 2, 2, 4, 0, pitch) == 4);
    CHECK(grid::drag(20, 2, 2, 4, -57, pitch) == 4); // moins d'une demi-rangée : rien
    CHECK(grid::drag(20, 2, 2, 4, -58, pitch) == 6); // doigt vers le haut : la suite
    CHECK(grid::drag(20, 2, 2, 4, -200, pitch) == 8);
    CHECK(grid::drag(20, 2, 2, 4, 58, pitch) == 2); // vers le bas : le début
    CHECK(grid::drag(20, 2, 2, 4, 400, pitch) == 0); // borné au début
    CHECK(grid::drag(20, 2, 2, 14, -400, pitch) == 16); // et à la dernière page
}

TEST_CASE("od3d grid: a fling adds a few rows") {
    CHECK(grid::fling_rows(0) == 0);
    CHECK(grid::fling_rows(-499) == 0); // glissement lent : pas d'inertie
    CHECK(grid::fling_rows(-500) == 1);
    CHECK(grid::fling_rows(-1200) == 2);
    CHECK(grid::fling_rows(-9000) == 3); // inertie légère
    CHECK(grid::fling_rows(1200) == -2); // doigt vers le bas : retour au début
}

TEST_CASE("od3d grid: the folder window moves only when the page leaves it") {
    // 23 fichiers à la racine : 24 entrées avec « .. », toutes dans la fenêtre de 24
    CHECK(grid::window_start(24, 24, -1, 0, 4) == -1);
    CHECK(grid::window_start(24, 24, -1, 20, 4) == -1); // dernière page (une case vide) : rien à relire
    // 60 fichiers, fenêtre de 24 : entrées -1 à 22 en mémoire
    CHECK(grid::window_start(61, 24, -1, 19, 4) == -1);
    CHECK(grid::window_start(61, 24, -1, 20, 4) == 20); // en dessous : la page en haut de la fenêtre
    CHECK(grid::window_start(61, 24, 20, 18, 4) == -1); // au-dessus : la page en bas, bornée à « .. »
    CHECK(grid::window_start(61, 24, 36, 30, 4) == 10);
    CHECK(grid::window_start(61, 24, 20, 56, 4) == 36); // bornée à la fin : la fenêtre reste pleine
    // Fenêtre de la page seule (pas de place dans le tas) : déplacée à chaque rangée, comme avant
    CHECK(grid::window_start(61, 4, 10, 12, 4) == 12);
    CHECK(grid::window_start(61, 4, 10, 8, 4) == 8);
}

TEST_CASE("od3d grid: reading the folder again, counted along the list") {
    // Lectures du dossier sur la clé en parcourant la liste à la molette, aller et retour : LazyDirView en fait une par
    // déplacement de sa fenêtre, d'au plus window - 1 entrées (move_window_by)
    const auto reads = [](int files, int window) {
        const int total = files + 1; // « .. », caché à la racine
        int start = -1, count = 0;
        const auto show = [&](int first) {
            const int s = grid::window_start(total, window, start, first, 4);
            count += (std::abs(s - start) + window - 2) / (window - 1);
            start = s;
        };
        grid::View v { 0, 0 };
        show(0); // ouverture
        for (const int dir : { 1, -1 }) {
            while (const auto next = grid::step(files, 2, 2, v, dir)) {
                v = *next;
                show(v.first);
            }
        }
        return count;
    };
    CHECK(reads(20, 4) == 17); // avant (8.0.2.33) : une lecture à l'ouverture et à chaque rangée (2 crans)
    CHECK(reads(20, 24) == 0); // maintenant : aucune après l'ouverture
    CHECK(reads(60, 4) == 57);
    CHECK(reads(60, 24) == 4); // une toutes les 10 rangées environ
}

TEST_CASE("od3d grid: loading order, flash first, then the USB drive, then the background") {
    using grid::Work;
    const auto work = [](grid::LoopState s) { return grid::next_work(s); };
    // Juste après un cran : les noms sont à l'écran, les images gardées en flash externe arrivent tout de suite
    CHECK(work({ .idle_ms = 0, .to_check = true, .to_read = true }) == Work::stored);
    // Toutes regardées en flash : la clé seulement après un court calme
    CHECK(work({ .idle_ms = 0, .to_read = true }) == Work::none);
    CHECK(work({ .idle_ms = grid::input_pause_ms - 1, .to_read = true }) == Work::none);
    CHECK(work({ .idle_ms = grid::input_pause_ms, .to_read = true }) == Work::usb);
    // Page complète : le travail de fond seulement après un vrai repos
    CHECK(work({ .idle_ms = grid::input_pause_ms }) == Work::none);
    CHECK(work({ .idle_ms = grid::rest_ms - 1 }) == Work::none);
    CHECK(work({ .idle_ms = grid::rest_ms }) == Work::ahead);
    CHECK(grid::input_pause_ms < grid::rest_ms);
}

TEST_CASE("od3d grid: a gesture interrupts loading, a flash write is never waited for") {
    using grid::Work;
    const auto work = [](grid::LoopState s) { return grid::next_work(s); };
    // Doigt posé, glissement ou lancer : rien n'est lu, quoi qu'il reste à faire
    CHECK(work({ .finger = true, .idle_ms = 5000, .to_check = true }) == Work::none);
    CHECK(work({ .finger = true, .idle_ms = 5000, .to_read = true }) == Work::none);
    CHECK(work({ .finger = true, .idle_ms = 5000 }) == Work::none);
    // Une molette pendant la lecture d'une carte (fichier ouvert) : la lecture attend, la molette est servie
    CHECK(work({ .idle_ms = 10, .to_read = true }) == Work::none);
    // Pendant une écriture en flash externe (tâche de fond), l'interface ne lit pas la flash : elle attendrait
    CHECK(work({ .idle_ms = 5000, .background = true, .to_check = true }) == Work::none);
    CHECK(work({ .idle_ms = 5000, .background = true }) == Work::none); // une écriture à la fois
    // ... mais la clé, si : une carte déjà regardée en flash se lit
    CHECK(work({ .idle_ms = 5000, .background = true, .to_read = true }) == Work::usb);
}

TEST_CASE("od3d grid: the focused card first, then in grid order") {
    CHECK(grid::next_card(0b0000, 0) == -1);
    CHECK(grid::next_card(0b1010, 3) == 3);
    CHECK(grid::next_card(0b1010, 0) == 1); // la carte ciblée est complète : la première qui attend
    CHECK(grid::next_card(0b1010, -1) == 1); // focus hors des cartes (en-tête, onglets)
    CHECK(grid::next_card(0b1000, 2) == 3);
}

TEST_CASE("od3d layout: card content stays off the rounded corners") {
    // in_body suit exactement les coins de display::draw_rounded_rect (corner_beyond_quarters : 0 = couleur pleine)
    for (const int r : { 2, 8, 12, 14 }) {
        for (int y = 0; y < r; ++y) {
            for (int x = 0; x < r; ++x) {
                INFO("r " << r << " x " << x << " y " << y);
                CHECK(layout::in_body(60, 50, r, x, y) == (spool::corner_beyond_quarters(x, y, r) == 0));
                CHECK(layout::in_body(60, 50, r, 59 - x, 49 - y) == (spool::corner_beyond_quarters(x, y, r) == 0));
            }
        }
    }
    CHECK_FALSE(layout::in_body(60, 50, 12, -1, 25));
    CHECK_FALSE(layout::in_body(60, 50, 12, 30, 50));

    // Le libellé de toute la largeur d'une carte de bobine du MMU (74 × 56) : le bas touchait les coins (retour du 22/11)
    const Rect16 body(100, 40, 74, 56);
    const Rect16 old_label(100, 40 + 39, 74, 16);
    CHECK_FALSE(layout::inside_body(body, 12, old_label));
    const Rect16 cleared = layout::clear_of_corners(body, 12, old_label);
    CHECK(layout::inside_body(body, 12, cleared));
    CHECK(cleared.Left() - body.Left() == body.Right() - cleared.Right()); // centré : le texte centré le reste
    CHECK(layout::clear_of_corners(body, 12, Rect16(110, 60, 30, 16)) == Rect16(110, 60, 30, 16)); // loin des coins : inchangé

    // Les trois dispositions, aux tailles de l'accueil (1, 3, 5 et 8 bobines) : 7 caractères de 9 px tiennent sous la
    // bobine du MMU, 6 à côté de la petite bobine
    const auto fits = [](Rect16 b, bool single, int chars) {
        INFO("corps " << b.Width() << " x " << b.Height());
        CHECK(layout::spool_parts_fit(b, 12, single));
        CHECK(layout::spool_parts(b, 12, single).label.Width() >= chars * 9);
    };
    fits(Rect16(8, 46, 390, 56), true, 8);
    fits(Rect16(8, 46, 126, 56), false, 6);
    fits(Rect16(8, 46, 74, 56), false, 7);
    fits(Rect16(8, 46, 93, 26), false, 6);
    fits(Rect16(8, 77, 93, 25), false, 6);
    // INDX sans le bouton du MMU (IG-08) : la bande de 464 px, 3 têtes de 151 px et 2 × 4 de 112 px
    fits(Rect16(8, 46, 151, 56), false, 8);
    fits(Rect16(8, 77, 112, 25), false, 6);
    CHECK(layout::spool_cell(Rect16(8, 46, 464, 56), 8, 5, 7).Width() >= 112);
}

TEST_CASE("od3d layout: settings blocks fit between the header and the tabs") {
    // L'onglet Réglages (page_settings_od3d.hpp) : layout::cell(style::page, 3, 4, i)
    for (uint8_t i = 0; i < 12; ++i) {
        const Rect16 b = layout::cell(style::page, 3, 4, i);
        INFO("block " << int(i));
        // Anneau de 2 px compris : sous l'en-tête et sa zone de retour (46), au-dessus du trait des onglets (275)
        CHECK(b.Left() - 2 >= 6);
        CHECK(b.Right() + 2 <= 479 - 6);
        CHECK(b.Top() - 2 >= 44);
        CHECK(b.Bottom() + 2 <= 274);
        CHECK(b.Width() >= 128); // au moins la taille de Fichiers et Contrôle sur l'accueil
        CHECK(b.Height() >= style::h_tile);
        for (uint8_t j = 0; j < i; ++j) {
            const Rect16 o = layout::cell(style::page, 3, 4, j);
            // Les anneaux de deux blocs voisins ne se touchent pas
            const Rect16 ri(b.Left() - 2, b.Top() - 2, b.Width() + 4, b.Height() + 4), rj(o.Left() - 2, o.Top() - 2, o.Width() + 4, o.Height() + 4);
            CHECK_FALSE(layout::overlap(ri, rj));
        }
    }
    CHECK(layout::cell(style::page, 3, 4, 2).Right() == 480 - 8 - 1); // la 3e colonne s'arrête à la marge de droite
}

TEST_CASE("od3d layout: lists fill the screen when they fit, scroll at 40 px otherwise") {
    for (int count = 1; count <= 30; ++count) {
        INFO("lignes " << count);
        const int pitch = layout::row_pitch(count, layout::list.Height());
        CHECK(pitch >= style::h_row_min);
        CHECK(pitch <= style::h_row_max);
        if (count * style::h_row_min <= layout::list.Height()) {
            CHECK(count * pitch <= layout::list.Height()); // elle tient sans défiler
        } else {
            CHECK(pitch == style::h_row);
        }
    }
    // Les lignes et la piste dans la zone de la liste, sans se toucher
    const Rect16 row = layout::list_row(layout::list, style::h_row, 0), track = layout::list_track(layout::list);
    CHECK(row == Rect16(8, 46, 464, 40));
    CHECK(track == Rect16(474, 46, 4, 229));
    CHECK(row.Right() + style::ring < track.Left());
    CHECK(layout::list_row(layout::list, 38, 5).Bottom() <= layout::list.Bottom());
}

// ---- Disposition v2 (PLAN_2026-12-10_interface.md §2.4) ----

TEST_CASE("od3d layout: bands and leftovers cut a rect without gap or overlap") {
    const Rect16 r(8, 46, 464, 226);
    CHECK(layout::inset(r, 12) == Rect16(20, 58, 440, 202));
    CHECK(layout::top(r, 40) == Rect16(8, 46, 464, 40));
    CHECK(layout::bottom(r, 40) == Rect16(8, 232, 464, 40));
    CHECK(layout::left(r, 100) == Rect16(8, 46, 100, 226));
    CHECK(layout::right(r, 100) == Rect16(372, 46, 100, 226));
    // below/above/after/before : la bande, l'écart, puis le reste, jusqu'au bord
    CHECK(layout::below(r, 40).Top() == layout::top(r, 40).Bottom() + 1 + style::gap);
    CHECK(layout::below(r, 40).Bottom() == r.Bottom());
    CHECK(layout::above(r, 40).Bottom() + 1 + style::gap == layout::bottom(r, 40).Top());
    CHECK(layout::after(r, 100, 4).Left() == 8 + 100 + 4);
    CHECK(layout::after(r, 100, 4).Right() == r.Right());
    CHECK(layout::before(r, 100).Right() + 1 + style::gap == layout::right(r, 100).Left());
    // Trop grand : vide, jamais négatif
    CHECK(layout::inset(Rect16(0, 0, 10, 10), 6).IsEmpty());
    CHECK(layout::below(r, 400).IsEmpty());
    CHECK(layout::above(r, 400).IsEmpty());
    CHECK(layout::top(r, 400) == r);
    CHECK(layout::right(r, 900) == r);
}

TEST_CASE("od3d layout: columns, rows, cells and shares fill the rect") {
    const Rect16 r(8, 46, 464, 226);
    for (uint8_t n = 1; n <= 7; ++n) {
        INFO("n = " << int(n));
        int width = 0, height = 0;
        for (uint8_t i = 0; i < n; ++i) {
            const Rect16 c = layout::column(r, n, i), w = layout::row(r, n, i);
            width += c.Width();
            height += w.Height();
            if (i) {
                CHECK(c.Left() == layout::column(r, n, i - 1).Right() + 1 + style::gap);
                CHECK(w.Top() == layout::row(r, n, i - 1).Bottom() + 1 + style::gap);
                CHECK(c.Width() <= layout::column(r, n, i - 1).Width()); // les px qui restent vont aux premières
            }
        }
        CHECK(width + (n - 1) * style::gap == r.Width());
        CHECK(height + (n - 1) * style::gap == r.Height());
        CHECK(layout::column(r, n, n - 1).Right() == r.Right());
        CHECK(layout::row(r, n, n - 1).Bottom() == r.Bottom());
    }
    CHECK(layout::cell(r, 3, 4, 4) == Rect16(166, 105, 149, 51)); // 2e colonne, 2e rangée
    // Poids : largeurs proportionnelles, le reste aux premières, le bord droit atteint
    const Rect16 bar(0, 0, 100, 10);
    CHECK(layout::share(bar, { 1, 1, 1 }, 0, 0).Width() == 34);
    CHECK(layout::share(bar, { 1, 1, 1 }, 1, 0) == Rect16(34, 0, 33, 10));
    CHECK(layout::share(bar, { 1, 1, 1 }, 2, 0).Right() == bar.Right());
    CHECK(layout::share(bar, { 1, 3 }, 1, 4) == Rect16(28, 0, 72, 10));
    CHECK(layout::share_rows(Rect16(0, 0, 10, 100), { 1, 3 }, 1, 4) == Rect16(0, 28, 10, 72));
    CHECK(layout::column(r, 0, 0).IsEmpty());
}

TEST_CASE("od3d layout: join, centre, text lines and page templates") {
    CHECK(layout::join(layout::footer_button(0), layout::footer_button(1)) == Rect16(8, 232, 307, 40));
    CHECK(layout::centered(Rect16(0, 0, 100, 50), 20, 10) == Rect16(40, 20, 20, 10));
    CHECK(layout::text_line(Rect16(8, 46, 150, 48), 0) == Rect16(20, 58, 126, 16));
    CHECK(layout::text_line(Rect16(8, 46, 150, 48), 1, style::font_title, style::pad_s) == Rect16(16, 73, 134, 19));
    CHECK(layout::footer_button(2) == Rect16(323, 232, 149, 40));
    CHECK(layout::footer_button(1, 2) == Rect16(244, 232, 228, 40));
    for (uint8_t lines = 0; lines <= 3; ++lines) {
        INFO("lignes de note : " << int(lines));
        const Rect16 body = layout::body(lines);
        CHECK(body.Top() == style::page.Top());
        if (lines) {
            CHECK(layout::note(lines).Height() == lines * style::line_h(style::font_body));
            CHECK(layout::note(lines).Bottom() + 1 + style::gap_s == layout::footer.Top());
            CHECK(body.Bottom() + 1 + style::gap_s == layout::note(lines).Top());
        } else {
            CHECK(body.Bottom() + 1 + style::gap == layout::footer.Top());
        }
    }
}

TEST_CASE("od3d style: radius by height, pills and tones") {
    CHECK(style::radius_for(style::h_button) == style::radius);
    CHECK(style::radius_for(style::h_button_s) == style::radius_small);
    CHECK(style::radius_for(style::h_chip) == style::radius_small);
    CHECK(style::pill(style::h_chrome) == 13);
    CHECK(style::tone_fill(style::Tone::ok) == style::ok_fill);
    CHECK(style::tone_text(style::Tone::danger) == style::text_danger);
    CHECK(style::tone_color(style::Tone::neutral) == style::text_muted);
    CHECK(style::tone_color(style::Tone::accent) == style::accent); // lue à l'appel : suit le thème
    CHECK(style::char_w(style::font_hero) == 30);
    CHECK(style::line_h(style::font_title) == 19);
}
