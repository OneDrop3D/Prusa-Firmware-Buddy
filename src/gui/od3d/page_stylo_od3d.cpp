/// @file
#include "page_stylo_od3d.hpp"

#include <algorithm>
#include <cstring>
#include <optional>

namespace od3d {

namespace {

    using M = StyloModel;
    namespace p = stylo_page;

    /// La couleur de ce que le schéma montre en évidence : l'accent, ou le ton d'un refus
    Color highlight(const M &m) {
        return m.tone == style::Tone::neutral ? style::accent : style::tone_color(m.tone);
    }

    // style-debut: schémas du guide, à l'échelle de la base (vue de dessus : mm de la machine, base du 11/12 au soir,
    // doc/od3d/STYLO.md §1.7, rond en (31,9 ; 127)) ou en millièmes du puits (vues de côté) ; une flèche qui avance
    // montre le geste demandé

    /// Vue de dessus du plateau (250 × 220 mm), le fond (Y 220) en haut
    struct Plan {
        float x0, y0; ///< le coin avant gauche (0 ; 0 mm), en px
        float s; ///< px par mm
        Rect16 mm(float a, float b, float c, float d) const {
            const int16_t l = int16_t(x0 + a * s + 0.5f), t = int16_t(y0 - d * s + 0.5f);
            return Rect16::fromLTRB(l, t, std::max<int16_t>(int16_t(x0 + c * s + 0.5f), int16_t(l + 1)), std::max<int16_t>(int16_t(y0 - b * s + 0.5f), int16_t(t + 1)));
        }
        point_i16_t at(float x, float y) const {
            return { int16_t(x0 + x * s + 0.5f), int16_t(y0 - y * s + 0.5f) };
        }
    };
    constexpr float bed_w = 250, bed_h = 220;
    Plan plan(Rect16 r) {
        const float s = std::min(r.Width() / bed_w, r.Height() / bed_h);
        return { r.Left() + (r.Width() - bed_w * s) / 2, r.Top() + (r.Height() + bed_h * s) / 2, s };
    }

    /// Une part de r en millièmes
    constexpr Rect16 part(Rect16 r, int a, int b, int c, int d) {
        return Rect16::fromLTRB(int16_t(r.Left() + r.Width() * a / 1000), int16_t(r.Top() + r.Height() * b / 1000), int16_t(r.Left() + r.Width() * c / 1000), int16_t(r.Top() + r.Height() * d / 1000));
    }
    constexpr int16_t at_x(Rect16 r, int a) {
        return int16_t(r.Left() + r.Width() * a / 1000);
    }
    constexpr int16_t at_y(Rect16 r, int b) {
        return int16_t(r.Top() + r.Height() * b / 1000);
    }

    /// La flèche du geste, dans sa position 0 ; elle avance de gap_s px par phase vers sa pointe
    struct Shaft {
        int16_t x, from, to; ///< le trait, de from à la pointe to
    };
    constexpr int16_t travel = 3 * style::gap_s; ///< phases 0 à 3

    std::optional<Shaft> shaft(const M &m) {
        const Rect16 in = layout::inset(p::pic(m), style::pad);
        switch (m.pic) {
        case M::Pic::bed_out: { // STY-05 : la base et la feuille sortent par l'avant
            const Plan pl = plan(in);
            return Shaft { pl.at(126, 0).x, pl.at(0, 150).y, pl.at(0, 60).y };
        }
        case M::Pic::base: { // la feuille glisse par l'avant jusqu'à la barre du haut
            const Plan pl = plan(in);
            return Shaft { pl.at(126, 0).x, pl.at(0, 40).y, pl.at(0, 110).y };
        }
        case M::Pic::pen_out: // le stylo sort par le haut
            return Shaft { at_x(in, 910), at_y(in, 760), at_y(in, 360) };
        case M::Pic::push: // le doigt pousse la pointe vers le haut
            return Shaft { at_x(in, 810), at_y(in, 940), at_y(in, 740) };
        case M::Pic::gravity: // le stylo glisse dans la bague jusqu'à la tôle
            return Shaft { at_x(in, 910), at_y(in, 300), at_y(in, 700) };
        case M::Pic::plate: // la plaque monte jusqu'à la pointe (sur la CORE One, c'est le plateau qui bouge)
            return Shaft { at_x(in, 760), at_y(in, 880), at_y(in, 560) };
        default:
            return std::nullopt;
        }
    }

