/// @file
#include "page_home_od3d.hpp"

#include <cstring>

namespace od3d {

namespace {
    using style::Tone;

    /// Carte d'une bobine, selon sa place (layout::spool_parts) : étroite (MMU3) bobine en haut et « n MATIÈRE » dessous ;
    /// large (sans MMU, INDX 3 têtes) bobine à gauche, matière et état à droite ; basse (INDX 8 têtes) petite bobine et
    /// « n MATIÈRE » sur une ligne. Chargée : l'anneau de l'accent, le libellé en texte fort (l'accent n'atteint pas 4,5:1
    /// sur le verre ciblé ni hors des zones calmes : doc/od3d/STYLE.md §11) ; bientôt vide : libellé jaune.
    void spool_card(ui::Canvas &c, Rect16 r, const HomeModel::Spool &s, bool single, ui::State st) {
        if (!c.touches(r)) {
            return;
        }
        ui::body(c, r, ui::skin(ui::Look::card, st, c.ground()));
        const layout::SpoolParts p = layout::spool_parts(r, style::radius_for(r.Height()), single);
        c.spool(p.spool, s.look, p.d, s.loaded ? std::optional<Color>(style::accent) : std::nullopt);
        const Color fg = !s.enabled ? style::text_faint : s.low ? style::warning
            : s.loaded                                         ? style::text_strong
                                                               : style::text_soft;
        if (p.state.IsEmpty()) {
            ui::label(c, p.label, ui::raw(s.label.data()), style::font_body, fg, r.Height() < style::h_button ? Align_t::LeftCenter() : Align_t::Center());
            return;
        }
        ui::label(c, p.label, ui::raw(s.label.data()), single ? style::font_title : style::font_body, fg);
        ui::label(c, p.state, ui::raw(s.state.data()), style::font_body, !s.enabled ? style::text_faint : s.tone == Tone::neutral ? style::text_muted : s.tone == Tone::accent ? style::text_strong : style::tone_text(s.tone));
    }

    /// Carte du dernier fichier : verre, case de la vignette, « Dernier fichier », nom, « Imprimer » (inactif sans fichier).
    /// La case : l'aplat des vignettes quand il y a une vignette à venir (elle s'y peint par-dessus, fenêtre directe de
    /// l'écran : elle arrive sur un fond qui ne change pas, T97) ; sans elle, l'illustration du thème (la scène, dessinée
    /// pour cette case), ou en Classique l'aplat et l'icône du dossier. Ses coins sont ceux de la vignette (radius_small,
    /// ScaledQoiReader::Params de l'écran) : l'image posée dessus ne change pas leur forme.
    void file_card(ui::Canvas &c, const HomeModel &m) {
        if (!c.touches(home_file)) {
            return;
        }
        ui::body(c, home_file, ui::skin(ui::Look::card, {}, c.ground()));
        const bool empty = m.file != HomeModel::File::file || m.no_thumb;
        c.round(home_thumb, style::radius_small, empty && m.scene ? style::canvas : style::thumb_back);
        if (empty && !m.scene) {
            c.icon(point_i16_t { int16_t(home_thumb.Left() + (home_thumb.Width() - style::icon) / 2), int16_t(home_thumb.Top() + (home_thumb.Height() - style::icon) / 2) }, img::folder_full_16x16);
        }
        ui::label(c, home_latest, ui::tr(N_("Latest file")), style::font_body, style::text_muted);
        const ui::Text line = m.file == HomeModel::File::file ? m.name
            : m.file == HomeModel::File::no_file              ? ui::tr(N_("No printable file"))
                                                              : ui::tr(N_("Insert a USB drive"));
        const style::FontRole font = ui::fit(c, line, home_name.Width());
        ui::label(c, home_name, line, font, m.file == HomeModel::File::file ? style::text_strong : style::text_muted);
        // « Print » est déjà traduit « Impression » chez Prusa, d'où une autre clé
        ui::button(c, home_print, { .label = ui::tr(N_("Print now")), .icon = &img::print_16x16, .look = ui::Look::primary },
            ui::state(m.chrome.focus, HomeModel::tag_print, m.file == HomeModel::File::file));
    }

    /// Carte « Températures » : le titre, puis buse, plateau et chambre avec leurs icônes (comme l'en-tête)
    void temps_card(ui::Canvas &c, Rect16 r, const HomeModel &m, ui::State st) {
        if (!c.touches(r)) {
            return;
        }
        ui::body(c, r, ui::skin(ui::Look::card, st, c.ground()));
        const Rect16 lines = layout::centered(r, r.Width() - 2 * style::pad, style::line_h(style::font_title) + style::line_h(style::font_body));
        const ui::Text title = ui::tr(N_("Temperatures"));
        ui::label(c, layout::top(lines, style::line_h(style::font_title)), title, ui::fit(c, title, lines.Width()), style::text_strong);
        // style-debut: en attente du socle (ligne des trois températures avec leurs icônes : temps_line, privée dans ui_od3d.cpp)
        const Rect16 line = layout::bottom(lines, style::line_h(style::font_body));
        const img::Resource *icons[] = { &img::nozzle_16x16, &img::heatbed_16x16, &img::enclosure_16x16 };
        int x = line.Left();
        for (size_t i = 0; i < m.temps.size(); ++i) {
            c.icon(point_i16_t { int16_t(x), line.Top() }, *icons[i]);
            x += style::icon + 2;
            const std::span<const char> t(m.temps[i].data(), strlen(m.temps[i].data()));
            const int w = int(ui::glyphs(t)) * style::char_w(style::font_body);
            c.text(Rect16(x, line.Top(), w, line.Height()), t, style::font_body, style::text_soft);
            x += w + style::gap_chrome;
        }
        // style-fin
    }
} // namespace

void draw_home(ui::Canvas &c, const HomeModel &m) {
    c.background(ui::Ground::illustration);
    const uint8_t n = std::min(m.spool_count, HomeModel::max_spools);
    for (uint8_t i = 0; i < n; ++i) {
        spool_card(c, home_spool(i, n, m.mmu), m.spools[i], n == 1, ui::state(m.chrome.focus, HomeModel::tag_spool0 + i, m.spools[i].enabled));
    }
    if (m.mmu) {
        ui::tile(c, home_mmu, { .icon = &img::settings_16x16, .title = m.mmu_label ? ui::raw("MMU >") : ui::Text {}, .stacked = true },
            ui::state(m.chrome.focus, HomeModel::tag_mmu, m.mmu_enabled));
    }
    file_card(c, m);
    ui::tile(c, home_bottom(0), { .icon = &img::folder_full_16x16, .title = ui::tr(N_("Files")), .subtitle = m.files_sub }, ui::state(m.chrome.focus, HomeModel::tag_files));
    temps_card(c, home_bottom(1), m, ui::state(m.chrome.focus, HomeModel::tag_temps));
    ui::tile(c, home_bottom(2), { .icon = &img::calibrate_white_16x16, .tile = style::tile_motion, .title = ui::tr(N_("Control")), .subtitle = ui::raw("Axes") },
        ui::state(m.chrome.focus, HomeModel::tag_control));
}

} // namespace od3d
