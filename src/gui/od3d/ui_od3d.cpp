/// @file
/// OneDrop3D : les composants (ui_od3d.hpp, PLAN_2026-12-10_interface.md §3.4 à §3.8). Chaque composant peint par le
/// Canvas, d'après son rectangle, sa …Spec, son état et la palette du thème lue au dessin ; rien n'est gardé d'un appel
/// à l'autre. Les cotes de l'en-tête et des onglets sont celles de od3d::Header et od3d::TabBar (widgets_od3d.cpp) :
/// les zones calmes des illustrations en dépendent.
#include "ui_od3d.hpp"

#include "motion_od3d.hpp"
#include "spinner_od3d.hpp"
#include "spool_draw.hpp"
#include "text_od3d.hpp"
#include "theme_od3d.hpp"

#include <algorithm>
#include <cstring>
#include <string_view>

namespace od3d::ui {

namespace {

    constexpr int16_t icon_gap = 6; ///< icône → texte d'un bouton
    constexpr int16_t notch_w = 3; ///< encoche de la sélection (choix B)
    constexpr int16_t mark_w = 8; ///< carré de légende
    constexpr int16_t mark_gap = 6; ///< carré de légende → texte
    constexpr int16_t chrome_h = 40, compact_h = 31; ///< en-tête normal et compact (widgets_od3d.cpp, Geometry)
    constexpr int16_t temps_w = 173; ///< bouton des températures (widgets_od3d.cpp, temps_w)
    constexpr int16_t island_w = 150, island_pad = 7, island_text_gap = 5, island_text_end = 4;
    constexpr int16_t ring_w = 3; ///< anneau d'attente et de la pastille
    constexpr int16_t step_pitch = 19; ///< pas d'une liste d'étapes
    constexpr int16_t handle_w = 36, handle_h = 4, handle_dy = 5; ///< poignée d'une feuille

    int16_t cw(style::FontRole f) {
        return style::char_w(f);
    }

    /// L'icône d'un composant selon sa peau. Sur l'accent, toute l'icône prend la couleur du texte (on_accent) : passer
    /// les seuls gris au noir laissait l'orange d'une bobine ou d'une buse se perdre sur l'accent
    void skin_icon(Canvas &c, point_i16_t at, const img::Resource &res, const Skin &s) {
        if (s.icon == IconLook::black) {
            c.icon(at, res, s.fg);
        } else {
            c.icon(at, res, s.icon);
        }
    }

    /// Les octets des n premiers caractères de s
    size_t bytes_of(std::span<const char> s, size_t n) {
        size_t i = 0;
        for (size_t k = 0; i < s.size() && k <= n; ++i) {
            if ((uint8_t(s[i]) & 0xC0) != 0x80 && k++ == n) {
                break;
            }
        }
        return i;
    }

    /// La ligne i de s (lignes séparées par '\n')
    std::span<const char> line_of(std::span<const char> s, int i) {
        size_t start = 0;
        for (size_t k = 0; k < s.size() && i > 0; ++k) {
            if (s[k] == '\n') {
                start = k + 1;
                --i;
            }
        }
        if (i > 0) {
            return {};
        }
        size_t end = start;
        while (end < s.size() && s[end] != '\n') {
            ++end;
        }
        return s.subspan(start, end - start);
    }

    int lines_in(std::span<const char> s) {
        return s.empty() ? 0 : 1 + int(std::count(s.begin(), s.end(), '\n'));
    }

    /// Une ligne dans r ; trop longue, ou suivie d'un texte qui ne se voit pas (more) : elle finit par « ... »
    /// (text::ellipsize), jamais coupée net
    void put(Canvas &c, Rect16 r, std::span<const char> s, style::FontRole f, Color fg, Align_t align = Align_t::LeftCenter(), bool more = false) {
        s = line_of(s, 0);
        if ((s.empty() && !more) || !c.touches(r)) {
            return;
        }
        const size_t fits = r.Width() / cw(f);
        if (!more && glyphs(s) <= fits) {
            c.text(r, s, f, fg, align);
            return;
        }
        if (fits < 3) {
            return;
        }
        size_t n = bytes_of(s, fits - 3);
        while (n && (s[n - 1] == ' ' || (n >= 2 && s[n - 2] == '\xC2' && s[n - 1] == '\xB7'))) {
            n -= s[n - 1] == ' ' ? 1 : 2; // ni espace ni « · » juste avant « ... »
        }
        // Le texte coupé puis « ... », côte à côte : la boîte du tout posée selon align (sans copie sur la pile)
        const int head = int(glyphs(s.first(n))) * cw(f), dots = 3 * cw(f);
        Rect16 box(0, 0, uint16_t(head + dots), style::line_h(f));
        box.Align(r, align);
        c.text(Rect16(box.Left(), box.Top(), uint16_t(head), box.Height()), s.first(n), f, fg, Align_t::LeftTop());
        c.text(Rect16(int16_t(box.Left() + head), box.Top(), uint16_t(dots), box.Height()), std::span<const char>("...", 3), f, fg, Align_t::LeftTop());
    }

    /// Une ligne coupée aux espaces (UI-03, le bandeau d'état) : trop longue, elle s'arrête au dernier mot entier qui
    /// laisse la place de « ... » ; un mot seul plus long que la ligne est coupé au caractère, comme put()
    void put_words(Canvas &c, Rect16 r, std::span<const char> s, style::FontRole f, Color fg) {
        const size_t fits = r.Width() / cw(f);
        if (glyphs(s) <= fits || fits < 3) {
            put(c, r, s, f, fg);
            return;
        }
        const text::Line l = text::next_line(std::string_view(s.data(), s.size()), 0, fits - 3);
        put(c, r, l.columns_used <= fits - 3 ? s.first(l.end) : s, f, fg, Align_t::LeftCenter(), true);
    }

    /// Largeur en px de la 1re ligne de s
    int16_t width_of(std::span<const char> s, style::FontRole f) {
        return int16_t(glyphs(s) * cw(f));
    }

    /// Une ligne de texte de la police f, haute de line_h(f), à (x, y)
    Rect16 line_at(int x, int y, int w, style::FontRole f) {
        return Rect16(int16_t(x), int16_t(y), uint16_t(std::max(w, 0)), style::line_h(f));
    }

    /// Lignes de s coupées par text::next_line pour tenir en max caractères ; fits : toutes tiennent, sans mot trop long,
    /// en max_lines lignes au plus
    struct Wrapped {
        std::array<std::span<const char>, 3> line;
        uint8_t n = 0;
        bool fits = true;
    };
    Wrapped wrap(std::span<const char> s, size_t max, uint8_t max_lines) {
        Wrapped w;
        const std::string_view all(s.data(), s.size());
        uint8_t count = 0;
        for (size_t at = 0; at < all.size(); ++count) {
            const text::Line l = text::next_line(all, at, max);
            if (count < max_lines && count < w.line.size()) {
                w.line[count] = s.subspan(l.begin, l.end - l.begin);
            }
            w.fits = w.fits && l.columns_used <= max;
            at = l.next;
        }
        w.fits = w.fits && count <= max_lines;
        w.n = std::min(count, max_lines);
        return w;
    }

    /// v en décimal (0 à 999), rend les octets écrits
    size_t decimal(char *out, int v) {
        v = std::clamp(v, 0, 999);
        size_t n = 0;
        if (v >= 100) {
            out[n++] = char('0' + v / 100);
        }
        if (v >= 10) {
            out[n++] = char('0' + v / 10 % 10);
        }
        out[n++] = char('0' + v % 10);
        return n;
    }

    void disc_at(Canvas &c, Rect16 r, Color fill) {
        c.round(r, style::pill(r.Height()), fill);
    }