    void draw_arrow(ui::Canvas &c, const M &m) {
        const std::optional<Shaft> a = shaft(m);
        if (!a) {
            return;
        }
        const int16_t dir = a->to < a->from ? -1 : 1;
        const int16_t d = int16_t(dir * m.phase * style::gap_s);
        const int16_t y0 = int16_t(std::min(a->from, a->to) + d), y1 = int16_t(std::max(a->from, a->to) + d);
        c.fill(Rect16(int16_t(a->x - 1), y0, style::border_w, uint16_t(y1 - y0)), style::accent);
        move::chevron(c, { a->x, int16_t(a->to + d + dir * 3) }, dir < 0 ? move::Arrow::up : move::Arrow::down, style::accent);
    }

    /// Vue de dessus : le plateau ; la base (cadre, socle, rond, poche, pions du fond) et la feuille A5 contre la barre
    void top_view(ui::Canvas &c, Rect16 r, const M &m) {
        const Plan pl = plan(r);
        c.round(pl.mm(0, 0, bed_w, bed_h), style::radius_small, style::secondary);
        if (m.pic == M::Pic::bed_out) { // plateau à vider (STY-05) : la place de la base, en contour, et la flèche qui la sort
            c.border(pl.mm(16.9f, 2, 205.9f, 223), 0, style::text_muted, style::line_w);
            return;
        }
        if (m.pic == M::Pic::bed) {
            return; // plateau vide
        }
        const Color hi = highlight(m);
        const Rect16 sheet = pl.mm(52.4f, 2, 200.4f, 212);
        c.fill(sheet, style::text_soft);
        if (m.pic == M::Pic::sheet) {
            c.border(sheet, 0, hi, style::border_w);
        }
        c.fill(pl.mm(46.9f, 62, 52.4f, 222), style::text_muted); // barre gauche
        c.fill(pl.mm(46.9f, 212, 205.9f, 223), style::text_muted); // barre du haut
        c.fill(pl.mm(200.4f, 62, 205.9f, 222), style::text_muted); // barre droite
        c.fill(pl.mm(26.9f, 122, 46.9f, 137), style::text_muted); // socle du rond
        const Rect16 pocket = pl.mm(18.9f, 139, 46.9f, 195);
        if (m.pic == M::Pic::pocket) {
            c.fill(pocket, hi, 96);
            c.border(pocket, 0, hi, style::border_w);
        } else {
            c.border(pocket, 0, style::text_muted, style::line_w);
        }
        const point_i16_t o = pl.at(31.9f, 127);
        const int16_t d = std::max<int16_t>(int16_t(10 * pl.s), style::icon - 4); // plus grand qu'à l'échelle : on le voit
        const Rect16 disc = layout::centered(Rect16(o.x, o.y, 1, 1), d, d);
        if (m.pic == M::Pic::disc) {
            const Rect16 ring = layout::inset(disc, -4);
            c.border(ring, style::pill(ring.Height()), hi, style::border_w);
        }
        c.round(disc, style::pill(d), m.pic == M::Pic::disc ? hi : style::text_strong);
        for (const float x : { 55.f, 195.f }) { // les deux pions du fond, sous les trous de la barre
            const point_i16_t pin = pl.at(x, 220.5f);
            c.round(layout::centered(Rect16(pin.x, pin.y, 1, 1), style::dot, style::dot), style::pill(style::dot), m.pic == M::Pic::base ? style::accent : style::text_faint);
        }
    }

