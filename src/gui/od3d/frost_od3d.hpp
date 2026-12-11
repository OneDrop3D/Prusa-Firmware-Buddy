/// @file
/// OneDrop3D (interface G) : ce qui reste de l'ancien voile (23/11 à 10/12). Les fenêtres posées sur un écran (fiche
/// d'une bobine, éditeur de valeur) sont des feuilles (ui::Sheet) peintes par le moteur ; l'ouverture en 4 images et le
/// voile sont partis avec le nettoyage B7. Reste la fermeture : sur un écran qui n'est pas une page (liste de Prusa,
/// choix du thème), la place de la feuille refermée est repeinte d'une passe, de haut en bas.
#pragma once

namespace od3d::frost {

/// Une fenêtre posée sur l'écran vient d'être détruite : l'écran dessous repeint d'une passe la place qu'elle couvrait
/// (style::below_header), en-tête épargné ; tout l'écran au prochain dessin si ce n'est pas possible (un autre dialogue,
/// un écran qui va s'ouvrir). Sur un écran migré (ui::PageScreen::is_current_page()), rien : la page recompose elle-même
/// la place.
void close();

} // namespace od3d::frost
