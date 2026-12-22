/// @file
#include "page_stylo_od3d.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <i18n.h>
#include <optional>
#include <string_view_utf8.hpp>

namespace od3d {

namespace {

    using M = StyloModel;
    namespace p = stylo_page;

    /// Le rectangle du schéma
    constexpr Rect16 pic_rect(const M &m) {
        return m.layout == M::Layout::depth ? p::square : p::pic;
    }

    /// La couleur de ce que le schéma montre en évidence : l'accent, ou le ton d'un refus
    Color highlight(const M &m) {
        return m.tone == style::Tone::neutral ? style::accent : style::tone_color(m.tone);
    }

    // style-debut: schémas du guide, à l'échelle de la base (vue de dessus : mm de la machine, base du 11/12 au soir,
    // doc/od3d/STYLO.md §1.7, rond en (31,9 ; 127)) ou en millièmes du puits (vues de côté) ; une flèche qui avance
    // montre le geste demandé

    /// Vue de dessus du plateau (250 × 220 mm), le fond (Y 220) en haut
    struct Plan {
        float x0, y0; ///< le coin avant gauche (0 ; 0 mm), en px
        float s; ///< px par mm
        Rect16 mm(float a, float b, float c, float d) const {
            const int16_t l = int16_t(x0 + a * s + 0.5f), t = int16_t(y0 - d * s + 0.5f);
            return Rect16::fromLTRB(l, t, std::max<int16_t>(int16_t(x0 + c * s + 0.5f), int16_t(l + 1)), std::max<int16_t>(int16_t(y0 - b * s + 0.5f), int16_t(t + 1)));
        }
        point_i16_t at(float x, float y) const {
            return { int16_t(x0 + x * s + 0.5f), int16_t(y0 - y * s + 0.5f) };
        }
    };
    constexpr float bed_w = 250, bed_h = 220;
    Plan plan(Rect16 r) {
        const float s = std::min(r.Width() / bed_w, r.Height() / bed_h);
        return { r.Left() + (r.Width() - bed_w * s) / 2, r.Top() + (r.Height() + bed_h * s) / 2, s };
    }

    /// Une part de r en millièmes
    constexpr Rect16 part(Rect16 r, int a, int b, int c, int d) {
        return Rect16::fromLTRB(int16_t(r.Left() + r.Width() * a / 1000), int16_t(r.Top() + r.Height() * b / 1000), int16_t(r.Left() + r.Width() * c / 1000), int16_t(r.Top() + r.Height() * d / 1000));
    }
    constexpr int16_t at_x(Rect16 r, int a) {
        return int16_t(r.Left() + r.Width() * a / 1000);
    }
    constexpr int16_t at_y(Rect16 r, int b) {
        return int16_t(r.Top() + r.Height() * b / 1000);
    }

    /// La flèche du geste, dans sa position 0 ; elle avance de gap_s px par phase vers sa pointe
    struct Shaft {
        int16_t x, from, to; ///< le trait, de from à la pointe to
    };
    constexpr int16_t travel = 3 * style::gap_s; ///< phases 0 à 3

    std::optional<Shaft> shaft(const M &m) {
        const Rect16 in = layout::inset(pic_rect(m), style::pad);
        switch (m.pic) {
        case M::Pic::bed_out: { // STY-05 : la base et la feuille sortent par l'avant
            const Plan pl = plan(in);
            return Shaft { pl.at(126, 0).x, pl.at(0, 150).y, pl.at(0, 60).y };
        }
        case M::Pic::base: { // la feuille glisse par l'avant jusqu'à la barre du haut
            const Plan pl = plan(in);
            return Shaft { pl.at(126, 0).x, pl.at(0, 40).y, pl.at(0, 110).y };
        }
        case M::Pic::pen_out: // le stylo sort par le haut
            return Shaft { at_x(in, 910), at_y(in, 760), at_y(in, 360) };
        case M::Pic::push: // le doigt pousse la pointe vers le haut
            return Shaft { at_x(in, 810), at_y(in, 940), at_y(in, 740) };
        case M::Pic::gravity: // le stylo glisse dans la bague jusqu'à la tôle
            return Shaft { at_x(in, 910), at_y(in, 300), at_y(in, 700) };
        case M::Pic::plate: // la plaque monte jusqu'à la pointe (sur la CORE One, c'est le plateau qui bouge)
            return Shaft { at_x(in, 760), at_y(in, 880), at_y(in, 560) };
        default:
            return std::nullopt;
        }
    }

    void draw_arrow(ui::Canvas &c, const M &m) {
        const std::optional<Shaft> a = shaft(m);
        if (!a) {
            return;
        }
        const int16_t dir = a->to < a->from ? -1 : 1;
        const int16_t d = int16_t(dir * m.phase * style::gap_s);
        const int16_t y0 = int16_t(std::min(a->from, a->to) + d), y1 = int16_t(std::max(a->from, a->to) + d);
        c.fill(Rect16(int16_t(a->x - 1), y0, style::border_w, uint16_t(y1 - y0)), style::accent);
        move::chevron(c, { a->x, int16_t(a->to + d + dir * 3) }, dir < 0 ? move::Arrow::up : move::Arrow::down, style::accent);
    }

