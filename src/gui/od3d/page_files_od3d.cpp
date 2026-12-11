/// @file
#include "page_files_od3d.hpp"

namespace od3d {

namespace {

    using Kind = FileGridModel::Card::Kind;

    const img::Resource &well_icon(Kind kind) {
        return kind == Kind::file ? img::print_16x16 : kind == Kind::folder ? img::folder_full_16x16
                                                                            : img::folder_up_16x16;
    }

    /// Une carte : le puits (coins du haut), le bas de la carte (coins du bas, plus clair sous la molette), l'icône dans
    /// le puits (la vignette la couvre quand elle arrive), le nom, la durée et les bobines alignées à droite
    void card(ui::Canvas &c, uint8_t i, const FileGridModel::Card &f, ui::State st) {
        const Rect16 r = grid_card(i);
        if (f.kind == Kind::none || !c.touches(r)) {
            return;
        }
        const ui::Skin s = ui::skin(ui::Look::card, st, c.ground());
        const uint8_t rad = style::radius_for(r.Height());
        const Rect16 well = grid_well(i), text = grid_text(i);
        c.round(well, rad, style::thumb_back, UINT8_MAX, MIC_TOP_LEFT | MIC_TOP_RIGHT);
        c.round(text, rad, s.fill, s.fill_alpha, MIC_BOT_LEFT | MIC_BOT_RIGHT);
        const img::Resource &icon = well_icon(f.kind);
        c.icon(point_i16_t { int16_t(well.Left() + (well.Width() - icon.w) / 2), int16_t(well.Top() + (well.Height() - icon.h) / 2) }, icon);

        const Rect16 inner(text.Left() + style::pad, text.Top(), text.Width() - 2 * style::pad, text.Height());
        const style::FontRole font = ui::fit(c, f.name, inner.Width());
        const Rect16 name = layout::top(inner, style::line_h(font));
        ui::label(c, name, f.name, font, style::text_strong);
        const Rect16 info = layout::top(layout::below(inner, name.Height(), 0), style::line_h(style::font_body));
        const int16_t spools_w = f.spool_count ? f.spool_count * (style::spool_xs + style::gap_s) : 0;
        ui::label(c, layout::before(info, spools_w, 0), f.info, style::font_body, s.fg_soft);
        for (uint8_t k = 0; k < f.spool_count && k < f.spools.size(); ++k) {
            const int16_t x = info.Left() + info.Width() - (f.spool_count - k) * (style::spool_xs + style::gap_s) + style::gap_s;
            c.spool(point_i16_t { x, int16_t(info.Top() + (info.Height() - style::spool_xs) / 2) }, f.spools[k], style::spool_xs);
        }
    }

} // namespace

void draw_file_grid(ui::Canvas &c, const FileGridModel &m) {
    c.background(ui::Ground::page);
    if (m.count == 0) {
        ui::label(c, layout::centered(style::page, style::page.Width(), style::line_h(style::font_body)), m.empty, style::font_body, style::text_muted, Align_t::Center());
        return;
    }
    for (uint8_t i = 0; i < FileGridModel::places; ++i) {
        card(c, i, m.cards[i], ui::state(m.chrome.focus, i));
    }
    if (m.count > FileGridModel::places) {
        ui::scrollbar(c, grid_track(), FileGridModel::places, m.count, m.first);
    }
}

} // namespace od3d