    /// La coche en at : elle se trace quand elle arrive sur une page déjà là (une action a réussi)
    void check_mark(Canvas &c, point_i16_t at, Color fg) {
        const Rect16 r(at, style::icon, style::icon);
        if (!c.touches(r)) {
            return;
        }
        const int w = motion::follow(motion::What::check, r, style::icon, motion::medium).now();
        c.within(layout::left(r, int16_t(w))).icon(at, img::ok_16x16, fg);
    }

    /// Entre éteint et allumé : le bouton s'étire comme une goutte vers son nouveau bord, et le corps clair grandit avec lui.
    /// Aux deux bouts, le dessin posé : un disque gris dans un contour, ou un corps plein et son trou
    void toggle_moving(Canvas &c, Rect16 r, const motion::Shown &m, State st) {
        const Color off = st.disabled ? style::text_faint : style::text_muted;
        const uint8_t on = uint8_t(std::min(m.now(), 255));
        const int travel = r.Width() - r.Height(), grown = style::gap_s * m.now() / 256; // le corps déborde du bouton, de 0 à gap_s
        const Rect16 rest = layout::inset(layout::left(r, r.Height()), style::gap_s); // le bouton éteint ; allumé, le même à droite
        const int a = travel * std::min(m.front(), m.back()) / 256, b = travel * std::max(m.front(), m.back()) / 256;
        const Rect16 drop(int16_t(rest.Left() + a), rest.Top(), uint16_t(rest.Width() + b - a), rest.Height());
        const Rect16 lit = Rect16::fromLTRB(int16_t(rest.Left() - grown), int16_t(rest.Top() - grown), int16_t(drop.Left() + drop.Width() + grown), int16_t(rest.Top() + rest.Height() + grown));
        c.border(r, style::pill(r.Height()), off, style::border_w);
        c.round(lit, style::pill(lit.Height()), Color::mix(off, COLOR_WHITE, on));
        c.round(drop, style::pill(drop.Height()), Color::mix(off, style::surface, on));
    }