    /// Vue de dessus : le plateau ; la base (cadre, socle, rond, poche, pions du fond) et la feuille A5 contre la barre
    void top_view(ui::Canvas &c, Rect16 r, const M &m) {
        const Plan pl = plan(r);
        c.round(pl.mm(0, 0, bed_w, bed_h), style::radius_small, style::secondary);
        if (m.pic == M::Pic::bed_out) { // plateau à vider (STY-05) : la place de la base, en contour, et la flèche qui la sort
            c.border(pl.mm(16.9f, 2, 205.9f, 223), 0, style::text_muted, style::line_w);
            return;
        }
        if (m.pic == M::Pic::bed) {
            return; // plateau vide
        }
        const Color hi = highlight(m);
        const Rect16 sheet = pl.mm(52.4f, 2, 200.4f, 212);
        c.fill(sheet, style::text_soft);
        if (m.pic == M::Pic::sheet) {
            c.border(sheet, 0, hi, style::border_w);
        }
        c.fill(pl.mm(46.9f, 62, 52.4f, 222), style::text_muted); // barre gauche
        c.fill(pl.mm(46.9f, 212, 205.9f, 223), style::text_muted); // barre du haut
        c.fill(pl.mm(200.4f, 62, 205.9f, 222), style::text_muted); // barre droite
        c.fill(pl.mm(26.9f, 122, 46.9f, 137), style::text_muted); // socle du rond
        const Rect16 pocket = pl.mm(18.9f, 139, 46.9f, 195);
        if (m.pic == M::Pic::pocket) {
            c.fill(pocket, hi, 96);
            c.border(pocket, 0, hi, style::border_w);
        } else {
            c.border(pocket, 0, style::text_muted, style::line_w);
        }
        const point_i16_t o = pl.at(31.9f, 127);
        const int16_t d = std::max<int16_t>(int16_t(10 * pl.s), style::icon - 4); // plus grand qu'à l'échelle : on le voit
        const Rect16 disc = layout::centered(Rect16(o.x, o.y, 1, 1), d, d);
        if (m.pic == M::Pic::disc) {
            const Rect16 ring = layout::inset(disc, -4);
            c.border(ring, style::pill(ring.Height()), hi, style::border_w);
        }
        c.round(disc, style::pill(d), m.pic == M::Pic::disc ? hi : style::text_strong);
        for (const float x : { 55.f, 195.f }) { // les deux pions du fond, sous les trous de la barre
            const point_i16_t pin = pl.at(x, 220.5f);
            c.round(layout::centered(Rect16(pin.x, pin.y, 1, 1), style::dot, style::dot), style::pill(style::dot), m.pic == M::Pic::base ? style::accent : style::text_faint);
        }
    }

    /// Le stylo vu de côté, dans la bague devant la buse : le dépassement sous la buse (15 à 25 mm), ou la flèche qui le sort
    void pen_view(ui::Canvas &c, Rect16 r, const M &m) {
        c.fill(part(r, 0, 950, 1000, 1000), style::secondary); // la tôle
        c.round(part(r, 60, 0, 480, 230), style::radius_small, style::text_faint); // la tête
        const bool bare = m.pic == M::Pic::nozzle; // pas de stylo : la buse seule compte
        c.fill(part(r, 225, 230, 315, 320), bare ? highlight(m) : style::text_muted); // la buse
        c.fill(part(r, 250, 320, 290, 370), bare ? highlight(m) : style::text_muted);
        c.border(part(r, 560, 110, 790, 300), style::radius_small, style::text_muted, style::border_w); // la bague
        if (bare) {
            return;
        }
        const bool tip_only = m.pic == M::Pic::tip || m.pic == M::Pic::push;
        c.fill(part(r, 790, 180, 880, 230), tip_only ? style::text_muted : style::accent); // la vis qui serre le stylo
        c.round(part(r, 615, 20, 735, 770), style::radius_small, style::text_soft); // le stylo
        c.fill(part(r, 650, 770, 700, 840), tip_only ? highlight(m) : style::text_strong); // sa pointe
        if (m.pic != M::Pic::pen) {
            return;
        }
        const Color line = m.tone == style::Tone::neutral ? style::text_muted : style::tone_color(m.tone);
        const int16_t nozzle = at_y(r, 370), tip = at_y(r, 840), x = at_x(r, 570);
        c.fill(Rect16(at_x(r, 290), nozzle, uint16_t(x - at_x(r, 290)), style::line_w), line);
        c.fill(Rect16(x, int16_t(tip - 1), uint16_t(at_x(r, 650) - x), style::line_w), line);
        c.fill(Rect16(int16_t(x - 1), nozzle, style::border_w, uint16_t(tip - nozzle)), line);
        const int16_t lh = style::line_h(style::font_body);
        ui::label(c, Rect16(r.Left(), int16_t((nozzle + tip - lh) / 2), uint16_t(x - r.Left() - style::gap_s), lh), ui::raw("15-25 mm"), style::font_body, line, Align_t::RightCenter());
    }

    /// Calage par gravité : la buse à 20 mm de la tôle, au-dessus de la poche ; le stylo glissé dans la bague touche la tôle,
    /// la vis (accent) se desserre puis se resserre
    void gravity_view(ui::Canvas &c, Rect16 r) {
        c.fill(part(r, 0, 950, 1000, 1000), style::secondary); // la tôle, fond de la poche
        c.fill(part(r, 0, 860, 60, 950), style::text_muted); // les murs de la poche
        c.fill(part(r, 940, 860, 1000, 950), style::text_muted);
        c.round(part(r, 60, 0, 480, 230), style::radius_small, style::text_faint); // la tête
        c.fill(part(r, 225, 230, 315, 320), style::text_muted); // la buse
        c.fill(part(r, 250, 320, 290, 370), style::text_muted);
        c.border(part(r, 560, 110, 790, 300), style::radius_small, style::text_muted, style::border_w); // la bague
        c.fill(part(r, 790, 180, 880, 230), style::accent); // la vis
        c.round(part(r, 615, 140, 735, 880), style::radius_small, style::text_soft); // le stylo, plus bas
        c.fill(part(r, 650, 880, 700, 950), style::text_strong); // sa pointe sur la tôle
        const int16_t nozzle = at_y(r, 370), floor = at_y(r, 950), x = at_x(r, 570);
        c.fill(Rect16(at_x(r, 290), nozzle, uint16_t(x - at_x(r, 290)), style::line_w), style::text_muted);
        c.fill(Rect16(int16_t(x - 1), nozzle, style::border_w, uint16_t(floor - nozzle)), style::text_muted);
        const int16_t lh = style::line_h(style::font_body);
        ui::label(c, Rect16(r.Left(), int16_t((nozzle + floor - lh) / 2), uint16_t(x - r.Left() - style::gap_s), lh), ui::raw("20 mm"), style::font_body, style::text_muted, Align_t::RightCenter());
    }

