/// @file
/// OneDrop3D : les 7 pages de référence (page_demo_od3d.hpp). Chaque rectangle vient de layout:: et des jetons de
/// style:: ; les dessins propres (image du modèle, courbes) sont dans des blocs « style-debut », comme le seront les
/// fenêtres directes des écrans migrés.
#include "page_demo_od3d.hpp"

#include <cmath>
#include <optional>

namespace od3d::demo {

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

    ui::Chrome chrome_of(ui::Text title, bool back, uint8_t tab) {
        ui::Chrome ch { .title = title, .has_back = back, .nozzle = 24, .bed = 21, .chamber = 22, .network = &img::lan_16x16, .tab = tab };
        set(ch.clock, "19:43");
        return ch;
    }

    ui::Status status_of(ui::Status::Kind kind, const char *text, int8_t percent = -1, bool cancel = false) {
        ui::Status s { .kind = kind, .percent = percent, .can_cancel = cancel, .spin = 1 };
        set(s.text, text);
        return s;
    }

    // style-debut: images d'exemple du modèle et courbes, calculées point par point (sur l'imprimante : la vignette du G-code et la courbe de la mesure, des fenêtres directes)

    /// Un objet en perspective isométrique, sur fond transparent comme une vignette de PrusaSlicer : largeur a, profondeur
    /// b, hauteur h (unités de l'objet), sa couleur
    struct Iso {
        float a, b, h;
        Color color;
    };

    Iso iso_of(Thumb t) {
        switch (t) {
        case Thumb::plate:
            return { 1.8f, 1.2f, 0.3f, Color::from_raw(0x3D7BE0) }; // style: teinte d'un modèle d'exemple
        case Thumb::tower:
            return { 0.7f, 0.7f, 1.7f, Color::from_raw(0x46B98A) }; // style: teinte d'un modèle d'exemple
        default:
            return { 1.0f, 1.0f, 1.0f, Color::from_raw(0xF28A2E) }; // style: teinte d'un modèle d'exemple
        }
    }

    Color shade(Color c, int k) { // k / 100
        const auto ch = [k](uint8_t v) { return uint8_t(std::min(255, v * k / 100)); };
        return Color::from_rgb(ch(c.r), ch(c.g), ch(c.b)); // style: ombre d'une face de l'image d'exemple
    }

    /// Ce qui se voit de l'objet au point (u, v) du plan de l'image (unités de l'objet) : sa face, ou rien
    std::optional<Color> iso_point(const Iso &m, float u, float v) {
        const float s = u / 0.866f;
        {
            const float sum = 2 * (v + m.h), x = (s + sum) / 2, y = (sum - s) / 2;
            if (std::abs(x) <= m.a / 2 && std::abs(y) <= m.b / 2) {
                return shade(m.color, 112); // dessus
            }
        }
        {
            const float x = m.a / 2, y = x - s, z = (x + y) * 0.5f - v;
            if (std::abs(y) <= m.b / 2 && z >= 0 && z <= m.h) {
                return shade(m.color, 72); // face de droite
            }
        }
        {
            const float y = m.b / 2, x = s + y, z = (x + y) * 0.5f - v;
            if (std::abs(x) <= m.a / 2 && z >= 0 && z <= m.h) {
                return m.color; // face de gauche
            }
        }
        return std::nullopt;
    }

    struct ThumbCtx {
        Iso m;
        Rect16 r;
        float scale, v0;
    };

    ThumbCtx thumb_ctx(Thumb t, Rect16 r) {
        const Iso m = iso_of(t);
        const float top = -(m.a / 2 + m.b / 2) * 0.5f - m.h, bottom = (m.a / 2 + m.b / 2) * 0.5f;
        return { m, r, 0.72f * r.Height() / (bottom - top), (top + bottom) / 2 };
    }

    /// 2 × 2 échantillons par point ; ce qui n'est pas l'objet laisse voir le dessous (fond transparent)
    Color thumb_pixel(const void *p, int x, int y, Color under) {
        const ThumbCtx &k = *static_cast<const ThumbCtx *>(p);
        int r = 0, g = 0, b = 0, hit = 0;
        for (int sy = 0; sy < 2; ++sy) {
            for (int sx = 0; sx < 2; ++sx) {
                const float u = (x - k.r.Left() + 0.25f + 0.5f * sx - k.r.Width() / 2.0f) / k.scale;
                const float v = (y - k.r.Top() + 0.25f + 0.5f * sy - k.r.Height() / 2.0f) / k.scale + k.v0;
                const Color c = iso_point(k.m, u, v).value_or(under);
                hit += c != under;
                r += c.r;
                g += c.g;
                b += c.b;
            }
        }
        return hit ? Color::from_rgb(uint8_t(r / 4), uint8_t(g / 4), uint8_t(b / 4)) : under; // style: moyenne des 4 échantillons
    }

