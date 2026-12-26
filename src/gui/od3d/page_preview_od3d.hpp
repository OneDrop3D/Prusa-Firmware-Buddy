/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §7.8, fiche T104) : « Avant l'impression » en page (demande du 08/12 la
/// nuit : « les deux boutons restent à plat », les options à droite). À gauche, une seule carte, la fiche du fichier : son
/// nom, la vignette 62 × 34 (fenêtre directe de l'écran ; sans image, son icône), la durée, les grammes, les mètres et la
/// couche, une ligne par emplacement employé (la couleur du fichier, la bobine), puis les alertes, un trait au-dessus de
/// chacune : un toucher ouvre ce qui la règle (la fiche de la bobine, le choix de la plaque). À droite : Vitesse, Plateau,
/// Absorption du plateau, Stabilisation de la buse. En bas, sous les mêmes colonnes : « Imprimer », la mesure du plateau (le
/// maillage gardé, quand il est proposé) et « Associer les couleurs ». L'écran (ScreenPreview, screen_files_od3d.hpp)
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
        bool low = false; ///< la bobine n'a pas assez de filament pour le fichier, ou pas sa matière ou sa couleur : en jaune, un triangle à la place du chevron
    };

    struct Alert {
        ui::Text text {}; ///< ses lignes, coupées par l'écran ('\n')
        uint8_t lines = 0;
        bool opens = false; ///< un toucher ouvre ce qui la règle : le chevron d'une ligne
        bool info = false; ///< dit une chose, sans rien demander : ni jaune, ni triangle
    };

    ui::Chrome chrome {}; ///< chrome.focus : la cible qui a le focus (Tag)
    ui::Text name {}; ///< nom de la pièce (print_info::part_name)
    ui::Text layer {}; ///< hauteur de couche écrite dans le nom du fichier : « 0.2 mm »
    ui::Text duration {}, grams {}, meters {}; ///< « 2 h 14 », « 38 g », « 12.6 m »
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

    /// Fichier stylo (T129) : les stylos à la place des bobines (slots : pastille look.filament, « 1 · Noir »), grams
    /// « Stylos : 2 », le pictogramme d'un stylo sans image ; à droite « Tracé au stylo », la feuille A5 et le rappel de la
    /// porte et du stylo à la place des options ; « Tracer » sur tout le pied. Ni filament, ni association des couleurs,
    /// ni maillage, ni vitesse, ni absorption
    bool pen = false;
    bool waiting = false; ///< son image couvre la case, ou arrive : la case sans icône
};

namespace preview {
    inline constexpr int16_t image_w = style::thumb_xs_w, image_h = style::thumb_xs_h; ///< dans la clé des caches : ne pas changer
    inline constexpr int16_t options_w = 19 * style::char_w(style::font_body); ///< « durchwärmen » à gauche de son interrupteur
    inline constexpr int16_t slot_pitch = style::line_h(style::font_body); ///< d'une ligne d'emplacement à la suivante, au plus serré

