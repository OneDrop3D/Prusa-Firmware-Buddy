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
        const Color fg = !s.enabled ? style::text_faint : s.low ? style::warning
            : s.loaded                                          ? style::text_strong
                                                                : style::text_soft;
        // Bientôt vide : le triangle de l'étagère, pas la couleur seule ; à côté de la bobine, au milieu avec elle
        const bool low = s.low && s.enabled, beside = low && p.state.IsEmpty() && r.Height() >= style::h_button;
        const int16_t shift = beside ? (style::gap_s + style::icon) / 2 : 0;
        c.spool({ int16_t(p.spool.x - shift), p.spool.y }, s.look, p.d, s.loaded ? std::optional<Color>(style::accent) : std::nullopt);
        if (beside) {
            const Rect16 image = p.spool_image();
            ui::tone_icon(c, { int16_t(image.Left() + image.Width() + style::gap_s - shift), int16_t(p.spool.y + (p.d - style::icon) / 2) }, Tone::warning);
        }
        if (p.state.IsEmpty()) {
            if (low && !beside) {
                ui::tone_icon(c, layout::centered(layout::right(layout::before(r, style::pad_s, 0), style::icon), style::icon, style::icon).TopLeft(), Tone::warning);
            }
            ui::label(c, p.label, ui::raw(s.label.data()), style::font_body, fg, r.Height() < style::h_button ? Align_t::LeftCenter() : Align_t::Center());
            return;
        }
        ui::label(c, p.label, ui::raw(s.label.data()), single ? style::font_title : style::font_body, fg);
        if (low) {
            ui::tone_icon(c, p.state.TopLeft(), Tone::warning);
        }
        ui::label(c, low ? layout::after(p.state, style::icon, style::gap_s) : p.state, ui::raw(s.state.data()), style::font_body, !s.enabled ? style::text_faint : s.tone == Tone::neutral ? style::text_muted
                : s.tone == Tone::accent                                                                                                                                                    ? style::text_strong
                                                                                                                                                                                            : style::tone_text(s.tone));
    }

    /// « MMU » : l'icône de l'onglet Atelier, qu'elle ouvre, dans sa tuile à la place d'une bobine ; sans libellé, au milieu
    void mmu_card(ui::Canvas &c, const HomeModel &m) {
        const Rect16 r = home_mmu;
        if (!c.touches(r)) {
            return;
        }
        const ui::Skin s = ui::skin(ui::Look::card, ui::state(m.chrome.focus, HomeModel::tag_mmu, m.mmu_enabled), c.ground());
        ui::body(c, r, s);
        const layout::SpoolParts p = layout::spool_parts(r, style::radius_for(r.Height()), false);
        const ui::Text name = m.mmu_label ? ui::raw("MMU") : ui::tr(N_("Workshop"));
        const bool named = m.mmu_label || ui::width(c.frame().chars(name)) <= r.Width() - 2 * style::pad_s;
        const Rect16 t = layout::centered(named ? p.spool_image() : r, p.d, p.d);
        c.round(t, style::radius_small, style::tile_filament);
        c.icon(layout::centered(t, style::icon, style::icon).TopLeft(), img::user_filament_16x16, s.icon);
        if (named) {
            ui::label(c, p.label, name, style::font_body, s.fg, Align_t::Center());
        }
    }

    /// Une carte du bas : son titre ; dessous, l'icône et l'état. L'icône devant le titre, « Températures » ne tenait pas dans
    /// une carte de la largeur des deux autres
    void door(ui::Canvas &c, Rect16 r, const ui::Text &title, const img::Resource *icon, const ui::Text &state, ui::State st) {
        if (!c.touches(r)) {
            return;
        }
        const ui::Skin s = ui::skin(ui::Look::card, st, c.ground());
        ui::body(c, r, s);
        const Rect16 in = layout::before(layout::after(r, style::pad, 0), style::pad - style::line_w, 0); // une lettre finit un point avant sa chasse
        const style::FontRole font = ui::fit(c, title, in.Width());
        const int16_t title_h = style::line_h(font), state_h = style::line_h(style::font_body);
        const int16_t y = style::middle(r, title_h + state_h, font, style::font_body);
        ui::label(c, Rect16(in.Left(), y, in.Width(), title_h), title, font, st.disabled ? style::text_faint : style::text_strong);
        const Rect16 line(in.Left(), int16_t(y + title_h), in.Width(), state_h);
        if (icon) {
            c.icon(line.TopLeft(), *icon, s.icon);
        }
        ui::label(c, icon ? layout::after(line, style::icon, style::pad_s) : line, state, style::font_body, s.fg_soft);
    }

    /// Durée et poids du dernier fichier, ou avancement de l'impression, à gauche du bouton
    void facts(ui::Canvas &c, const HomeModel &m) {
        if (m.printing) {
            constexpr int16_t ink = style::ink_bottom(style::font_value) - style::ink_top(style::font_value);
            constexpr Rect16 block = layout::centered(home_facts, home_facts.Width(), ink + style::gap + style::h_bar);
            ui::label(c, layout::centered(layout::top(block, ink), block.Width(), style::line_h(style::font_value)), ui::raw(m.print_percent.data()), style::font_value, style::text_strong);
            ui::bar(c, layout::bottom(block, style::h_bar), m.percent);
            return;
        }
        const bool both = m.facts[0][0] && m.facts[1][0];
        const Rect16 lines = layout::lines(home_facts, both ? 2 : 1);
        for (uint8_t i = 0; i < m.facts.size(); ++i) {
            if (m.facts[i][0]) {
                ui::label(c, layout::row(lines, both ? 2 : 1, both ? i : 0, 0), ui::raw(m.facts[i].data()), style::font_body, i ? style::text_soft : style::text_strong);
            }
        }
    }

    /// Carte du dernier fichier : verre, case de la vignette, les textes, « Imprimer » (inactif sans clé ; sans fichier, « Parcourir » les
    /// dossiers) ; pendant
    /// une impression, la sienne et « Voir ».
    /// La case : l'aplat des vignettes quand il y a une vignette à venir (elle s'y peint par-dessus, fenêtre directe de
    /// l'écran : elle arrive sur un fond qui ne change pas, T97) ; sans elle, l'illustration du thème (la scène, dessinée
    /// pour cette case), ou en Classique l'aplat et l'icône du dossier. L'image (home_image, Thumb) reste
    /// sous ses coins arrondis.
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
                : m.file == HomeModel::File::reading              ? ui::tr(N_("Reading the USB drive..."))
                : m.file == HomeModel::File::unreadable           ? ui::tr(N_("USB drive unreadable"))
                                                                  : ui::tr(N_("Insert a USB drive"));
            const Color fg = m.file == HomeModel::File::file ? style::text_strong : style::text_muted;
            const std::span<const char> s = c.frame().chars(line);
            if (std::find(s.begin(), s.end(), '\n') == s.end() && ui::width(s) <= home_name.Width()) {
                ui::label(c, home_latest, ui::tr(N_("Latest file")), style::font_body, style::text_muted);
                ui::label(c, home_name, line, ui::fit(c, line, home_name.Width()), fg);
            } else {
                ui::paragraph(c, home_long_name, line, style::font_body, fg, 2);
            }
        }
        facts(c, m);
        // « Print » est déjà traduit « Impression » chez Prusa, d'où une autre clé
        const bool browse = !m.printing && (m.file == HomeModel::File::no_file || m.file == HomeModel::File::unreadable);
        ui::button(c, home_print, { .label = m.printing ? ui::tr(N_("View print")) : browse ? ui::tr(N_("Browse"))
                                                                                            : ui::tr(N_("Print now")),
                                      .icon = browse ? &img::folder_full_16x16 : &img::print_16x16,
                                      .look = ui::Look::primary },
            ui::state(m.chrome.focus, HomeModel::tag_print, m.printing || browse || m.file == HomeModel::File::file));
    }
} // namespace