    void thumb(ui::Canvas &c, Rect16 r, Thumb t) {
        if (t == Thumb::none || !c.touches(r)) {
            return;
        }
        const ThumbCtx k = thumb_ctx(t, r);
        c.pixels(r, thumb_pixel, &k);
    }

    /// L'image pendant l'impression : la ligne de l'écran où le bord avant de l'objet atteint percent de sa hauteur (sur
    /// l'imprimante : entre la première et la dernière rangée non transparentes de la vignette)
    void print_thumb(ui::Canvas &c, Rect16 r, Thumb t, uint8_t percent) {
        if (!c.touches(r)) {
            return;
        }
        const ThumbCtx k = thumb_ctx(t, r);
        const float front = (k.m.a / 2 + k.m.b / 2) * 0.5f - k.m.h * percent / 100;
        ui::print_image(c, r, thumb_pixel, &k, int16_t(std::lround(r.Top() + r.Height() / 2.0f + (front - k.v0) * k.scale)));
    }

    /// Spectre de résonance d'un axe (fréquence propre f0, amortissement zeta), de 0 à 1 sur t de 0 à 1
    float spectrum(float t, float f0, float zeta, float amp) {
        const float x = (10 + t * 110) / f0;
        return amp / std::sqrt((1 - x * x) * (1 - x * x) + (2 * zeta * x) * (2 * zeta * x)) * 2 * zeta * 0.92f;
    }

    struct CurveCtx {
        Rect16 r;
        Color x_color;
    };

    int curve_y(const CurveCtx &k, int x, bool axis_x) {
        const float t = float(x - k.r.Left()) / std::max(1, k.r.Width() - 1);
        const float v = axis_x ? spectrum(t, 48, 0.082f, 1) : spectrum(t, 41, 0.095f, 0.8f);
        return int(std::lround(k.r.Top() + k.r.Height() - 1 - std::min(v, 1.0f) * (k.r.Height() - 2)));
    }

    /// Deux courbes de 2 px : un point est sur la courbe s'il est entre sa hauteur ici et au point d'avant
    Color curve_pixel(const void *p, int x, int y, Color under) {
        const CurveCtx &k = *static_cast<const CurveCtx *>(p);
        Color out = under;
        for (const bool axis_x : { false, true }) {
            const int a = curve_y(k, x, axis_x), b = x > k.r.Left() ? curve_y(k, x - 1, axis_x) : a;
            if (y >= std::min(a, b) && y <= std::max(a, b) + 1) {
                out = axis_x ? k.x_color : style::curve_blue;
            }
        }
        return out;
    }

    // style-fin

    /// La ligne de texte de la police f juste sous prev
    Rect16 next_line(Rect16 prev, style::FontRole f) {
        return Rect16(prev.Left(), prev.Top() + prev.Height(), prev.Width(), style::line_h(f));
    }

    /// Carte de bobine de l'accueil : la bobine au-dessus, « n MATIÈRE » sur la ligne des libellés
    void spool_card(ui::Canvas &c, Rect16 r, const Slot &s, ui::State st) {
        if (!c.touches(r)) {
            return;
        }
        ui::body(c, r, ui::skin(ui::Look::card, st, c.ground()));
        const Rect16 text = layout::bottom(layout::above(r, 0, style::gap_s), style::line_h(style::font_body));
        const std::optional<Color> ring = s.tone == Tone::neutral ? std::nullopt : std::optional<Color>(style::tone_color(s.tone));
        c.spool(point_i16_t { int16_t(r.Left() + (r.Width() - style::spool_l) / 2), int16_t(r.Top() + (text.Top() - r.Top() - style::spool_l) / 2) }, s.look, style::spool_l, ring);
        ui::label(c, text, s.label, style::font_body, s.tone == Tone::neutral ? style::text_soft : style::tone_text(s.tone), Align_t::Center());
    }

