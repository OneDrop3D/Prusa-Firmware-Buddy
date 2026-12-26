/// @file
#include "page_preview_od3d.hpp"
#include "page_shelf_od3d.hpp" // file_dot
#include "page_stylo_od3d.hpp" // stylo_page::picto

namespace od3d {

namespace {

    /// Couleur du fichier › bobine, « n · matière », grammes du fichier à droite. Ce qui ne va pas : le triangle entre les deux
    /// ronds, à la place du chevron, et les grammes en jaune. Un stylo : la pastille de sa couleur, « n · nom »
    void slot_row(ui::Canvas &c, Rect16 row, const PreviewModel::Slot &s, uint8_t d, bool two_columns, bool pen) {
        if (!c.touches(row)) {
            return;
        }
        const auto disc = [&row, d] { return layout::centered(layout::left(row, d), d, d); };
        if (pen) {
            if (s.look.filament) {
                c.round(disc(), style::pill(d), *s.look.filament);
            }
            c.border(disc(), style::pill(d), style::text_muted, style::line_w); // un stylo noir se voit sur la carte
            ui::label(c, layout::after(row, d, style::pad_s), s.label, style::font_body, style::text_strong);
            return;
        }
        if (!two_columns) { // deux colonnes (INDX, plus de 5 têtes) : pas la place de la couleur demandée
            file_dot(c, disc(), s.file);
            row = layout::after(row, d, style::gap_s);
            const Rect16 sign = layout::centered(layout::left(row, style::icon), style::icon, style::icon);
            if (s.low) {
                ui::tone_icon(c, sign.TopLeft(), style::Tone::warning);
            } else { // un chevron fin, tracé : l'icône des listes pesait autant que les bobines
                const point_i16_t tip { int16_t(sign.Left() + style::icon / 2 + style::line_w), int16_t(sign.Top() + style::icon / 2) };
                for (const int side : { -style::gap_s, int(style::gap_s) }) {
                    c.line({ int16_t(tip.x - style::gap_s + style::line_w), int16_t(tip.y + side) }, tip, style::border_w, style::text_muted);
                }
            }
            row = layout::after(row, style::icon, style::gap_s);
        }
        c.spool(disc().TopLeft(), s.look, d);
        const Rect16 grams = layout::right(row, ui::width(c.frame().chars(s.grams)));
        ui::label(c, layout::before(layout::after(row, d, two_columns ? style::gap_s : style::pad_min), grams.Width(), style::gap_s), s.label, style::font_body, style::text_strong);
        ui::label(c, grams, s.grams, style::font_body, s.low ? style::tone_text(style::Tone::warning) : style::text_muted, Align_t::RightCenter());
    }

    /// Durée, grammes, mètres et couche : une ligne chacun sous l'image, ou sur deux lignes à sa droite
    void facts(ui::Canvas &c, const PreviewModel &m) {
        constexpr int16_t lh = style::line_h(style::font_body);
        if (preview::tall(m)) {
            const ui::Text texts[preview::facts] = { m.duration, m.grams, m.meters, m.layer };
            const int16_t room = int16_t(preview::slots_top(m) + m.slot_rows * preview::pitch(m) - preview::facts_top());
            const int16_t pitch = std::clamp<int16_t>(room / preview::facts, lh, style::spool_m);
            Rect16 line(preview::inner().Left(), int16_t(preview::facts_top()), preview::image_w + style::pad_s, uint16_t(pitch));
            for (const ui::Text &t : texts) {
                if (!t.empty() && !c.frame().chars(t).empty()) {
                    ui::label(c, line, t, style::font_body, t == m.duration ? style::text_strong : style::text_muted);
                    line = Rect16(line.Left(), int16_t(line.Top() + pitch), line.Width(), line.Height());
                }
            }
            return;
        }
        const Rect16 lines = layout::lines(preview::beside(), 2), first = layout::top(lines, lh);
        Rect16 second = layout::bottom(lines, lh);
        ui::label(c, first, m.duration, style::font_body, style::text_strong);
        ui::label(c, first, m.layer, style::font_body, style::text_muted, Align_t::RightCenter());
        const auto shown = [&c](const ui::Text &t) { return !c.frame().chars(t).empty(); };
        const ui::Text grams = m.slot_count == 1 && shown(m.slots[0].grams) ? ui::Text {} : m.grams; // une seule bobine : ils sont sur sa ligne
        for (const ui::Text &t : { grams, shown(grams) && shown(m.meters) ? ui::raw(" \xC2\xB7 ") : ui::Text {}, m.meters }) {
            ui::label(c, second, t, style::font_body, style::text_muted);
            second = layout::after(second, ui::width(c.frame().chars(t)), 0);
        }
    }