    /// E8 : la pointe au-dessus de la poche, vue de côté ; la plaque (tôle nue) entre les murs
    void plate_view(ui::Canvas &c, Rect16 r) {
        c.fill(part(r, 0, 880, 1000, 1000), style::secondary); // la tôle, fond de la poche
        c.fill(part(r, 40, 700, 140, 880), style::text_muted); // les murs de la poche
        c.fill(part(r, 860, 700, 960, 880), style::text_muted);
        c.fill(part(r, 380, 880, 620, 905), style::accent); // là où la pointe doit toucher
        c.round(part(r, 440, 0, 560, 560), style::radius_small, style::text_soft); // le stylo
        c.fill(part(r, 475, 560, 525, 640), style::text_strong); // sa pointe
    }

    /// L'imprimante vue de dessus : la tête et le porte-stylo qui dépasse devant ; la porte rabattue (ouverte) ou en
    /// travers (fermée, le porte-stylo la touche)
    void door_view(ui::Canvas &c, Rect16 r, const M &m) {
        c.border(part(r, 120, 40, 880, 760), style::radius_small, style::text_muted, style::border_w);
        c.fill(part(r, 410, 320, 590, 470), style::text_faint); // la tête
        const bool moving = m.pic == M::Pic::moving;
        c.fill(part(r, 470, 470, 530, 840), moving ? style::text_muted : highlight(m)); // le porte-stylo
        if (moving) { // la tête va et vient
            const int16_t y = at_y(r, 395);
            move::chevron(c, { at_x(r, 330), y }, move::Arrow::left, style::accent);
            move::chevron(c, { at_x(r, 670), y }, move::Arrow::right, style::accent);
        }
        if (m.pic == M::Pic::door_closed) {
            c.fill(part(r, 120, 760, 880, 810), m.tone == style::Tone::neutral ? style::text_muted : style::tone_color(m.tone));
        } else { // ouverte : en biais depuis le coin avant gauche
            const int16_t x0 = at_x(r, 120), y0 = at_y(r, 760), n = int16_t(r.Height() * 220 / 1000);
            for (int16_t k = 0; k < n; ++k) {
                c.fill(Rect16(int16_t(x0 - k * 2 / 3 - 3), int16_t(y0 + k), 6, 1), style::text_muted);
            }
        }
    }

    /// Le stylo couché : pointe à gauche, corps, capuchon à droite, dans un rectangle de proportions 4 : 1
    void pen_lying(ui::Canvas &c, Rect16 r, std::optional<Color> colour) {
        const Rect16 box = layout::centered(r, std::min<int16_t>(r.Width(), int16_t(r.Height() * 4)), std::min<int16_t>(r.Height(), int16_t(r.Width() / 4)));
        c.fill(part(box, 0, 440, 60, 560), style::text_strong); // la pointe
        c.fill(part(box, 60, 340, 160, 660), style::text_muted);
        c.round(part(box, 160, 200, 760, 800), style::pill(part(box, 160, 200, 760, 800).Height()), style::text_soft); // le corps
        const Rect16 cap = part(box, 760, 120, 1000, 880);
        c.round(cap, style::pill(cap.Height()), colour.value_or(style::text_muted));
        c.border(cap, style::pill(cap.Height()), style::text_muted, style::line_w); // un capuchon noir se voit sur le fond sombre
    }
    // style-fin

    void picture(ui::Canvas &c, const M &m) {
        const Rect16 r = pic_rect(m);
        if (m.pic == M::Pic::none || !c.touches(r)) {
            return;
        }
        ui::body(c, r, ui::skin(ui::Look::well, {}, c.ground()));
        const Rect16 in = layout::inset(r, style::pad);
        switch (m.pic) {
        case M::Pic::none:
            break;
        case M::Pic::bed:
        case M::Pic::bed_out:
        case M::Pic::base:
        case M::Pic::sheet:
        case M::Pic::disc:
        case M::Pic::pocket:
            top_view(c, in, m);
            break;
        case M::Pic::pen:
        case M::Pic::pen_out:
        case M::Pic::tip:
        case M::Pic::push:
        case M::Pic::nozzle:
            pen_view(c, in, m);
            break;
        case M::Pic::plate:
            plate_view(c, in);
            break;
        case M::Pic::gravity:
            gravity_view(c, in);
            break;
        case M::Pic::door_open:
        case M::Pic::door_closed:
        case M::Pic::moving:
            door_view(c, in, m);
            break;
        }
        draw_arrow(c, m);
    }

    /// Devant le titre : l'icône du ton, l'anneau d'attente, ou la pastille de la couleur du stylo
    void marker(ui::Canvas &c, const M &m) {
        const Rect16 r = p::marker(m);
        if (m.marker == M::Marker::none || !c.touches(r)) {
            return;
        }
        const Rect16 icon = layout::centered(r, style::icon, style::icon);
        switch (m.marker) {
        case M::Marker::none:
            break;
        case M::Marker::tone:
            ui::tone_icon(c, { icon.Left(), icon.Top() }, m.tone);
            break;
        case M::Marker::spinner:
            ui::spinner(c, icon, m.chrome.spin);
            break;
        case M::Marker::pen:
            c.round(icon, style::pill(icon.Height()), m.pen);
            c.border(icon, style::pill(icon.Height()), style::text_muted, style::line_w); // un stylo noir se voit sur le fond sombre
            break;
        }
    }

    constexpr uint8_t middle_cell = 4; ///< le milieu de la croix de « Déplacer » (son origine XY)