    /// Carte d'un fichier : puits de l'image en haut, nom, durée et poids, bobines employées
    void file_card(ui::Canvas &c, Rect16 r, const FilesModel::File &f, ui::State st) {
        if (!c.touches(r)) {
            return;
        }
        ui::body(c, r, ui::skin(ui::Look::card, st, c.ground()));
        const Rect16 well = layout::top(r, style::thumb_s_h + 2 * style::pad_s);
        c.round(well, style::radius_for(r.Height()), style::thumb_back, UINT8_MAX, MIC_TOP_LEFT | MIC_TOP_RIGHT);
        if (f.thumb == Thumb::none) {
            c.icon(point_i16_t { int16_t(well.Left() + (well.Width() - style::icon) / 2), int16_t(well.Top() + (well.Height() - style::icon) / 2) }, img::folder_full_16x16, ui::IconLook::dimmed);
        }
        thumb(c, layout::centered(well, style::thumb_s_w, style::thumb_s_h), f.thumb);
        const Rect16 lines(r.Left() + style::pad, well.Top() + well.Height(), r.Width() - 2 * style::pad, r.Height() - well.Height());
        const style::FontRole font = ui::fit(c, f.name, lines.Width());
        ui::label(c, layout::top(lines, style::line_h(font)), f.name, font, style::text_strong);
        const Rect16 info = next_line(layout::top(lines, style::line_h(font)), style::font_body);
        ui::label(c, info, f.info, style::font_body, style::text_muted);
        for (uint8_t k = 0; k < f.spool_count; ++k) {
            const int16_t x = info.Left() + info.Width() - style::spool_xs - k * (style::spool_xs + style::gap_s);
            c.spool(point_i16_t { x, int16_t(info.Top() + (info.Height() - style::spool_xs) / 2) }, f.spools[k], style::spool_xs);
        }
    }

    /// Carte de l'étagère du MMU : numéro, bobine, matière, état ; la chargée en relief avec un anneau et un repère
    void shelf_card(ui::Canvas &c, Rect16 r, const Slot &s, uint8_t n, bool loaded, ui::State st) {
        if (!c.touches(r)) {
            return;
        }
        static constexpr const char *numbers[] = { "1", "2", "3", "4", "5", "6", "7", "8" };
        ui::body(c, r, ui::skin(loaded ? ui::Look::raised : ui::Look::card, st, c.ground()));
        ui::label(c, layout::text_line(r, 0, style::font_body, style::gap_s), ui::raw(numbers[n % std::size(numbers)]), style::font_body, loaded ? style::text : style::text_muted);
        const point_i16_t at { int16_t(r.Left() + (r.Width() - style::spool_xxl) / 2), int16_t(r.Top() + style::pad_s) };
        c.spool(at, s.look, style::spool_xxl, loaded ? std::optional<Color>(style::accent) : std::nullopt);
        const Rect16 mat(r.Left(), at.y + style::spool_xxl + style::gap_s, r.Width(), style::line_h(style::font_title));
        ui::label(c, mat, s.label, style::font_title, s.look.filament ? style::text_strong : style::text_muted, Align_t::Center());
        const Rect16 state = next_line(mat, style::font_body);
        // La chargée le dit par l'anneau et le repère : son état en texte fort (l'accent sur le relief n'atteint pas 4,5:1)
        ui::label(c, state, s.state, style::font_body, s.tone == Tone::neutral ? style::text_muted : s.tone == Tone::accent ? style::text_strong : style::tone_text(s.tone), Align_t::Center());
        if (loaded) {
            c.fill(Rect16(r.Left() + (r.Width() - style::marker_w) / 2, r.Top() + r.Height() - style::pad_s - style::marker_h, style::marker_w, style::marker_h), style::accent);
        }
    }

    /// Curseur de défilement dans la marge droite de la page
    Rect16 scroll_track() {
        return layout::centered(Rect16(style::page.Left() + style::page.Width(), style::page.Top(), style::margin, style::page.Height()), style::gap_s, style::page.Height());
    }

} // namespace

// ---- 1. Accueil ----