    /// Le stylo vu de côté, dans la bague devant la buse : le dépassement sous la buse (15 à 25 mm), ou la flèche qui le sort
    void pen_view(ui::Canvas &c, Rect16 r, const M &m) {
        c.fill(part(r, 0, 950, 1000, 1000), style::secondary); // la tôle
        c.round(part(r, 60, 0, 480, 230), style::radius_small, style::text_faint); // la tête
        const bool bare = m.pic == M::Pic::nozzle; // pas de stylo : la buse seule compte
        c.fill(part(r, 225, 230, 315, 320), bare ? highlight(m) : style::text_muted); // la buse
        c.fill(part(r, 250, 320, 290, 370), bare ? highlight(m) : style::text_muted);
        c.border(part(r, 560, 110, 790, 300), style::radius_small, style::text_muted, style::border_w); // la bague
        if (bare) {
            return;
        }
        const bool tip_only = m.pic == M::Pic::tip || m.pic == M::Pic::push;
        c.fill(part(r, 790, 180, 880, 230), tip_only ? style::text_muted : style::accent); // la vis qui serre le stylo
        c.round(part(r, 615, 20, 735, 770), style::radius_small, style::text_soft); // le stylo
        c.fill(part(r, 650, 770, 700, 840), tip_only ? highlight(m) : style::text_strong); // sa pointe
        if (m.pic != M::Pic::pen) {
            return;
        }
        const Color line = m.tone == style::Tone::neutral ? style::text_muted : style::tone_color(m.tone);
        const int16_t nozzle = at_y(r, 370), tip = at_y(r, 840), x = at_x(r, 570);
        c.fill(Rect16(at_x(r, 290), nozzle, uint16_t(x - at_x(r, 290)), style::line_w), line);
        c.fill(Rect16(x, int16_t(tip - 1), uint16_t(at_x(r, 650) - x), style::line_w), line);
        c.fill(Rect16(int16_t(x - 1), nozzle, style::border_w, uint16_t(tip - nozzle)), line);
        const int16_t lh = style::line_h(style::font_body);
        ui::label(c, Rect16(r.Left(), int16_t((nozzle + tip - lh) / 2), uint16_t(x - r.Left() - style::gap), lh), ui::raw("15-25 mm"), style::font_body, line, Align_t::RightCenter());
    }

    /// Calage par gravité : la buse à 20 mm de la tôle, au-dessus de la poche ; le stylo glissé dans la bague touche la tôle,
    /// la vis (accent) se desserre puis se resserre
    void gravity_view(ui::Canvas &c, Rect16 r) {
        c.fill(part(r, 0, 950, 1000, 1000), style::secondary); // la tôle, fond de la poche
        c.fill(part(r, 0, 860, 60, 950), style::text_muted); // les murs de la poche
        c.fill(part(r, 940, 860, 1000, 950), style::text_muted);
        c.round(part(r, 60, 0, 480, 230), style::radius_small, style::text_faint); // la tête
        c.fill(part(r, 225, 230, 315, 320), style::text_muted); // la buse
        c.fill(part(r, 250, 320, 290, 370), style::text_muted);
        c.border(part(r, 560, 110, 790, 300), style::radius_small, style::text_muted, style::border_w); // la bague
        c.fill(part(r, 790, 180, 880, 230), style::accent); // la vis
        c.round(part(r, 615, 140, 735, 880), style::radius_small, style::text_soft); // le stylo, plus bas
        c.fill(part(r, 650, 880, 700, 950), style::text_strong); // sa pointe sur la tôle
        const int16_t nozzle = at_y(r, 370), floor = at_y(r, 950), x = at_x(r, 570);
        c.fill(Rect16(at_x(r, 290), nozzle, uint16_t(x - at_x(r, 290)), style::line_w), style::text_muted);
        c.fill(Rect16(int16_t(x - 1), nozzle, style::border_w, uint16_t(floor - nozzle)), style::text_muted);
        const int16_t lh = style::line_h(style::font_body);
        ui::label(c, Rect16(r.Left(), int16_t((nozzle + floor - lh) / 2), uint16_t(x - r.Left() - style::gap), lh), ui::raw("20 mm"), style::font_body, style::text_muted, Align_t::RightCenter());
    }

    /// E8 : la pointe au-dessus de la poche, vue de côté ; la plaque (tôle nue) entre les murs
    void plate_view(ui::Canvas &c, Rect16 r) {
        c.fill(part(r, 0, 880, 1000, 1000), style::secondary); // la tôle, fond de la poche
        c.fill(part(r, 40, 700, 140, 880), style::text_muted); // les murs de la poche
        c.fill(part(r, 860, 700, 960, 880), style::text_muted);
        c.fill(part(r, 380, 880, 620, 905), style::accent); // là où la pointe doit toucher
        c.round(part(r, 440, 0, 560, 560), style::radius_small, style::text_soft); // le stylo
        c.fill(part(r, 475, 560, 525, 640), style::text_strong); // sa pointe
    }