    /// La croix de « Déplacer » : X et Y, le rond au milieu (la cible)
    void cross(ui::Canvas &c, const M &m) {
        if (!c.touches(p::square)) {
            return;
        }
        ui::body(c, p::square, ui::skin(ui::Look::card, {}, c.ground()));
        using move::Arrow;
        constexpr Arrow arrows[] = { Arrow::up, Arrow::left, Arrow::right, Arrow::down };
        constexpr const char *labels[] = { "Y+", "X-", "X+", "Y-" };
        for (uint8_t tag = M::tag_y_plus; tag <= M::tag_y_minus; ++tag) { // la croix entière (H12-1 : Y+ est la première)
            move::arrow_key(c, p::target(m, tag), arrows[tag], ui::raw(labels[tag]), tag == M::tag_y_minus, ui::state(m.chrome.focus, tag, p::lit(m, tag)));
        }
        const Rect16 middle = move::cross_key(middle_cell);
        const Rect16 ring = layout::centered(middle, style::icon_tile + style::gap, style::icon_tile + style::gap);
        c.border(ring, style::pill(ring.Height()), style::accent, style::border_w);
        const Rect16 disc = layout::centered(middle, style::icon, style::icon);
        c.round(disc, style::pill(disc.Height()), style::accent);
    }

} // namespace

stylo_page::Contenu stylo_page::contenu(const stylo::Vue &v, stylo::Mode mode, bool porte_inconnue) {
    using stylo::Etape;
    using P = M::Pic;
    using style::Tone;
    switch (v.etape) {
    case Etape::aucune:
        break;
    case Etape::retirer:
        return { .texte = N_("Remove the pen.\nThe head then finds its home position."), .principal = N_("Pen removed"), .pic = P::pen_out };
    case Etape::refroidir:
        return { .texte = N_("Cooling down.\nNozzle: %d °C (max %d).\nBed: %d °C (max %d).\nThe next step comes by itself."), .pic = P::nozzle, .attente = true };
    case Etape::vider:
        return { .texte = N_("Remove the base and the sheet.\nThe nozzle will touch the bare bed."), .principal = N_("The bed is empty"), .pic = P::bed_out, .tone = Tone::warning };
    case Etape::mesure:
        return { .texte = N_("The printer gets its bearings.\nPosition of the head, height of the bed.\nKeep your hands away."), .pic = P::bed, .attente = true };
    case Etape::base:
        return { .texte = N_("Place the base and the sheet.\nBase on the two rear pins.\nA5 sheet against the top bar."), .principal = N_("Base and sheet in place"), .pic = P::base };
    case Etape::monter: {
        constexpr const char *texte = N_("Fit the pen: %s\nTip 15 to 25 mm below the nozzle.\nTighten the screw.");
        if (v.blanc) {
            // STY-1 : essai à blanc : rien à monter, la bague reste vide
            return { .texte = N_("Test without pen: %s\nLeave the holder empty."), .principal = N_("The holder is empty"), .pic = P::pen_out };
        }
        if (mode == stylo::Mode::gravite) { // le stylo se monte au-dessus de la poche
            return { .texte = N_("Take the pen: %s\nKeep it in hand: the head goes over the pocket."), .principal = N_("Pen in hand"), .second = N_("Test without pen"), .pic = P::gravity };
        }
        return { .texte = texte, .principal = N_("Pen in place"), .second = N_("Test without pen"), .pic = P::pen };
    }
    case Etape::gravite:
        return { .texte = N_("Drop the pen in: %s\nLoosen the screw, let the tip rest on the plate, tighten."), .principal = N_("Pen in place"), .pic = P::gravity };
    case Etape::arret_porte: // STYLO-6 : valeurs[0] = 0, aucun stylo monté (origine et mesure, essai sans stylo) : rien à retirer
        if (!v.valeurs[0]) {
            return { .texte = N_("Door closed: drawing stopped.\nStart the file again to redo it."), .principal = N_("Ok"), .pic = P::door_closed, .tone = Tone::danger, .arret = false };
        }
        return { .texte = N_("Door closed: drawing stopped.\nRemove the pen, then start the file again."), .principal = N_("Pen removed"), .pic = P::door_closed, .tone = Tone::danger, .arret = false };
    case Etape::arret_choc:
        if (!v.valeurs[0]) {
            return { .texte = N_("Crash detected: drawing stopped.\nCheck that nothing blocks the head, then start the file again."), .principal = N_("Ok"), .pic = P::nozzle, .tone = Tone::danger, .arret = false };
        }
        return { .texte = N_("Crash detected: drawing stopped.\nRemove the pen. Check that nothing blocks the head, then start the file again."), .principal = N_("Pen removed"), .pic = P::pen_out, .tone = Tone::danger, .arret = false };
    case Etape::arret_capteur: // audit du 22/12, n° 50
        if (!v.valeurs[0]) {
            return { .texte = N_("The sensor no longer answers: drawing stopped.\nStart the file again to redo it."), .principal = N_("Ok"), .pic = P::nozzle, .tone = Tone::danger, .arret = false };
        }
        return { .texte = N_("The sensor no longer answers: drawing stopped.\nRemove the pen, then start the file again."), .principal = N_("Pen removed"), .pic = P::pen_out, .tone = Tone::danger, .arret = false };
    case Etape::trajet: // audit du 22/12, n° 47
        return { .texte = N_("The head is moving.\nKeep your hands away."), .pic = P::moving, .attente = true };
    case Etape::decompte: // T175 : la main est encore à la porte ; « Annuler » arrête le départ
        return { .texte = N_("Starting in %d s.\nKeep your hands away."), .principal = N_("Cancel start"), .pic = P::door_open, .arret = false, .attente = true };
    case Etape::retenu: // T175 : départ annulé ; R7 : la porte est ouverte, le texte le dit (« Ouvrez la porte » avant)
        return { .texte = N_("Door open: nothing moves.\nResume when your hands are out of the way."), .principal = N_("Resume print"), .pic = P::door_open };
    case Etape::auto_feuille: // T176 : « Arrêter » arrête d'abord la descente (relecture R7), puis « Stylo i sur n » (STYLO-2)
        return { .texte = N_("Setting the height.\nThe tip touches the sheet.\nKeep your hands away."), .pic = P::sheet, .force = true, .attente = true };
    case Etape::retirer_vis: { // T179 : impression 3D ; la porte peut rester fermée ensuite
        // R-b : au départ, avant toute chauffe (M2020 S4) ; valeurs[0] = 1 : dans G28, en repli, après la chauffe du
        // G-code de départ : la buse est chaude, le texte le dit
        const char *const froide = N_("Remove the pen screw.\nIt would hit the door glass.");
        const char *const chaude = N_("Remove the pen screw.\nHot nozzle.\nThe screw would hit the door glass.");
        return { .texte = v.valeurs[0] ? chaude : froide, .principal = N_("Screw removed"), .pic = P::door_closed, .tone = Tone::warning };
    }
    case Etape::arret_vis:
        return { .texte = N_("Pen screw not removed: print stopped.\nRemove it, then start again."), .principal = N_("Ok"), .pic = P::door_closed, .tone = Tone::danger, .arret = false };
    case Etape::refus_feuille: { // A6 : le calage revient à « Stylo i sur n » ; T185 : « rien senti » dit sa borne (valeurs[1])
        const char *const haute = N_("The sheet is %d mm higher than expected.\nIs it flat? Check it, then try again.");
        const char *const rien = N_("Sheet not felt %d mm below the expected height.\nCheck that the pen has not moved, then try again.");
        return { .texte = v.valeurs[0] > 0 ? haute : rien, .principal = N_("Try again"), .pic = P::sheet, .tone = Tone::warning };
    }
    case Etape::refus_impression: // B1 : le texte de STY-10, d'avant T175
        return { .texte = N_("Pen holder mounted: printing refused.\nRemove it, then start again."), .principal = N_("Ok"), .second = N_("I removed it"), .pic = P::door_open, .tone = Tone::warning, .arret = false };
    case Etape::meme_base: { // valeurs[0] = 0 : X et Y ont perdu leur origine, elle se refait (audit du 22/12, n° 46)
        const char *const rien = N_("Same base, new sheet?\nIf the base has not moved, the drawing starts without measuring.");
        const char *const origine = N_("Same base, new sheet?\nIf the base has not moved, the head finds its home again, but the bed is not measured.");
        return { .texte = v.valeurs[0] ? rien : origine, .principal = N_("Same base"), .second = N_("Base moved"), .pic = P::sheet };
    }
    case Etape::essai_vide:
        return { .texte = N_("Test without pen.\nThe holder must be empty: the nozzle runs 65 mm above the sheet."), .principal = N_("The holder is empty"), .second = N_("Back"), .pic = P::pen_out, .tone = Tone::warning };
    case Etape::vider_bague:
        return { .texte = N_("Remove the pen from the holder.\nThe head goes over the pocket."), .principal = N_("Pen removed"), .pic = P::pen_out };
    case Etape::calage_xy:
        return { .texte = N_("Bring the tip to the center of the disc."), .principal = N_("The tip is centered"), .layout = M::Layout::cross, .force = true };
    case Etape::placer_rond: { // T182c : à vue, au-dessus du rond ; la recherche par le capteur repart de là. R5 : valeurs[0]
        // = 1, le rond a été trouvé, mais loin de sa place prévue (« introuvable » aurait été faux)
        const char *const absent = N_("Disc not found.\nBring the tip above the disc: the search starts again.");
        const char *const loin = N_("Disc far from its usual place.\nBring the tip above it.");
        return { .texte = v.valeurs[0] ? loin : absent, .principal = N_("The tip is above it"), .layout = M::Layout::cross, .force = true };
    }
    case Etape::garder_xy:
        return { .texte = N_("Keep the same centering?\nYes if both pens are the same model."), .principal = N_("Keep"), .second = N_("Redo"), .pic = P::disc };
    case Etape::calage_z:
        return { .texte = N_("Raise the bed up to the tip.\nStop as soon as it touches."), .principal = N_("It touches"), .pic = P::plate, .layout = M::Layout::depth, .force = true };
    case Etape::retirer_n:
        return { .texte = N_("Remove pen %d.\nPut its cap back on."), .principal = N_("Pen removed"), .pic = P::pen_out };
    case Etape::fin:
        if (!v.valeurs[0]) { // essai sans stylo (audit du 22/12, n° 121)
            return { .texte = N_("Drawing finished.\nRemove the pen screw."), .principal = N_("Screw removed"), .pic = P::door_closed, .tone = Tone::ok, .arret = false };
        }
        // C3 : un seul bouton remet stylo et vis à « retirés » (T179) : il nomme les deux
        return { .texte = N_("Drawing finished.\nRemove the pen and its screw.\nPut its cap back on."), .principal = N_("Pen and screw removed"), .pic = P::pen_out, .tone = Tone::ok, .arret = false };
    case Etape::monte:
        return { .texte = N_("A pen may still be mounted.\nRemove it before doing anything else."), .principal = N_("Pen removed"), .pic = P::pen_out, .tone = Tone::warning, .arret = false };
    case Etape::refus_haut:
        // Le bouton dit ce qu'il fait : « Ok » arrêtait l'impression sans prévenir (audit du 22/12, n° 126)
        return { .texte = N_("The drawing is %d mm too high for the pen.\nMove it on the computer, then start again."), .principal = N_("Stop print"), .pic = P::sheet, .tone = Tone::danger, .arret = false };
    case Etape::refus_atteinte:
        return { .texte = N_("The drawing is %d mm out of the pen's reach.\nMove it on the computer, then start again."), .principal = N_("Stop print"), .pic = P::sheet, .tone = Tone::danger, .arret = false };
    case Etape::refus_rond:
        return { .texte = N_("The disc is not where expected. Check the base, then try again."), .principal = N_("Try again"), .pic = P::disc, .tone = Tone::warning };
    case Etape::refus_court:
        return { .texte = N_("The pen does not stick out enough. Pull it out 10 mm, then try again."), .principal = N_("Try again"), .pic = P::pen, .tone = Tone::warning };
    case Etape::refus_degagement:
        return { .texte = N_("The pen sticks out %d mm. This drawing needs %d. Pull it out further."), .principal = N_("Try again"), .pic = P::pen, .tone = Tone::warning };
    case Etape::refus_long:
        return { .texte = N_("The pen sticks out too far. Push it back up."), .principal = N_("Try again"), .pic = P::pen, .tone = Tone::warning };
    case Etape::auto_z: { // T178 : valeurs[0] = 1, premier calage, sans dépassement connu (la descente part de haut)
        const char *const premier = N_("Setting the height.\nThe tip goes down into the pocket.\nFirst time: it takes longer.\nKeep your hands away.");
        const char *const connu = N_("Setting the height.\nThe tip goes down into the pocket.\nKeep your hands away.");
        return { .texte = v.valeurs[0] ? premier : connu, .second = N_("Set by hand"), .pic = P::pocket, .force = true, .attente = true };
    }
    case Etape::auto_xy:
        return { .texte = N_("Centering the tip.\nIt touches the disc for about one minute.\nA felt tip may mark it: that is normal.\nKeep your hands away."), .second = N_("Set by hand"), .pic = P::disc, .force = true, .attente = true };
    case Etape::refus_capteur: { // T182c : valeurs[0] = 0 : le rond reste introuvable (R5 : valeurs[1], trouvé trop loin) ;
        // sinon (T185) la borne Z atteinte
        const char *const rond = N_("Disc not found.\nThe rest is done by hand.");
        const char *const loin = N_("Disc far from its usual place.\nThe rest is done by hand.");
        const char *const capteur = N_("The sensor does not feel the pen.\nThe bed went up as far as it can (Z %d).");
        return { .texte = v.valeurs[0] ? capteur : v.valeurs[1] ? loin : rond, .principal = N_("Set by hand"), .pic = v.valeurs[0] ? P::pocket : P::disc, .tone = Tone::warning };
    }
    case Etape::refus_refaire:
        return { .texte = N_("Disc badly measured.\nThe printer measures it again."), .principal = N_("Try again"), .pic = P::disc, .tone = Tone::warning };
    case Etape::porte_ouvrir: {
        // Capteur de porte absent : l'utilisateur confirme ; sinon, la porte ouverte suffit
        const char *const ouverte = N_("It is open"); // N_() n'est pas un const char * : pas dans un « ? : »
        return { .texte = N_("Open the door.\nKeep it open for the whole job: the pen screw would hit it."), .principal = porte_inconnue ? ouverte : nullptr, .pic = P::door_open };
    }
    case Etape::porte_fermee:
        return { .texte = N_("Open the door again.\nThe pen screw would hit it.\nThe rest then follows by itself."), .pic = P::door_closed, .tone = Tone::warning };
    case Etape::porte_stylo:
        // Le bouton nomme ce qu'il déclare : porte ouverte puis « C'est fait » notait la vis retirée (audit du 22/12, n° 45)
        return { .texte = N_("Refused: the pen screw would hit the door.\nOpen the door or remove the screw, then start again."), .principal = N_("Ok"), .second = N_("Screw removed"), .pic = P::door_closed, .tone = Tone::warning, .arret = false };
    case Etape::garder_porte_stylo:
        return { .texte = N_("Is the pen holder staying on?"), .principal = N_("It stays"), .second = N_("I removed it"), .pic = P::door_open, .arret = false };
    case Etape::detecte:
        return { .texte = N_("Pen detected: %d g.\nKeep your hands away."), .pic = P::tip, .tone = Tone::ok };
    case Etape::doigt: {
        // T181 : valeurs[0] = 0 pendant le zéro (la main loin du stylo), sinon la poussée à atteindre [g] ; valeurs[1] :
        // poussée vue, il faut lâcher (C1 : rien ne part avant). La cellule ne distingue pas une poussée sur la buse
        // d'une poussée sur la pointe (même force, même sens) : le texte le dit
        const char *const zero = N_("Do not touch the pen.\nSensor test: first the pen alone.");
        const char *const pousser = N_("Push the pen tip up.\nSensor test: up to %d g, then let go. The tip, not the nozzle.");
        const char *const lacher = N_("Let go of the tip.\nSensor test: the push was felt.");
        return { .texte = !v.valeurs[0] ? zero : v.valeurs[1] ? lacher : pousser, .second = N_("Set by hand"), .pic = v.valeurs[0] && !v.valeurs[1] ? P::push : P::tip, .force = true };
    }
    case Etape::trop_fort: { // valeurs[1] : le calage à la main suit, le bouton le dit ; un schéma sans stylo qui sort (audit du 22/12, n° 120)
        const char *const continuer = N_("Continue");
        const char *const a_la_main = N_("Set by hand");
        return { .texte = N_("Too much pressure: %d g.\nThe tip was raised."), .principal = v.valeurs[1] ? a_la_main : continuer, .pic = P::pocket, .tone = Tone::danger };
    }
    case Etape::trop_agite:
        return { .texte = N_("The sensor is not steady.\nIt varies by %d g, for a pressure of %d g."), .principal = N_("Set by hand"), .pic = P::tip, .tone = Tone::warning };
    case Etape::cellule_ecartee: {
        const char *const peu = N_("The sensor answers badly.\n%d readings in %d ms.");
        const char *const figee = N_("The sensor answers badly.\nIts value no longer changes.");
        return { .texte = v.valeurs[0] == 2 ? figee : peu, .principal = N_("Set by hand"), .pic = P::tip, .tone = Tone::warning };
    }
    case Etape::refus_course: { // T185 : la borne atteinte (valeurs[0] : mm sous le contact attendu ; R6 : 0, moins d'1 mm),
        // puis la recherche complète
        const char *const mm = N_("Pen not felt %d mm below the expected contact.\nIt may have moved. The sensor test and the search start again.");
        const char *const moins = N_("Pen not felt, less than 1 mm below the expected contact.\nIt may have moved. The sensor test and the search start again.");
        return { .texte = v.valeurs[0] ? mm : moins, .principal = N_("Try again"), .pic = P::pocket, .tone = Tone::warning };
    }
    case Etape::refus_pression:
        return { .texte = N_("Pressure not reached.\nEven 2 mm past the contact: is the pen screw tight?"), .principal = N_("Set by hand"), .pic = P::pocket, .tone = Tone::warning };
    }
    return {};
}

void stylo_page::format(const Contenu &c, const stylo::Vue &v, const char *nom, std::span<char> full) {
    using stylo::Etape;
    StringViewUtf8Parameters<48> params;
    const string_view_utf8 t = *c.texte ? ui::translate(c.texte) : string_view_utf8::MakeNULLSTR(); // gettext("") : l'en-tête du .mo
    if (!strchr(c.texte, '%')) { // formatted() arrête le firmware (std::terminate) sur un paramètre de trop
        t.copyToRAM(full.data(), full.size());
        return;
    }
    const int16_t *n = v.valeurs;
    switch (v.etape) {
    case Etape::refroidir:
        t.formatted(params, int(n[0]), int(n[1]), int(n[2]), int(n[3])).copyToRAM(full.data(), full.size());
        break;
    case Etape::monter:
    case Etape::gravite:
        t.formatted(params, nom).copyToRAM(full.data(), full.size());
        break;
    case Etape::retirer_n:
        t.formatted(params, int(v.stylo) - 1).copyToRAM(full.data(), full.size());
        break;
    case Etape::refus_haut:
    case Etape::refus_atteinte:
    case Etape::detecte:
    case Etape::trop_fort:
    case Etape::decompte:
    case Etape::doigt: // T181 : seul le texte « Poussez… » a un %d
    case Etape::refus_course: // T185
    case Etape::refus_capteur: // T185 : « Rond introuvable » n'a pas de %d
        t.formatted(params, int(n[0])).copyToRAM(full.data(), full.size());
        break;
    case Etape::refus_feuille: // T185 : « plus haute » lit valeurs[0], « rien senti » sa borne, valeurs[1]
        t.formatted(params, int(n[0] > 0 ? n[0] : n[1])).copyToRAM(full.data(), full.size());
        break;
    case Etape::refus_degagement:
    case Etape::trop_agite:
        t.formatted(params, int(n[0]), int(n[1])).copyToRAM(full.data(), full.size());
        break;
    case Etape::cellule_ecartee:
        t.formatted(params, int(n[1]), int(n[2])).copyToRAM(full.data(), full.size());
        break;
    default:
        t.copyToRAM(full.data(), full.size());
        break;
    }
}

namespace {