void draw_home(ui::Canvas &c, const HomeModel &m) {
    c.background(ui::Ground::illustration);
    ui::header(c, m.chrome);
    const Rect16 spools = layout::top(style::page, style::h_tile_l);
    for (uint8_t i = 0; i < m.slots.size(); ++i) {
        spool_card(c, layout::column(spools, 6, i, style::gap_s), m.slots[i], ui::state(m.chrome.focus, i));
    }
    ui::tile(c, layout::column(spools, 6, 5, style::gap_s), { .icon = &img::settings_16x16, .title = ui::raw("MMU >"), .stacked = true }, ui::state(m.chrome.focus, HomeModel::tag_mmu));

    const Rect16 card = layout::above(layout::below(style::page, style::h_tile_l, style::gap_s), style::h_tile, style::gap_s);
    ui::body(c, card, ui::skin(ui::Look::card, {}, c.ground()));
    const Rect16 well = layout::left(layout::inset(card, style::gap_s), style::thumb_l_w);
    ui::body(c, well, ui::skin(ui::Look::well, {}, c.ground()));
    thumb(c, layout::centered(well, style::thumb_l_w, style::thumb_l_h), m.thumb);
    const Rect16 info = layout::after(layout::inset(card, style::gap_s), style::thumb_l_w, style::pad);
    ui::label(c, layout::top(info, style::line_h(style::font_body)), ui::tr(N_("Latest file")), style::font_body, style::text_muted);
    ui::label(c, layout::top(layout::below(info, style::line_h(style::font_body), style::gap_s), style::line_h(style::font_title)), m.file, style::font_title, style::text_strong);
    const Rect16 print = layout::right(layout::bottom(layout::inset(card, style::gap_s), style::h_button_s), 14 * style::char_w(style::font_body));
    ui::button(c, print, { .label = ui::tr(N_("Print now")), .icon = &img::print_16x16, .look = ui::Look::primary }, ui::state(m.chrome.focus, HomeModel::tag_print));

    const Rect16 bottom = layout::bottom(style::page, style::h_tile);
    ui::tile(c, layout::share(bottom, { 2, 3, 2 }, 0), { .icon = &img::folder_full_16x16, .title = ui::tr(N_("Files")), .subtitle = m.files_sub }, ui::state(m.chrome.focus, HomeModel::tag_files));
    ui::tile(c, layout::share(bottom, { 2, 3, 2 }, 1), { .icon = &img::temperature_16x16, .tile = style::tile_heat, .title = ui::tr(N_("Temperatures")), .subtitle = m.temps_sub }, ui::state(m.chrome.focus, HomeModel::tag_temps));
    ui::tile(c, layout::share(bottom, { 2, 3, 2 }, 2), { .icon = &img::calibrate_white_16x16, .tile = style::tile_motion, .title = ui::tr(N_("Control")), .subtitle = m.control_sub }, ui::state(m.chrome.focus, HomeModel::tag_control));
    ui::tab_bar(c, m.chrome);
}

namespace {
    std::array<Slot, 5> slots_of(bool home) {
        return { {
            { { std::nullopt, 100 }, ui::raw(home ? "1 -" : "-"), ui::tr(N_("Empty")) },
            { { Color::from_raw(0xEDEDED), 80 }, ui::raw(home ? "2 PLA" : "PLA"), ui::tr(N_("Loaded")), Tone::accent }, // style: teinte de bobine d'exemple
            { { Color::from_raw(0x2F6FD6), 60 }, ui::raw(home ? "3 PLA" : "PLA"), ui::raw("~523 g") }, // style: teinte de bobine d'exemple
            { { Color::from_raw(0x2E9E5B), 35 }, ui::raw(home ? "4 PETG" : "PETG"), ui::raw("~309 g") }, // style: teinte de bobine d'exemple
            { { Color::from_raw(0xD7263D), 10 }, ui::raw(home ? "5 PLA" : "PLA"), ui::raw("~119 g"), Tone::warning }, // style: teinte de bobine d'exemple
        } };
    }
} // namespace

HomeModel demo_home() {
    HomeModel m { .chrome = chrome_of(ui::tr(N_("Home")), false, 0), .slots = slots_of(true) };
    m.file = ui::raw("Cube_0.2mm_PLA_COREONE_2h14m.bgcode");
    m.files_sub = ui::raw("USB");
    m.temps_sub = ui::raw("24\xC2\xB0 21\xC2\xB0 22\xC2\xB0");
    m.control_sub = ui::raw("Axes");
    return m;
}

HomeModel demo_home_busy() {
    HomeModel m = demo_home();
    m.chrome.status = status_of(ui::Status::Kind::busy, "Chargement 2 \xC2\xB7 Purge", 45, true);
    return m;
}

// ---- 2. Imprimer ----

void draw_files(ui::Canvas &c, const FilesModel &m) {
    c.background(ui::Ground::page);
    ui::header(c, m.chrome);
    for (uint8_t i = 0; i < m.files.size(); ++i) {
        file_card(c, layout::cell(style::page, 2, 2, i), m.files[i], ui::state(m.chrome.focus, i));
    }
    const int shown = int(m.files.size());
    ui::scrollbar(c, scroll_track(), shown, m.count, m.first);
    ui::tab_bar(c, m.chrome);
}

