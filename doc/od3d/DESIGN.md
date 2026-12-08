# Interface G : couleurs, géométrie, thèmes

Document de référence pour modifier l'interface OneDrop3D (`src/gui/od3d/`). À lire avant de toucher à un écran, à une couleur ou à un thème.

L'utilisateur a deux exigences constantes :
- **la vitesse et l'absence de scintillement passent avant l'apparence** ;
- **tout est construit pour qu'une erreur de couleur ou de détourage soit impossible**, pas seulement corrigée au cas par cas.

## 1. Couleurs

### 1.1 Palette du thème (`style::Palette`, `style_od3d.hpp`)

Ces couleurs changent avec le thème. On les lit au moment du dessin, par les références `style::screen`, `style::surface`, etc.

| Jeton | Rôle |
|---|---|
| `screen` | fond uni des écrans (listes, dialogues, réglages, Atelier, Fichiers) |
| `surface` | cartes, boutons, pastille des températures |
| `secondary`, `tile`, `line` | bouton secondaire, tuile d'icône, traits de séparation |
| `thumb_back` | fond des vignettes |
| `accent`, `on_accent`, `accent_focus` | bouton principal, onglet actif, élément chargé ; texte posé dessus ; l'accent sous la molette |
| `choice`, `grid`, `crosshair` | choix sélectionné, grille et viseur de la carte du plateau |
| `veil` | voile derrière nos fenêtres |
| **`canvas`** | **clé** : le fond illustré de l'accueil |
| **`glass`** | **clé** : une carte de verre posée sur le fond illustré |
| **`tab_bar`** | **clé** : la barre d'onglets, de verre elle aussi |

Les couleurs constantes gardent leur sens dans tous les thèmes : textes (`text_strong`, `text`, `text_soft`, `text_muted`, `text_faint`), `warning`, `danger`, le vert de réussite et les couleurs des courbes.

### 1.2 Couleurs clés

`canvas`, `glass` et `tab_bar` ne sont jamais montrées telles quelles quand le thème a une illustration. Le pilote de l'écran (`ili9488.cpp`) les remplace par l'illustration (`canvas`), ou par l'illustration mélangée à la couleur des cartes (`glass`, `tab_bar`). Le calcul vient de `theme_od3d.cpp`.

Chaque clé diffère de sa couleur de base d'un pas de bleu, invisible à l'œil. Un test (`theme_od3d_test.cpp`) vérifie que les trois clés sont uniques : aucune autre couleur de la palette ni aucun texte ne peut être remplacé par erreur.

En Classique, `canvas` vaut `screen` et `glass` vaut `surface` : il n'y a pas d'illustration et rien n'est remplacé.

### 1.3 Règles

1. **Une couleur de palette ne se copie jamais dans un `static` ni dans une globale.** Elle garderait le thème d'avant. La CI refuse `static`/`inline` `Color x = style::…`. Dans une fenêtre, une copie dans un membre est permise, parce qu'un changement de thème reconstruit l'écran (§ 4).
2. **Tout mélange contre un fond passe par `theme::under(fond, x, y)`.** Cela vaut pour les coins arrondis, le bord d'une bobine, le coin d'une vignette et l'alpha d'une icône, avec les coordonnées **absolues** à l'écran. `under()` renvoie le vrai pixel montré là : l'illustration sous une clé, sinon la couleur elle-même. Mélanger contre la couleur clé donnait le liseré d'1 px du 08/12.
3. **Un dessin calculé pixel par pixel (`draw_pixels`, `draw_computed`) renvoie des couleurs finales.** Il ne renvoie jamais une couleur clé : le pilote ne le repasse pas. Exemple : `draw_card_around_thumb` (accueil) renvoie `under(style::glass, x, y)`.
4. Le pilote ne repasse que les tampons remplis avec une couleur clé : les lettres (`theme::note_glyphs`, appelé par `store_char_in_buffer`) et `draw_rounded_rect` (`theme::note_colors`). Ailleurs, il ne lit aucun pixel. Les lettres posées sur une clé sont refaites contre l'illustration, niveau de couverture par niveau de couverture.
5. **Un élément se détoure sur le fond de son écran.** Une `Card` sans `back` (`COLOR_NONE`) prend le fond de l'écran (`ground(parent)`). Sans `body_color`, elle est de verre sur un fond illustré, et de la couleur des cartes ailleurs. Un écran illustré passe `style::canvas` au constructeur de `od3d::Screen` : ses éléments le voient dès leur construction.

