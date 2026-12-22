/// @file
#include "page_files_od3d.hpp"

#include <bit>
#include <optional>

namespace od3d {

namespace {

    using Kind = FileGridModel::Card::Kind;

    const img::Resource &well_icon(Kind kind) {
        return kind == Kind::file ? img::print_16x16 : kind == Kind::folder ? img::folder_full_16x16
                                                                            : img::folder_up_16x16;
    }

    /// Une carte : le puits (coins du haut), le bas de la carte (coins du bas, plus clair sous la molette), l'icône dans
    /// le puits (la vignette la couvre quand elle arrive), le nom, la durée et les bobines alignées à droite
    /// Le texte d'une carte : à pad des bords de son bas
    Rect16 card_inner(uint8_t i) {
        const Rect16 text = grid_text(i);
        return Rect16(text.Left() + style::pad, text.Top(), text.Width() - 2 * style::pad, text.Height());
    }

    /// La police des noms : gras si tous ceux de la page tiennent en gras, sinon normale pour tous (comme le choix du
    /// thème) ; un nom court seul en gras décalait sa durée de 3 px par rapport à sa voisine
    style::FontRole name_font(ui::Canvas &c, const FileGridModel &m) {
        for (uint8_t i = 0; i < FileGridModel::places; ++i) {
            if (m.cards[i].kind != Kind::none && ui::fit(c, ui::raw(m.cards[i].name.data()), card_inner(i).Width()) != style::font_title) {
                return style::font_body;
            }
        }
        return style::font_title;
    }

    void card(ui::Canvas &c, uint8_t i, const FileGridModel &m, ui::State st, style::FontRole font) {
        const FileGridModel::Card &f = m.cards[i];
        const Rect16 r = grid_card(i);
        if (f.kind == Kind::none || !c.touches(r)) {
            return;
        }
        const ui::Skin s = ui::skin(ui::Look::card, st, c.ground());
        const uint8_t rad = style::radius_for(r.Height());
        const Rect16 well = grid_well(i), text = grid_text(i);
        c.round(well, rad, style::thumb_back, UINT8_MAX, MIC_TOP_LEFT | MIC_TOP_RIGHT);
        c.round(text, rad, s.fill, s.fill_alpha, MIC_BOT_LEFT | MIC_BOT_RIGHT);
        if (const img::Resource &icon = well_icon(f.kind); !f.waiting) {
            c.icon(point_i16_t { int16_t(well.Left() + (well.Width() - icon.w) / 2), int16_t(well.Top() + (well.Height() - icon.h) / 2) }, icon);
        }

        const Rect16 inner = card_inner(i);
        const ui::Text name = ui::raw(f.name.data());
        ui::label(c, layout::top(inner, style::line_h(font)), name, font, style::text_strong);
        const Rect16 info = layout::top(layout::below(inner, style::line_h(font), 0), style::line_h(style::font_body));
        const ui::Text line = f.kind == Kind::file ? ui::raw(f.info.data()) : f.kind == Kind::folder ? ui::tr(N_("Folder"))
                                                                                                     : ui::tr(N_("Back"));
        const int n = std::popcount(f.spools);
        const int16_t step = style::spool_xs + style::gap_s;
        ui::label(c, layout::before(info, n * step, 0), line, style::font_body, s.fg_soft);
        int16_t x = info.Left() + info.Width() - n * step + style::gap_s;
        for (uint8_t slot = 0; slot < FileGridModel::max_spools; ++slot) {
            if (f.spools >> slot & 1) {
                const spool::Look look { m.no_spool >> slot & 1 ? std::nullopt : std::optional<Color>(m.colors[slot]), 100 };
                c.spool(point_i16_t { x, int16_t(info.Top() + (info.Height() - style::spool_xs) / 2) }, look, style::spool_xs);
                x += step;
            }
        }
    }

    ui::Text wait_text(FileGridModel::Wait wait) {
        return wait == FileGridModel::Wait::upload    ? ui::tr(N_("USB drive busy: upload in progress"))
            : wait == FileGridModel::Wait::unreadable ? ui::tr(N_("USB drive unreadable, retrying"))
                                                      : ui::tr(N_("Loading"));
    }

} // namespace

void draw_file_grid(ui::Canvas &c, const FileGridModel &m) {
    c.background(ui::Ground::page);
    if (m.usb && m.wait != FileGridModel::Wait::none) { // dans un sous-dossier, « Retour » au-dessus
        const Rect16 free = m.count ? layout::bottom(style::page, style::page.Height() / 2) : style::page;
        ui::label(c, layout::centered(free, free.Width(), style::line_h(style::font_body)), wait_text(m.wait), style::font_body, style::text_muted, Align_t::Center());
    } else if (m.count == 0) {
        const ui::Text empty = m.usb ? ui::tr(N_("No printable file")) : ui::tr(N_("Insert a USB drive"));
        ui::label(c, layout::centered(style::page, style::page.Width(), style::line_h(style::font_body)), empty, style::font_body, style::text_muted, Align_t::Center());
        return;
    }
    const style::FontRole font = name_font(c, m);
    for (uint8_t i = 0; i < FileGridModel::places; ++i) {
        card(c, i, m, ui::state(m.chrome.focus, i), font);
    }
    if (m.subfolder && m.count <= 1 && m.wait == FileGridModel::Wait::none) { // dossier sans fichier : « Retour » seul, la phrase dans la moitié basse
        const Rect16 low = layout::bottom(style::page, style::page.Height() / 2);
        ui::label(c, layout::centered(low, low.Width(), style::line_h(style::font_body)), ui::tr(N_("No printable file")), style::font_body, style::text_muted, Align_t::Center());
    }
    if (m.count > FileGridModel::places) {
        ui::scrollbar(c, grid_track(), FileGridModel::places, m.count, m.first);
    }
}

} // namespace od3d