    /// Au-dessus du pied : la fiche du fichier, puis les options ; tout est à gap_s
    constexpr Rect16 upper() {
        return layout::above(style::page, style::h_button, style::gap_s);
    }
    constexpr Rect16 left() {
        return layout::before(upper(), options_w, style::gap_s);
    }
    constexpr Rect16 right() {
        return layout::right(upper(), options_w);
    }
    constexpr int16_t left_bottom() {
        return left().Top() + left().Height();
    }
    /// L'intérieur de la fiche, à pad de ses bords
    constexpr Rect16 inner() {
        return layout::before(layout::after(left(), style::pad, 0), style::pad, 0);
    }
    constexpr Rect16 name() {
        return Rect16(inner().Left(), left().Top() + style::pad_s - style::ink_top(style::font_title), inner().Width(), style::line_h(style::font_title));
    }
    /// La vignette 62 × 34 (fenêtre directe de l'écran)
    constexpr Rect16 image() {
        return Rect16(inner().Left(), name().Top() + style::ink_bottom(style::font_title) + style::pad_min, image_w, image_h);
    }
    /// Quatre ou cinq bobines : leurs lignes à droite de l'image, la durée et les poids sous elle. Sinon la durée et les poids à
    /// droite de l'image, les lignes dessous sur toute la largeur (deux colonnes de 4 au-delà de 5 bobines, INDX ; les stylos)
    constexpr bool tall(const PreviewModel &m) {
        return !m.pen && m.slot_rows > 3 && m.slot_rows == m.slot_count;
    }
    /// À droite de l'image, haut comme elle
    constexpr Rect16 beside() {
        const Rect16 in = inner();
        return layout::after(Rect16(in.Left(), image().Top(), in.Width(), image_h), image_w, style::pad);
    }
    /// Sous l'image (tall) : une ligne par valeur
    inline constexpr uint8_t facts = 4;
    constexpr int16_t facts_top() {
        return image().Top() + image_h + style::ring;
    }
    /// Où commencent les lignes d'emplacement
    constexpr int16_t slots_top(const PreviewModel &m) {
        return int16_t(image().Top() + (tall(m) ? 0 : image_h + style::line_w + style::ring));
    }
    /// Une alerte : l'encre de son texte à pad_s de ses bords ; une information, que rien ne touche, à pad_min
    constexpr uint8_t alert_h(uint8_t lines, bool info = false) {
        constexpr int16_t ink = style::ink_bottom(style::font_body) - style::ink_top(style::font_body);
        return uint8_t((lines - 1) * style::line_h(style::font_body) + ink + 2 * (info ? style::pad_min : style::pad_s));
    }
    /// La place des alertes au plus serré : sous les lignes d'emplacement et les valeurs, jusqu'en bas de la fiche
    constexpr int16_t alerts_room(const PreviewModel &m) {
        const int16_t rows = slots_top(m) + m.slot_rows * slot_pitch;
        return left_bottom() - (tall(m) ? std::max<int16_t>(rows, facts_top() + facts * style::line_h(style::font_body)) : rows);
    }
    /// Où commence l'alerte i ; après la dernière : le bas de la fiche
    constexpr int16_t alert_top(const PreviewModel &m, uint8_t i) {
        int16_t y = left_bottom();
        for (uint8_t k = i; k < m.alert_count; ++k) {
            y -= alert_h(m.alerts[k].lines, m.alerts[k].info);
        }
        return y;
    }
    constexpr Rect16 alert(const PreviewModel &m, uint8_t i) {
        return Rect16(left().Left(), alert_top(m, i), left().Width(), alert_h(m.alerts[i].lines, m.alerts[i].info));
    }
    /// Son texte, entre l'icône et le chevron
    constexpr Rect16 alert_text(Rect16 alert, bool opens) {
        return layout::before(layout::after(alert, style::pad + style::icon, style::pad_s), style::pad + (opens ? ui::accessory_w(ui::Accessory::chevron) + style::pad_s : 0), 0);
    }
    constexpr int16_t alert_w(bool opens) {
        return alert_text(left(), opens).Width();
    }
    /// D'une ligne d'emplacement à la suivante : elles se partagent la place que laissent les alertes
    constexpr int16_t pitch(const PreviewModel &m) {
        const int16_t bottom = int16_t(alert_top(m, 0) - style::gap_s); // sans alerte : le bas de la fiche
        return m.slot_rows ? std::clamp<int16_t>((bottom - slots_top(m)) / m.slot_rows, slot_pitch, style::h_row_min) : slot_pitch;
    }
    /// Ligne de l'emplacement k, colonne par colonne (print_info::row_place)
    constexpr Rect16 slot(const PreviewModel &m, uint8_t k) {
        const uint8_t rows = m.slot_rows ? m.slot_rows : 1;
        const Rect16 col = layout::column(tall(m) ? beside() : inner(), rows < m.slot_count ? 2 : 1, k / rows);
        return Rect16(col.Left(), int16_t(slots_top(m) + k % rows * pitch(m)), col.Width(), pitch(m));
    }
    /// Option i de la colonne de droite : Vitesse et Plateau (étiquette et valeur), Absorption et Stabilisation (interrupteur)
    constexpr Rect16 option(uint8_t i) {
        return layout::row(right(), 4, i, style::gap_s);
    }
    /// Le pied : « Imprimer », la mesure du plateau si elle est proposée, « Associer les couleurs » sauf avec une seule bobine ;
    /// le dernier sous les options, les autres sous la fiche
    constexpr Rect16 foot(uint8_t i, bool mesh, bool map) {
        const uint8_t n = uint8_t(1 + mesh + map);
        return n == 1    ? layout::footer
            : i == n - 1 ? layout::right(layout::footer, options_w)
                         : layout::column(layout::before(layout::footer, options_w, style::gap_s), n - 1, i, style::gap_s);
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
    /// Corps de la cible tag (Tag)
    constexpr Rect16 target(uint8_t tag, bool mesh_offered, bool map_offered) {
        return tag < PreviewModel::tag_speed ? layout::top(left(), alert_h(1)) // posée par fill_alerts
            : tag < PreviewModel::tag_print  ? option(uint8_t(tag - PreviewModel::tag_speed))
            : tag == PreviewModel::tag_print ? print(mesh_offered, map_offered)
            : tag == PreviewModel::tag_mesh  ? mesh(map_offered)
                                             : map(mesh_offered);
    }

    static_assert(beside().Width() >= text::width("1 h 40") + style::gap + text::width("0.15 mm") && beside().Width() >= text::width("112 g \xC2\xB7 37.6 m"), "à droite de la vignette");
    constexpr PreviewModel spools(uint8_t rows, uint8_t count) {
        PreviewModel m;
        m.slot_rows = rows;
        m.slot_count = count;
        return m;
    }
    static_assert(alerts_room(spools(5, 5)) >= alert_h(2) && alerts_room(spools(4, 8)) >= alert_h(2), "le pire cas (5 emplacements du MMU, ou 2 colonnes de 4 de l'INDX) laisse encore une alerte de deux lignes");
    static_assert(alerts_room(spools(1, 1)) >= alert_h(1) + alert_h(2) + alert_h(1, true) && alert_w(true) >= 24 * style::char_w(style::font_body), "trois alertes sous une seule bobine");
    static_assert(option(3).Height() >= style::h_button && option(3).Top() + option(3).Height() == left_bottom());
    static_assert(print(true, true).Width() >= 2 * style::pad_s + style::icon + style::pad_s + text::width("Imprimer"), "« Imprimer » avec son icône");
} // namespace preview

/// Le contenu : le fond de la page, la colonne du fichier, les options, le pied (l'en-tête et les onglets sont des
/// fenêtres de l'écran)
void draw_preview(ui::Canvas &c, const PreviewModel &m);

} // namespace od3d
