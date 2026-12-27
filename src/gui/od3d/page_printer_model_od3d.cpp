/// @file
#include "page_printer_model_od3d.hpp"
#include "motion_od3d.hpp"

#include <cmath> // style: std::sqrt, une onde

namespace od3d {

namespace {
    namespace p = printer_model_page;
    using Tag = PrinterModelModel::Tag;

    // style-debut: la machine, dessinée dans une grille de 75 × 100
    struct Grid {
        Rect16 box;
        int16_t x(int u) const { return int16_t(box.Left() + u * box.Width() / 75); }
        int16_t y(int v) const { return int16_t(box.Top() + v * box.Height() / 100); }
        Rect16 rect(int u0, int v0, int u1, int v1) const { return Rect16::fromLTRB(x(u0), y(v0), x(u1), y(v1)); }
    };

    /// Un trait droit : ses points, pas leur milieu (deux traits voisins gardent la même épaisseur)
    void rod(ui::Canvas &c, Rect16 r, Color color) {
        c.round(r, uint8_t(std::min<int>(r.Width(), r.Height()) / 2), color);
    }

    /// La machine de face ; on : les pièces montées, à l'accent ; les autres se devinent ; hot : celle qui s'enclenche, dans glow
    void machine(ui::Canvas &c, Rect16 box, uint8_t on, Color stroke, MachinePart hot = MachinePart::count, Color glow = {}) {
        if (!c.touches(box)) {
            return;
        }
        const Grid g { box };
        const uint8_t w = box.Width() > 120 ? 3 : 2; // épaisseur des traits
        const auto tint = [=](MachinePart part) { return part == hot ? glow : on >> uint8_t(part) & 1 ? style::accent
                                                                                                      : style::line; };

        // Les volets de l'aération, sur le toit
        for (int i = 0; i < 4; ++i) {
            c.line({ g.x(23 + 8 * i), g.y(6) }, { g.x(28 + 8 * i), g.y(1) }, w, tint(MachinePart::vent));
        }
        // La coque, ses pieds, l'écran et sa molette
        c.round(g.rect(9, 94, 19, 100), w, stroke);
        c.round(g.rect(56, 94, 66, 100), w, stroke);
        const Rect16 shell = g.rect(0, 8, 75, 97);
        c.round(shell, style::radius_small, style::secondary);
        c.border(shell, style::radius_small, stroke, w);
        c.round(g.rect(40, 13, 60, 23), w, style::tab_bar);
        c.round(g.rect(64, 15, 69, 21), style::radius_small, stroke);
        // Derrière la vitre : les tiges, le plateau et une pièce, la tête
        c.round(g.rect(6, 27, 69, 91), style::radius_small, style::tab_bar);
        rod(c, Rect16(g.x(13), g.y(44), w, uint16_t(g.y(87) - g.y(44))), style::line);
        rod(c, Rect16(int16_t(g.x(62) - w), g.y(44), w, uint16_t(g.y(87) - g.y(44))), style::line);
        c.round(g.rect(31, 60, 44, 72), w, style::tile);
        c.round(g.rect(15, 72, 60, 75), w / 2, stroke);
        c.round(g.rect(33, 33, 42, 43), w, stroke);
        c.round(g.rect(36, 42, 39, 47), w / 2, stroke);
        // Les courroies : deux poulies et leurs deux brins, derrière la tête
        const Color belts = tint(MachinePart::belts);
        for (const int v : { 32, 37 }) {
            rod(c, Rect16(g.x(13), g.y(v), uint16_t(g.x(33) - g.x(13)), uint16_t(w - 1)), belts);
            rod(c, Rect16(g.x(42), g.y(v), uint16_t(g.x(62) - g.x(42)), uint16_t(w - 1)), belts);
        }
        const uint16_t d = uint16_t(g.y(37) + w - 1 - g.y(32));
        c.border(Rect16(int16_t(g.x(13) - d / 2), g.y(32), d, d), style::radius_small, belts, w);
        c.border(Rect16(int16_t(g.x(62) - d / 2), g.y(32), d, d), style::radius_small, belts, w);
        // Les joints de dilatation, entre le plateau et ses tiges
        const Color joints = tint(MachinePart::joints);
        c.round(g.rect(10, 68, 16, 79), w, joints);
        c.round(g.rect(59, 68, 65, 79), w, joints);
        // La brosse, au bout du plateau
        const Color brush = tint(MachinePart::brush);
        c.round(g.rect(48, 69, 57, 72), 1, brush);
        for (const int u : { 48, 51, 54 }) {
            rod(c, Rect16(int16_t(g.x(u) + 1), g.y(63), uint16_t(w - 1), uint16_t(g.y(70) - g.y(63))), brush);
        }
    }
    // style-fin

