/// @file
#include "page_home_od3d.hpp"

#include <algorithm>

namespace od3d {

namespace {
    using style::Tone;

    /// Carte d'une bobine, selon sa place (layout::spool_parts) : étroite (MMU3) bobine en haut et « n MATIÈRE » dessous ;
    /// large (sans MMU, INDX 3 têtes) bobine à gauche, matière et état à droite ; basse (INDX 8 têtes) petite bobine et
    /// « n MATIÈRE » sur une ligne. Chargée : l'anneau de l'accent, le libellé en texte fort (l'accent n'atteint pas 4,5:1
    /// sur le verre ciblé ni hors des zones calmes : doc/od3d/STYLE.md §11) ; bientôt vide : libellé jaune et triangle.
    void spool_card(ui::Canvas &c, Rect16 r, const HomeModel::Spool &s, bool single, ui::State st) {
        if (!c.touches(r)) {
            return;
        }
        ui::body(c, r, ui::skin(ui::Look::card, st, c.ground()));
        const layout::SpoolParts p = layout::spool_parts(r, style::radius_for(r.Height()), single);
        c.spool(p.spool, s.look, p.d, s.loaded ? std::optional<Color>(style::accent) : std::nullopt);
        const Color fg = !s.enabled ? style::text_faint : s.low ? style::warning
            : s.loaded                                          ? style::text_strong
                                                                : style::text_soft;
        // Bientôt vide : le triangle de l'étagère, pas la couleur seule
        const bool low = s.low && s.enabled;
        if (p.state.IsEmpty()) {
            if (low) {
                const Rect16 side = layout::right(layout::inset(r, style::gap_s), style::icon);
                ui::tone_icon(c, r.Height() < style::h_button ? layout::centered(side, style::icon, style::icon).TopLeft() : side.TopLeft(), Tone::warning);
            }
            ui::label(c, p.label, ui::raw(s.label.data()), style::font_body, fg, r.Height() < style::h_button ? Align_t::LeftCenter() : Align_t::Center());
            return;
        }
        ui::label(c, p.label, ui::raw(s.label.data()), single ? style::font_title : style::font_body, fg);
        if (low) {
            ui::tone_icon(c, p.state.TopLeft(), Tone::warning);
        }
        ui::label(c, low ? layout::after(p.state, style::icon, style::ring) : p.state, ui::raw(s.state.data()), style::font_body, !s.enabled ? style::text_faint : s.tone == Tone::neutral ? style::text_muted
                : s.tone == Tone::accent                                                                                                                                                   ? style::text_strong
                                                                                                                                                                                           : style::tone_text(s.tone));
    }

    /// Durée et poids du dernier fichier, ou avancement de l'impression. Dans un puits, opaque : sous la zone calme des
    /// textes, l'illustration d'un thème passe derrière la carte
    void facts(ui::Canvas &c, const HomeModel &m) {
        const bool pair = m.facts[1][0];
        if (!m.printing && !m.facts[0][0] && !pair) {
            return;
        }
        ui::body(c, home_facts, ui::skin(ui::Look::well, {}, c.ground()));
        const Rect16 in = layout::inset(home_facts, style::gap_s);
        if (m.printing) {
            ui::label(c, layout::above(in, style::h_bar, style::ring), ui::raw(m.print_percent.data()), style::font_value, style::text_strong, Align_t::Center());
            ui::bar(c, layout::centered(layout::bottom(in, style::h_bar), in.Width() - 2 * style::gap_s, style::h_bar), m.percent);
            return;
        }
        for (uint8_t i = 0; i < m.facts.size(); ++i) {
            const Rect16 line = m.facts[0][0] && pair ? layout::row(in, 2, i, 0) : in;
            ui::label(c, line, ui::raw(m.facts[i].data()), style::font_body, i ? style::text_soft : style::text_strong, Align_t::Center());
        }
    }