    /// Les alertes, les dernières lignes de la fiche : un trait au-dessus de chacune, le chevron de celle qui s'ouvre
    void alerts(ui::Canvas &c, const PreviewModel &m) {
        for (uint8_t i = 0; i < m.alert_count; ++i) {
            const PreviewModel::Alert &a = m.alerts[i];
            const Rect16 r = preview::alert(m, i);
            if (!c.touches(r)) {
                continue;
            }
            const ui::State st = ui::state(m.chrome.focus, uint8_t(PreviewModel::tag_alert + i), a.opens || a.info);
            if (st.focused) {
                c.round(r, style::radius, ui::skin(ui::Look::card, st, c.ground()).fill, UINT8_MAX, i + 1 == m.alert_count ? MIC_BOT_LEFT | MIC_BOT_RIGHT : 0);
            }
            c.fill(layout::top(r, style::line_w), style::line);
            ui::tone_icon(c, { int16_t(r.Left() + style::pad), int16_t(r.Top() + (r.Height() - style::icon) / 2) }, a.info ? style::Tone::neutral : style::Tone::warning);
            if (a.opens) {
                ui::accessory(c, { int16_t(r.Left() + r.Width() - style::pad - ui::accessory_w(ui::Accessory::chevron)), int16_t(r.Top() + r.Height() / 2) }, ui::Accessory::chevron, {});
            }
            ui::paragraph(c, layout::lines(preview::alert_text(r, a.opens), a.lines), a.text, style::font_body, a.info ? style::text_soft : style::tone_text(style::Tone::warning), a.lines);
        }
    }

    /// Un réglage oui/non : le libellé (sa 1re ligne, le reste est l'explication des Réglages) sur deux lignes au plus, et
    /// l'interrupteur à droite, comme dans une liste
    void toggle(ui::Canvas &c, Rect16 r, const ui::Text &label, bool on, ui::State st) {
        if (!c.touches(r)) {
            return;
        }
        const ui::Skin s = ui::skin(ui::Look::card, st, c.ground());
        ui::body(c, r, s);
        ui::accessory(c, { int16_t(r.Left() + r.Width() - style::pad - style::toggle_w), int16_t(r.Top() + r.Height() / 2) }, on ? ui::Accessory::toggle_on : ui::Accessory::toggle_off, st);
        const Rect16 place = layout::after(layout::before(r, style::pad + style::toggle_w, style::pad_s), style::pad, 0);
        const std::span<const char> full = c.frame().chars(label);
        const std::string_view text = std::string_view(full.data(), full.size()).substr(0, std::string_view(full.data(), full.size()).find('\n'));
        const text::Line first = text::next_line(text, 0, place.Width());
        const uint8_t n = first.next < text.size() ? 2 : 1;
        const Rect16 lines = layout::lines(place, n);
        c.text(layout::row(lines, n, 0, 0), text.substr(0, first.end), style::font_body, s.fg);
        if (n > 1) {
            c.text(layout::row(lines, n, 1, 0), text.substr(first.next), style::font_body, s.fg);
        }
    }

    /// Une option : étiquette au-dessus, valeur dessous, et un texte à droite de l'étiquette (« Très rapide », « 170 % »)
    void option(ui::Canvas &c, Rect16 r, const ui::ValueSpec &spec, ui::State st, const ui::Text &aside) {
        if (!c.touches(r)) {
            return;
        }
        const ui::Skin s = ui::skin(spec.look, st, c.ground());
        ui::body(c, r, s);
        // La ligne de l'étiquette : elle se serre d'un point sur sa valeur (value_lines)
        const int16_t label_top = r.Top() + ui::value_lines(c, r, spec, s, true) - style::line_h(spec.plain ? style::font_body : style::font_title) - style::line_h(style::font_body) + style::line_w;
        ui::label(c, Rect16(r.Left() + style::pad, label_top, r.Width() - 2 * style::pad, style::line_h(style::font_body)), aside, style::font_body, s.fg_soft, Align_t::RightCenter());
    }