    const char *part_text(MachinePart part) {
        switch (part) {
        case MachinePart::belts:
            return N_("1.5GT belts\nSmoother walls");
        case MachinePart::joints:
            return N_("Gen 2 joints\nFaster start");
        case MachinePart::brush:
            return N_("Prusa brush\nClean nozzle at start");
        default:
            return N_("Automatic vent\nOpened by the head");
        }
    }

    // style-debut: la fin, dans les cotes de la grande machine
    /// Un cercle autour de la machine, vu dans r : deux bords par rangée. ui::Canvas::border calculait chaque point du coin : trois
    /// ondes prenaient 100 ms par image, et le final sautait à sa fin (motion::late_ms)
    void wave(ui::Canvas &c, Rect16 r, int side, int radius, int width, Color color) {
        const Rect16 band = r.Intersection(c.clip());
        const int cx = p::pass_machine.Left() + p::pass_machine.Width() / 2, cy = r.Top() + r.Height() / 2;
        for (int y = band.Top(); y < band.Top() + band.Height(); ++y) {
            const int inside = radius * radius - (y - cy) * (y - cy);
            if (inside <= 0) {
                continue;
            }
            const float half = std::sqrt(float(inside)), thick = std::min(width * radius / half, 24.f), from = cx + side * half - thick / 2, to = from + thick;
            // Chaque bord couvre une part de son point : lissé
            const int x = int(from), last = int(to);
            c.fill(Rect16(int16_t(x), int16_t(y), 1, 1), color, uint8_t(255 - int((from - float(x)) * 255)));
            c.fill(Rect16(int16_t(x + 1), int16_t(y), uint16_t(std::max(last - x - 1, 0)), 1), color);
            c.fill(Rect16(int16_t(last), int16_t(y), 1, 1), color, uint8_t((to - float(last)) * 255));
        }
    }