    /// La partie du travail que montre v ; une porte à rouvrir, un décompte ou un trajet gardent celle d'avant
    M::Stage stage(const stylo::Vue &v, M::Stage before, bool trace) {
        using stylo::Etape;
        using S = M::Stage;
        switch (v.etape) {
        case Etape::retirer:
        case Etape::refroidir:
        case Etape::vider:
        case Etape::mesure:
        case Etape::base:
        case Etape::porte_ouvrir:
        case Etape::meme_base:
            return S::bed;
        case Etape::monter:
        case Etape::retirer_n:
        case Etape::refus_court:
        case Etape::refus_degagement:
        case Etape::refus_long:
        case Etape::detecte:
        case Etape::vider_bague:
        case Etape::essai_vide:
            return S::pen;
        case Etape::porte_fermee:
        case Etape::decompte:
        case Etape::retenu:
        case Etape::trajet:
            return before != S::none ? before : trace ? S::drawing : v.stylo ? S::pen : S::bed;
        case Etape::fin:
        case Etape::garder_porte_stylo:
            return S::done;
        case Etape::aucune:
        case Etape::monte:
        case Etape::refus_haut:
        case Etape::refus_atteinte:
        case Etape::porte_stylo:
        case Etape::arret_porte:
        case Etape::arret_choc:
        case Etape::arret_capteur:
        case Etape::arret_vis:
        case Etape::refus_impression:
        case Etape::retirer_vis:
            return S::none;
        default:
            return S::setting;
        }
    }