void draw_home(ui::Canvas &c, const HomeModel &m) {
    c.background(ui::Ground::illustration);
    const uint8_t n = std::min(m.spool_count, HomeModel::max_spools);
    for (uint8_t i = 0; i < n; ++i) {
        spool_card(c, home_spool(i, n, m.mmu), m.spools[i], n == 1, ui::state(m.chrome.focus, HomeModel::tag_spool0 + i, m.spools[i].enabled));
    }
    if (m.mmu) {
        mmu_card(c, m);
    }
    file_card(c, m);
    const auto state = [&m](uint8_t tag, bool on = true) { return ui::state(m.chrome.focus, tag, on); };
    door(c, home_bottom(0), ui::tr(N_("Files")), &img::folder_full_16x16, m.files_sub, state(HomeModel::tag_files));
    // Les valeurs sont dans l'en-tête, juste au-dessus : ici, ce qui se passe
    door(c, home_bottom(1), ui::tr(N_("Temperatures")), m.temps_icon, ui::raw(m.temps_sub.data()), state(HomeModel::tag_temps));
    door(c, home_bottom(2), ui::tr(N_("Control")), &img::calibrate_white_16x16, ui::tr(N_("Axes")), state(HomeModel::tag_control, m.control_enabled));
}

} // namespace od3d