## 2. Où se voit l'illustration

- **Accueil** :
  - le fond ;
  - toutes ses cartes, qui sont de verre ;
  - l'en-tête (titre, heure, pastille de verre) ;
  - la **case d'aperçu du dernier fichier** : sans vignette, elle montre la scène telle quelle (`draw_window`, `screen_home_od3d.cpp`).
- **Barre d'onglets** : sur tous nos écrans.
- **Tout le reste est uni.** Listes, dialogues, Réglages, Atelier et Fichiers n'ont jamais de motif derrière une ligne de liste ou un texte (retour du 08/12 : des rayures passaient derrière les lignes).

## 3. Géométrie (`style_od3d.hpp`)

| | |
|---|---|
| Écran | 480 × 320 |
| En-tête | 40 px, trait en y = 40 |
| Barre d'onglets | 44 px en bas (y 276–319), 4 onglets de 120 px |
| Contenu | y 46 à 274 (`style::content`, `style::top` = 46) |
| Marges | 8 px à gauche et à droite |
| Arrondis | `radius_small` 8 (tuiles d'icône, pastilles), `radius` 12 (cartes, boutons, listes, dialogues) |
| Marge de focus | 2 px autour du corps de chaque élément actif (`style::with_ring`) ; la molette éclaircit le corps (`style::focused`), sans anneau blanc |
| Cibles tactiles | au moins 44 px pour le retour et les onglets |
| Tuile « Fichiers » de l'accueil | 128 × 48 : tuile d'icône de 22 px, titre en gras, sous-titre en petit |
| Tuiles des choix (thèmes) | 148 × 48, 3 par rangée, 4 rangées (12 au plus par page) |
| Polices | `small` 9 × 16, `normal` (gras) 11 × 19 |

## 4. Changer de thème

Un seul chemin : `od3d::apply_theme(id)` (`screen_themes_od3d.cpp`). Il fait quatre choses :
- il enregistre le choix ;
- il met en place la palette et l'illustration (`theme::apply`, qui fait aussi `++theme::generation`) ;
- il oublie ce que l'en-tête et les onglets croyaient à l'écran, et vide les vignettes gardées en mémoire ;
- il appelle **`Screens::recreate_current()`**, qui reconstruit l'écran ouvert à sa place, avec son état.

Pièges :
- **Ne jamais faire `close_screen()` puis `Open()` du même écran.** Pour Prusa, cela veut dire « remonter cet écran d'un cran » : l'écran d'en dessous est écrasé dans la pile. Au 2e changement, l'accueil l'était, d'où l'écran bleu « Screen stack underflow » du 08/12. Fermer le bas de la pile ne fait plus rien, mais le chemin reste faux.
- Un `od3d::Screen` construit sous un autre thème se reconstruit tout seul (`theme_generation`).
- Les éléments fixes (`chrome::kept`) comptent le thème et le fond de l'écran dans leur clé. Sinon la pastille des températures gardait les couleurs du thème d'avant.

## 5. Thèmes et illustrations

`utils/od3d/themes_od3d.py` est la **source unique** :
- numéros enregistrés ;
- noms et catégories ;
- palettes ;
- illustrations et zones calmes.

Il produit trois choses :
- `src/gui/od3d/theme_table_od3d.inc` : versionné. Le job « controles » de la CI vérifie qu'il est à jour avec `--check`.
- Les fichiers `.art` : générés à la compilation (`src/resources/CMakeLists.txt`), installés avec les ressources de Prusa dans `/system/res/od3d/themes` (flash externe). Chacun fait 76 860 octets (480 × 320 en 16 couleurs).
- Les aperçus (`themes_apercu_od3d.py`, sur le Mac) : `~/Desktop/Prusa Firmware/maquettes/themes.html`.

### 5.1 Ajouter un thème

1. Dans `THEMES`, **ajouter à la fin**. L'ordre donne le numéro enregistré : ne jamais renuméroter ni retirer.
   - Palette avec `derive(fond, cartes, onglets, accent, texte_noir_sur_accent)`.
   - Catégorie.
   - Fonction de dessin `art_<nom>`.
   - Couleurs réservées dans `SPOTS` : les couleurs rares mais essentielles, comme l'or ou une livrée. Sans elles, la palette de 16 couleurs les perd.
   - Ligne du bandeau des tuiles dans `BANDS`.
2. `python3 utils/od3d/themes_od3d.py --table src/gui/od3d/theme_table_od3d.inc`.
3. Traduire le nom dans les 7 langues (`utils/od3d/traductions_od3d.py`), sauf les noms propres (écuries, pilotes).
4. Regarder les aperçus.
5. Le test `theme_od3d_test.cpp` vérifie le nombre de thèmes : le mettre à jour.

### 5.2 Composer une illustration

- **La scène** : le sujet (voiture, ruines, soleil, ballon…) se dessine dans `WIN` = la case d'aperçu de l'accueil (12, 112, 187 × 103). Un `static_assert` dans `screen_home_od3d.cpp` vérifie que les deux restent égales.
- **Zones calmes** (`ZONES`) : partout où un texte est posé sur l'illustration (en-tête de l'accueil, libellés des bobines, textes de la carte du fichier, cartes du bas, libellés des onglets), l'illustration est assombrie juste assez pour le contraste demandé :
  - 4,5:1 pour les textes ;
  - 3:1 pour l'accent.
  La génération **échoue** si un pixel reste en dessous. Ces zones recopient la géométrie du firmware : déplacer un texte de l'accueil, de l'en-tête ou des onglets, c'est mettre ces zones à jour.
