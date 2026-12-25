/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.8, fiche T104) : « Avant l'impression » en page, même disposition
/// qu'avant (demande du 08/12 la nuit : « les deux boutons restent à plat », les options à droite). À gauche : le nom, la
/// vignette 62 × 34 (fenêtre directe de l'écran, PreviewThumb ; sans image, son icône), la durée et « grammes · mètres »
/// à sa droite, une ligne par emplacement employé : la couleur du fichier, la bobine (deux colonnes de 4 au-delà de 5, INDX), puis
/// les alertes : un toucher ouvre ce qui la règle (la fiche de la bobine, le choix de la plaque). À
/// droite : Vitesse, Plateau, Absorption du plateau, Stabilisation de la buse. En bas : « Imprimer », la mesure du plateau
/// (le maillage gardé, quand il est proposé) et « Associer les couleurs ». L'écran (ScreenPreview, screen_files_od3d.hpp)
/// remplit le modèle et pose une cible (ui::Zone) sur chaque option et chaque bouton.
#pragma once

#include "layout_od3d.hpp"
#include "spool_draw.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

namespace od3d {

struct PreviewModel {
    static constexpr uint8_t max_alerts = 3; ///< ce qui tient sous une seule bobine
    /// Les cibles, dans l'ordre de la molette : les alertes, les options de haut en bas, puis les boutons
    enum Tag : uint8_t { tag_alert,
        tag_speed = tag_alert + max_alerts,
        tag_plate,
        tag_bed,
        tag_nozzle,
        tag_print,
        tag_mesh,
        tag_map,
        tags };
    static constexpr uint8_t max_slots = 8; ///< outils d'un fichier : 8 têtes de l'INDX au plus (print_info::max_tools)

    struct Slot {
        spool::Look look {};
        std::optional<Color> file {}; ///< couleur demandée par le fichier, à gauche de la bobine ; nullopt : « ? »
        ui::Text label {}; ///< « 3 · PLA » (« 7 PETG » en deux colonnes)
        ui::Text grams {}; ///< « 38 g »
        bool low = false; ///< la bobine n'a pas assez de filament pour le fichier, ou pas sa matière ou sa couleur : en jaune, avec un triangle
    };

    struct Alert {
        ui::Text text {}; ///< ses lignes, coupées par l'écran ('\n')
        uint8_t lines = 0;
        bool opens = false; ///< un toucher ouvre ce qui la règle : carte et chevron
        bool info = false; ///< dit une chose, sans rien demander : ni jaune, ni triangle
    };

    ui::Chrome chrome {}; ///< chrome.focus : la cible qui a le focus (Tag)
    ui::Text name {}; ///< nom de la pièce (print_info::part_name)
    ui::Text layer {}; ///< hauteur de couche écrite dans le nom du fichier : « 0.2 mm », à droite de la durée
    ui::Text duration {}, amounts {}; ///< « 2 h 14 », « 38 g · 12.6 m »
    std::array<Slot, max_slots> slots {};
    uint8_t slot_count = 0;
    uint8_t slot_rows = 0; ///< lignes de la liste (print_info::list_rows) : au-delà, une 2e colonne
    std::array<Alert, max_alerts> alerts {}; ///< celles qui tiennent en entier
    uint8_t alert_count = 0;
    ui::Text speed {}; ///< mode de vitesse de cette impression : « Normal »
    ui::Text speed_percent {}; ///< « 100 % »
    ui::Text plate {}; ///< nom du plateau posé
    bool bed_soak = true, nozzle_soak = true; ///< absorption du plateau, stabilisation de la buse
    bool mesh_offered = false; ///< la mesure du plateau (maillage gardé) à côté d'« Imprimer »
    bool mesh_reuse = false; ///< repris (sinon palpé en entier)
    bool map_offered = true; ///< « Associer les couleurs » : pas avec un seul emplacement (MMU désactivé), rien à associer
    bool can_plate = true; ///< pas d'impression en cours : le plateau ne change pas sous elle
    bool can_print = true; ///< clé présente, pas d'impression en cours : sinon « Imprimer » et « Associer » sont inactifs
    ui::Text why_not {}; ///< « Imprimer » éteint : pourquoi, à la place de son libellé ; vide : il reste
    bool can_map = true; ///< et le MMU répond : sinon « Associer » est inactif