    /// L'imprimante vue de dessus : la tête et le porte-stylo qui dépasse devant ; la porte rabattue (ouverte) ou en
    /// travers (fermée, le porte-stylo la touche)
    void door_view(ui::Canvas &c, Rect16 r, const M &m) {
        c.border(part(r, 120, 40, 880, 760), style::radius_small, style::text_muted, style::border_w);
        c.fill(part(r, 410, 320, 590, 470), style::text_faint); // la tête
        const bool moving = m.pic == M::Pic::moving;
        c.fill(part(r, 470, 470, 530, 840), moving ? style::text_muted : highlight(m)); // le porte-stylo
        if (moving) { // la tête va et vient
            const int16_t y = at_y(r, 395);
            move::chevron(c, { at_x(r, 330), y }, move::Arrow::left, style::accent);
            move::chevron(c, { at_x(r, 670), y }, move::Arrow::right, style::accent);
        }
        if (m.pic == M::Pic::door_closed) {
            c.fill(part(r, 120, 760, 880, 810), m.tone == style::Tone::neutral ? style::text_muted : style::tone_color(m.tone));
        } else { // ouverte : en biais depuis le coin avant gauche
            const int16_t x0 = at_x(r, 120), y0 = at_y(r, 760), n = int16_t(r.Height() * 220 / 1000);
            for (int16_t k = 0; k < n; ++k) {
                c.fill(Rect16(int16_t(x0 - k * 2 / 3 - 3), int16_t(y0 + k), 6, 1), style::text_muted);
            }
        }
    }

    /// Le stylo couché : pointe à gauche, corps, capuchon à droite, dans un rectangle de proportions 4 : 1
    void pen_lying(ui::Canvas &c, Rect16 r, std::optional<Color> colour) {
        const Rect16 box = layout::centered(r, std::min<int16_t>(r.Width(), int16_t(r.Height() * 4)), std::min<int16_t>(r.Height(), int16_t(r.Width() / 4)));
        c.fill(part(box, 0, 440, 60, 560), style::text_strong); // la pointe
        c.fill(part(box, 60, 340, 160, 660), style::text_muted);
        c.round(part(box, 160, 200, 760, 800), style::pill(part(box, 160, 200, 760, 800).Height()), style::text_soft); // le corps
        const Rect16 cap = part(box, 760, 120, 1000, 880);
        c.round(cap, style::pill(cap.Height()), colour.value_or(style::text_muted));
        c.border(cap, style::pill(cap.Height()), style::text_muted, style::line_w); // un capuchon noir se voit sur le fond sombre
    }
    // style-fin

    void picture(ui::Canvas &c, const M &m) {
        const Rect16 r = p::pic(m);
        if (m.pic == M::Pic::none || !c.touches(r)) {
            return;
        }
        ui::body(c, r, ui::skin(ui::Look::well, {}, c.ground()));
        const Rect16 in = layout::inset(r, style::pad);
        switch (m.pic) {
        case M::Pic::none:
            break;
        case M::Pic::bed:
        case M::Pic::bed_out:
        case M::Pic::base:
        case M::Pic::sheet:
        case M::Pic::disc:
        case M::Pic::pocket:
            top_view(c, in, m);
            break;
        case M::Pic::pen:
        case M::Pic::pen_out:
        case M::Pic::tip:
        case M::Pic::push:
        case M::Pic::nozzle:
            pen_view(c, in, m);
            break;
        case M::Pic::plate:
            plate_view(c, in);
            break;
        case M::Pic::gravity:
            gravity_view(c, in);
            break;
        case M::Pic::door_open:
        case M::Pic::door_closed:
        case M::Pic::moving:
            door_view(c, in, m);
            break;
        }
        draw_arrow(c, m);
    }