- Garder les éléments vifs hors des zones calmes : sinon le voile se voit comme un rectangle.
- 16 couleurs par illustration, tramées. Le pilote lit une ligne de 240 octets à la fois et convertit chaque pixel par une table : environ 10 cycles par pixel, plus une lecture de la flash externe par ligne.

### 5.3 Catégories

- Le choix du thème ouvre d'abord une page de tuiles de catégories (`CATEGORIES` : identifiant, nom, icône), puis les thèmes de la catégorie en tuiles. Chaque tuile montre un bandeau de la scène et le nom ; le thème actuel a son nom de la couleur de l'accent.
- **12 thèmes au plus par catégorie** (une page de 4 × 3 tuiles, vérifié par le test).
- Une icône de catégorie doit exister dans tous les `src/gui/res/*_used_imgs.txt` des imprimantes compilées.
- Un nom trop long pour une ligne de tuile (15 caractères) réduit son prénom à l'initiale : « M. Schumacher ».

### 5.4 Droits (dépôt public, GPL)

- Illustrations originales, dessinées par le script.
- **Aucun** logo, écusson, sponsor, numéro déposé, casque réel, portrait ni élément de Nintendo : ni Triforce, ni blason, ni épée, ni personnage, ni nom.
- Les noms des écuries et des pilotes ne servent que de libellé.
- Les livrées et les couleurs des drapeaux sont approchées.

## 6. Pièges connus

- `fprintf` vide les décimales sur l'imprimante (newlib-nano) : utiliser `snprintf`.
- Un texte de carte ne doit pas repeindre les coins arrondis : `layout::clear_of_corners`.
- Pendant un `Record` (contenu d'une carte relevé avant le cadre), `display::fill_rect` peint pour de vrai. Le contenu d'une carte ne passe que par `draw_text`, `draw_icon`, `draw_spool`, `draw_pixels` et `noted()`.
- Les illustrations ne sont installées qu'avec les ressources, au 1er démarrage après une mise à jour. Le thème est donc remis en place après cette installation (`guimain.cpp`). Si l'illustration manque, le thème s'affiche uni, sans erreur.
- La place des ressources est mesurée au moment de la compilation, pas sur l'imprimante : surveiller la taille du `.bbf` et la place libre de `/system`.