    const img::Resource &tone_res(Tone t) {
        switch (t) {
        case Tone::ok:
            return img::ok_16x16;
        case Tone::warning:
            return img::warning_16x16;
        case Tone::danger:
            return img::error_16x16;
        default:
            return img::info_16x16;
        }
    }

} // namespace

// ---- Peau ----

Skin skin(Look look, State st, Ground ground) {
    Skin s { .fill = style::surface, .fill_alpha = 255, .border = style::line, .border_w = 0, .fg = style::text, .fg_soft = style::text_muted, .icon = IconLook::plain };
    switch (look) {
    case Look::card:
        s.fill = ground == Ground::illustration ? style::glass : style::surface;
        s.border_w = style::choices.card_edge ? style::line_w : 0;
        break;
    case Look::raised:
        s.fill = style::secondary;
        break;
    case Look::primary:
        s.fill = style::accent;
        s.fg = s.fg_soft = style::on_accent;
        s.icon = IconLook::black;
        break;
    case Look::outline:
        s.fill_alpha = 0;
        s.border_w = style::line_w;
        s.fg = style::text_soft;
        break;
    case Look::selected:
        s.fill = style::choice;
        s.fg = style::text_strong;
        if (style::choices.selection_notch) {
            s.notch = true;
        } else {
            s.border = style::accent;
            s.border_w = style::border_w;
        }
        break;
    case Look::warning:
        s.fill_alpha = 0;
        s.border = style::warning;
        s.border_w = style::border_w;
        s.fg = style::warning;
        break;
    case Look::danger:
        s.fill_alpha = 0;
        s.border = style::danger;
        s.border_w = style::border_w;
        s.fg = style::text_danger;
        break;
    case Look::well:
        s.fill = style::thumb_back;
        s.fg = style::text_muted;
        break;
    }
    if (st.focused && look == Look::primary) {
        s.frame = true; // l'accent reste plein : éclairci, le bouton ciblé avait l'air éteint
    } else if (st.focused && look != Look::well) {
        s.fill = s.fill_alpha ? style::focused(s.fill) : style::secondary; // un aspect sans corps prend le corps secondary
        s.fill_alpha = 255;
        s.fg_soft = style::text_soft; // text_muted sur le relief éclairci : moins de 4,5:1
    }
    if (st.disabled) {
        s.fg = s.fg_soft = style::text_faint;
        s.icon = IconLook::dimmed;
        if (look == Look::primary) {
            s.fill = style::secondary;
        }
        if (look == Look::warning || look == Look::danger || look == Look::selected) {
            s.border = style::line;
        }
    }
    return s;
}

void body(Canvas &c, Rect16 r, const Skin &s, bool disc) {
    if (!c.touches(r)) {
        return;
    }
    const uint8_t rad = disc ? uint8_t(std::min<int>(r.Width(), r.Height()) / 2) : style::radius_for(r.Height());
    if (s.fill_alpha) {
        c.round(r, rad, s.fill, s.fill_alpha);
    }
    if (s.notch) {
        c.within(layout::left(r, notch_w)).round(r, rad, style::accent);
    }
    if (s.border_w) {
        c.border(r, rad, s.border, s.border_w);
    }
    if (s.frame) {
        c.border(layout::inset(r, style::ring), uint8_t(rad - style::ring), s.fg, style::border_w);
    }
}

style::FontRole fit(Canvas &c, const Text &t, uint16_t width) {
    return glyphs(c.frame().chars(t)) * cw(style::font_title) <= width ? style::font_title : style::font_body;
}

void label(Canvas &c, Rect16 r, const Text &t, style::FontRole font, Color fg, Align_t align) {
    if (t.empty() || !c.touches(r)) {
        return;
    }
    put(c, r, c.frame().chars(t), font, fg, align);
}

uint8_t line_count(std::string_view t, uint16_t width) {
    uint8_t n = 0;
    for (size_t at = 0; at < t.size(); ++n) {
        at = text::next_line(t, at, width / cw(style::font_body)).next;
    }
    return n;
}

uint8_t paragraph(Canvas &c, Rect16 r, const Text &t, style::FontRole font, Color fg, uint8_t lines, Align_t align, std::optional<Color> soft) {
    if (t.empty()) {
        return 0;
    }
    const std::span<const char> s = c.frame().chars(t);
    const std::string_view all(s.data(), s.size());
    const int lh = style::line_h(font);
    const size_t columns = std::max(r.Width() / cw(font), 1);
    const uint8_t room = uint8_t(std::min<int>(lines, r.Height() / lh));
    uint8_t n = 0;
    bool after_break = false; // après le premier '\n' : soft
    for (size_t at = 0; at < all.size() && n < room; ++n) {
        const text::Line l = text::next_line(all, at, columns);
        const bool more = n + 1 == room && l.next < all.size();
        // La dernière ligne qui laisse du texte : autant qu'il en tient, puis « ... »
        const std::span<const char> line = more ? s.subspan(l.begin) : s.subspan(l.begin, l.end - l.begin);
        put(c, line_at(r.Left(), r.Top() + lh * n, r.Width(), font), line, font, after_break && soft ? *soft : fg, align, more);
        after_break = after_break || (l.end < all.size() && all[l.end] == '\n');
        at = l.next;
    }
    return n;
}

// ---- Bouton ----

namespace {
    std::array<Rect16, 4> primaries {}; ///< REGL-1 : corps des actions principales actives peintes (le plus ancien remplacé)
    uint8_t next_primary = 0;
} // namespace

bool primary_at(Rect16 zone_rect) {
    return std::any_of(primaries.begin(), primaries.end(), [&](Rect16 p) { return !p.IsEmpty() && style::with_ring(p) == zone_rect; });
}

void button(Canvas &c, Rect16 r, const ButtonSpec &spec, State st) {
    if (!c.touches(r)) {
        return;
    }
    // REGL-1 : ce corps est-il l'action principale (Zone::windowEvent y joue « Confirmer ») ? Repeint autrement : non
    if (const auto it = std::find(primaries.begin(), primaries.end(), r); spec.look == Look::primary && !st.disabled) {
        if (it == primaries.end()) {
            primaries[next_primary++ % primaries.size()] = r;
        }
    } else if (it != primaries.end()) {
        *it = Rect16();
    }
    const Skin s = skin(spec.look, st, c.ground());
    body(c, r, s, spec.disc);
    const int iw = spec.icon ? spec.icon->w : spec.spool ? spec.spool_d : 0;
    // Un texte seul dans une colonne étroite (moins de 9 caractères à pad_s des bords : le pied de l'écran Impression,
    // 86 px) va jusqu'à ring des bords : 9 caractères par ligne (« Reprendre »)
    const int margin = !iw && !spec.dot && r.Width() - 2 * style::pad_s < 9 * cw(spec.font) ? style::ring : style::pad_s;
    const int avail = r.Width() - 2 * margin;
    const int cy = r.Top() + r.Height() / 2;
    const auto lead = [&](int x) {
        if (spec.icon) {
            skin_icon(c, point_i16_t { int16_t(x), int16_t(cy - spec.icon->h / 2) }, *spec.icon, s);
        } else if (spec.spool) {
            c.spool(point_i16_t { int16_t(x), int16_t(cy - spec.spool_d / 2) }, *spec.spool, spec.spool_d);
        }
    };
    if (spec.dot) {
        label(c, Rect16(r.Left() + style::pad_s, r.Top(), uint16_t(std::max(avail - style::dot - style::gap_s, 0)), r.Height()), spec.label, style::font_body, s.fg);
        dot(c, point_i16_t { int16_t(r.Left() + r.Width() - style::pad_s - style::dot), int16_t(cy - style::dot / 2) }, *spec.dot);
        return;
    }
    if (spec.accessory != Accessory::none) {
        // Un réglage oui/non : l'interrupteur à droite, comme dans une liste ; le libellé à gauche, sur 2 lignes s'il le faut
        const int16_t aw = accessory_w(spec.accessory);
        accessory(c, point_i16_t { int16_t(r.Left() + r.Width() - style::pad_s - aw), int16_t(cy) }, spec.accessory, st);
        const std::span<const char> text = c.frame().chars(spec.label);
        const int w = std::max(avail - aw - style::gap_s, 0), lh = style::line_h(spec.font);
        const Wrapped lines = wrap(text, size_t(w / cw(spec.font)), r.Height() >= style::h_button_s ? 2 : 1);
        const int y0 = r.Top() + (r.Height() - lh * lines.n) / 2;
        for (int i = 0; i < lines.n; ++i) {
            const bool cut = !lines.fits && i == lines.n - 1; // la suite, que put() finit par « ... »
            put(c, line_at(r.Left() + style::pad_s, y0 + lh * i, w, spec.font), cut ? text.subspan(size_t(lines.line[i].data() - text.data())) : lines.line[i], spec.font, s.fg);
        }
        return;
    }
    const std::span<const char> text = c.frame().chars(spec.label);
    if (text.empty()) {
        lead(r.Left() + (r.Width() - iw) / 2);
        return;
    }
    const style::FontRole f = spec.font;
    const int lh = style::line_h(f);
    const int tw = width_of(text, f);
    const int lead_w = iw ? iw + icon_gap : 0;
    if (lines_in(text) == 1 && lead_w + tw <= avail) {
        const int x = r.Left() + (r.Width() - lead_w - tw) / 2;
        lead(x);
        c.text(Rect16(int16_t(x + lead_w), r.Top(), uint16_t(tw), r.Height()), text, f, s.fg);
        return;
    }
    // Trop long : icône à gauche, texte sur 2 lignes ; si un mot ne tient toujours pas, le texte seul (une puce : une ligne)
    const int tx = r.Left() + margin + lead_w, tw2 = r.Left() + r.Width() - margin - tx;
    const bool two = r.Height() >= style::h_button_s;
    Wrapped lines = wrap(text, size_t(tw2 / cw(f)), 2);
    bool with_icon = iw != 0;
    if (!(two && lines.fits)) {
        lines = wrap(text, size_t(avail / cw(f)), two ? 2 : 1);
        with_icon = false;
    }
    if (with_icon) {
        lead(r.Left() + margin);
    }
    const int w = with_icon ? tw2 : avail, x = with_icon ? tx : r.Left() + margin;
    const int y0 = r.Top() + (r.Height() - lh * lines.n) / 2;
    for (int i = 0; i < lines.n; ++i) {
        // Texte coupé : la dernière ligne garde la suite, que put() finit par « ... »
        const bool cut = !lines.fits && i == lines.n - 1;
        const std::span<const char> s_i = cut ? text.subspan(size_t(lines.line[i].data() - text.data())) : lines.line[i];
        put(c, line_at(x, y0 + lh * i, w, f), s_i, f, s.fg, with_icon ? Align_t::LeftCenter() : Align_t::Center());
    }
}

// ---- Tuile ----

void tile(Canvas &c, Rect16 r, const TileSpec &spec, State st) {
    if (!c.touches(r)) {
        return;
    }
    const Skin s = skin(spec.look, st, c.ground());
    body(c, r, s);
    const int16_t aw = accessory_w(spec.accessory);
    if (spec.stacked) {
        const int lh = style::line_h(style::font_body);
        const int ty = r.Top() + r.Height() - style::gap_s - lh;
        const bool titled = !spec.title.empty();
        if (spec.icon) {
            const int iy = titled ? r.Top() + (ty - r.Top() - spec.icon->h) / 2 : r.Top() + (r.Height() - spec.icon->h) / 2; // sans libellé : au milieu
            skin_icon(c, point_i16_t { int16_t(r.Left() + (r.Width() - spec.icon->w) / 2), int16_t(iy) }, *spec.icon, s);
        }
        if (!titled) {
            return;
        }
        // Le libellé et son accessoire centrés ensemble (« MMU › »)
        const int w = std::min<int>(width_of(c.frame().chars(spec.title), style::font_body) + (aw ? style::ring + aw : 0), r.Width() - 2 * style::ring);
        const int x = r.Left() + (r.Width() - w) / 2;
        label(c, line_at(x, ty, w - (aw ? style::ring + aw : 0), style::font_body), spec.title, style::font_body, s.fg, aw ? Align_t::LeftCenter() : Align_t::Center());
        if (aw) {
            accessory(c, point_i16_t { int16_t(x + w - aw), int16_t(ty + lh / 2) }, spec.accessory, st);
        }
        return;
    }
    const Rect16 t(r.Left() + style::pad_s, r.Top() + (r.Height() - style::icon_tile) / 2, style::icon_tile, style::icon_tile);
    c.round(t, style::radius_small, spec.tile);
    if (spec.icon) {
        c.icon(point_i16_t { int16_t(t.Left() + (t.Width() - spec.icon->w) / 2), int16_t(t.Top() + (t.Height() - spec.icon->h) / 2) }, *spec.icon, st.disabled ? IconLook::dimmed : IconLook::plain);
    }
    // Titre à gap_s de la tuile, jusqu'à ring du bord (ou de l'accessoire) : « Impression » (10 caractères gras) tient
    // dans un bloc de 149 px
    const int tx = t.Left() + t.Width() + style::gap_s, tw = tile_title_w(r, spec.accessory);
    if (aw) {
        accessory(c, point_i16_t { int16_t(r.Left() + r.Width() - tile_accessory_margin(spec.accessory) - aw), int16_t(r.Top() + r.Height() / 2) }, spec.accessory, st);
    }
    const style::FontRole f = r.Height() >= style::h_tile && !spec.plain ? fit(c, spec.title, uint16_t(tw)) : style::font_body;
    const int sub_h = spec.subtitle.empty() ? 0 : style::line_h(style::font_body);
    const int y0 = r.Top() + (r.Height() - style::line_h(f) - sub_h) / 2;
    label(c, line_at(tx, y0, tw, f), spec.title, f, st.disabled ? style::text_faint : f == style::font_title ? style::text_strong : s.fg);
    label(c, line_at(tx, y0 + style::line_h(f), tw, style::font_body), spec.subtitle, style::font_body,
        st.disabled ? style::text_faint : spec.subtitle_tone != Tone::neutral ? style::tone_text(spec.subtitle_tone) : s.fg_soft);
}

// ---- Valeur ----

void icon_values(Canvas &c, Rect16 r, std::span<const IconValue> items, Color fg, Align_t align) {
    if (!c.touches(r)) {
        return;
    }
    int total = items.empty() ? 0 : -style::gap_chrome;
    for (const IconValue &v : items) {
        total += style::icon + 2 + width_of(c.frame().chars(v.text), style::font_body) + style::gap_chrome;
    }
    int x = r.Left() + (align.Horizontal() == Align_t::horizontal::center && r.Width() > total ? (r.Width() - total) / 2 : 0);
    for (const IconValue &v : items) {
        const std::span<const char> t = c.frame().chars(v.text);
        const int w = width_of(t, style::font_body);
        if (x + style::icon + 2 + w > r.Left() + r.Width()) {
            break; // entière ou pas du tout : rien hors de r (une valeur absurde à 4 chiffres débordait sur le réseau)
        }
        if (v.icon) {
            c.icon(point_i16_t { int16_t(x), r.Top() }, *v.icon);
        }
        x += style::icon + 2;
        c.text(line_at(x, r.Top(), w, style::font_body), t, style::font_body, fg);
        x += w + style::gap_chrome;
    }
}

int16_t value_lines(Canvas &c, Rect16 r, const ValueSpec &spec, const Skin &s) {
    const style::FontRole vf = spec.big ? style::font_value : style::font_title;
    const int lh = style::line_h(style::font_body), vh = style::line_h(vf);
    const int label_h = spec.label.empty() ? 0 : lh;
    const int n = label_h + vh + (spec.sub.empty() ? 0 : lh);
    const int acc_w = spec.accessory != Accessory::none ? accessory_w(spec.accessory) + style::pad_s : 0;
    int gap = label_h ? style::gap_s : 0, y = r.Top() + style::gap_s + 2;
    if (y + n + gap > r.Top() + r.Height() - 2) { // un corps de 40 px : les lignes collées, au milieu
        gap = 0;
        y = r.Top() + std::max(0, (r.Height() - n) / 2);
    }
    const int x = r.Left() + style::pad, w = r.Width() - 2 * style::pad - acc_w;
    const int label_w = spec.accessory_on_value ? w + acc_w : w; // l'accessoire sur la ligne de la valeur : l'étiquette entière
    const bool off = s.fg == style::text_faint;
    if (label_h) {
        int lx = x;
        if (spec.mark) {
            c.fill(Rect16(int16_t(x), int16_t(y + (lh - mark_w) / 2), mark_w, mark_w), *spec.mark);
            lx += mark_w + mark_gap;
        } else if (spec.icon) {
            skin_icon(c, point_i16_t { int16_t(x), int16_t(y + (lh - spec.icon->h) / 2) }, *spec.icon, s);
            lx += spec.icon->w + style::gap_s;
        }
        label(c, line_at(lx, y, label_w - (lx - x), style::font_body), spec.label, style::font_body, s.fg_soft);
    }
    const int vy = y + label_h + gap;
    label(c, line_at(x, vy, w, vf), spec.value, vf, off ? style::text_faint : spec.tone != Tone::neutral ? style::tone_text(spec.tone) : style::text_strong);
    label(c, line_at(x, vy + vh, w, style::font_body), spec.sub, style::font_body, off ? style::text_faint : style::text_soft);
    if (acc_w) {
        const int ay = spec.accessory_on_value ? vy + vh - vh / 2 : r.Top() + r.Height() / 2;
        accessory(c, point_i16_t { int16_t(r.Left() + r.Width() - style::pad - accessory_w(spec.accessory)), int16_t(ay) }, spec.accessory, State { .disabled = off });
    }
    return int16_t(vy + vh + (spec.sub.empty() ? 0 : lh) - r.Top());
}

void value(Canvas &c, Rect16 r, const ValueSpec &spec, State st) {
    if (!c.touches(r)) {
        return;
    }
    const Skin s = skin(spec.look, st, c.ground());
    body(c, r, s);
    value_lines(c, r, spec, s);
}

// ---- Ligne de liste, section, note ----

void row(Canvas &c, Rect16 r, const RowSpec &spec, State st, Edge edge) {
    if (!c.touches(r)) {
        return;
    }
    const bool first = uint8_t(edge) & uint8_t(Edge::first), last = uint8_t(edge) & uint8_t(Edge::last);
    const uint8_t corners = (first ? MIC_TOP_LEFT | MIC_TOP_RIGHT : 0) | (last ? MIC_BOT_LEFT | MIC_BOT_RIGHT : 0);
    const Skin card = skin(Look::card, State { .focused = st.focused && !spec.selected }, c.ground());
    c.round(r, style::radius, spec.edited ? style::choice : card.fill, 255, corners);
    if (!first) {
        c.fill(layout::top(r, style::line_w), style::line);
    }
    if (spec.selected) {
        body(c, r, skin(Look::selected, State { .focused = st.focused }, c.ground())); // le choix éclairci quand la molette y est
    }
    const Rect16 inner = first ? r : layout::below(r, style::line_w, 0);
    const int cy = inner.Top() + inner.Height() / 2;
    int lx = r.Left() + style::pad;
    if (spec.icon) {
        const Rect16 t(int16_t(lx), cy - style::icon_tile / 2, style::icon_tile, style::icon_tile);
        c.round(t, style::radius_small, spec.tile);
        c.icon(point_i16_t { int16_t(t.Left() + (t.Width() - spec.icon->w) / 2), int16_t(t.Top() + (t.Height() - spec.icon->h) / 2) }, *spec.icon, st.disabled ? IconLook::dimmed : IconLook::plain);
        lx += style::icon_tile + style::pad;
    }
    int right = r.Left() + r.Width() - style::pad;
    if (spec.selected) { // sa coche, de la couleur de son contour ; elle prend la place de l'accessoire
        right -= style::icon;
        c.icon(point_i16_t { int16_t(right), int16_t(cy - style::icon / 2) }, img::ok_16x16, style::accent);
        right -= style::pad_s;
    } else if (spec.accessory != Accessory::none) {
        right -= accessory_w(spec.accessory);
        accessory(c, point_i16_t { int16_t(right), int16_t(cy) }, spec.accessory, st);
        right -= style::pad_s;
    }
    if (spec.value_w) {
        right -= spec.value_w + style::gap;
    }
    if (const std::span<const char> v = c.frame().chars(spec.value); !v.empty()) {
        const int w = std::min<int>(width_of(v, style::font_body), right - lx);
        put(c, line_at(right - w, cy - style::line_h(style::font_body) / 2, w, style::font_body), v, style::font_body,
            st.disabled ? style::text_faint : spec.tone != Tone::neutral ? style::tone_text(spec.tone) : style::text_muted, Align_t::RightCenter());
        right -= w + style::gap;
    }
    const int lw = right - lx, lh = style::line_h(style::font_body);
    const std::span<const char> full = c.frame().chars(spec.label);
    std::span<const char> head = line_of(full, 0), rest;
    int n = std::min(2, std::max(lines_in(full), spec.edited ? 2 : 1));
    // Retour du 18/12 (« Température de la B... ») : un libellé d'une ligne trop long se coupe aux mots sur deux lignes
    if (const size_t fits = size_t(std::max(lw, 0)) / cw(style::font_body); n == 1 && glyphs(head) > fits && inner.Height() >= 2 * lh) {
        if (const text::Line l = text::next_line(std::string_view(head.data(), head.size()), 0, fits); l.next < head.size()) {
            rest = head.subspan(l.next);
            head = head.first(l.end);
            n = 2;
        }
    }
    const int y0 = inner.Top() + (inner.Height() - lh * n) / 2;
    put(c, line_at(lx, y0, lw, style::font_body), head, style::font_body, st.disabled ? style::text_faint : style::text);
    if (spec.edited) {
        label(c, line_at(lx, y0 + lh, lw, style::font_body), tr(N_("Knob: adjust, click: OK")), style::font_body, style::accent);
    } else if (!rest.empty()) {
        put(c, line_at(lx, y0 + lh, lw, style::font_body), rest, style::font_body, st.disabled ? style::text_faint : style::text);
    } else if (n > 1) {
        put(c, line_at(lx, y0 + lh, lw, style::font_body), line_of(full, 1), style::font_body, st.disabled ? style::text_faint : style::text_muted);
    }
}

void section(Canvas &c, Rect16 r, const Text &title) {
    if (!c.touches(r)) {
        return;
    }
    const bool rule = style::choices.section_rule;
    const int x = r.Left() + style::pad, th = style::line_h(style::font_title);
    // Sans filet (choix retenu) : le titre se colle à sa carte, la place libre le sépare du groupe d'au-dessus
    const int y = rule ? r.Top() + (r.Height() - th) / 2 : r.Top() + r.Height() - th - style::gap_s;
    const std::span<const char> s = c.frame().chars(title);
    const int w = std::min<int>(width_of(s, style::font_title), r.Width() - 2 * style::pad);
    put(c, line_at(x, y, w, style::font_title), s, style::font_title, rule ? style::text_muted : style::text_soft);
    if (rule) {
        const int x0 = x + w + style::gap;
        c.fill(Rect16(int16_t(x0), int16_t(y + th / 2), uint16_t(std::max(0, r.Left() + r.Width() - x0)), style::line_w), style::line);
    }
}

void list(Canvas &c, const ListSpec &spec) {
    if (!c.touches(spec.rect) || !spec.item) {
        return;
    }
    Canvas in = c.within(spec.rect); // la dernière place est coupée net en bas
    for (uint8_t i = 0; i < spec.places; ++i) {
        const Rect16 r = layout::list_row(spec.rect, spec.pitch, i);
        if (!in.touches(r)) {
            continue; // pas dans cette bande : la place n'est pas même décrite
        }
        ListItem it;
        spec.item(spec.ctx, i, it);
        switch (it.kind) {
        case ListItem::Kind::row:
            row(in, r, it.row, it.state, it.edge);
            break;
        case ListItem::Kind::section:
            section(in, r, it.row.label);
            break;
        case ListItem::Kind::note: {
            const int n = std::clamp(lines_in(in.frame().chars(it.row.label)), 1, 2);
            note(in, layout::centered(r, r.Width(), int16_t(n * style::line_h(style::font_body))), it.row.label, it.row.tone, uint8_t(n));
            break;
        }
        case ListItem::Kind::none:
            break;
        }
    }
    if (spec.count > spec.shown) {
        scrollbar(c, layout::list_track(spec.rect), spec.shown, spec.count, spec.first);
    }
}

void tone_icon(Canvas &c, point_i16_t at, Tone tone) {
    if (tone == Tone::neutral) {
        c.icon(at, tone_res(tone));
    } else if (tone == Tone::ok) {
        check_mark(c, at, style::tone_color(tone));
    } else {
        c.icon(at, tone_res(tone), tone == Tone::danger ? style::text_danger : style::tone_color(tone));
    }
}

void note(Canvas &c, Rect16 r, const Text &text, Tone tone, uint8_t lines) {
    if (!c.touches(r)) {
        return;
    }
    const int lh = style::line_h(style::font_body);
    tone_icon(c, point_i16_t { int16_t(r.Left() + style::pad + (style::icon_tile - style::icon) / 2), r.Top() }, tone);
    const int tx = r.Left() + style::pad + style::icon_tile + style::pad, tw = r.Left() + r.Width() - style::pad - tx;
    paragraph(c, Rect16(int16_t(tx), r.Top(), uint16_t(std::max(tw, 0)), uint16_t(lines * lh)), text, style::font_body,
        tone == Tone::neutral ? style::text_soft : style::tone_text(tone), lines);
}

void progress_note(Canvas &c, Rect16 r, const Text &text, int8_t percent, uint8_t spin, uint8_t lines) {
    if (!c.touches(r)) {
        return;
    }
    const int lh = style::line_h(style::font_body);
    spinner(c, Rect16(int16_t(r.Left() + style::pad + (style::icon_tile - style::icon) / 2), r.Top(), style::icon, style::icon), spin, percent);
    const int tx = r.Left() + style::pad + style::icon_tile + style::pad, tw = r.Left() + r.Width() - style::pad - tx;
    const uint8_t text_lines = uint8_t(std::max(lines - 1, 1)); // la dernière ligne est à la barre
    const uint8_t n = paragraph(c, Rect16(int16_t(tx), r.Top(), uint16_t(std::max(tw, 0)), uint16_t(text_lines * lh)), text, style::font_body, style::text_soft, text_lines);
    if (percent >= 0) {
        // Sous la dernière ligne du texte ; 2 lignes : au milieu de ce qui reste sous la phrase
        const int y = lines <= 2 ? r.Top() + lh + (r.Height() - lh - style::h_bar) / 2 : r.Top() + lh * std::max<int>(n, 1) + (lh - style::h_bar) / 2;
        bar(c, Rect16(int16_t(tx), int16_t(y), uint16_t(tw), style::h_bar), uint8_t(percent));
    }
}

void scrollbar(Canvas &c, Rect16 track, int shown, int count, int offset) {
    if (!c.touches(track) || count <= 0) {
        return;
    }
    const uint8_t rad = style::pill(track.Width());
    c.round(track, rad, style::line);
    // Au moins une tuile d'icône de haut (retour du 22/11 : « ce qui dit s'il y a du texte en dessous est trop petit »)
    const int th = std::clamp(track.Height() * shown / count, int(style::icon_tile), int(track.Height()));
    const int y = track.Top() + (track.Height() - th) * std::clamp(offset, 0, std::max(1, count - shown)) / std::max(1, count - shown);
    c.round(Rect16(track.Left(), int16_t(y), track.Width(), uint16_t(th)), rad, style::text_muted);
}

// ---- Panneau, légende, étapes, barre, petits signes ----

Rect16 panel(Canvas &c, Rect16 r, const PanelSpec &spec) {
    const Rect16 inner = panel_inner(r, !(spec.title.empty() && spec.note.empty()));
    if (!c.touches(r)) {
        return inner;
    }
    body(c, r, skin(spec.look, {}, c.ground()));
    const Rect16 line = panel_head(r);
    // Le titre s'arrête avant la note (« ... » s'il la touche)
    const size_t note_chars = spec.note.empty() ? 0 : glyphs(c.frame().chars(spec.note));
    label(c, layout::before(line, int16_t(note_chars * cw(style::font_body)), note_chars ? style::gap : 0), spec.title, style::font_body, style::text_muted);
    label(c, line, spec.note, style::font_body, spec.note_tone == Tone::neutral ? style::text_muted : style::tone_text(spec.note_tone), Align_t::RightCenter());
    return inner;
}

void legend(Canvas &c, Rect16 r, std::span<const Legend> items) {
    if (!c.touches(r)) {
        return;
    }
    int x = r.Left() + r.Width();
    for (size_t k = items.size(); k-- > 0;) {
        const std::span<const char> s = c.frame().chars(items[k].text);
        const int w = width_of(s, style::font_body);
        if (w + mark_w + mark_gap > x - r.Left()) {
            break; // entière ou pas du tout : rien hors de r (un redessin qui ne coupe pas r ne l'effacerait pas)
        }
        x -= w;
        put(c, line_at(x, r.Top(), w, style::font_body), s, style::font_body, style::text_muted);
        x -= mark_w + mark_gap;
        c.fill(Rect16(int16_t(x), int16_t(r.Top() + (r.Height() - mark_w) / 2), mark_w, mark_w), items[k].mark);
        x -= style::gap;
    }
}

namespace {
    /// Repère d'une étape, dans le carré de 16 px en (x, y)
    void step_mark(Canvas &c, int x, int y, StepSpec::Mark mark) {
        const Rect16 dot10(int16_t(x + ring_w), int16_t(y + ring_w), uint16_t(style::icon - 2 * ring_w), uint16_t(style::icon - 2 * ring_w));
        switch (mark) {
        case StepSpec::Mark::done:
            check_mark(c, point_i16_t { int16_t(x), int16_t(y) }, style::ok);
            break;
        case StepSpec::Mark::current:
            disc_at(c, dot10, style::accent);
            break;
        case StepSpec::Mark::todo:
            c.border(dot10, style::pill(dot10.Height()), style::text_faint, style::border_w);
            break;
        case StepSpec::Mark::failed:
            tone_icon(c, point_i16_t { int16_t(x), int16_t(y) }, Tone::danger); // pas un disque : rouge, il se confondait avec l'étape en cours
            break;
        case StepSpec::Mark::skipped:
            c.fill(Rect16(int16_t(x + style::gap_s), int16_t(y + style::icon / 2 - 1), uint16_t(style::icon - 2 * style::gap_s), 2), style::text_muted);
            break;
        }
    }