    /// La fin, d'un côté de la machine (side : -1, elle est à droite ; 1, à gauche) : trois ondes s'en écartent, des étincelles
    /// jaillissent de son pied, montent et retombent
    void sparks(ui::Canvas &c, Rect16 r, int side, int t) {
        if (t <= 0 || t >= 256 || !c.touches(r)) {
            return;
        }
        // Trois ondes, puis 24 étincelles ; le départ, la portée et la hauteur de chacune sont tirés de son numéro
        ui::Canvas in = c.within(r);
        for (const int late : { 0, 32, 64 }) {
            if (const int age = (t - late) * 2; age > 0 && age < 256) {
                wave(in, r, side, p::pass_machine.Width() / 2 + (style::pad_l + r.Width()) * age / 256 + style::pad_l, late ? 2 : 4, Color::mix(late ? style::text_muted : style::accent, style::canvas, uint8_t(age)));
            }
        }
        for (uint32_t i = 1; i <= 24; ++i) {
            const uint32_t h = (i * 2 + uint32_t(side > 0)) * 2654435761u;
            const int life = 150, age = t - int(h >> 25) * 3 / 4;
            if (age <= 0 || age >= life) {
                continue;
            }
            const int reach = r.Width() * (24 + int(h >> 8 & 71)) / 100, peak = r.Height() * (36 + int(h >> 16 & 63)) / 100;
            const int x = side * reach * age / life, y = 4 * peak * age / life * (life - age) / life;
            const int size = 3 + int(i % 4);
            const Color tint = i % 3 ? style::accent : style::text_strong;
            in.round(Rect16(int16_t(r.Left() + (side > 0 ? 0 : r.Width() - size) + x), int16_t(r.Top() + r.Height() - size - y), uint16_t(size), uint16_t(size)), 2, tint, uint8_t(255 - 200 * age / life));
        }
    }
    // style-fin
} // namespace

Rect16 printer_model_page::part_in(Rect16 box, MachinePart part) {
    // style-debut: la même grille
    const Grid g { box };
    switch (part) {
    case MachinePart::belts:
        return g.rect(8, 30, 67, 41);
    case MachinePart::joints:
        return g.rect(9, 67, 66, 80);
    case MachinePart::brush:
        return g.rect(47, 62, 58, 73);
    default:
        return g.rect(20, 0, 56, 8);
    }
    // style-fin
}

Rect16 printer_model_page::burst(MachinePart part) {
    return layout::inset(part_in(pass_machine, part), -style::pad_l);
}

void draw_printer_model(ui::Canvas &c, const PrinterModelModel &m) {
    c.background(ui::Ground::page);
    if (c.touches(p::card)) {
        ui::panel(c, p::card, {});
        ui::label(c, p::name, ui::raw(m.editions[m.edition]), style::font_title, style::text_strong, Align_t::Center());
        machine(c, p::drawing, m.on, style::text_muted);
        ui::button(c, p::apply, { .label = ui::tr(m.changed ? N_("Apply") : N_("See the animation")), .look = m.changed ? ui::Look::primary : ui::Look::raised },
            ui::state(m.chrome.focus, Tag::tag_apply, m.can_apply));
    }
    for (uint8_t i = 0; i < m.edition_count; ++i) {
        const char *const name = m.editions[i] + sizeof("CORE ") - 1; // « One+ Gen2 » : « CORE » se répétait trois fois
        ui::button(c, p::edition(i, m.edition_count), { .label = ui::raw(name), .look = i == m.edition ? ui::Look::selected : ui::Look::card },
            ui::state(m.chrome.focus, uint8_t(Tag::tag_edition + i)));
    }
    for (uint8_t i = 0; i < m.part_count; ++i) {
        const bool on = m.on >> uint8_t(m.parts[i]) & 1;
        const uint8_t edge = uint8_t(i == 0) * uint8_t(ui::Edge::first) + uint8_t(i + 1 == m.part_count) * uint8_t(ui::Edge::last);
        ui::row(c, p::part(i), { .label = ui::tr(part_text(m.parts[i])), .accessory = on ? ui::Accessory::toggle_on : ui::Accessory::toggle_off },
            ui::state(m.chrome.focus, uint8_t(Tag::tag_part + i)), ui::Edge(edge));
    }
}

void draw_printer_pass(ui::Canvas &c, const PrinterPassModel &m) {
    c.background(ui::Ground::page);
    const Rect16 area = p::pass_area;
    const int bottom = area.Top() + area.Height();
    const int line = area.Top() + motion::follow(motion::What::rows, area, m.rising ? 0 : int(area.Height()), p::pass_ms).even();
    const auto rows = [&](int from, int to) { return c.within(Rect16::fromLTRB(area.Left(), int16_t(from), int16_t(area.Left() + area.Width()), int16_t(to))); };
    const Rect16 name = layout::top(p::pass_text, style::line_h(style::font_title)), note = layout::below(p::pass_text, name.Height(), 0);

    // Au-dessus du trait, l'ancienne s'efface ; au-dessous, la neuve : ses pièces neuves attendent leur tour
    if (line > area.Top()) {
        ui::Canvas above = rows(area.Top(), line);
        machine(above, p::pass_machine, m.on_before, style::text_faint);
        ui::label(above, name, ui::raw(m.before), style::font_title, style::text_faint, Align_t::Center());
    }
    ui::Canvas below = rows(line, bottom);
    MachinePart hot = MachinePart::count;
    motion::Shown flash { 0, 0, 256 };
    for (uint8_t i = 0; i < uint8_t(MachinePart::count); ++i) {
        if (m.fresh() >> i & 1) {
            const bool lit = m.lit >> i & 1;
            const motion::Shown shown = motion::follow(motion::What::burst, p::burst(MachinePart(i)), lit ? 256 : 0, p::burst_ms);
            if (lit && shown.moving()) {
                hot = MachinePart(i);
                flash = shown;
            }
        }
    }
    machine(below, p::pass_machine, uint8_t((m.on_after & m.on_before) | m.lit), style::text_strong, hot, Color::mix(style::text_strong, style::accent, uint8_t(std::min(flash.now(), 255))));

    if (m.mounting != MachinePart::count) {
        const std::span<const char> text = c.frame().chars(ui::tr(part_text(m.mounting)));
        const auto cut = std::ranges::find(text, '\n');
        below.text(name, std::span<const char>(text.begin(), cut), style::font_title, style::accent, Align_t::Center());
        below.text(note, std::span<const char>(cut == text.end() ? cut : cut + 1, text.end()), style::font_body, style::text_muted, Align_t::Center());
    } else {
        ui::label(below, name, ui::raw(m.after), style::font_title, style::text_strong, Align_t::Center());
    }
    if (m.done) {
        const int16_t name_w = ui::width(c.frame().chars(ui::raw(m.after)), style::font_title);
        ui::tone_icon(c, { int16_t(area.Left() + (area.Width() - name_w) / 2 - style::icon - style::pad_s), int16_t(name.Top() + (name.Height() - style::icon) / 2) }, style::Tone::ok);
        if (m.restart) {
            ui::label(c, note, ui::tr(N_("The printer restarts")), style::font_body, style::text_muted, Align_t::Center());
        }
    }

    // style-debut: la buse va et vient sur le trait qui monte ; à la fin, un reflet remonte la machine et les étincelles partent
    if (hot != MachinePart::count) { // le cadre part de la pièce qui s'enclenche, s'écarte et se fond dans la page
        c.border(layout::inset(p::part_in(p::pass_machine, hot), int16_t(-style::pad_l * flash.now() / 256)), style::radius_small, Color::mix(style::accent, style::canvas, uint8_t(std::min(flash.t, 255))), 2);
    }
    if (line > area.Top() && line < bottom) {
        const Rect16 bed = layout::inset(p::pass_machine, -style::pad_l);
        const int run = bed.Width() - 12, at = (bottom - line) * 7 % (2 * run);
        const int16_t x = int16_t(bed.Left() + (at < run ? at : 2 * run - at)), y = int16_t(line);
        c.fill(Rect16(bed.Left(), y, bed.Width(), motion::row_h), style::accent);
        c.fill(Rect16(int16_t(x - 10), y, 32, motion::row_h).Intersection(bed), style::text_strong); // le métal chaud, sous la buse
        for (uint32_t i = 1; i <= 6; ++i) {
            const uint32_t h = (uint32_t(line) * 8 + i) * 2654435761u;
            c.fill(Rect16(int16_t(x - 24 + int(h >> 26)), int16_t(y - 2 - int(h >> 16 & 7)), 2, 2), i % 2 ? style::accent : style::text_strong);
        }
        c.round(Rect16(x, int16_t(y - motion::row_head), 12, motion::row_head - 3), 2, style::text_strong);
        c.round(Rect16(int16_t(x + 4), int16_t(y - 4), 4, 4), 1, style::text_strong);
    }
    const motion::Shown shine = motion::follow(motion::What::rows, p::pass_machine, m.done ? 0 : int(p::pass_machine.Height()), p::shine_ms);
    if (m.done && shine.moving()) {
        c.within(p::pass_machine).fill(Rect16(p::pass_machine.Left(), int16_t(p::pass_machine.Top() + shine.even() - motion::row_head), p::pass_machine.Width(), motion::row_head + motion::row_h), style::accent, 110);
    }
    for (int i = 0; i < 2; ++i) {
        sparks(c, p::sparks[i], 2 * i - 1, motion::follow(motion::What::burst, p::sparks[i], m.done ? 256 : 0, p::sparks_ms).even());
    }
    // style-fin
}

} // namespace od3d