FilesModel demo_files() {
    FilesModel m { .chrome = chrome_of(ui::raw("Fichiers 1-4/25"), true, 1) };
    const spool::Look white { Color::from_raw(0xEDEDED), 80 }; // style: teinte de bobine d'exemple
    const spool::Look blue { Color::from_raw(0x2F6FD6), 60 }; // style: teinte de bobine d'exemple
    const spool::Look green { Color::from_raw(0x2E9E5B), 35 }; // style: teinte de bobine d'exemple
    const spool::Look red { Color::from_raw(0xD7263D), 10 }; // style: teinte de bobine d'exemple
    m.files = { {
        { ui::raw("Cube_0.2mm_PLA_COREONE.bgcode"), ui::raw("2 h 14 \xC2\xB7 38 g"), Thumb::cube, { white }, 1 },
        { ui::raw("Rehausseur_pied_bureau.bgcode"), ui::raw("5 h 02 \xC2\xB7 112 g"), Thumb::plate, { blue }, 1 },
        { ui::raw("Tour_de_calibration.bgcode"), ui::raw("1 h 40 \xC2\xB7 31 g"), Thumb::tower, { white, green }, 2 },
        { ui::raw("Clip_cable_0.2mm_PLA.bgcode"), ui::raw("0 h 25 \xC2\xB7 6 g"), Thumb::none, { red }, 1 },
    } };
    m.count = 25;
    m.chrome.focus = 0;
    return m;
}

// ---- 3. Impression ----

void draw_print(ui::Canvas &screen, const PrintModel &m) {
    screen.background(ui::Ground::page);
    ui::Canvas c = m.failure_sheet ? screen.within(ui::sheet_above(ui::SheetSize::small)) : screen; // sous la feuille : caché
    ui::header(c, m.chrome);
    const Rect16 upper = layout::above(style::page, style::h_button);
    const Rect16 band = layout::bottom(upper, style::h_chrome);
    const Rect16 track = layout::bottom(layout::above(upper, style::h_chrome, style::gap_s), style::h_track + 2 * style::gap_s);
    const Rect16 top = layout::above(layout::above(upper, style::h_chrome, style::gap_s), track.Height(), style::gap_s);

    const Rect16 well = layout::share(top, { 3, 4 }, 0);
    ui::body(c, well, ui::skin(ui::Look::well, {}, c.ground()));
    print_thumb(c, layout::centered(well, style::thumb_m_w, style::thumb_m_h), m.thumb, m.percent);

    const Rect16 col = layout::share(top, { 3, 4 }, 1);
    ui::body(c, col, ui::skin(ui::Look::card, {}, c.ground()));
    const Rect16 hero = layout::text_line(col, 0, style::font_hero, style::pad_s);
    ui::label(c, hero, m.hero, style::font_hero, style::text_strong);
    const Rect16 remaining = next_line(hero, style::font_body);
    ui::label(c, remaining, m.remaining, style::font_body, style::text_soft);
    ui::label(c, next_line(remaining, style::font_body), m.ends, style::font_body, style::text_muted);
    const point_i16_t at { int16_t(col.Left() + col.Width() - style::pad - style::spool_l), int16_t(col.Top() + style::pad_s) };
    c.spool(at, m.spool, style::spool_l);
    ui::label(c, Rect16(col.Left(), at.y + style::spool_l + style::gap_s, col.Width() - style::pad, style::line_h(style::font_body)), m.spool_label, style::font_body, style::text_soft, Align_t::RightCenter());

    // Frise : piste de h_track, faite en accent, curseur blanc
    ui::bar(c, layout::centered(track, track.Width(), style::h_track), m.percent);
    c.fill(Rect16(track.Left() + track.Width() * m.percent / 100 - 1, track.Top(), style::marker_h, track.Height()), style::text_strong);

    ui::status_band(c, band, m.status, ui::state(m.chrome.focus, ui::tag_status), ui::state(m.chrome.focus, ui::tag_cancel));

    ui::value(c, layout::column(layout::footer, 5, 0), { .label = ui::tr(N_("Speed")), .value = m.speed }, ui::state(m.chrome.focus, PrintModel::tag_speed));
    ui::value(c, layout::column(layout::footer, 5, 1), { .label = ui::tr(N_("Live Z")), .value = m.live_z }, ui::state(m.chrome.focus, PrintModel::tag_live_z));
    ui::button(c, layout::column(layout::footer, 5, 2), { .label = ui::tr(N_("Adjust")), .look = ui::Look::card }, ui::state(m.chrome.focus, PrintModel::tag_adjust));
    ui::button(c, layout::column(layout::footer, 5, 3), { .label = ui::tr(N_("Pause")), .look = ui::Look::card }, ui::state(m.chrome.focus, PrintModel::tag_pause));
    ui::button(c, layout::column(layout::footer, 5, 4), { .label = ui::tr(N_("Stop print")), .look = ui::Look::danger }, ui::state(m.chrome.focus, PrintModel::tag_stop));
    ui::tab_bar(c, m.chrome);

    if (m.failure_sheet) {
        ui::sheet(screen, ui::SheetSize::small, m.sheet);
        ui::button(screen, ui::sheet_button(ui::SheetSize::small, 0, 2), { .label = ui::tr(N_("Retry")), .look = ui::Look::primary }, ui::state(m.chrome.focus, PrintModel::tag_retry));
        ui::button(screen, ui::sheet_button(ui::SheetSize::small, 1, 2), { .label = ui::tr(N_("Close")), .look = ui::Look::outline }, ui::state(m.chrome.focus, PrintModel::tag_close));
    }
}