    Color step_text(StepSpec::Mark mark) {
        switch (mark) {
        case StepSpec::Mark::done:
            return style::text_muted;
        case StepSpec::Mark::current:
            return style::text_strong;
        case StepSpec::Mark::failed:
            return style::text_danger;
        default:
            return style::text_soft;
        }
    }
} // namespace

void steps(Canvas &c, Rect16 r, std::span<const StepSpec> list) {
    if (!c.touches(r)) {
        return;
    }
    const int tx = r.Left() + style::icon_tile;
    for (size_t i = 0; i < list.size(); ++i) {
        const int y = r.Top() + step_pitch * int(i);
        if (y + style::line_h(style::font_body) > r.Top() + r.Height()) {
            break;
        }
        step_mark(c, r.Left(), y, list[i].mark);
        label(c, line_at(tx, y, r.Left() + r.Width() - tx, style::font_body), list[i].text, style::font_body, step_text(list[i].mark));
    }
}

void step_band(Canvas &c, Rect16 r, std::span<const StepSpec> list) {
    if (!c.touches(r)) {
        return;
    }
    for (size_t i = 0; i < list.size(); ++i) {
        const Rect16 chip = layout::column(r, uint8_t(list.size()), uint8_t(i), style::gap_s);
        const bool now = list[i].mark == StepSpec::Mark::current;
        c.round(chip, style::pill(chip.Height()), now ? style::choice : skin(Look::card, {}, c.ground()).fill);
        if (now) {
            c.border(chip, style::pill(chip.Height()), style::accent, style::line_w);
        }
        const int mx = chip.Left() + icon_gap;
        step_mark(c, mx, chip.Top() + (chip.Height() - style::icon) / 2, list[i].mark);
        const int tx = mx + style::icon + icon_gap;
        label(c, Rect16(int16_t(tx), chip.Top(), uint16_t(std::max(0, chip.Left() + chip.Width() - icon_gap - tx)), chip.Height()), list[i].text, style::font_body,
            list[i].mark == StepSpec::Mark::done ? style::text_muted
                : list[i].mark == StepSpec::Mark::skipped ? style::text_faint // sautée : éteinte
                                                          : style::text);
    }
}

void bar(Canvas &c, Rect16 r, uint8_t percent, Tone tone) {
    if (!c.touches(r)) {
        return;
    }
    const uint8_t rad = style::pill(r.Height());
    c.round(r, rad, style::line);
    if (const int w = motion::follow(motion::What::bar, r, r.Width() * std::min<int>(percent, 100) / 100, motion::slow).now(); w > 0) {
        c.within(layout::left(r, int16_t(w))).round(r, rad, style::tone_color(tone));
    }
}

void accessory(Canvas &c, point_i16_t at, Accessory a, State st) {
    const IconLook look = st.disabled ? IconLook::dimmed : IconLook::plain;
    switch (a) {
    case Accessory::none:
        return;
    case Accessory::chevron:
        c.icon(point_i16_t { at.x, int16_t(at.y - img::arrow_right_10x16.h / 2) }, img::arrow_right_10x16, look);
        return;
    case Accessory::check:
        check_mark(c, point_i16_t { at.x, int16_t(at.y - img::ok_16x16.h / 2) }, st.disabled ? style::text_faint : style::ok);
        return;
    case Accessory::toggle_off:
    case Accessory::toggle_on: {
        const Rect16 r(at.x, int16_t(at.y - style::toggle_h / 2), style::toggle_w, style::toggle_h);
        if (!c.touches(r)) {
            return;
        }
        const motion::Shown m = motion::follow(motion::What::toggle, r, a == Accessory::toggle_on ? 256 : 0, motion::slow);
        if (m.moving()) {
            toggle_moving(c, r, m, st);
            return;
        }
        if (a == Accessory::toggle_on) {
            c.icon(r.TopLeft(), img::switch_on_36x18, look);
            return;
        }
        // Creux et gris : l'image de Prusa, pleine et presque aussi claire qu'allumée, ne se distinguait que par le bouton
        const Color fg = st.disabled ? style::text_faint : style::text_muted;
        c.border(r, style::pill(style::toggle_h), fg, style::border_w);
        disc_at(c, layout::inset(layout::left(r, style::toggle_h), style::gap_s), fg);
        return;
    }
    case Accessory::toggle_mid:
        c.icon(point_i16_t { at.x, int16_t(at.y - img::switch_mid_36x18.h / 2) }, img::switch_mid_36x18, look);
        return;
    }
}

int16_t percent(Canvas &c, Rect16 r, int value) {
    std::array<char, 8> p {};
    const auto write = [&p](int v) {
        const size_t n = decimal(p.data(), v);
        memcpy(p.data() + n, " %", 2);
        return std::span<const char>(p.data(), n + 2);
    };
    const int16_t w = width_of(write(value), style::font_body); // sa place est celle de la valeur d'arrivée, pas de celle qui défile
    if (const Rect16 at = layout::right(r, w); c.touches(at)) {
        c.text(at, write(motion::follow(motion::What::number, layout::right(r, 5 * cw(style::font_body)), value, motion::slow).now()), style::font_body, style::text_strong, Align_t::RightCenter());
    }
    return w;
}

void dot(Canvas &c, point_i16_t at, Tone tone) {
    disc_at(c, Rect16(at, style::dot, style::dot), style::tone_color(tone));
}

void spinner(Canvas &c, Rect16 box, uint8_t step, int8_t percent) {
    const Rect16 sq = layout::centered(box, style::icon, style::icon);
    if (!c.touches(sq)) {
        return;
    }
    if (percent < 0) {
        c.ring(sq, ring_w, style::line, style::accent, uint16_t(step % spinner::steps * 360 / spinner::steps), 90);
    } else {
        c.ring(sq, ring_w, style::line, style::accent, 0, uint16_t(motion::follow(motion::What::arc, sq, std::min<int>(percent, 100) * 360 / 100, motion::slow).now()));
    }
}

// ---- Image de l'impression ----

Color print_point(Color image, Color under, int y, int16_t cut) {
    // Comme PrintThumb (screen_printing_od3d.cpp) et le gris de ScaledQoiReader (thumbnail_od3d.cpp) : le trait de
    // l'accent de 1 px sur toute la largeur, au-dessus la moitié de la luminance
    if (y == cut) {
        return style::accent;
    }
    if (image == under || y > cut) {
        return image;
    }
    const int l = (77 * image.r + 150 * image.g + 29 * image.b) >> 9; // luminance, puis moitié
    return Color::from_rgb(uint8_t(l), uint8_t(l), uint8_t(l));
}

void print_image(Canvas &c, Rect16 r, Canvas::PixelFn image, const void *ctx, int16_t cut) {
    struct Ctx {
        Canvas::PixelFn image;
        const void *ctx;
        int16_t cut;
    } const k { image, ctx, cut };
    c.pixels(r, [](const void *p, int x, int y, Color under) {
        const Ctx &q = *static_cast<const Ctx *>(p);
        return print_point(q.image(q.ctx, x, y, under), under, y, q.cut);
    }, &k);
}

// ---- Feuille ----

void sheet(Canvas &c, SheetSize size, const SheetSpec &spec) {
    const Rect16 r = sheet_rect(size);
    if (!c.touches(r)) {
        return;
    }
    c.round(r, style::radius, style::surface, 255, MIC_TOP_LEFT | MIC_TOP_RIGHT);
    const Rect16 handle(r.Left() + (r.Width() - handle_w) / 2, r.Top() + handle_dy, handle_w, handle_h);
    c.round(handle, style::pill(handle.Height()), style::handle);
    const bool marked = spec.busy || spec.tone != Tone::neutral;
    const Rect16 title = marked ? sheet_title(size) : layout::top(sheet_inner(size), style::line_h(style::font_title));
    if (!spec.title.empty() && marked) { // sans titre (fiche d'une bobine, qui a sa tête) : pas de repère
        const Rect16 mark = sheet_mark(size);
        if (spec.busy) {
            spinner(c, mark, spec.spin, spec.percent);
        } else {
            tone_icon(c, point_i16_t { mark.Left(), mark.Top() }, spec.tone);
        }
    }
    label(c, title, spec.title, style::font_title, style::text_strong);
    paragraph(c, sheet_text(size), spec.text, style::font_body, style::text, UINT8_MAX, Align_t::LeftCenter(), style::text_soft);
}

// ---- Bandeau d'état ----

void status_band(Canvas &c, Rect16 r, const Status &st, State state) {
    using K = Status::Kind;
    if (st.kind == K::none || !c.touches(r)) {
        return;
    }
    Color fill = st.kind == K::info ? skin(Look::card, {}, c.ground()).fill : st.kind == K::busy ? style::secondary
        : st.kind == K::ask                                                                       ? style::warning_fill
                                                                                                  : style::danger_fill;
    if (state.focused) {
        fill = style::focused(fill);
    }
    c.round(r, style::pill(r.Height()), fill);
    const int cy = r.Top() + (r.Height() - style::icon) / 2;
    int x = r.Left() + (st.kind == K::info ? style::pad : icon_gap), right = r.Left() + r.Width() - style::pad;
    if (st.kind == K::busy) {
        spinner(c, Rect16(int16_t(x), int16_t(cy), style::icon, style::icon), st.spin, st.percent);
        x += style::icon + style::pad_s;
    } else if (st.kind != K::info) {
        tone_icon(c, point_i16_t { int16_t(x), int16_t(cy) }, st.kind == K::ask ? Tone::warning : Tone::danger);
        x += style::icon + style::pad_s;
    }
    if (st.kind != K::info && st.opens) {
        right -= accessory_w(Accessory::chevron);
        accessory(c, point_i16_t { int16_t(right), int16_t(r.Top() + r.Height() / 2) }, Accessory::chevron, {});
        right -= style::pad_s;
    }
    if (st.kind == K::busy && st.percent >= 0) {
        right -= percent(c, line_at(x, cy, right - x, style::font_body), st.percent) + style::gap;
    }
    // Lu après les autres textes (le tampon de repli de Frame::chars ne vaut que jusqu'au suivant)
    const std::span<const char> text = c.frame().chars(raw(st.text));
    const Rect16 area = line_at(x, cy, right - x, style::font_body);
    if (st.kind == K::info) {
        put_words(c, area, text, style::font_body, style::text_soft);
        return;
    }
    // « action · étape » : l'action en fort, l'étape en doux (en cours) ou en fort (question, échec)
    static constexpr char sep[] = " \xC2\xB7 ";
    const std::string_view all(text.data(), text.size());
    const size_t at = all.find(sep);
    const std::span<const char> head = at == std::string_view::npos ? text : text.first(at);
    const int hw = width_of(head, style::font_body);
    if (at != std::string_view::npos && x + hw + 10 * cw(style::font_body) > right) {
        put_words(c, area, text, style::font_body, style::text_strong); // pas la place de l'étape : tout en fort, « ... » à la fin
        return;
    }
    put_words(c, area, head, style::font_body, style::text_strong);
    if (at != std::string_view::npos) {
        put_words(c, line_at(x + hw, cy, right - x - hw, style::font_body), text.subspan(at), style::font_body, st.kind == K::busy ? style::text_soft : style::text_strong);
    }
}

// ---- En-tête et barre d'onglets ----

HeaderParts header_parts(bool has_back, bool compact, uint8_t clock_chars) {
    const int16_t h = compact ? compact_h : chrome_h;
    const int16_t y = (h - style::h_chrome) / 2;
    const Rect16 back(style::margin, y, style::h_chrome, style::h_chrome);
    has_back = has_back && !compact; // le compact n'a pas la place du disque du retour
    const int16_t clock_w = int16_t(clock_chars * cw(style::font_body));
    const int16_t clock_x = style::screen_w - style::margin - clock_w;
    const int16_t net_x = clock_x - style::gap_chrome - style::icon;
    const Rect16 temps(int16_t(net_x - style::gap_chrome - temps_w), y, temps_w, style::h_chrome);
    const int16_t title_x = has_back ? back.Right() + 1 + style::gap_chrome : style::margin;
    const int16_t island_right = temps.Left() - 2 * style::ring - style::gap_chrome;
    const int16_t island_left = std::max<int16_t>(island_right - island_w, back.Right() + 1 + 2 * style::ring + style::gap_chrome);
    return HeaderParts {
        .back = has_back ? back : Rect16(),
        .title = Rect16(title_x, 0, uint16_t(temps.Left() - style::ring - style::gap_chrome - title_x), uint16_t(h)),
        .island = Rect16(island_left, y, uint16_t(island_right - island_left), style::h_chrome),
        .temps = temps,
        .status = Rect16(title_x, y, uint16_t(style::screen_w - style::margin - title_x), style::h_chrome),
        .network = point_i16_t { net_x, int16_t((h - style::icon) / 2) },
        .clock = Rect16(clock_x, 0, uint16_t(clock_w), uint16_t(h)),
        .line = Rect16(0, h, style::screen_w, style::line_w),
    };
}

namespace {
    /// « 24° » ou « --° » (pas encore mesuré, pas de capteur) ; rend les octets
    size_t degrees(char *out, int16_t v) {
        size_t n = v < 0 ? (memcpy(out, "--", 2), 2) : decimal(out, v);
        memcpy(out + n, "\xC2\xB0", 2);
        return n + 2;
    }