    void path_band(ui::Canvas &c, const M &m) {
        if (m.stage == M::Stage::none || !c.touches(p::path)) {
            return;
        }
        using Mark = ui::StepSpec::Mark;
        std::array<ui::StepSpec, 4> steps { { { ui::tr(N_("Bed")) }, { ui::tr(N_("Pen")) }, { ui::tr(N_("Setting")) }, { ui::tr(N_("Drawing")) } } };
        const uint8_t now = uint8_t(uint8_t(m.stage) - uint8_t(M::Stage::bed));
        for (uint8_t i = 0; i < steps.size(); ++i) {
            steps[i].mark = i < now ? Mark::done : i == now ? Mark::current : Mark::todo;
        }
        ui::step_band(c, p::path, steps);
    }

} // namespace

void stylo_page::pressure(const stylo::Vue &v, std::span<char> out) {
    const int g = std::abs(int(v.force)); // sans signe, comme les consignes (audit du 22/12, n° 123)
    if (v.etape == stylo::Etape::doigt && v.valeurs[0] && !v.valeurs[1]) {
        snprintf(out.data(), out.size(), "%d / %d g", g, int(v.valeurs[0]));
    } else {
        snprintf(out.data(), out.size(), "%d g", g);
    }
}

void stylo_page::head(const M &m, const stylo::Vue &v, std::span<char> out) {
    if (v.stylos > 1 && m.stage >= M::Stage::pen && m.stage <= M::Stage::drawing) {
        StringViewUtf8Parameters<8> params;
        ui::translate(N_("Pen %d of %d")).formatted(params, int(v.stylo), int(v.stylos)).copyToRAM(out.data(), out.size());
    } else {
        ui::translate(N_("Pen mode")).copyToRAM(out.data(), out.size());
    }
}

void stylo_page::fill(M &m, const Contenu &c, const stylo::Vue &v, bool trace) {
    using style::Tone;
    m.stage = stage(v, m.stage, trace);
    m.layout = c.layout;
    m.pic = c.pic;
    m.tone = c.tone;
    m.phase = 0;
    const bool pastille = v.etape == stylo::Etape::monter && v.couleur != stylo::sans_couleur;
    m.marker = c.attente ? M::Marker::spinner : c.tone != Tone::neutral ? M::Marker::tone : pastille ? M::Marker::pen : M::Marker::none;
    m.pen = Color::from_raw(v.couleur); // style: couleur du stylo, donnée par le fichier (M2021 C"RRGGBB")
    m.settings = v.etape == stylo::Etape::monter && !v.blanc;
    m.buttons = {};
    if (c.principal) {
        m.buttons[0] = { .label = ui::tr(c.principal), .look = ui::Look::primary };
    }
    if (c.second && c.principal) {
        m.buttons[1] = { .label = ui::tr(c.second) };
    } else if (c.second) { // calage automatique : « À la main » à la place de l'action, qui l'arrête
        m.buttons[0] = { .label = ui::tr(c.second), .look = ui::Look::outline };
    }
    if (c.arret) {
        m.buttons[2] = { .label = ui::tr(N_("Stop print")), .look = ui::Look::danger };
    }
}

void stylo_page::split(const char *full, std::span<char> title, std::span<char> text) {
    const auto copy = [](std::span<char> out, const char *s, size_t n) {
        n = std::min(n, out.size() - 1);
        std::memcpy(out.data(), s, n);
        out[n] = '\0';
    };
    const char *end = std::strchr(full, '\n');
    const char *rest = end ? end + 1 : nullptr;
    if (!end) {
        if (const char *sentence = std::strstr(full, ". ")) { // « Le stylo dépasse trop. Remontez-le. »
            end = sentence + 1;
            rest = sentence + 2;
        }
    }
    copy(title, full, end ? size_t(end - full) : std::strlen(full));
    copy(text, rest ? rest : "", rest ? std::strlen(rest) : 0);
}

void stylo_page::picto(ui::Canvas &c, Rect16 r, std::optional<Color> colour) {
    if (c.touches(r)) {
        pen_lying(c, layout::inset(r, style::gap_s), colour);
    }
}

Rect16 stylo_page::arrow(const M &m) {
    const std::optional<Shaft> a = shaft(m);
    if (!a) {
        return {};
    }
    const int16_t chevron = style::icon; // le chevron déborde du trait de 7 px de part et d'autre
    const int16_t y0 = int16_t(std::min(a->from, a->to) - travel - chevron), y1 = int16_t(std::max(a->from, a->to) + travel + chevron);
    return Rect16(int16_t(a->x - chevron / 2), y0, uint16_t(chevron), uint16_t(y1 - y0));
}

void draw_stylo(ui::Canvas &c, const StyloModel &m) {
    c.background(ui::Ground::page);
    const auto st = [&](uint8_t tag) { return ui::state(m.chrome.focus, tag, p::lit(m, tag)); };

    if (m.layout == M::Layout::cross) {
        cross(c, m);
    } else {
        picture(c, m);
    }
    if (m.layout != M::Layout::guide) {
        ui::label(c, move::value_line(0), ui::raw(m.z), style::font_body, style::text_muted, Align_t::Center());
        // Le plateau, pas « Z+ / Z− » (essai du 11/12 : Z+ fait baisser le plateau) : en haut, il monte vers la pointe
        move::bed_key(c, p::target(m, M::tag_bed_up), true, st(M::tag_bed_up));
        move::bed_key(c, p::target(m, M::tag_bed_down), false, st(M::tag_bed_down));
        static constexpr const char *step_labels[] = { "5 mm", "1 mm", "0.1 mm" };
        for (uint8_t i = 0; i < std::size(step_labels); ++i) {
            const uint8_t tag = uint8_t(M::tag_step0 + i);
            ui::button(c, p::step(i), { .label = ui::raw(step_labels[i]), .look = i == m.step ? ui::Look::selected : ui::Look::card }, st(tag));
        }
    } else if (m.settings) {
        ui::button(c, p::mode(m), { .label = m.mode }, st(M::tag_mode));
        if (m.sensor) {
            ui::button(c, p::less, { .label = ui::raw("-"), .disc = true, .font = style::font_value }, st(M::tag_less));
            ui::label(c, p::threshold, m.threshold, style::font_body, style::text, Align_t::Center());
            ui::button(c, p::more, { .label = ui::raw("+"), .disc = true, .font = style::font_value }, st(M::tag_more));
        }
    }
    if (!m.force.empty()) {
        ui::value(c, p::force(m), { .label = ui::tr(N_("Pressure")), .value = m.force }, {});
    }

    marker(c, m);
    const Rect16 zone = p::lines_zone(m);
    const uint8_t used = ui::paragraph(c, zone, ui::raw(m.title), style::font_title, style::text_strong, p::title_lines);
    ui::paragraph(c, layout::below(zone, int16_t(used * style::line_h(style::font_title)), style::gap_s), ui::raw(m.text), style::font_body, style::text);

    path_band(c, m);
    for (uint8_t i = 0; i < m.buttons.size(); ++i) {
        if (!m.buttons[i].label.empty()) {
            ui::button(c, p::foot(m, i), m.buttons[i], st(uint8_t(M::tag_foot0 + i)));
        }
    }
}

} // namespace od3d