PrintModel demo_print() {
    PrintModel m { .chrome = chrome_of(ui::tr(N_("Printing")), true, 1) };
    m.percent = 47;
    m.hero = ui::raw("47 %");
    m.spool = { Color::from_raw(0xEDEDED), 80 }; // style: teinte de bobine d'exemple
    m.spool_label = ui::raw("2 \xC2\xB7 PLA");
    m.remaining = ui::raw("1 h 23 restant \xC2\xB7 Z 12.4 mm");
    m.ends = ui::raw("se termine \xC3\xA0 14:32");
    m.status = status_of(ui::Status::Kind::info, "Prochain changement dans 12 min");
    m.speed = ui::raw("100 %");
    m.live_z = ui::raw("0.000");
    return m;
}

PrintModel demo_print_busy() {
    PrintModel m = demo_print();
    m.status = status_of(ui::Status::Kind::busy, "Changement d'outil \xC2\xB7 Chargement", 60);
    return m;
}

PrintModel demo_print_failed() {
    PrintModel m = demo_print();
    m.status = status_of(ui::Status::Kind::failed, "\xC3\x89" "chec : Chargement 3 \xC2\xB7 Insertion");
    m.failure_sheet = true;
    m.sheet = { .tone = Tone::danger, .title = ui::raw("\xC3\x89" "chec : Chargement 3"), .text = ui::raw("Pendant : Insertion\nCode 04101 : le capteur FINDA ne\ns'est pas d\xC3\xA9" "clench\xC3\xA9.") };
    m.chrome.focus = PrintModel::tag_retry;
    return m;
}

// ---- 4. Réglages ----

void draw_settings(ui::Canvas &c, const SettingsModel &m) {
    c.background(ui::Ground::page);
    ui::header(c, m.chrome);
    for (uint8_t i = 0; i < m.blocks.size(); ++i) {
        const SettingsModel::Block &b = m.blocks[i];
        ui::tile(c, layout::cell(style::page, 3, 4, i), { .icon = b.icon, .tile = *b.tile, .title = b.title, .subtitle = b.state, .subtitle_tone = b.tone }, ui::state(m.chrome.focus, i));
    }
    ui::tab_bar(c, m.chrome);
}

SettingsModel demo_settings() {
    SettingsModel m { .chrome = chrome_of(ui::tr(N_("Settings")), true, 3) };
    m.blocks = { {
        { &img::wizard_16x16, &style::tile_motion, ui::tr(N_("Tuning")), ui::raw("2 \xC3\xA0 faire"), Tone::warning },
        { &img::print_16x16, &style::tile_heat, ui::tr(N_("Printing")), ui::tr(N_("Functions")) },
        { &img::spool_16x16, &style::tile_filament, ui::tr(N_("Filament")), ui::tr(N_("Presets")) },
        { &img::finda_16x16, &style::tile_filament, ui::raw("MMU"), ui::tr(N_("Enabled")) },
        { &img::nozzle_16x16, &style::tile_motion, ui::tr(N_("Hardware")), ui::tr(N_("Head, nozzle")) },
        { &img::enclosure_16x16, &style::tile_heat, ui::tr(N_("Chamber")), ui::tr(N_("Air, lights")) },
        { &img::home_shape_16x16, &style::tile, ui::tr(N_("Display")), ui::tr(N_("Classic")) },
        { &img::music_16x16, &style::tile, ui::tr(N_("Sound")), ui::tr(N_("Silent")) },
        { &img::lan_16x16, &style::tile_network, ui::tr(N_("Network")), ui::raw("Ethernet") },
        { &img::language_16x16, &style::tile_network, ui::tr(N_("Language")), ui::raw("Fran\xC3\xA7" "ais") },
        { &img::settings_16x16, &style::tile, ui::tr(N_("System")), ui::tr(N_("Diagnostics")) },
        { &img::info_16x16, &style::tile, ui::tr(N_("Info")), ui::raw("9.1.0") },
    } };
    return m;
}