    /// Fichier stylo (T129) : les stylos à la place des bobines (slots : pastille look.filament, « 1 · Noir »), amounts
    /// « Stylos : 2 », le pictogramme d'un stylo sans image ; à droite « Tracé au stylo », la feuille A5 et le rappel de la
    /// porte et du stylo à la place des options ; « Tracer » sur tout le pied. Ni filament, ni association des couleurs,
    /// ni maillage, ni vitesse, ni absorption
    bool pen = false;
    bool waiting = false; ///< son image couvre la case, ou arrive : la case sans icône
};

namespace preview {
    inline constexpr int16_t image_w = style::thumb_xs_w, image_h = style::thumb_xs_h; ///< dans la clé des caches : ne pas changer
    inline constexpr int16_t tight = style::line_w; ///< écarts de la colonne de gauche : 5 emplacements et 2 lignes d'alerte tiennent
    inline constexpr int16_t slot_pitch = style::line_h(style::font_body); ///< d'une ligne d'emplacement à la suivante, au plus serré

    constexpr Rect16 upper() {
        return layout::above(style::page, style::h_button);
    }
    /// Colonne de gauche : le fichier
    constexpr Rect16 left() {
        return layout::column(upper(), 2, 0);
    }
    /// Colonne de droite : les options
    constexpr Rect16 right() {
        return layout::column(upper(), 2, 1);
    }
    /// Remonté de ring : le haut de ses capitales s'aligne sur la carte d'à côté
    constexpr Rect16 name() {
        return Rect16(left().Left(), left().Top() - style::ring, left().Width(), style::line_h(style::font_title));
    }
    /// La vignette 62 × 34 (fenêtre directe de l'écran)
    constexpr Rect16 image() {
        return Rect16(left().Left(), name().Top() + name().Height() + tight, image_w, image_h);
    }
    /// Durée et « grammes · mètres », à droite de la vignette
    constexpr Rect16 summary() {
        return layout::after(Rect16(left().Left(), image().Top(), left().Width(), image().Height()), image().Width(), style::gap);
    }
    constexpr int16_t slots_top() {
        return image().Top() + image().Height() + tight;
    }
    /// La place des alertes au plus serré : sous la dernière des rows lignes d'emplacement, jusqu'en bas de la colonne
    constexpr Rect16 alerts(uint8_t rows) {
        const int16_t y = slots_top() + rows * slot_pitch + tight;
        return Rect16::fromLTRB(left().Left(), y, left().Left() + left().Width(), left().Top() + left().Height() + style::line_w);
    }
    constexpr uint8_t alert_h(uint8_t lines) {
        return uint8_t(lines * style::line_h(style::font_body) + style::line_w);
    }
    /// D'un emplacement au suivant : les lignes s'écartent dans la place que laissent les alertes
    constexpr int16_t pitch(const PreviewModel &m) {
        int16_t room = left().Top() + left().Height() - slots_top();
        for (uint8_t k = 0; k < m.alert_count; ++k) {
            room -= alert_h(m.alerts[k].lines) + (k ? 0 : tight);
        }
        return m.slot_rows ? std::clamp<int16_t>(room / m.slot_rows, slot_pitch, style::spool_m) : slot_pitch;
    }
    /// Ligne de l'emplacement k, colonne par colonne (print_info::row_place : deux colonnes de 4 au-delà de 5 emplacements, INDX)
    constexpr Rect16 slot(const PreviewModel &m, uint8_t k) {
        const uint8_t rows = m.slot_rows ? m.slot_rows : 1;
        const int16_t p = pitch(m);
        const Rect16 col = layout::column(left(), rows < m.slot_count ? 2 : 1, k / rows, style::gap_s);
        return Rect16(col.Left(), int16_t(slots_top() + k % rows * p + (p - slot_pitch) / 2), col.Width(), style::line_h(style::font_body));
    }
    /// L'alerte i, sous les autres : elles se touchent, un trait entre deux
    constexpr Rect16 alert(const PreviewModel &m, uint8_t i) {
        int16_t y = slots_top() + m.slot_rows * pitch(m) + tight;
        for (uint8_t k = 0; k < i; ++k) {
            y += alert_h(m.alerts[k].lines);
        }
        return Rect16(left().Left(), y, left().Width(), alert_h(m.alerts[i].lines));
    }
    /// Son texte, entre le triangle et le chevron ; une information n'a ni l'un ni l'autre
    constexpr Rect16 alert_text(Rect16 alert, bool opens, bool info) {
        if (info) {
            return alert;
        }
        const Rect16 text = layout::after(alert, style::gap_s + style::icon, style::gap_s);
        return opens ? layout::before(text, style::gap_s + ui::accessory_w(ui::Accessory::chevron), style::gap_s) : text;
    }
    inline constexpr int16_t alert_w(bool opens, bool info) {
        return alert_text(left(), opens, info).Width();
    }
    /// Option i de la colonne de droite : Vitesse et Plateau (deux lignes), Absorption et Stabilisation (un interrupteur)
    constexpr Rect16 option(uint8_t i) {
        return layout::share_rows(right(), { 9, 9, 8, 8 }, i, style::gap_s);
    }
    /// Le pied : « Imprimer », la mesure du plateau si elle est proposée, « Associer les couleurs » sauf avec une seule
    /// bobine ; en parts égales
    constexpr Rect16 foot(uint8_t i, bool mesh, bool map) {
        const uint8_t n = uint8_t(1 + mesh + map);
        return n == 1 ? layout::footer : layout::footer_button(i, n);
    }
    constexpr Rect16 print(bool mesh, bool map) {
        return foot(0, mesh, map);
    }
    constexpr Rect16 mesh(bool map) {
        return foot(1, true, map);
    }
    constexpr Rect16 map(bool mesh) {
        return foot(uint8_t(1 + mesh), mesh, true);
    }
    /// « Tracer » d'un fichier stylo : tout le pied
    inline constexpr Rect16 draw = layout::footer;
    /// Fichier stylo, à droite : « Tracé au stylo », la feuille, puis le rappel
    inline constexpr uint8_t pen_note_lines = 4;
    constexpr Rect16 pen_note() {
        const Rect16 inner = ui::panel_inner(right());
        const int16_t below_sheet = inner.Top() + style::line_h(style::font_title) + style::gap;
        return Rect16(right().Left(), below_sheet, right().Width(), uint16_t(pen_note_lines * style::line_h(style::font_body)));
    }
    /// Corps de la cible tag (Tag)
    constexpr Rect16 target(uint8_t tag, bool mesh_offered, bool map_offered) {
        return tag < PreviewModel::tag_speed ? layout::top(left(), alert_h(1)) // posée par fill_alerts
            : tag < PreviewModel::tag_print  ? option(uint8_t(tag - PreviewModel::tag_speed))
            : tag == PreviewModel::tag_print ? print(mesh_offered, map_offered)
            : tag == PreviewModel::tag_mesh  ? mesh(map_offered)
                                             : map(mesh_offered);
    }

    static_assert(summary().Width() >= text::width("38 g \xC2\xB7 12.6 m"), "« 38 g · 12.6 m » à droite de la vignette");
    static_assert(alerts(5).Height() >= alert_h(2), "le pire cas (5 emplacements du MMU, ou 2 colonnes de 4 de l'INDX) laisse encore une alerte de deux lignes");
    static_assert(alerts(1).Height() >= PreviewModel::max_alerts * alert_h(2) && alert_w(true, false) >= 20 * style::char_w(style::font_body), "trois alertes de deux lignes sous une seule bobine");
    static_assert(option(1).Height() >= style::h_button && option(3).Height() >= style::h_row_min && option(3).Top() + option(3).Height() <= upper().Top() + upper().Height());
    static_assert(print(true, true).Width() >= 2 * style::pad_s + style::icon + text::width("Imprimer"), "« Imprimer » avec son icône");
} // namespace preview

/// Le contenu : le fond de la page, la colonne du fichier, les options, le pied (l'en-tête et les onglets sont des
/// fenêtres de l'écran)
void draw_preview(ui::Canvas &c, const PreviewModel &m);

} // namespace od3d
