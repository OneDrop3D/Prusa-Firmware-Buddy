/// @file
#include "page_preview_od3d.hpp"
#include "page_shelf_od3d.hpp" // file_dot
#include "page_stylo_od3d.hpp" // stylo_page::picto

namespace od3d {

namespace {

    /// Couleur du fichier › bobine, « n · matière », grammes du fichier à droite (en jaune s'ils dépassent le reste de la bobine) ; un stylo :
    /// la pastille de sa couleur, « n · nom »
    void slot_row(ui::Canvas &c, Rect16 row, const PreviewModel::Slot &s, bool two_columns, bool pen) {
        if (!c.touches(row)) {
            return;
        }
        if (pen) {
            const Rect16 dot(row.Left(), int16_t(row.Top() + (row.Height() - style::spool_s) / 2), style::spool_s, style::spool_s);
            if (s.look.filament) {
                c.round(dot, style::pill(dot.Height()), *s.look.filament);
            }
            c.border(dot, style::pill(dot.Height()), style::text_muted, style::line_w); // un stylo noir se voit sur le fond
            ui::label(c, layout::after(row, style::spool_s, style::gap_s), s.label, style::font_body, style::text_strong);
            return;
        }
        if (!two_columns) { // la couleur demandée à gauche de la bobine ; deux colonnes (INDX, plus de 5 têtes) : pas la place
            file_dot(c, layout::left(row, style::spool_s), s.file);
            c.icon({ int16_t(row.Left() + style::spool_s + style::ring), row.Top() }, img::arrow_right_10x16, ui::IconLook::dimmed);
            row = layout::after(row, style::spool_s + img::arrow_right_10x16.w, 2 * style::ring);
        }
        c.spool(point_i16_t { row.Left(), int16_t(row.Top() + (row.Height() - style::spool_s) / 2) }, s.look, style::spool_s);
        // Deux colonnes : « 7 PETG » (6 caractères) puis « 120g » (4) dans 114 px, les grammes à leur largeur seulement
        const Rect16 grams = layout::right(row, int16_t((two_columns ? ui::glyphs(c.frame().chars(s.grams)) : 6) * style::char_w(style::font_body)));
        ui::label(c, layout::before(layout::after(row, style::spool_s, style::gap_s), int16_t(grams.Width() + (s.low && !two_columns ? style::icon : 0)), two_columns ? 0 : style::gap_s), s.label, style::font_body, style::text_strong);
        if (s.low && !two_columns) { // deux colonnes : pas la place, les grammes en jaune seulement
            ui::tone_icon(c, { int16_t(grams.Left() - style::icon), row.Top() }, style::Tone::warning);
        }
        ui::label(c, grams, s.grams, style::font_body, s.low ? style::tone_text(style::Tone::warning) : style::text_muted, Align_t::RightCenter());
    }

    /// Une option : étiquette au-dessus, valeur dessous, l'étiquette sur toute la largeur ; à droite, un interrupteur sur
    /// la ligne de la valeur (accessory_on_value) ou un texte sur celle de l'étiquette (« Stabilisation de la buse » et
    /// « Très rapide » tiennent en entier)
    void option(ui::Canvas &c, Rect16 r, ui::ValueSpec spec, ui::State st, ui::Accessory toggle, const ui::Text &aside = {}) {
        if (!c.touches(r)) {
            return;
        }
        spec.accessory = toggle;
        spec.accessory_on_value = true;
        const ui::Skin s = ui::skin(spec.look, st, c.ground());
        ui::body(c, r, s);
        const int16_t value_bottom = r.Top() + ui::value_lines(c, r, spec, s);
        const int16_t right = r.Left() + r.Width() - style::pad;
        const int16_t label_top = value_bottom - style::line_h(style::font_title) - style::line_h(style::font_body);
        ui::label(c, Rect16::fromLTRB(r.Left() + style::pad, label_top, right, label_top + style::line_h(style::font_body)), aside, style::font_body, s.fg_soft, Align_t::RightCenter());
    }