SettingsModel demo_settings_ask() {
    SettingsModel m = demo_settings();
    m.chrome.status = status_of(ui::Status::Kind::ask, "Chargement 2 \xC2\xB7 Couleur correcte ?");
    return m;
}

SettingsModel demo_settings_failed() {
    SettingsModel m = demo_settings();
    m.chrome.status = status_of(ui::Status::Kind::failed, "\xC3\x89" "chec : Chargement 3 \xC2\xB7 Insertion");
    return m;
}

// ---- 5. Sous-menu ----

void draw_list(ui::Canvas &c, const ListModel &m) {
    c.background(ui::Ground::page);
    ui::header(c, m.chrome);
    ui::Canvas list = c.within(style::content); // la ligne du bas est coupée net par les onglets : la liste défile
    ui::section(list, layout::top(style::page, style::h_row), m.section);
    for (uint8_t i = 0; i < m.rows.size(); ++i) {
        const Rect16 r(style::page.Left(), style::page.Top() + style::h_row * (i + 1), style::page.Width(), style::h_row);
        ui::row(list, r, m.rows[i], ui::state(m.chrome.focus, i), i == 0 ? ui::Edge::first : ui::Edge::middle);
    }
    const int shown = style::page.Height() / style::h_row;
    ui::scrollbar(c, scroll_track(), shown, m.count, 0);
    ui::tab_bar(c, m.chrome);
}

ListModel demo_list() {
    ListModel m { .chrome = chrome_of(ui::tr(N_("Printing")), true, 3), .section = ui::tr(N_("At start")) };
    m.rows = { {
        { .icon = &img::heatbed_16x16, .tile = style::tile_heat, .label = ui::raw("Plateau\nPrusa, Bambu 257 mm, CryoGrip"), .accessory = ui::Accessory::chevron },
        { .icon = &img::heatbed_16x16, .tile = style::tile_heat, .label = ui::raw("Absorption du plateau\nCoup\xC3\xA9" "e : rapide, 1re couche in\xC3\xA9" "gale"), .accessory = ui::Accessory::toggle_on },
        { .icon = &img::nozzle_16x16, .tile = style::tile_heat, .label = ui::raw("Stabilisation de la buse\nCoup\xC3\xA9" "e : pas de pause de 5 s"), .accessory = ui::Accessory::toggle_off },
        { .icon = &img::heatbed_16x16, .tile = style::tile_heat, .label = ui::raw("R\xC3\xA9utiliser le maillage\nModifiable avant chaque impression"), .value = ui::raw("24 h max") },
        { .icon = &img::heatbed_16x16, .tile = style::tile_heat, .label = ui::raw("Refaire le maillage\nPalpage complet \xC3\xA0 la prochaine impression") },
    } };
    m.count = 13;
    m.chrome.focus = 2;
    return m;
}

// ---- 6. Calibration ----

void draw_calibration(ui::Canvas &c, const CalibrationModel &m) {
    c.background(ui::Ground::page);
    ui::header(c, m.chrome);
    const Rect16 body = layout::body(2);
    const Rect16 values = layout::share_rows(body, { 4, 5 }, 0);
    for (uint8_t i = 0; i < m.axes.size(); ++i) {
        ui::value(c, layout::column(values, 2, i), m.axes[i], {});
    }
    const Rect16 well = layout::share_rows(body, { 4, 5 }, 1);
    const Rect16 inner = ui::panel(c, well, { .title = m.spectrum, .look = ui::Look::well });
    const ui::Legend legend[] = { { style::accent, ui::raw("X") }, { style::curve_blue, ui::raw("Y") } };
    ui::legend(c, ui::panel_head(well), legend);
    const CurveCtx curves { inner, style::accent };
    c.pixels(inner, curve_pixel, &curves);
    ui::progress_note(c, layout::note(2), m.note, m.percent, m.chrome.spin);
    const ui::ButtonSpec action = m.measuring ? ui::ButtonSpec { .label = ui::tr(N_("Cancel")), .icon = &img::cancel_16x16, .look = ui::Look::outline }
                                              : ui::ButtonSpec { .label = ui::tr(N_("Start")), .icon = &img::print_16x16, .look = ui::Look::primary };
    ui::button(c, layout::footer_button(0), action, ui::state(m.chrome.focus, CalibrationModel::tag_action));
    ui::button(c, layout::footer_button(1), { .label = ui::tr(N_("Apply")), .icon = &img::ok_16x16 }, ui::state(m.chrome.focus, CalibrationModel::tag_apply, m.can_apply));
    ui::button(c, layout::footer_button(2), { .label = ui::tr(N_("Prusa value")), .icon = &img::arrow_left_16x16, .look = ui::Look::outline }, ui::state(m.chrome.focus, CalibrationModel::tag_prusa));
    ui::tab_bar(c, m.chrome);
}

