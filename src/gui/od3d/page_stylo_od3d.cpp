/// @file
#include "page_stylo_od3d.hpp"

#include <algorithm>
#include <cstdlib>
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
    enum class Ink : uint8_t {
        faint,
        muted,
        soft,
        strong,
        well,
        highlight, ///< la couleur donnée à pieces()
    };
    /// Une pièce d'un schéma : sa part de r (a, b, c, d), ses coins, sa couleur. En tables : un appel par pièce coûtait 45 octets
    struct Piece {
        int16_t a, b, c, d;
        uint8_t radius;
        Ink ink;
    };
    void pieces(ui::Canvas &c, Rect16 r, std::span<const Piece> list, Color highlight = {}) {
        const Color inks[] = { style::text_faint, style::text_muted, style::text_soft, style::text_strong, style::thumb_back, highlight };
        for (const Piece &i : list) {
            const Rect16 at = part(r, i.a, i.b, i.c, i.d);
            const Color color = inks[size_t(i.ink)];
            i.radius ? c.round(at, i.radius, color) : c.fill(at, color);
        }
    }
    constexpr int16_t at_x(Rect16 r, int a) {
        return int16_t(r.Left() + r.Width() * a / 1000);
    }
    constexpr int16_t at_y(Rect16 r, int b) {
        return int16_t(r.Top() + r.Height() * b / 1000);
    }

    /// La flèche du geste, dans sa position 0 ; elle avance de gap_s px par phase vers sa pointe
    struct Shaft {
        point_i16_t from;
        int16_t len;
        int8_t dx, dy; ///< un point vers la pointe
        /// Le point à along px de from vers la pointe, à side px de côté
        point_i16_t at(int along, int side = 0) const {
            return { int16_t(from.x + dx * along + dy * side), int16_t(from.y + dy * along + dx * side) };
        }
    };
    constexpr int16_t travel = 3 * style::gap_s; ///< phases 0 à 3
    constexpr int16_t arrow_w = 3, arrow_head = style::pad_s; ///< le trait, et ce que la pointe déborde de lui
    constexpr uint8_t glass = 80; ///< la vitre d'une porte en évidence : on voit dedans

    std::optional<Shaft> shaft(const M &m) {
        const Rect16 in = layout::inset(p::pic(m), style::pad);
        const auto upright = [](int16_t x, int16_t from, int16_t to) { return Shaft { { x, from }, int16_t(std::abs(to - from)), 0, int8_t(to < from ? -1 : 1) }; };
        switch (m.pic) {
        case M::Pic::bed_out: { // STY-05 : la base et la feuille sortent par l'avant
            const Plan pl = plan(in);
            return upright(pl.at(126, 0).x, pl.at(0, 150).y, pl.at(0, 60).y);
        }
        case M::Pic::base: { // la feuille glisse par l'avant jusqu'à la barre du haut
            const Plan pl = plan(in);
            return upright(pl.at(126, 0).x, pl.at(0, 40).y, pl.at(0, 110).y);
        }
        case M::Pic::pen_out: // le stylo sort par le haut
            return upright(at_x(in, 910), at_y(in, 760), at_y(in, 360));
        case M::Pic::push: // le doigt pousse la pointe vers le haut
            return upright(at_x(in, 810), at_y(in, 900), at_y(in, 700));
        case M::Pic::gravity: // le stylo glisse dans la bague jusqu'à la tôle
            return upright(at_x(in, 910), at_y(in, 300), at_y(in, 700));
        case M::Pic::plate: // la plaque monte jusqu'à la pointe (sur la CORE One, c'est le plateau qui bouge)
            return upright(at_x(in, 760), at_y(in, 880), at_y(in, 560));
        case M::Pic::screw: // la vis sort par l'avant
            return Shaft { { at_x(in, 650), at_y(in, 700) }, int16_t(in.Width() / 4), 1, 0 };
        default:
            return std::nullopt;
        }
    }

    void draw_arrow(ui::Canvas &c, const Shaft &a, uint8_t phase) {
        const int tail = phase * style::gap_s, tip = tail + a.len;
        c.line(a.at(tail), a.at(tip), arrow_w, style::accent);
        c.line(a.at(tip - arrow_head, arrow_head), a.at(tip), arrow_w, style::accent);
        c.line(a.at(tip - arrow_head, -arrow_head), a.at(tip), arrow_w, style::accent);
    }

    /// Vue de dessus : le plateau ; la base (cadre, socle, rond, poche, pions du fond) et la feuille A5 contre la barre
    void top_view(ui::Canvas &c, Rect16 r, const M &m) {
        const Plan pl = plan(r);
        c.round(pl.mm(0, 0, bed_w, bed_h), style::radius_small, style::secondary);
        if (m.pic == M::Pic::bed_out) { // plateau à vider (STY-05) : la place de la base, en contour, et la flèche qui la sort
            c.border(pl.mm(16.9f, 2, 205.9f, 223), 0, style::text_muted, style::line_w);
            return;
        }
        const Color hi = highlight(m);
        const Rect16 sheet = pl.mm(52.4f, 2, 200.4f, 212);
        c.fill(sheet, style::text_soft);
        if (m.pic == M::Pic::sheet) {
            c.border(sheet, 0, hi, style::border_w);
        }
        // En dixièmes de mm : barres gauche, du haut et droite, socle du rond
        static constexpr int16_t bars[][4] = {
            { 469, 620, 524, 2220 },
            { 469, 2120, 2059, 2230 },
            { 2004, 620, 2059, 2220 },
            { 269, 1220, 469, 1370 },
        };
        for (const auto &b : bars) {
            c.fill(pl.mm(b[0] / 10.f, b[1] / 10.f, b[2] / 10.f, b[3] / 10.f), style::text_muted);
        }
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

    /// La vis du stylo, de côté, dans un carré de side px dont at est le milieu du bord gauche : le filet, puis la tête large qu'on
    /// tourne à la main
    void pen_screw(ui::Canvas &c, point_i16_t at, int16_t side, Color color) {
        const Rect16 box(at.x, int16_t(at.y - side / 2), side, side);
        const int16_t head = int16_t(side / 3);
        const Rect16 thread = layout::before(layout::centered(box, side, int16_t(side / 2)), head, 0);
        c.fill(thread, color);
        for (int16_t x = int16_t(thread.Left() + style::gap_s - 1); x < thread.Right(); x += style::gap_s) {
            c.fill(Rect16(x, thread.Top(), 1, thread.Height()), style::thumb_back);
        }
        c.round(layout::right(box, head), style::ring, color);
    }
    constexpr int16_t screw_side = style::icon + style::ring; ///< à côté d'un stylo entier

    /// La tête, sa buse et la bague du stylo qu'elle porte, dans r (vues de côté ; l'avant de l'imprimante à droite)
    void head_side(ui::Canvas &c, Rect16 r, Color nozzle) {
        static constexpr Piece list[] = {
            { 60, 0, 480, 230, style::radius_small, Ink::faint },
            { 225, 230, 315, 320, 0, Ink::highlight }, // la buse
            { 250, 320, 290, 370, 0, Ink::highlight },
            { 480, 175, 560, 235, 0, Ink::muted }, // le bras
        };
        pieces(c, r, list, nozzle);
        c.border(part(r, 560, 110, 790, 300), style::radius_small, style::text_muted, style::border_w); // la bague
    }

    /// Le stylo vu de côté, dans la bague devant la buse : le dépassement sous la buse (15 à 25 mm), ou la flèche qui le sort
    void pen_view(ui::Canvas &c, Rect16 r, const M &m) {
        c.fill(part(r, 0, 950, 1000, 1000), style::text_faint); // la tôle
        const bool bare = m.pic == M::Pic::nozzle; // pas de stylo : la buse seule compte
        head_side(c, r, bare ? highlight(m) : style::text_muted);
        if (bare) {
            return;
        }
        const bool tip_only = m.pic == M::Pic::tip || m.pic == M::Pic::push;
        pen_screw(c, { at_x(r, 790), at_y(r, 205) }, screw_side, tip_only ? style::text_muted : style::accent);
        static constexpr Piece list[] = {
            { 615, 20, 735, 770, style::radius_small, Ink::soft }, // le stylo
            { 650, 770, 700, 840, 0, Ink::highlight }, // sa pointe
        };
        pieces(c, r, list, tip_only ? highlight(m) : style::text_strong);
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
        static constexpr Piece pocket[] = {
            { 0, 950, 1000, 1000, 0, Ink::faint }, // la tôle, fond de la poche
            { 0, 860, 60, 950, 0, Ink::muted }, // les murs de la poche
            { 940, 860, 1000, 950, 0, Ink::muted },
        };
        pieces(c, r, pocket);
        head_side(c, r, style::text_muted);
        pen_screw(c, { at_x(r, 790), at_y(r, 205) }, screw_side, style::accent);
        static constexpr Piece pen[] = {
            { 615, 140, 735, 880, style::radius_small, Ink::soft }, // le stylo, plus bas
            { 650, 880, 700, 950, 0, Ink::strong }, // sa pointe sur la tôle
        };
        pieces(c, r, pen);
        const int16_t nozzle = at_y(r, 370), floor = at_y(r, 950), x = at_x(r, 570);
        c.fill(Rect16(at_x(r, 290), nozzle, uint16_t(x - at_x(r, 290)), style::line_w), style::text_muted);
        c.fill(Rect16(int16_t(x - 1), nozzle, style::border_w, uint16_t(floor - nozzle)), style::text_muted);
        const int16_t lh = style::line_h(style::font_body);
        ui::label(c, Rect16(r.Left(), int16_t((nozzle + floor - lh) / 2), uint16_t(x - r.Left() - style::gap), lh), ui::raw("20 mm"), style::font_body, style::text_muted, Align_t::RightCenter());
    }

    /// E8 : la pointe au-dessus de la poche, vue de côté ; la plaque (tôle nue) entre les murs
    void plate_view(ui::Canvas &c, Rect16 r) {
        static constexpr Piece list[] = {
            { 0, 880, 1000, 1000, 0, Ink::faint }, // la tôle, fond de la poche
            { 40, 700, 140, 880, 0, Ink::muted }, // les murs de la poche
            { 860, 700, 960, 880, 0, Ink::muted },
            { 380, 880, 620, 905, 0, Ink::highlight }, // là où la pointe doit toucher
            { 440, 0, 560, 560, style::radius_small, Ink::soft }, // le stylo
            { 475, 560, 525, 640, 0, Ink::strong }, // sa pointe
        };
        pieces(c, r, list, style::accent);
    }

    /// Le porte-stylo de près, vu de côté : la tête, la bague, puis la vis, contre la porte fermée (screw_door) ou non. En
    /// évidence, la bague (holder) ou la vis
    void holder_view(ui::Canvas &c, Rect16 in, const M &m) {
        const bool holder = m.pic == M::Pic::holder;
        const Rect16 r = holder ? part(in, 180, 0, 1180, 1000) : in; // sans la vis, au milieu
        const Color hi = m.tone == style::Tone::ok ? style::accent : highlight(m); // « Tracé terminé » : la vis reste à retirer
        const Color ring = holder ? hi : style::text_muted;
        static constexpr Piece list[] = {
            { 0, 170, 330, 630, style::radius_small, Ink::faint }, // la tête
            { 110, 630, 220, 710, 0, Ink::muted }, // la buse
            { 140, 710, 190, 770, 0, Ink::muted },
            { 330, 270, 370, 570, 0, Ink::highlight }, // la plaque et le bras du porte-stylo
            { 370, 380, 420, 460, 0, Ink::highlight },
        };
        pieces(c, r, list, ring);
        c.border(part(r, 410, 300, 640, 540), style::radius_small, ring, style::gap_s); // la bague
        if (holder) {
            return;
        }
        pen_screw(c, { at_x(r, 640), at_y(r, 420) }, int16_t(r.Width() / 4), hi);
        if (m.pic == M::Pic::screw_door) {
            c.fill(part(r, 900, 0, 930, 1000), style::text_muted); // la porte, sa poignée dehors
            c.border(part(r, 915, 640, 1000, 820), style::ring, style::text_muted, arrow_w);
        }
    }

    /// L'imprimante vue de face : le caisson et son écran, dedans la tête sur son rail et le plateau. En évidence, la porte
    /// ouverte vers la gauche, ou fermée devant ; ou la tête qui va et vient (moving)
    void front_view(ui::Canvas &c, Rect16 in, const M &m) {
        const int16_t w = int16_t(in.Width() * 2 / 3);
        const Rect16 r = m.pic == M::Pic::door_open ? layout::right(in, w) : layout::centered(in, w, in.Height());
        const Rect16 bay = part(r, 80, 60, 920, 800);
        const Color hi = highlight(m);
        c.round(r, style::radius, style::text_faint); // le caisson
        static constexpr Piece list[] = {
            { 80, 60, 920, 800, style::ring, Ink::well }, // dedans : bay
            { 580, 860, 860, 940, style::ring, Ink::well }, // son écran
            { 80, 225, 920, 245, 0, Ink::faint }, // le rail
            { 390, 140, 610, 330, style::ring, Ink::muted }, // la tête
            { 460, 330, 540, 380, 0, Ink::muted },
            { 200, 640, 800, 670, 0, Ink::faint }, // le plateau
        };
        pieces(c, r, list);
        if (m.pic == M::Pic::moving) {
            for (const int8_t side : { -1, 1 }) {
                draw_arrow(c, { { at_x(r, 500 + side * 170), at_y(r, 235) }, style::icon, side, 0 }, 0);
            }
        } else if (m.pic == M::Pic::door_closed) {
            c.fill(bay, hi, glass);
            c.border(bay, style::ring, hi, arrow_w);
            c.round(part(r, 800, 380, 840, 520), style::ring, hi); // la poignée
        } else { // le battant vu de biais : le bord libre, plus près de nous, plus bas
            const point_i16_t a { bay.Left(), bay.Top() }, d { bay.Left(), int16_t(bay.Bottom()) };
            const point_i16_t b { int16_t(in.Left() + style::gap_s), int16_t(a.y + style::pad_min) }, e { b.x, int16_t(d.y + 2 * style::pad) };
            for (int16_t x = b.x; x < a.x; ++x) {
                const auto edge = [&](int16_t free, int16_t hinge) { return int16_t(free + (hinge - free) * (x - b.x) / (a.x - b.x)); };
                c.fill(Rect16(x, edge(b.y, a.y), 1, uint16_t(edge(e.y, d.y) - edge(b.y, a.y))), hi, glass);
            }
            c.line(a, b, arrow_w, hi);
            c.line(b, e, arrow_w, hi);
            c.line(e, d, arrow_w, hi);
            c.line(d, a, arrow_w, hi);
            c.line({ int16_t(b.x + style::pad_s), at_y(r, 420) }, { int16_t(b.x + style::pad_s), at_y(r, 560) }, arrow_w, hi); // la poignée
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
        ui::body(c, r, ui::Look::well);
        const Rect16 in = layout::inset(r, style::pad);
        switch (m.pic) {
        case M::Pic::none:
            break;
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
        case M::Pic::holder:
        case M::Pic::screw:
        case M::Pic::screw_door:
            holder_view(c, in, m);
            break;
        case M::Pic::door_open:
        case M::Pic::door_closed:
        case M::Pic::moving:
            front_view(c, in, m);
            break;
        }
        if (const std::optional<Shaft> a = shaft(m)) {
            draw_arrow(c, *a, m.phase);
        }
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
        ui::body(c, p::square, ui::Look::card);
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
    size_t n = end ? size_t(end - full) : std::strlen(full);
    n -= n && full[n - 1] == '.'; // comme tous nos titres
    copy(title, full, n);
    copy(text, rest ? rest : "", rest ? std::strlen(rest) : 0);
}

void stylo_page::even(const M &m, std::span<char> title, std::span<char> text) {
    const uint16_t width = lines_zone(m).Width();
    // La consigne passe à la ligne après « . » ou « : », sauf si cela en coûte une de plus
    for (char *from = text.data(), *p = from; *p; ++p) {
        if (*p == '\n') {
            from = p + 1;
        } else if (*p == ' ' && p > from && std::strchr(".:?", p[-1])) {
            const std::string_view all(from, std::strcspn(from, "\n")), head(from, size_t(p - from));
            if (ui::line_count(head, width) + ui::line_count(all.substr(head.size() + 1), width) <= ui::line_count(all, width)) {
                *p = '\n';
                from = p + 1;
            }
        }
    }
    const auto cut = [width](char *s, style::FontRole f) {
        while (*s) {
            const std::string_view sentence(s, std::strcspn(s, "\n"));
            const int narrow = text::balanced(sentence, width, f);
            for (size_t at = 0; at < sentence.size();) {
                const text::Line l = text::next_line(sentence, at, narrow, f);
                if (l.next < sentence.size()) {
                    s[l.end] = '\n';
                }
                at = l.next;
            }
            s += sentence.size();
            s += *s == '\n';
        }
    };
    cut(title.data(), style::font_title);
    cut(text.data(), style::font_body);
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
    const auto dot = [&a](int along) { return Rect16(a->at(along).x, a->at(along).y, 1, 1); };
    return layout::inset(layout::join(dot(0), dot(a->len + travel)), -(arrow_head + arrow_w));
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
        // Le plateau, pas « Z+ / Z− » (essai du 11/12 : Z+ fait baisser le plateau) : en haut, il monte vers la pointe
        move::bed_key(c, p::target(m, M::tag_bed_up), true, st(M::tag_bed_up));
        move::bed_key(c, p::target(m, M::tag_bed_down), false, st(M::tag_bed_down));
        static constexpr const char *step_labels[] = { "5 mm", "1 mm", "0.1 mm" };
        for (uint8_t i = 0; i < std::size(step_labels); ++i) {
            const uint8_t tag = uint8_t(M::tag_step0 + i);
            ui::button(c, p::step(i), ui::raw(step_labels[i]), i == m.step ? ui::Look::selected : ui::Look::card, st(tag));
        }
    } else if (m.settings) {
        ui::button(c, p::mode(m), m.mode, ui::Look::raised, st(M::tag_mode));
        if (m.sensor) {
            sign(c, p::less, false, st(M::tag_less));
            ui::label(c, p::threshold, m.threshold, style::font_body, style::text, Align_t::Center());
            sign(c, p::more, true, st(M::tag_more));
        }
    }
    if (const Rect16 card = p::force(m); !m.force.empty() && c.touches(card)) {
        const ui::Skin skin = ui::body(c, card, ui::Look::card);
        const bool by_hand = m.layout != M::Layout::guide;
        ui::value_lines(c, by_hand ? layout::column(card, 2, 0, 0) : card, { .label = ui::tr(N_("Pressure")), .value = m.force }, skin, true);
        if (by_hand) {
            const Rect16 right = layout::column(card, 2, 1, 0);
            c.fill(Rect16(right.Left(), int16_t(right.Top() + style::pad_s), style::line_w, uint16_t(right.Height() - 2 * style::pad_s)), style::line);
            ui::value_lines(c, right, { .label = ui::tr(N_("Height")), .value = ui::raw(m.z) }, skin, true);
        }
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