    /// Les alertes, un trait entre deux ; celle qui s'ouvre est une carte avec un chevron
    void alerts(ui::Canvas &c, const PreviewModel &m) {
        for (uint8_t i = 0; i < m.alert_count; ++i) {
            const PreviewModel::Alert &a = m.alerts[i];
            const Rect16 r = preview::alert(m, i);
            if (!c.touches(r)) {
                continue;
            }
            const ui::State st = ui::state(m.chrome.focus, uint8_t(PreviewModel::tag_alert + i));
            if (a.opens) {
                // Une seule carte pour toutes : arrondie en haut de la première et en bas de la dernière
                const ui::Skin s = ui::skin(ui::Look::card, st, c.ground());
                const bool last = i + 1 == m.alert_count || !m.alerts[i + 1].opens;
                c.round(r, style::radius_small, s.fill, s.fill_alpha, (i ? 0 : MIC_TOP_LEFT | MIC_TOP_RIGHT) | (last ? MIC_BOT_LEFT | MIC_BOT_RIGHT : 0));
                ui::accessory(c, { int16_t(r.Left() + r.Width() - style::gap_s - ui::accessory_w(ui::Accessory::chevron)), int16_t(r.Top() + r.Height() / 2) }, ui::Accessory::chevron, st);
            }
            if (i) {
                c.fill(layout::top(r, style::line_w), style::line);
            }
            const style::Tone tone = a.info ? style::Tone::neutral : style::Tone::warning;
            ui::tone_icon(c, { int16_t(r.Left() + style::gap_s), int16_t(r.Top() + (r.Height() - style::icon) / 2) }, tone);
            const Rect16 text = preview::alert_text(r, a.opens);
            ui::paragraph(c, layout::centered(text, text.Width(), a.lines * style::line_h(style::font_body)), a.text, style::font_body, a.info ? style::text_soft : style::tone_text(tone), a.lines);
        }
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

    // Le fichier
    ui::label(c, preview::name(), m.name, ui::fit(c, m.name, preview::name().Width()), style::text_strong); // gras s'il tient
    const Rect16 image = preview::image();
    if (c.touches(image)) {
        c.round(image, style::radius_for(image.Height()), style::thumb_back);
        if (m.waiting) {
            // l'image la couvre, ou arrive
        } else if (m.pen) {
            stylo_page::picto(c, image, std::nullopt); // un fichier stylo sans vignette : un stylo
        } else {
            c.icon(point_i16_t { int16_t(image.Left() + (image.Width() - style::icon) / 2), int16_t(image.Top() + (image.Height() - style::icon) / 2) }, img::print_16x16);
        }
    }
    const int16_t lh = style::line_h(style::font_body);
    const Rect16 summary = layout::centered(preview::summary(), preview::summary().Width(), 2 * lh);
    ui::label(c, layout::top(summary, lh), m.duration, style::font_body, style::text_strong);
    ui::label(c, layout::top(summary, lh), m.layer, style::font_body, style::text_muted, Align_t::RightCenter());
    ui::label(c, layout::bottom(summary, lh), m.amounts, style::font_body, style::text_muted);
    const bool two_columns = m.slot_rows < m.slot_count;
    for (uint8_t k = 0; k < m.slot_count && k < m.slots.size(); ++k) {
        slot_row(c, preview::slot(m, k), m.slots[k], two_columns, m.pen);
    }
    alerts(c, m);

    if (m.pen) { // « Tracé au stylo » : la feuille, le rappel ; « Tracer » sur tout le pied
        const Rect16 inner = ui::panel(c, preview::right(), { .title = ui::tr(N_("Pen drawing")) });
        ui::label(c, layout::top(inner, style::line_h(style::font_title)), ui::tr(N_("A5 sheet")), style::font_title, style::text_strong);
        ui::note(c, preview::pen_note(), ui::tr(N_("Door open. Remove the pen before starting.")), style::Tone::warning, preview::pen_note_lines);
        main_button(c, preview::draw, ui::tr(N_("Draw")), m);
        return;
    }

    // Les options de cette impression
    const ui::Accessory bed = m.bed_soak ? ui::Accessory::toggle_on : ui::Accessory::toggle_off;
    const ui::Accessory nozzle = m.nozzle_soak ? ui::Accessory::toggle_on : ui::Accessory::toggle_off;
    // Les quatre options sans icône : avec une, « Absorption du plateau » (21 caractères) ne tiendrait plus ; la
    // vitesse seule en avait une et décalait son étiquette
    option(c, preview::option(0), { .label = ui::tr(N_("Speed")), .value = m.speed }, ui::state(m.chrome.focus, P::tag_speed), ui::Accessory::none, m.speed_percent);
    ui::value(c, preview::option(1), { .label = ui::tr(N_("Build plate")), .value = m.plate, .accessory = ui::Accessory::chevron }, ui::state(m.chrome.focus, P::tag_plate, m.can_plate));
    // Les titres des mêmes réglages dans Réglages › Impression : seule leur 1re ligne s'affiche
    option(c, preview::option(2), { .label = ui::tr(N_("Bed heat soak\nOff: faster, uneven 1st layer")) }, ui::state(m.chrome.focus, P::tag_bed), bed); // l'interrupteur seul, comme dans les listes
    option(c, preview::option(3), { .label = ui::tr(N_("Nozzle settle wait\nOff: no pause at each heat-up")) }, ui::state(m.chrome.focus, P::tag_nozzle), nozzle);

    // Le pied
    main_button(c, preview::print(m.mesh_offered, m.map_offered), ui::tr(N_("Print now")), m);
    if (m.mesh_offered) {
        ui::value(c, preview::mesh(m.map_offered), { .label = ui::tr(N_("Bed")), .value = ui::tr(m.mesh_reuse ? N_("Already measured") : N_("To be measured")), .look = ui::Look::raised }, ui::state(m.chrome.focus, P::tag_mesh));
    }
    if (m.map_offered) {
        ui::button(c, preview::map(m.mesh_offered), { .label = ui::tr(N_("Map colors")) }, ui::state(m.chrome.focus, P::tag_map, m.can_map));
    }
}

} // namespace od3d
