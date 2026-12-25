/// @file
/// OneDrop3D (F1, interface G ; T102) : éditeur de valeur — grande feuille du moteur par bandes (ui::Sheet,
/// page_value_editor_od3d.hpp) : le nom de la valeur, « - » et « + » (inactifs en butée), la valeur en grand, la barre de
/// la plage, Annuler et OK. Les limites et le pas viennent d'un NumericInputConfig de Prusa (températures maximales
/// comprises) ; la valeur n'est appliquée par l'appelant qu'après OK.
#pragma once

#include "page_screen_od3d.hpp"
#include "page_value_editor_od3d.hpp"

#include <array>
#include <numeric_input_config.hpp>
#include <optional>
#include <span>

class IWindowMenu;
class IWindowMenuItem;

namespace od3d {

/// Molette : un pas par cran, clic = OK, appui long = Annuler. Toucher : -, + (gardés appuyés : la valeur défile, sauf si apply l'applique à chaque pas), la barre (valeur sous le doigt, qui peut
/// glisser), Annuler, OK ; au-dessus de la feuille ou glisser hors de la barre = Annuler. La valeur reste toujours dans
/// les limites : OK est toujours possible (le clavier numérique de Prusa, qu'il remplace pour toutes les valeurs WiSpin,
/// bloquait, BUG-6). Quand la valeur change, seules la rangée des chiffres et la barre sont recomposées.
class ValueEditor final : public ui::Sheet {
public:
    using Apply = void (*)(float value);

    /// @param apply si donnée, appliquée à chaque pas (comme la maquette) et remise à la valeur de départ si
    ///              l'éditeur est fermé sans OK ; sinon c'est à l'appelant d'appliquer la valeur rendue
    /// @param unit si donnée, affichée après la valeur à la place de l'unité de config (« g » : Prusa n'a pas d'unité
    ///             de masse)
    /// @param from gardé pour les appelants : la feuille du moteur s'ouvre à sa place, d'un seul flux
    /// @param live si non nul : chaque pas bouge la machine pendant qu'elle imprime (Live Z). La barre ne va qu'à ± live de la
    ///             valeur de départ, et suit le mouvement du doigt au lieu de sauter sous lui (un toucher sur elle ne fait rien) ;
    ///             « - », « + » et la molette vont jusqu'aux limites. Seul le bouton « Annuler » rend la valeur de départ : un
    ///             balayage, un toucher au-dessus ou une question de Prusa gardent ce qui est déjà fait. Se ferme seule après 30 s
    ///             sans réglage
    /// @returns la valeur choisie, ou nullopt si l'éditeur a été fermé sans OK
    static std::optional<float> exec(const string_view_utf8 &label, float value, const NumericInputConfig &config, Apply apply = nullptr, const char *unit = nullptr, Rect16 from = {}, float live = 0);

    /// Rect de la ligne de item dans menu (le from d'exec) ; vide hors de l'écran
    static Rect16 row(const IWindowMenu &menu, const IWindowMenuItem &item);

private:
    ValueEditor(const string_view_utf8 &label, float value, const NumericInputConfig &config, Apply apply, const char *unit, float live);

    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;
    void screenEvent(window_t *sender, GUI_event_t event, void *param) override;

    void step(int steps, bool quiet = false);
    void set(float set, bool quiet = false); ///< quiet : sans le son de pas (glissement sur la barre)
    void follow_finger(); ///< LOOP : la valeur suit le doigt posé sur la barre
    float fraction() const; ///< position sur la barre, 0 à 1
    void show(); ///< la valeur dans le modèle de la feuille
    void print(std::span<char> out, float v) const; ///< ses chiffres, avec leur signe s'il peut être négatif

    const NumericInputConfig &config;
    float value;
    const float live; ///< non nul : réglage en direct (exec)
    const float bar_min, bar_max; ///< les bouts de la barre : les limites, ou ± live autour de la valeur de départ
    float drag_from = 0; ///< en direct : la valeur quand le doigt a commencé à glisser
    int16_t drag_x = 0; ///< en direct : où il était au tour d'avant
    Apply apply;
    const char *unit;
    bool accepted = false;
    bool cancelled = false; ///< par le bouton « Annuler »
    uint32_t next_ms = 0; ///< doigt gardé sur « - » ou « + » : le prochain pas
    uint32_t used_ms; ///< dernier réglage demandé
    uint8_t repeats = 0; ///< pas faits par ce doigt (20 : de 5 en 5)
    bool dragged = false; ///< le doigt a glissé sur la barre : le balayage qui suit n'annule pas
    ValueModel model;
};

} // namespace od3d
