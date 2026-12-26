/// @file
#include "page_files_od3d.hpp"

#include <bit>
#include <optional>

namespace od3d {

namespace {

    /// Rien à montrer : ce qui manque, puis quoi faire ; reading : la clé se lit, l'anneau tourne à la place de l'icône
    void empty_state(ui::Canvas &c, const img::Resource &icon, const ui::Text &title, const ui::Text &help, bool reading = false, uint8_t spin = 0) {
        constexpr Rect16 disc = layout::centered(layout::top(grid_empty(), style::h_tile), style::h_tile, style::h_tile);
        constexpr Rect16 text = layout::below(grid_empty(), style::h_tile), title_at = layout::top(text, style::line_h(style::font_title)), help_at = layout::bottom(text, 2 * style::line_h(style::font_body));
        c.round(disc, style::pill(disc.Height()), style::tile);
        if (reading) {
            ui::spinner(c, grid_ring(false), spin);
        } else {
            c.icon(point_i16_t { int16_t(disc.Left() + (disc.Width() - icon.w) / 2), int16_t(disc.Top() + (disc.Height() - icon.h) / 2) }, icon);
        }
        ui::label(c, title_at, title, ui::fit(c, title, text.Width()), style::text_strong, Align_t::Center());
        ui::paragraph(c, help_at, help, style::font_body, style::text_soft, 2, Align_t::Center());
    }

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

    ui::Text card_name(const FileGridModel::Card &f) {
        return f.kind == Kind::up ? ui::tr(N_("Back")) : ui::raw(f.name.data());
    }

    /// La place du nom : ce que la couche laisse à sa gauche
    int16_t name_width(uint8_t i, const FileGridModel::Card &f) {
        const int16_t layer = f.layer[0] ? int16_t(text::width(f.layer.data()) + style::gap) : 0;
        return int16_t(card_inner(i).Width() - layer);
    }

    /// La police des noms : gras si tous ceux de la page tiennent en gras, sinon normale pour tous (comme le choix du
    /// thème) ; un nom court seul en gras décalait sa durée de 3 px par rapport à sa voisine
    style::FontRole name_font(ui::Canvas &c, const FileGridModel &m) {
        for (uint8_t i = 0; i < FileGridModel::places; ++i) {
            if (m.cards[i].kind != Kind::none && ui::fit(c, card_name(m.cards[i]), name_width(i, m.cards[i])) != style::font_title) {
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
        if (f.kind != Kind::file) { // un dossier ne ressemble pas à un fichier sans image
            const Rect16 disc = layout::centered(well, style::h_tile, style::h_tile);
            c.round(disc, style::pill(disc.Height()), style::tile);
        }
        if (const img::Resource &icon = well_icon(f.kind); !f.waiting) {
            c.icon(layout::centered(well, icon.w, icon.h).TopLeft(), icon);
        }

        // Les deux lignes au milieu ensemble, gras ou non
        const Rect16 inner = card_inner(i);
        constexpr int16_t lh = style::line_h(style::font_body);
        const Rect16 head(inner.Left(), style::middle(inner, style::line_h(font) + lh, font, style::font_body), inner.Width(), style::line_h(font));
        ui::label(c, layout::left(head, name_width(i, f)), card_name(f), font, style::text_strong);
        ui::label(c, head, ui::raw(f.layer.data()), style::font_body, s.fg_soft, Align_t::RightCenter());
        const Rect16 info(inner.Left(), int16_t(head.Top() + head.Height()), inner.Width(), lh);
        const ui::Text line = f.kind == Kind::file ? ui::raw(f.info.data()) : f.kind == Kind::folder ? ui::tr(N_("Folder"))
                                                                                                     : ui::tr(N_("Previous folder"));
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
        return wait == FileGridModel::Wait::upload    ? ui::tr(N_("A file is arriving"))
            : wait == FileGridModel::Wait::unreadable ? ui::tr(N_("USB drive unreadable"))
                                                      : ui::tr(N_("Reading the USB drive..."));
    }

    ui::Text wait_help(FileGridModel::Wait wait) {
        return wait == FileGridModel::Wait::upload    ? ui::tr(N_("The list comes back when the upload ends."))
            : wait == FileGridModel::Wait::unreadable ? ui::tr(N_("Trying again. If it lasts, unplug the drive and plug it back in."))
                                                      : ui::Text {};
    }

} // namespace

void draw_file_grid(ui::Canvas &c, const FileGridModel &m) {
    c.background(ui::Ground::page);
    if (m.usb && m.wait != FileGridModel::Wait::none) { // dans un sous-dossier, « Retour » au-dessus
        const bool reading = m.wait == FileGridModel::Wait::reading;
        if (m.count) {
            constexpr int16_t h = style::line_h(style::font_title);
            const std::span<const char> help = c.frame().chars(wait_help(m.wait));
            const uint8_t n = help.empty() ? 0 : ui::line_count({ help.data(), help.size() }, grid_wait().Width());
            const Rect16 block = reading ? layout::bottom(grid_wait(), h) : layout::centered(grid_wait(), grid_wait().Width(), int16_t(h + n * style::line_h(style::font_body)));
            ui::label(c, layout::top(block, h), wait_text(m.wait), ui::fit(c, wait_text(m.wait), block.Width()), style::text_soft, Align_t::Center());
            ui::paragraph(c, layout::below(block, h, 0), wait_help(m.wait), style::font_body, style::text_muted, UINT8_MAX, Align_t::Center());
            if (reading) {
                ui::spinner(c, grid_ring(true), m.chrome.spin);
            }
        } else {
            empty_state(c, img::usb_20x16, wait_text(m.wait), wait_help(m.wait), reading, m.chrome.spin);
        }
    } else if (m.count == 0) {
        if (m.usb) {
            empty_state(c, img::print_16x16, ui::tr(N_("No printable file")), ui::tr(N_("Copy a .bgcode file to the USB drive, or send it over the network.")));
        } else {
            empty_state(c, img::usb_20x16, ui::tr(N_("Insert a USB drive")), ui::tr(N_("The files to print will appear here.")));
        }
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