    /// Carte du dernier fichier : verre, case de la vignette, les textes, « Imprimer » (inactif sans clé ; sans fichier, « Parcourir » les
    /// dossiers) ; pendant
    /// une impression, la sienne et « Voir ».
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
            c.icon(point_i16_t { int16_t(home_thumb.Left() + (home_thumb.Width() - style::icon) / 2), int16_t(home_thumb.Top() + (home_thumb.Height() - style::icon) / 2) }, m.file == HomeModel::File::file ? img::print_16x16 : img::folder_full_16x16);
        }
        if (m.printing) {
            ui::label(c, home_latest, ui::raw(m.print_line.data()), style::font_body, style::text_strong);
            ui::label(c, home_name, m.name, style::font_body, style::text_soft);
        } else {
            const ui::Text line = m.file == HomeModel::File::file ? m.name
                : m.file == HomeModel::File::no_file              ? ui::tr(N_("No file here: look in the folders")) // PAGES-18 : les dossiers ne sont pas lus ici
                                                                  : ui::tr(N_("Insert a USB drive"));
            const Color fg = m.file == HomeModel::File::file ? style::text_strong : style::text_muted;
            const std::span<const char> s = c.frame().chars(line);
            if (std::find(s.begin(), s.end(), '\n') == s.end() && ui::glyphs(s) * style::char_w(style::font_body) <= home_name.Width()) {
                ui::label(c, home_latest, ui::tr(N_("Latest file")), style::font_body, style::text_muted);
                ui::label(c, home_name, line, ui::fit(c, line, home_name.Width()), fg);
            } else {
                ui::paragraph(c, home_long_name, line, style::font_body, fg, 2);
            }
        }
        facts(c, m);
        // « Print » est déjà traduit « Impression » chez Prusa, d'où une autre clé
        const bool browse = !m.printing && m.file == HomeModel::File::no_file;
        ui::button(c, home_print, { .label = m.printing ? ui::tr(N_("View print")) : browse ? ui::tr(N_("Browse"))
                                                                                            : ui::tr(N_("Print now")),
                                      .icon = browse ? &img::folder_full_16x16 : &img::print_16x16,
                                      .look = ui::Look::primary },
            ui::state(m.chrome.focus, HomeModel::tag_print, m.printing || m.file != HomeModel::File::no_usb));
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
        const ui::IconValue items[] = { { &img::nozzle_16x16, ui::raw(m.temps[0].data()) }, { &img::heatbed_16x16, ui::raw(m.temps[1].data()) },
            { &img::enclosure_16x16, ui::raw(m.temps[2].data()) } };
        ui::icon_values(c, layout::bottom(lines, style::line_h(style::font_body)), items, style::text_soft);
    }
} // namespace

void draw_home(ui::Canvas &c, const HomeModel &m) {
    c.background(ui::Ground::illustration);
    const uint8_t n = std::min(m.spool_count, HomeModel::max_spools);
    for (uint8_t i = 0; i < n; ++i) {
        spool_card(c, home_spool(i, n, m.mmu), m.spools[i], n == 1, ui::state(m.chrome.focus, HomeModel::tag_spool0 + i, m.spools[i].enabled));
    }
    if (m.mmu) {
        // L'icône de l'onglet Atelier, qu'elle ouvre (l'engrenage est celle des Réglages)
        ui::tile(c, home_mmu, { .icon = &img::user_filament_16x16, .title = m.mmu_label ? ui::raw("MMU") : ui::Text {}, .stacked = true, .accessory = m.mmu_label ? ui::Accessory::chevron : ui::Accessory::none },
            ui::state(m.chrome.focus, HomeModel::tag_mmu, m.mmu_enabled));
    }
    file_card(c, m);
    ui::tile(c, home_bottom(0), { .icon = &img::folder_full_16x16, .title = ui::tr(N_("Files")), .subtitle = m.files_sub }, ui::state(m.chrome.focus, HomeModel::tag_files));
    temps_card(c, home_bottom(1), m, ui::state(m.chrome.focus, HomeModel::tag_temps));
    ui::tile(c, home_bottom(2), { .icon = &img::calibrate_white_16x16, .tile = style::tile_motion, .title = ui::tr(N_("Control")), .subtitle = ui::tr(N_("Axes")) },
        ui::state(m.chrome.focus, HomeModel::tag_control, m.control_enabled));
}

} // namespace od3d