    /// L'action de la page ; éteinte, elle dit pourquoi
    void main_button(ui::Canvas &c, Rect16 r, const ui::Text &label, const PreviewModel &m) {
        const bool off = !m.can_print && !m.why_not.empty();
        ui::button(c, r, { .label = off ? m.why_not : label, .icon = off ? nullptr : &img::print_16x16, .look = ui::Look::primary }, ui::state(m.chrome.focus, PreviewModel::tag_print, m.can_print));
    }

} // namespace

void draw_preview(ui::Canvas &c, const PreviewModel &m) {
    using P = PreviewModel;
    c.background(ui::Ground::page);

    // La fiche du fichier
    ui::body(c, preview::left(), ui::skin(ui::Look::card, {}, c.ground()));
    ui::label(c, preview::name(), m.name, ui::fit(c, m.name, preview::name().Width()), style::text_strong); // gras s'il tient
    const Rect16 image = preview::image();
    if (c.touches(image)) {
        c.round(image, style::radius_for(image.Height()), style::thumb_back);
        if (m.waiting) {
            // l'image la couvre, ou arrive
        } else if (m.pen) {
            stylo_page::picto(c, image, std::nullopt); // un fichier stylo sans vignette : un stylo
        } else {
            c.icon(layout::centered(image, style::icon, style::icon).TopLeft(), img::print_16x16);
        }
    }
    facts(c, m);
    const bool two_columns = m.slot_rows < m.slot_count;
    // De la place : de plus grands ronds, plus encore pour une bobine seule
    const int16_t pitch = preview::tall(m) || two_columns ? 0 : preview::pitch(m);
    const uint8_t d = pitch >= 2 * style::spool_l ? style::spool_l : pitch >= style::spool_m + style::gap_s ? style::spool_m
                                                                                                            : style::spool_s;
    for (uint8_t k = 0; k < m.slot_count && k < m.slots.size(); ++k) {
        slot_row(c, preview::slot(m, k), m.slots[k], d, two_columns, m.pen);
    }
    alerts(c, m);

    if (m.pen) { // « Tracé au stylo » : la feuille, le rappel ; « Tracer » sur tout le pied
        const Rect16 inner = ui::panel(c, preview::right(), { .title = ui::tr(N_("Pen drawing")) });
        ui::label(c, layout::top(inner, style::line_h(style::font_title)), ui::tr(N_("A5 sheet")), style::font_title, style::text_strong);
        const Rect16 note = layout::below(inner, style::line_h(style::font_title));
        ui::tone_icon(c, note.TopLeft(), style::Tone::warning);
        ui::paragraph(c, layout::after(note, style::icon, style::pad_s), ui::tr(N_("Keep the door open.\nRemove the pen before starting.")), style::font_body, style::tone_text(style::Tone::warning));
        main_button(c, preview::draw, ui::tr(N_("Draw")), m);
        return;
    }

    // Les options de cette impression
    const uint16_t room = uint16_t(preview::option(0).Width() - 2 * style::pad);
    const bool plain = ui::fit(c, m.speed, room) != style::font_title || ui::fit(c, m.plate, room) != style::font_title; // en gras toutes les deux, ou aucune
    option(c, preview::option(0), { .label = ui::tr(N_("Speed")), .value = m.speed, .plain = plain }, ui::state(m.chrome.focus, P::tag_speed), m.speed_percent);
    ui::value(c, preview::option(1), { .label = ui::tr(N_("Build plate")), .value = m.plate, .plain = plain }, ui::state(m.chrome.focus, P::tag_plate, m.can_plate));
    // Les titres des mêmes réglages dans Réglages › Impression : seule leur 1re ligne s'affiche
    toggle(c, preview::option(2), ui::tr(N_("Bed heat soak\nOff: faster, uneven 1st layer")), m.bed_soak, ui::state(m.chrome.focus, P::tag_bed));
    toggle(c, preview::option(3), ui::tr(N_("Nozzle settle wait\nOff: no pause at each heat-up")), m.nozzle_soak, ui::state(m.chrome.focus, P::tag_nozzle));

    // Le pied
    main_button(c, preview::print(m.mesh_offered, m.map_offered), ui::tr(N_("Print now")), m);
    if (m.mesh_offered) {
        ui::value(c, preview::mesh(m.map_offered), { .label = ui::tr(N_("Bed")), .value = ui::tr(m.mesh_reuse ? N_("Mesh ready") : N_("To measure")), .look = ui::Look::raised }, ui::state(m.chrome.focus, P::tag_mesh));
    }
    if (m.map_offered) {
        ui::button(c, preview::map(m.mesh_offered), { .label = ui::tr(N_("Map colors")) }, ui::state(m.chrome.focus, P::tag_map, m.can_map));
    }
}

} // namespace od3d
