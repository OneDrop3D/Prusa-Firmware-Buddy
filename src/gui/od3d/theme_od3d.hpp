/// @file
/// OneDrop3D : thèmes de l'interface G (Réglages › Interface › Thème, demande du 08/12 : « des thèmes d'interface […]
/// des images de fond, il faut que ce soit esthétique »). Une palette par thème (style::Palette) et un fond calculé,
/// couleur(x, y) : aucune image en flash, et rien de protégé (dépôt public : ni logo ni personnage, les écuries ne sont
/// que des couleurs et un nom). Pur : ni écran ni config_store (tests/unit/feature/od3d/theme_od3d_test.cpp).
///
/// Le fond : l'écran peint ses fonds de la couleur style::screen ; quand un thème a un motif, le pilote de l'écran
/// (ili9488.cpp) remplace cette couleur par le motif, au remplissage (fill) comme dans les tampons déjà calculés des
/// textes, coins et icônes (patch). Les textes posés sur le fond le gardent derrière eux, sans rien changer aux écrans.
#pragma once

#include "style_od3d.hpp"

namespace od3d::theme {

/// Enregistré (config_store « OD3D Theme ») : ne jamais renuméroter, un nouveau thème s'ajoute juste avant count
enum class Id : uint8_t {
    classic,
    legend,
    mclaren,
    ferrari,
    red_bull,
    mercedes,
    aston_martin,
    alpine,
    williams,
    racing_bulls,
    haas,
    audi,
    cadillac,
    aurora,
    synthwave,
    ocean,
    starry_night,
    forge,
    count,
};

enum class Motif : uint8_t {
    none, ///< fond uni (Classique)
    forest, ///< treillis doré et lisière de sapins
    livery, ///< fibre de carbone et bandes de livrée
    split, ///< deux moitiés, gris et noir, chevrons
    aurora, ///< voiles d'aurore sur un ciel de nuit
    synthwave, ///< soleil rayé et grille en perspective
    ocean, ///< vagues superposées
    stars, ///< étoiles et voie lactée
    embers, ///< braises et lueur de forge
};

struct Theme {
    const char *name; ///< msgid anglais à traduire, ou nom d'écurie affiché tel quel (translated == false)
    bool translated;
    style::Palette palette;
    Motif motif;
    Color top, bottom; ///< dégradé du fond, du haut vers le bas de l'écran
    Color ink, ink2; ///< couleurs du motif (assez sombres pour les textes : contraste ≥ 4,5:1, testé)
    uint8_t variant = 0; ///< livrée : 0 deux bandes en biais, 1 chevron, 2 rayures
};

const Theme &get(Id id);

/// Valeur enregistrée → thème (hors bornes : Classique)
Id from_stored(uint8_t value);

/// Couleur du fond au pixel (x, y) de l'écran (tramée pour les 6 bits par couleur de l'écran)
Color backdrop(const Theme &theme, int x, int y);

/// La barre d'onglets : le fond voilé de sa couleur (le motif s'y devine, la barre reste une barre)
Color tab_glass(const Theme &theme, int x, int y);

/// Écrit band (b, g, r par pixel, ligne après ligne : le tampon de l'écran) : le fond, ou la barre d'onglets si tabs
void fill(const Theme &theme, uint8_t *out, Rect16 band, bool tabs = false);

/// Dans un tampon de rect déjà calculé (b, g, r), remplace les pixels de style::screen et de style::tab_bar (key666,
/// tab666) par le fond ou la barre voilée : derrière les textes, les coins arrondis et les icônes
void patch(const Theme &theme, uint8_t *buffer, Rect16 rect);

/// Met en place le thème : palette de style:: et fond du pilote de l'écran. Les fenêtres déjà construites gardent leurs
/// couleurs : l'appelant recrée l'écran ouvert
void apply(Id id);

/// Fond actif pour le pilote de l'écran : nullptr quand le thème n'a pas de motif (rien ne change)
inline const Theme *active = nullptr;
/// style::screen au format de l'écran (& 0xFCFCFC) : la couleur que le motif remplace
inline uint32_t key666 = 0;
/// style::tab_bar au format de l'écran : la couleur que la barre voilée remplace
inline uint32_t tab666 = 0;

} // namespace od3d::theme
