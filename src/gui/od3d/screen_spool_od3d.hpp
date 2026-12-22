/// @file
/// OneDrop3D (F1, interface G) : l'assistant « Changer la bobine » en 3 étapes (SPEC_G.md §3.5, §3.6) et
/// l'utilisation d'une bobine (§3.7). L'assistant passe par les commandes du MMU : M705 (éjection) avant l'étape 1,
/// M704 (préchargement jusqu'au FINDA) à l'étape 2 ; l'étape 3 enregistre la matière et la couleur de l'emplacement.
#pragma once

#include "atelier_od3d.hpp"
#include "page_screen_od3d.hpp"
#include "page_spool_od3d.hpp"

#include <array>
#include <utility>

namespace od3d {

enum class SpoolChange : uint8_t {
    change, ///< retirer, insérer, choisir
    insert, ///< emplacement vide : insérer, choisir
    material, ///< choisir seulement (« Matière et couleur »)
};

/// Ouvre l'assistant de l'emplacement (0 à 4) et envoie la commande de sa première étape
void open_change_spool(uint8_t slot, SpoolChange mode);

/// Ouvre « Bobine n · utilisation »
void open_spool_usage(uint8_t slot);

/// L'assistant, dessiné par sa page (page_spool_od3d.hpp, T106) : une cible (ui::Zone) par bouton ; les matières, les
/// couleurs et les poids n'existent qu'à l'étape 3
class ScreenChangeSpool final : public ui::PageScreen {
public:
    ScreenChangeSpool();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    explicit ScreenChangeSpool(std::index_sequence<I...>);

    void layout(bool refocus = true); ///< refocus : le focus de départ de l'étape (NAV-12 : pas après un choix touché)
    void enable_primary(); ///< « Terminé » et « Bobine entamée », avec la raison s'ils sont éteints
    void finish(bool partial); ///< partial : une bobine déjà entamée, son reste est demandé d'abord

    StringViewUtf8Parameters<4> header_params; ///< avant l'en-tête, qui garde le titre formaté
    std::array<char, 36> done_name {}; ///< « PETG vert », « PETG vert · 1 kg »
    std::array<char, 16> paint_text {}; ///< « vert »
    std::array<char, 48> primary_text {}; ///< « Terminé · PETG vert »
    std::array<char, 12> other_weight {}; ///< « Autre » ou la valeur libre choisie (« 1250 g »)
    std::array<char, 12> other_material {}; ///< MMU-4 : « Autre » ou la matière hors de la liste (« ABS »)

    Header header;
    ChangeSpoolModel model;
    ui::Zone zones[ChangeSpoolModel::tag_count];
    TabBar tabs;
};

/// « Utilisation » d'une bobine (F13), dessinée par sa page (page_spool_od3d.hpp, T106) : poids net, reste (à corriger
/// après une pesée), alerte de fin, consommations. Une bobine à étiquette OpenPrintTag montre les données de
/// l'étiquette, sans modification.
class ScreenSpoolUsage final : public ui::PageScreen {
public:
    explicit ScreenSpoolUsage(uint8_t slot);

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    ScreenSpoolUsage(uint8_t slot, std::index_sequence<I...>);

    void refresh(); ///< valeurs, textes et éléments actifs d'après le suivi
    void edit(uint8_t tag);

    uint8_t slot;
    int shown_g = -1; ///< reste affiché, pour ne redessiner que s'il change (pendant une impression)
    StringViewUtf8Parameters<4> title_params; ///< avant l'en-tête, qui garde le titre formaté
    Header header;
    SpoolUsageModel model;
    ui::Zone zones[SpoolUsageModel::tag_count];
    TabBar tabs;
};

} // namespace od3d