    /// Les 3 températures centrées dans r (une ligne de 16 px)
    void temps_line(Canvas &c, Rect16 r, const Chrome &ch) {
        const int16_t values[] = { ch.nozzle, ch.bed, ch.chamber };
        std::array<std::array<char, 8>, 3> texts;
        for (int i = 0; i < 3; ++i) {
            texts[i][degrees(texts[i].data(), values[i])] = '\0';
        }
        const IconValue items[] = { { &img::nozzle_16x16, raw(texts[0].data()) }, { &img::heatbed_16x16, raw(texts[1].data()) }, { &img::enclosure_16x16, raw(texts[2].data()) } };
        icon_values(c, r, items, style::text, Align_t::CenterTop());
    }

    /// La pastille : anneau (ou buse), texte centré ; la couleur dit l'état de l'impression
    void island_pill(Canvas &c, Rect16 r, const Chrome &ch, State st) {
        using island::Kind;
        c.round(r, style::pill(r.Height()), st.focused ? style::focused(style::secondary) : style::secondary);
        const Rect16 mark(r.Left() + island_pad, r.Top() + (r.Height() - style::icon) / 2, style::icon, style::icon);
        Color fg = style::text_strong;
        const island::Face &f = ch.island;
        if (f.kind == Kind::preheat) {
            c.icon(point_i16_t { mark.Left(), mark.Top() }, img::nozzle_16x16);
        } else if (island::spins(f.kind) && f.tone != island::Tone::waiting) { // en attente (plateau à nettoyer) : anneau fixe, gris
            spinner(c, mark, ch.spin);
        } else {
            Color arc = style::accent;
            switch (f.tone) {
            case island::Tone::paused:
                arc = fg = style::warning;
                break;
            case island::Tone::waiting:
                arc = fg = style::text_muted;
                break;
            case island::Tone::error:
                arc = style::danger;
                fg = style::text_danger;
                break;
            default:
                break;
            }
            c.ring(mark, ring_w, style::line, arc, 0, uint16_t(std::min<int>(f.percent, 100) * 360 / 100));
        }
        const int x = mark.Left() + mark.Width() + island_text_gap;
        label(c, line_at(x, r.Top() + (r.Height() - style::line_h(style::font_body)) / 2, r.Left() + r.Width() - island_text_end - x, style::font_body),
            raw(ch.island_text.data()), style::font_body, fg, Align_t::Center());
    }