    /// Devant le titre : l'icône du ton, l'anneau d'attente, ou la pastille de la couleur du stylo
    void marker(ui::Canvas &c, const M &m) {
        const Rect16 r = p::marker(m);
        if (m.marker == M::Marker::none || !c.touches(r)) {
            return;
        }
        const Rect16 icon = layout::centered(r, style::icon, style::icon);
        switch (m.marker) {
        case M::Marker::none:
            break;
        case M::Marker::tone:
            ui::tone_icon(c, { icon.Left(), icon.Top() }, m.tone);
            break;
        case M::Marker::spinner:
            ui::spinner(c, icon, m.chrome.spin);
            break;
        case M::Marker::pen:
            c.round(icon, style::pill(icon.Height()), m.pen);
            c.border(icon, style::pill(icon.Height()), style::text_muted, style::line_w); // un stylo noir se voit sur le fond sombre
            break;
        }
    }

    /// « − » et « + », tracés : au milieu de leur rond, où la police ne les pose pas
    void sign(ui::Canvas &c, Rect16 r, bool plus, ui::State st) {
        if (!c.touches(r)) {
            return;
        }
        ui::button(c, r, { .disc = true }, st);
        const Color fg = ui::skin(ui::Look::raised, st, c.ground()).fg;
        constexpr int16_t long_side = style::icon - style::ring;
        c.fill(layout::centered(r, long_side, style::border_w), fg);
        if (plus) {
            c.fill(layout::centered(r, style::border_w, long_side), fg);
        }
    }

    constexpr uint8_t middle_cell = 4; ///< le milieu de la croix de « Déplacer » (son origine XY)

    /// La croix de « Déplacer » : X et Y, le rond au milieu (la cible)
    void cross(ui::Canvas &c, const M &m) {
        if (!c.touches(p::square)) {
            return;
        }
        ui::body(c, p::square, ui::skin(ui::Look::card, {}, c.ground()));
        using move::Arrow;
        constexpr Arrow arrows[] = { Arrow::up, Arrow::left, Arrow::right, Arrow::down };
        constexpr const char *labels[] = { "Y+", "X-", "X+", "Y-" };
        for (uint8_t tag = M::tag_y_plus; tag <= M::tag_y_minus; ++tag) { // la croix entière (H12-1 : Y+ est la première)
            move::arrow_key(c, p::target(m, tag), arrows[tag], ui::raw(labels[tag]), tag == M::tag_y_minus, ui::state(m.chrome.focus, tag, p::lit(m, tag)));
        }
        const Rect16 middle = move::cross_key(middle_cell);
        const Rect16 ring = layout::centered(middle, style::icon_tile + style::gap, style::icon_tile + style::gap);
        c.border(ring, style::pill(ring.Height()), style::accent, style::border_w);
        const Rect16 disc = layout::centered(middle, style::icon, style::icon);
        c.round(disc, style::pill(disc.Height()), style::accent);
    }

