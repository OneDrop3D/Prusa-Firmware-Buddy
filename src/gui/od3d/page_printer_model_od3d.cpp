/// @file
#include "page_printer_model_od3d.hpp"
#include "motion_od3d.hpp"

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

    /// La machine de face ; on : les pièces montées, à l'accent ; les autres se devinent
    void machine(ui::Canvas &c, Rect16 box, uint8_t on, Color stroke) {
        if (!c.touches(box)) {
            return;
        }
        const Grid g { box };
        const uint8_t w = box.Width() > 120 ? 3 : 2; // épaisseur des traits
        const auto tint = [on](MachinePart part) { return on >> uint8_t(part) & 1 ? style::accent : style::line; };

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

    /// Une machine et son nom, comme le passage les montre
    void face(ui::Canvas c, const char *name, uint8_t on, Color stroke) {
        machine(c, p::pass_machine, on, stroke);
        ui::label(c, p::pass_name, ui::raw(name), style::font_title, stroke, Align_t::Center());
    }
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

void draw_printer_model(ui::Canvas &c, const PrinterModelModel &m) {
    c.background(ui::Ground::page);
    if (c.touches(p::card)) {
        ui::panel(c, p::card, {});
        ui::label(c, p::name, ui::raw(m.editions[m.edition]), style::font_title, style::text_strong, Align_t::Center());
        machine(c, p::drawing, m.on, style::text_muted);
        if (m.changed) {
            ui::button(c, p::apply, { .label = ui::tr(N_("Apply")), .look = ui::Look::primary }, ui::state(m.chrome.focus, Tag::tag_apply, m.can_apply));
        } else {
            ui::label(c, p::apply, ui::tr(N_("Current model")), style::font_body, style::text_muted, Align_t::Center());
        }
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
    const int16_t line = int16_t(area.Top() + motion::follow(motion::What::rows, area, m.rising ? 0 : int(area.Height()), p::pass_ms).now());
    face(c.within(Rect16::fromLTRB(area.Left(), area.Top(), area.Left() + area.Width(), line)), m.before, m.on_before, style::text_faint);
    face(c.within(Rect16::fromLTRB(area.Left(), line, area.Left() + area.Width(), area.Top() + area.Height())), m.after, m.on_after, style::text_strong);
    if (m.done) {
        const int16_t name_w = ui::width(c.frame().chars(ui::raw(m.after)), style::font_title);
        ui::tone_icon(c, { int16_t(area.Left() + (area.Width() - name_w) / 2 - style::icon - style::pad_s), int16_t(p::pass_name.Top() + (p::pass_name.Height() - style::icon) / 2) }, style::Tone::ok);
    } else if (line > area.Top() && line < area.Top() + area.Height()) {
        // style-debut: la buse va et vient sur le trait qui monte
        const Rect16 bed = layout::inset(p::pass_machine, -style::pad_l);
        const int run = bed.Width() - 12, at = (area.Top() + area.Height() - line) * 7 % (2 * run);
        const int16_t x = int16_t(bed.Left() + (at < run ? at : 2 * run - at));
        c.fill(Rect16(bed.Left(), line, bed.Width(), motion::row_h), style::accent);
        c.round(Rect16(x, int16_t(line - motion::row_head), 12, motion::row_head - 3), 2, style::text_strong);
        c.round(Rect16(int16_t(x + 4), int16_t(line - 4), 4, 4), 1, style::text_strong);
        // style-fin
    }
}

} // namespace od3d