    bool shows_band(const Status &s) {
        return s.kind == Status::Kind::busy || s.kind == Status::Kind::ask || s.kind == Status::Kind::failed;
    }
} // namespace

void header(Canvas &c, const Chrome &ch) {
    const std::span<const char> clock(ch.clock.data(), strnlen(ch.clock.data(), ch.clock.size()));
    const HeaderParts p = header_parts(ch.has_back, ch.compact, uint8_t(std::max<size_t>(glyphs(clock), 5)));
    if (!c.touches(Rect16(0, 0, style::screen_w, uint16_t(p.line.Bottom() + 1)))) {
        return;
    }
    if (!p.back.IsEmpty()) {
        const Color fill = state(ch.focus, tag_back).focused ? style::lighter(style::tile) : style::tile;
        c.round(p.back, style::radius_small, fill);
        c.icon(point_i16_t { int16_t(p.back.Left() + (p.back.Width() - style::icon) / 2), int16_t(p.back.Top() + (p.back.Height() - style::icon) / 2) }, img::arrow_left_16x16);
    }
    if (shows_band(ch.status)) {
        status_band(c, p.status, ch.status, state(ch.focus, tag_status));
    } else {
        const std::span<const char> notice(ch.notice.data(), strnlen(ch.notice.data(), ch.notice.size()));
        const int lh = style::line_h(style::font_body);
        const bool notice_fits = !notice.empty() && p.title.Height() >= 2 * lh && width_of(line_of(notice, 0), style::font_body) <= p.title.Width()
            && width_of(line_of(notice, 1), style::font_body) <= p.title.Width();
        if (notice_fits) {
            const int y = p.title.Top() + (p.title.Height() - 2 * lh) / 2;
            c.text(line_at(p.title.Left(), y, p.title.Width(), style::font_body), line_of(notice, 0), style::font_body, style::warning);
            c.text(line_at(p.title.Left(), y + lh, p.title.Width(), style::font_body), line_of(notice, 1), style::font_body, style::text_soft);
        } else if (ch.island.kind != island::Kind::none) {
            island_pill(c, p.island, ch, state(ch.focus, tag_island));
        } else {
            // Trop long pour la grande police : la petite, doublée d'un point (grasse aussi), puis « ... »
            const style::FontRole f = fit(c, ch.title, p.title.Width());
            label(c, p.title, ch.title, f, style::text);
            if (f != style::font_title) {
                label(c, Rect16(int16_t(p.title.Left() + 1), p.title.Top(), p.title.Width(), p.title.Height()), ch.title, f, style::text);
            }
        }
        const Skin t = skin(Look::card, state(ch.focus, tag_temps), c.ground());
        body(c, p.temps, t);
        temps_line(c, Rect16(p.temps.Left() + style::gap_s, p.temps.Top() + (p.temps.Height() - style::icon) / 2, p.temps.Width() - 2 * style::gap_s, style::icon), ch);
        if (ch.network) {
            c.icon(p.network, *ch.network, ch.network_up ? IconLook::plain : IconLook::dimmed);
        }
        put(c, p.clock, clock, style::font_body, style::text_muted, Align_t::RightCenter());
    }
    c.fill(p.line, style::line);
}

void tab_bar(Canvas &c, const Chrome &ch) {
    if (ch.tab == no_tab || !c.touches(Rect16::fromLTRB(0, style::tab_line.Top(), style::screen_w, style::screen_h))) {
        return;
    }
    static constexpr const char *labels[] = { N_("Home"), N_("Print files"), N_("Workshop"), N_("Settings") };
    static constexpr const img::Resource *icons[] = { &img::home_full_16x16, &img::print_16x16, &img::user_filament_16x16, &img::settings_16x16 };
    constexpr int16_t marker_dx = 38, pill_dx = 6, pill_dy = 4, text_dy = 24, text_dx = 10, glyph_dy = 6;
    c.fill(style::tab_line, style::line);
    // De verre sur l'accueil illustré ; ailleurs le bas du dégradé de la page ; en Classique, sa couleur (bar_ground)
    const Color bar = c.ground() == Ground::illustration || !theme::is_key(style::screen) ? style::tab_bar : style::screen;
    c.fill(style::tab_bar_rect, bar);
    for (uint8_t i = 0; i < 4; ++i) {
        const Rect16 r = tab_rect(i);
        if (!c.touches(r)) {
            continue;
        }
        const bool active = i == ch.tab;
        const std::span<const char> text = c.frame().chars(tr(labels[i]));
        const bool wide = width_of(text, style::font_body) > r.Width() - 2 * text_dx; // « Einstellungen » : toute la case
        if (state(ch.focus, uint8_t(tag_tab + i)).focused) {
            const Rect16 pill = wide ? Rect16(r.Left() + 1, r.Top() + pill_dy, r.Width() - 2, r.Height() - pill_dy - 1)
                                     : Rect16(r.Left() + pill_dx, r.Top() + pill_dy, r.Width() - 2 * pill_dx, r.Height() - pill_dy - 1);
            c.round(pill, style::radius_small, style::surface);
        }
        const Color fg = active ? style::accent : style::text_muted;
        c.icon(point_i16_t { int16_t(r.Left() + (r.Width() - icons[i]->w) / 2), int16_t(r.Top() + glyph_dy) }, *icons[i], fg);
        const Rect16 t = wide ? Rect16(r.Left() + 1, r.Top() + text_dy, r.Width() - 2, style::line_h(style::font_body))
                              : Rect16(r.Left() + text_dx, r.Top() + text_dy, r.Width() - 2 * text_dx, style::line_h(style::font_body));
        put(c, t, text, style::font_body, fg, Align_t::Center());
    }
    // Le repère glisse de l'onglet quitté à l'onglet ouvert, étiré comme l'interrupteur
    const Rect16 track = layout::top(style::tab_bar_rect, style::marker_h);
    if (c.touches(track)) {
        const motion::Shown m = motion::follow(motion::What::marker, track, tab_rect(ch.tab).Left() + marker_dx, motion::slow);
        const int x0 = std::min(m.front(), m.back()), x1 = std::max(m.front(), m.back()) + style::marker_w;
        c.round(Rect16(int16_t(x0), track.Top(), uint16_t(x1 - x0), track.Height()), 2, style::accent, 255, MIC_BOT_LEFT | MIC_BOT_RIGHT);
    }
}

} // namespace od3d::ui