    void path_band(ui::Canvas &c, const M &m) {
        if (m.stage == M::Stage::none || !c.touches(p::path)) {
            return;
        }
        using Mark = ui::StepSpec::Mark;
        std::array<ui::StepSpec, 4> steps { { { ui::tr(N_("Bed")) }, { ui::tr(N_("Pen")) }, { ui::tr(N_("Setting")) }, { ui::tr(N_("Drawing")) } } };
        const uint8_t now = uint8_t(uint8_t(m.stage) - uint8_t(M::Stage::bed));
        for (uint8_t i = 0; i < steps.size(); ++i) {
            steps[i].mark = i < now ? Mark::done : i == now ? Mark::current
                                                            : Mark::todo;
        }
        ui::step_band(c, p::path, steps);
    }

} // namespace

void stylo_page::split(const char *full, std::span<char> title, std::span<char> text) {
    const auto copy = [](std::span<char> out, const char *s, size_t n) {
        n = std::min(n, out.size() - 1);
        std::memcpy(out.data(), s, n);
        out[n] = '\0';
    };
    const char *end = std::strchr(full, '\n');
    const char *rest = end ? end + 1 : nullptr;
    if (!end) {
        if (const char *sentence = std::strstr(full, ". ")) { // « Le stylo dépasse trop. Remontez-le. »
            end = sentence + 1;
            rest = sentence + 2;
        }
    }
    copy(title, full, end ? size_t(end - full) : std::strlen(full));
    copy(text, rest ? rest : "", rest ? std::strlen(rest) : 0);
}

void stylo_page::picto(ui::Canvas &c, Rect16 r, std::optional<Color> colour) {
    if (c.touches(r)) {
        pen_lying(c, layout::inset(r, style::gap_s), colour);
    }
}

stylo_page::Words stylo_page::words(const M &m) {
    const Rect16 zone = lines_zone(m);
    const auto height = [&](std::string_view s, style::FontRole f, int most) {
        int n = 0;
        for (size_t at = 0; at < s.size() && n < most; ++n) {
            at = text::next_line(s, at, zone.Width(), f).next;
        }
        return n * style::line_h(f);
    };
    const int title_h = height(m.title, style::font_title, title_lines), text_h = height(m.text, style::font_body, UINT8_MAX);
    const int h = title_h + (text_h ? style::gap_s + text_h : 0);
    const int down = m.layout == M::Layout::guide ? std::max(0, (zone.Height() - h) / 2) : 0;
    return { int16_t(zone.Top() + down), int16_t(title_h) };
}

Rect16 stylo_page::marker(const M &m) {
    return Rect16(text_zone(m).Left(), words(m).top, style::icon, style::line_h(style::font_title));
}

Rect16 stylo_page::arrow(const M &m) {
    const std::optional<Shaft> a = shaft(m);
    if (!a) {
        return {};
    }
    const int16_t chevron = style::icon; // le chevron déborde du trait de 7 px de part et d'autre
    const int16_t y0 = int16_t(std::min(a->from, a->to) - travel - chevron), y1 = int16_t(std::max(a->from, a->to) + travel + chevron);
    return Rect16(int16_t(a->x - chevron / 2), y0, uint16_t(chevron), uint16_t(y1 - y0));
}

void draw_stylo(ui::Canvas &c, const StyloModel &m) {
    c.background(ui::Ground::page);
    const auto st = [&](uint8_t tag) { return ui::state(m.chrome.focus, tag, p::lit(m, tag)); };

    if (m.layout == M::Layout::cross) {
        cross(c, m);
    } else {
        picture(c, m);
    }
    if (m.layout != M::Layout::guide) {
        ui::label(c, move::value_line(0), ui::raw(m.z), style::font_body, style::text_muted, Align_t::Center());
        // Le plateau, pas « Z+ / Z− » (essai du 11/12 : Z+ fait baisser le plateau) : en haut, il monte vers la pointe
        move::bed_key(c, p::target(m, M::tag_bed_up), true, st(M::tag_bed_up));
        move::bed_key(c, p::target(m, M::tag_bed_down), false, st(M::tag_bed_down));
        static constexpr const char *step_labels[] = { "5 mm", "1 mm", "0.1 mm" };
        for (uint8_t i = 0; i < std::size(step_labels); ++i) {
            const uint8_t tag = uint8_t(M::tag_step0 + i);
            ui::button(c, p::step(i), { .label = ui::raw(step_labels[i]), .look = i == m.step ? ui::Look::selected : ui::Look::card }, st(tag));
        }
    } else if (m.settings) {
        ui::button(c, p::mode(m), { .label = m.mode }, st(M::tag_mode));
        if (m.sensor) {
            sign(c, p::less, false, st(M::tag_less));
            ui::label(c, p::threshold, m.threshold, style::font_body, style::text, Align_t::Center());
            sign(c, p::more, true, st(M::tag_more));
        }
    }
    if (!m.force.empty()) {
        ui::value(c, p::force(m), { .label = ui::tr(N_("Pressure")), .value = m.force }, {});
    }

    if (const Rect16 all = p::text_zone(m); c.touches(all)) {
        marker(c, m);
        const p::Words words = p::words(m);
        const Rect16 lines = layout::below(p::lines_zone(m), int16_t(words.top - all.Top()), 0);
        ui::paragraph(c, layout::top(lines, words.title_h), ui::raw(m.title), style::font_title, style::text_strong);
        ui::paragraph(c, layout::below(lines, words.title_h, style::gap_s), ui::raw(m.text), style::font_body, style::text);
    }

    path_band(c, m);
    for (uint8_t i = 0; i < m.buttons.size(); ++i) {
        if (!m.buttons[i].label.empty()) {
            ui::button(c, p::foot(m, i), m.buttons[i], st(uint8_t(M::tag_foot0 + i)));
        }
    }
}

} // namespace od3d