CalibrationModel demo_calibration() {
    CalibrationModel m { .chrome = chrome_of(ui::tr(N_("Axis damping")), true, 3) };
    m.axes = { {
        { .label = ui::tr(N_("X-axis")), .value = ui::raw("zeta 0.082"), .sub = ui::raw("Q 6.1 \xC2\xB7 48 Hz"), .mark = style::accent, .big = true },
        { .label = ui::tr(N_("Y-axis")), .value = ui::raw("zeta 0.095"), .sub = ui::raw("Q 5.3 \xC2\xB7 41 Hz"), .mark = style::curve_blue, .big = true },
    } };
    m.spectrum = ui::tr(N_("Spectrum"));
    m.note = ui::raw("Mesure de l'axe X... 45 %");
    m.percent = 45;
    m.measuring = true;
    m.chrome.spin = 2;
    return m;
}

// ---- 7. Atelier ----

void draw_workshop(ui::Canvas &screen, const WorkshopModel &m) {
    screen.background(ui::Ground::page);
    ui::Canvas c = m.ask_sheet ? screen.within(ui::sheet_above(ui::SheetSize::small)) : screen; // sous la feuille : caché
    ui::header(c, m.chrome);
    const Rect16 cuts = layout::bottom(style::page, 2 * style::h_button + style::gap);
    const Rect16 cards = layout::below(layout::above(style::page, cuts.Height()), style::marker_h, 0);
    for (uint8_t i = 0; i < m.slots.size(); ++i) {
        const Rect16 r = layout::column(cards, 5, i);
        const bool loaded = i == m.loaded; // remontée de marker_h
        shelf_card(c, loaded ? Rect16(r.Left(), r.Top() - style::marker_h, r.Width(), r.Height()) : r, m.slots[i], i, loaded, ui::state(m.chrome.focus, i));
    }
    struct Cut {
        const img::Resource *icon;
        Color tile;
        ui::Text title, sub;
    };
    const Cut list[] = {
        { &img::cycle_16x16, style::tile_motion, ui::tr(N_("Preload")), ui::raw("Tout") },
        { &img::move_16x16, style::tile_motion, ui::tr(N_("Motors")), ui::tr(N_("Open >")) },
        { &img::user_filament_16x16, style::tile_filament, ui::tr(N_("Press. adv.")), ui::tr(N_("Open >")) },
        { &img::settings_16x16, style::tile, ui::raw("Options"), ui::tr(N_("Open >")) },
        { &img::info_16x16, style::tile, ui::tr(N_("MMU info")), ui::tr(N_("Open >")) },
    };
    for (uint8_t i = 0; i < std::size(list); ++i) {
        const Rect16 r = layout::column(layout::row(cuts, 2, i / 3), 3, i % 3);
        ui::tile(c, r, { .icon = list[i].icon, .tile = list[i].tile, .title = list[i].title, .subtitle = list[i].sub }, ui::state(m.chrome.focus, uint8_t(WorkshopModel::tag_preload + i)));
    }
    ui::tab_bar(c, m.chrome);
    if (m.ask_sheet) {
        ui::sheet(screen, ui::SheetSize::small, m.sheet);
        const ui::Text answers[] = { ui::tr(N_("Yes")), ui::raw("Purger plus"), ui::tr(N_("Retry")) }; // les réponses de Prusa, mises en forme par l'écran
        for (uint8_t i = 0; i < std::size(answers); ++i) {
            ui::button(screen, ui::sheet_button(ui::SheetSize::small, i, 3), { .label = answers[i], .look = i ? ui::Look::raised : ui::Look::primary }, ui::state(m.chrome.focus, uint8_t(WorkshopModel::tag_sheet0 + i)));
        }
    }
}

WorkshopModel demo_workshop() {
    WorkshopModel m { .chrome = chrome_of(ui::raw("MMU"), true, 2), .slots = slots_of(false), .loaded = 1 };
    return m;
}

WorkshopModel demo_workshop_ask() {
    WorkshopModel m = demo_workshop();
    m.chrome.status = status_of(ui::Status::Kind::ask, "Chargement 2 \xC2\xB7 Couleur correcte ?");
    m.ask_sheet = true;
    m.sheet = { .tone = Tone::warning, .title = ui::raw("Chargement 2"), .text = ui::raw("La couleur est-elle correcte ?") };
    m.chrome.focus = WorkshopModel::tag_sheet0;
    return m;
}

} // namespace od3d::demo
