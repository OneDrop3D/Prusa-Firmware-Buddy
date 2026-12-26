# Interface G : moteur, couleurs, thèmes

Document de référence pour modifier l'interface OneDrop3D (`src/gui/od3d/`). À lire avant de toucher à un écran, à une couleur ou à un thème. Pour écrire une page (jetons, disposition, composants, contrôle en CI, banc d'images) : [STYLE.md](STYLE.md).

L'utilisateur a deux exigences constantes :
- **la vitesse et l'absence de scintillement passent avant l'apparence** ;
- **tout est construit pour qu'une erreur de couleur ou de détourage soit impossible**, pas seulement corrigée au cas par cas.

## 0. Comment un écran se dessine (depuis la refonte de décembre 2026)

- **Une page** = un modèle et une fonction de dessin pure (`page_<nom>_od3d.*`). Le moteur (`ui::render`, `canvas_od3d.*`) la compose en mémoire, bande par bande, du fond vers le dessus, chaque point mélangé au vrai point dessous, et l'envoie à l'écran **en un seul flux**. Un redessin partiel recompose toujours depuis le fond : il n'y a plus rien à détourer.
- **L'écran** (`ui::PageScreen`, `page_screen_od3d.*`) remplit le modèle, pose des cibles invisibles (`ui::Zone`) et marque ce qui change. L'en-tête et la barre d'onglets sont deux fenêtres qui se peignent par le moteur (`ChromeView`, `widgets_od3d.*`) ; déjà à l'écran telles quelles, elles ne sont pas renvoyées (`chrome::kept`).
- **Fenêtres directes** : une vignette, une courbe, le plan du plateau se peignent hors du flux (`ui::Direct`, blocs `// style-debut` comptés par le contrôle du style). Une vignette prête est un trou du flux : rien n'est envoyé dessous avant elle.
- **Feuilles** (fiche d'une bobine, éditeur de valeur, question) : `ui::Sheet`, un flux elles aussi.
- **Changement de page (T135, 11/12)** : l'écran reste allumé (plus d'« éclair ») ; tout part d'un seul balayage de haut en bas : l'en-tête (ou son seul titre, s'il est déjà à l'écran), la page d'un flux avec les vignettes prêtes à leur place, la barre d'onglets (rien si elle est déjà là). Une liste part tranche par tranche, chaque ligne suivie de sa valeur. Une feuille refermée sur une page : sa place seulement (la page, puis les onglets). Un dialogue refermé sur un écran qui n'est pas une page, une liste de choix, un écran de machine à états de Prusa : leurs fenêtres de haut en bas, le fond entre elles seulement, sans aplat d'abord. Preuve : vérification 8 du banc (`banc.hpp`).
- **Ce qui garde l'ancien dessin** (fenêtres qui peignent chacune leur rect, fond peint entre elles de haut en bas : `draw_whole`, `fill_background`, `GapFrame`) : les listes et les cadres des machines à états de Prusa (leurs lignes passent par le moteur, `menu_od3d.cpp`), l'anneau d'attente des cadres de Prusa (`od3d::Spinner`), la fermeture d'une feuille sur un écran qui n'est pas une page (`frost::close`). Le contrôle du style les compte comme exceptions déclarées, avec leur appelant.

## 1. Couleurs

### 1.1 Palette du thème (`style::Palette`, `style_od3d.hpp`)

Ces couleurs changent avec le thème. On les lit au moment du dessin, par les références `style::screen`, `style::surface`, etc.

| Jeton | Rôle |
|---|---|
| **`screen`** | fond des pages (listes, dialogues, réglages, Atelier, Fichiers). **Clé** dans un thème illustré : un dégradé vertical (§ 2.1) ; uni en Classique |
| `surface` | cartes, boutons, pastille des températures |
| `secondary`, `tile`, `line` | bouton secondaire, tuile d'icône, traits de séparation |
| `thumb_back` | fond des vignettes |
| `accent`, `on_accent`, `accent_focus` | bouton principal, onglet actif, élément chargé ; texte posé dessus ; l'accent sous la molette |
| `choice`, `grid`, `crosshair` | choix sélectionné, grille et viseur de la carte du plateau |
| `veil` | voile au-dessus de la fiche d'une bobine qui suit le doigt |
| `warning` | alerte : jaune, ou orange (voir plus bas) |
| **`canvas`** | **clé** : le fond illustré de l'accueil |
| **`glass`** | **clé** : une carte de verre posée sur le fond illustré |
| **`glass_focus`** | **clé** : la même carte sous la molette, de verre elle aussi (`style::focused(glass)`), plus claire |
| **`tab_bar`** | **clé** : la barre d'onglets de l'accueil, de verre elle aussi |

Les couleurs constantes gardent leur sens dans tous les thèmes : textes (`text_strong`, `text`, `text_soft`, `text_muted`, `text_faint`), états (`ok`, `danger` et les fonds d'état), couleurs des courbes. Les teintes des bobines sont une seule table, `spool::tint` (`spool_draw.hpp`).

**Une alerte, un choix, un échec ne se ressemblent dans aucun thème** (26/12), par trois règles sur la teinte de l'accent, thèmes personnels compris :
- **`warning`** : jaune ; **orange** (`#FF8C1A`) si l'accent est jaune ou doré (teinte de 35 à 85° : Légende, Red Bull, Aston Martin, Renault, Vettel, Räikkönen), `style::alert()` et `alert()` de `themes_od3d.py`. L'or d'un thème ne change pas.
- **Un choix** (`Look::selected`, coche d'une liste) : entouré de l'accent ; de **blanc** si l'accent est rouge (à 15° près : Ferrari, Haas, Audi, Schumacher, Prost), `style::chosen()`. Le contour rouge reste à l'échec.
- **Les icônes de Prusa** : leur orange (`#FF6633`) prend l'accent au dessin (`Canvas::icon`). Classique garde l'orange de Prusa, au point près.
- `ok` et `danger` ne changent jamais : trop proches d'un accent (Aurore boréale ; thèmes rouges), ils ont toujours leur forme en plus, coche ou octogone. Essai : `ui_od3d_test.cpp`, dans les 28 thèmes.

### 1.2 Couleurs clés

`canvas`, `glass`, `glass_focus`, `tab_bar` et `screen` restent dans la palette : la table générée (`theme_table_od3d.inc`) et les thèmes personnels (`.od3t`, `theme_perso_od3d.cpp`) les écrivent de la même façon, et un thème personnel déjà rangé se lit toujours. `canvas` et `glass` diffèrent de `screen` et `surface` d'un pas de bleu, invisible à l'œil. Un test (`theme_od3d_test.cpp`) et `themes_od3d.py` vérifient que les cinq clés sont uniques : aucune autre couleur de la palette ni aucun texte ne peut être pris pour une clé.

- **Le moteur** les traite comme des couleurs ordinaires : un aplat d'une clé montre ce qu'elle montre (`theme::under`, point par point, en mémoire). C'est ainsi qu'une carte de l'accueil est de verre (`ui::Look::card` sur `Ground::illustration` : `glass`, et `glass_focus` sous la molette), que la barre d'onglets de l'accueil prend l'illustration et que le fond d'une page suit le dégradé. Rien n'est détouré après coup.
- **Le pilote de l'écran** (`ili9488.cpp`, `display_ex.cpp`) ne remplace plus une clé que pour l'ancien dessin restant (§ 0) : le fond `screen` des écrans de Prusa et du choix du thème (dégradé de la page), les lettres et les coins posés dessus (`theme::note_glyphs`, `note_colors`, `patch`, `finish`). Le calcul vient de `theme_od3d.cpp`.

En Classique, `canvas` vaut `screen`, `glass` vaut `surface` et le dégradé est uni : il n'y a pas d'illustration et rien n'est remplacé.

### 1.3 Règles

1. **Une couleur de palette ne se copie jamais dans un `static` ni dans une globale.** Elle garderait le thème d'avant. La CI refuse `static`/`inline` `Color x = style::…`. Un modèle de page garde un pointeur sur le jeton (`const Color *tile = &style::tile_heat`), lu au dessin.
2. **Un écran ou une page n'écrit ni couleur ni cote** : des jetons et `layout::` (STYLE.md § 2 à § 4). Le contrôle du style le vérifie en CI.
3. **Tout mélange contre un fond se fait contre ce que l'écran montre vraiment** : dans le moteur, c'est automatique (chaque point est mélangé au point dessous) ; hors du moteur (fenêtre directe), par `theme::under(fond, x, y)`, avec les coordonnées **absolues** à l'écran. Mélanger contre la couleur clé donnait le liseré d'1 px du 08/12.
4. **Un dessin calculé pixel par pixel (`draw_pixels`, `Canvas::pixels`) renvoie des couleurs finales**, jamais une couleur clé.

## 2. Où se voit l'illustration

- **Accueil** :
  - le fond ;
  - toutes ses cartes, qui sont de verre ;
  - l'en-tête (titre, heure, pastille de verre) ;
  - la **case d'aperçu du dernier fichier** : sans vignette, elle montre la scène telle quelle (`draw_home`, `page_home_od3d.cpp`) ;
  - la barre d'onglets, de verre.
- **Nulle part ailleurs.** Listes, dialogues, Réglages, Atelier et Fichiers n'ont jamais de motif derrière une ligne de liste ou un texte (retour du 08/12 : des rayures passaient derrière les lignes). Leur barre d'onglets non plus (`ui::tab_bar`, `ui_od3d.cpp`).

### 2.1 Fond des pages (retour du 08/12 au soir)

L'écran est regardé d'en haut, de biais : les couleurs sombres et saturées y virent au bleu délavé, et les cartes se détachaient mal des grands aplats.

- **Le fond d'une page** (en-tête et barre d'onglets compris) est un **dégradé vertical léger**, du haut (`page_top`, le plus clair) au bas (`page_bottom`) : une couleur par ligne, calculée (`theme::under(style::screen, x, y)`), **sans lecture de fichier**. Rien d'autre : pas de texture, pas de motif. Le moteur mélange chaque point d'un texte au vrai point dessous ; l'ancien dessin passe par le pilote (`patch`, § 1.2).
- **Les palettes des thèmes illustrés** viennent de `calm()` (`themes_od3d.py`) : des gris à peine teintés de la couleur du thème (`PAGE` : niveaux du haut, du milieu, du bas, des cartes), et l'accent éclairci juste assez pour 4,6:1 sur les cartes (`lift()`). Une écurie ou un pilote teinte ses pages de son accent, comme une ambiance (avant le 11/12 : un gris carbone commun aux 20).
- **Niveaux** (11/12, photo de l'écran réel en Légende : cartes peu détachées, vues de biais) : page plus sombre (haut 16, milieu 10, bas 4 ; avant 24, 16, 7), cartes au même niveau (44) : une carte ciblée (cartes + 15) doit garder le texte estompé à 4,5:1. Contraste cartes / haut de la page : 1,27 → 1,31 à 1,41.
- **Par construction, aucun bord de lettre sur une couleur clé** (`glyph_collisions`, 11/12) : les 14 niveaux de couverture d'une lettre (blanche, texte, doux, estompé, éteint, accent) posée sur `canvas` ou `screen` ne tombent sur aucune autre clé, sinon le pilote les prendrait pour du verre (test « contrôle du liseré »). `calm()` prend les niveaux demandés, sinon les plus proches (page ± 1, ± 2…, puis cartes − 1, − 2 : Red Bull, Aston Martin, Renault, Vettel ont des cartes à 42) ; `--check` refuse une collision.
- **Contrôles** (script : `contrast_pairs()`, `--rapport` ; test : `theme_od3d_test.cpp`) : texte, texte doux et estompé à 4,5:1 sur les cartes, le relief, le choix, le haut et le bas de la page, les onglets et la carte ciblée ; l'accent sur les cartes, le choix et le haut de la page ; le texte sur l'accent et l'accent ciblé ; les états (`ok`, `warning`, `text_danger`) sur les cartes et sur leur fond, le texte fort sur les trois fonds d'état. Plus : luminance des cartes ≥ 2 × celle du haut de la page. Les contrôles d'un thème personnel à l'imprimante ne changent pas (THEME_PERSO.md § 3.3).
- Classique ne change pas : fond uni, `page_top = page_bottom = screen`.

## 3. Géométrie

Les cotes sont des jetons (`style_od3d.hpp`) et la disposition se calcule (`layout_od3d.hpp`) : voir STYLE.md § 2 et § 4. Ce qui ne bouge pas :

| | |
|---|---|
| Écran | 480 × 320 |
| En-tête | 40 px, trait en y = 40 (31 px en compact, écrans de Prusa) |
| Barre d'onglets | 44 px en bas (y 276–319), 4 onglets de 120 px, trait en y = 275 |
| Page | `style::page` = x 8 à 471, y 46 à 271 ; marges de 8 px |
| Focus | 2 px autour du corps de chaque élément actif (`style::with_ring`) ; la molette éclaircit le corps (`style::focused`), sans anneau |
| Cibles tactiles | au moins 44 px pour le retour et les onglets |
| Zones calmes de l'accueil | les textes de l'accueil, de l'en-tête et des onglets restent dans les `ZONES` et `ZONES_MORE` de `themes_od3d.py` (§ 5.2) ; la case d'aperçu reste {12, 112, 187, 103} |
| Tuiles du choix du thème | `page_themes_od3d.hpp` : selon leur nombre n, 1 × 2 (n ≤ 2), 2 × 2, 3 × 2, 3 × 3, 3 × 4 (12 au plus) par `layout::cell`, la dernière seule sur sa rangée en pleine largeur ; corps de 48 px au moins (`static_assert`) |

## 4. Changer de thème

Un seul chemin : `od3d::apply_theme(id)`, ou `od3d::apply_perso_theme(emplacement)` pour un thème personnel (`screen_themes_od3d.cpp`). Il fait quatre choses :
- il enregistre le choix ;
- il met en place la palette et l'illustration (`theme::apply`, qui fait aussi `++theme::generation`) ;
- il oublie ce que l'en-tête et les onglets croyaient à l'écran, et vide les vignettes gardées en mémoire ;
- il appelle **`Screens::recreate_current()`**, qui reconstruit l'écran ouvert à sa place, avec son état.

Pièges :
- **Ne jamais faire `close_screen()` puis `Open()` du même écran.** Pour Prusa, cela veut dire « remonter cet écran d'un cran » : l'écran d'en dessous est écrasé dans la pile. Au 2e changement, l'accueil l'était, d'où l'écran bleu « Screen stack underflow » du 08/12. Fermer le bas de la pile ne fait plus rien, mais le chemin reste faux.
- Un `od3d::Screen` construit sous un autre thème se reconstruit tout seul (`theme_generation`).
- L'en-tête et la barre d'onglets déjà à l'écran (`chrome::kept`) comptent le thème et le fond de l'écran dans leur clé. Sinon la pastille des températures gardait les couleurs du thème d'avant.

## 5. Thèmes et illustrations

`utils/od3d/themes_od3d.py` est la **source unique** :
- numéros enregistrés ;
- noms et catégories ;
- palettes ;
- illustrations et zones calmes.

Il produit trois choses :
- `src/gui/od3d/theme_table_od3d.inc` : versionné. Le job « controles » de la CI vérifie qu'il est à jour avec `--check`.
- Les fichiers `.art` et `tiles.art` (les vignettes) : générés à la compilation (`src/resources/CMakeLists.txt`), installés avec les ressources de Prusa dans `/system/res/od3d/themes` (flash externe). Format au § 5.4.
- Les aperçus (`themes_apercu_od3d.py`, sur le Mac) : `~/Desktop/Prusa Firmware/maquettes/themes.html`.

### 5.1 Ajouter un thème

1. Dans `THEMES`, **ajouter à la fin**. L'ordre donne le numéro enregistré : ne jamais renuméroter ni retirer.
   - Palette avec `derive(fond, cartes, onglets, accent, texte_noir_sur_accent)`.
   - Catégorie.
   - Fonction de dessin `art_<nom>`.
   - Couleurs réservées dans `SPOTS` : les couleurs rares mais essentielles, comme l'or ou une livrée. Sans elles, la palette de 16 couleurs les perd.
   - Ligne du bandeau des tuiles dans `BANDS` ; milieu du sujet dans `CENTERS` s'il n'est pas au milieu de la vignette.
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
- **Zones calmes en plus** (`ZONES_MORE`, 11/12, P4.11 du plan directeur) : toute la bande des bobines (y 46 à 103, texte estompé à 4,5:1 sur le verre et le verre ciblé), pour la rangée du haut d'une INDX à 6, 7 ou 8 têtes et les cartes larges (une bobine, INDX à 3 têtes), dont les textes sont au-dessus de y 80 ; et les cartes du bas jusqu'à leurs bords et leurs coins arrondis (26/12 : une bande de livrée y gardait un carré plus clair). Nos illustrations et celles que fait l'outil (`theme_perso.py`, par `calm_image`) les respectent ; **elles ne sont pas dans la table C++** (`OD3D_THEME_ZONES`) que l'imprimante applique à un thème personnel : un `.od3t` accepté hier l'est demain. Un thème personnel ancien peut donc laisser un libellé de la rangée du haut d'une INDX à 8 têtes sous 4,5:1.
- Garder les éléments vifs hors des zones calmes : sinon le voile se voit comme un rectangle.
- 256 couleurs par illustration, **sans tramage** (retour du 08/12 au soir : 16 couleurs tramées donnaient des images bruitées) : des aplats et des dégradés lisses. Éviter les textures fines (fibre de carbone, poussière d'étoiles serrée) : du bruit à l'œil, et des lignes qui se codent mal (100 Ko au lieu de 25).
- **Le sujet est grand** : il remplit la case (voiture de la roue arrière au nez, ballon de 50 px…). Rien d'important sous une carte : seule la case montre l'illustration telle quelle.
- **Écuries et pilotes** (`art_team`, 11/12, retour « trop simples ») : une scène par famille (`scene` : vibreur, grille de départ et ses feux, stands et garage éclairé de la couleur de l'écurie, course de nuit et ville), la voiture générique (`draw_car` : 172 px, modelée par la lumière du dessus, halo, ailerons, flasques ; `pattern` : où va la couleur secondaire), les bandes de la livrée (et du drapeau d'un pilote) sur toute la largeur, sous les textes de la carte du fichier et au-dessus des cartes du bas, où rien n'est écrit. Le décor est coupé à la case.
- **Légende** (11/12, « à pousser plus loin ») : un portail de pierre éclairé d'or de l'intérieur, sa frise de runes inventées, un sentier, deux arbres anciens, des lucioles, le cadre doré. Deux teintes (`LEGEND_HUES`) : `forest` (en place), des verts tirés vers le jaune, qui restent verts sur l'écran réel (il rend les verts bleutés et délavés de biais) ; `emerald`, l'ancienne, pour comparer dans les aperçus.

### 5.3 Catégories

- Le choix du thème ouvre d'abord une page de tuiles de catégories (`CATEGORIES` : identifiant, nom, icône), puis les thèmes de la catégorie en tuiles (§ 3). Écrans migrés (T109) : `page_themes_od3d.*` (la page), `screen_themes_od3d.*` (une cible par tuile ; les vignettes sont peintes dans le flux de la page, `ThemesView`, et lues dans la flash externe pendant qu'il part : `theme::Tile`, 2,7 Ko du tas chacune, 3 ouvertes au plus).
- Une tuile de thème montre la vignette de la scène, son nom et un trait de son accent ; le thème actuel a l'aspect « sélectionné » (contour de l'accent) et une coche sur sa vignette. Une tuile de catégorie montre la vignette du thème actuel s'il en fait partie (elle est alors « sélectionnée », le thème écrit dessous), sinon du premier, et le nombre de thèmes. Aucun texte de l'accent : il n'atteint pas 4,5:1 sur une tuile ciblée.
- Où va la vignette : rangée pleine largeur, à gauche, à sa taille ; grille large (2 rangées), en haut ; **grille serrée** (3 ou 4 rangées), à gauche sur toute la hauteur, le nom à droite sur deux lignes : sa place est celle du plus long mot des noms de la page (`word_chars` : 8 caractères pour les écuries, 10 pour les pilotes). La vignette est réduite juste assez pour couvrir sa case, jamais agrandie (`ThemesCrop`, calculé une fois par case) ; sans vignette, les couleurs du thème (`ThemesMock`). Plus de « fins bandeaux » (retour du 08/12).
- `CENTERS` : milieu du sujet dans la vignette (0 à 219) ; une case plus étroite qu'elle se coupe autour de lui (l'aileron et la roue arrière d'une voiture, un ballon), sans sortir de l'image.
- `BANDS` : ligne de la scène où commence le sujet ; la vignette est centrée 12 lignes plus bas (écuries : 38, pour garder les étoiles et la voiture).
- **12 thèmes au plus par catégorie** (une page de 4 × 3 tuiles, vérifié par le test).
- Une icône de catégorie doit exister dans tous les `src/gui/res/*_used_imgs.txt` des imprimantes compilées.
- Un nom trop long pour une ligne de tuile (15 caractères) réduit son prénom à l'initiale : « M. Schumacher ».

### 5.4 Format des fichiers et budget

**`<thème>.art`** (petit-boutiste) : `"OD3A"`, version 2, 8 bits par pixel, largeur, hauteur, nombre de couleurs n (u16) ; puis n couleurs r, g, b ; puis la table des lignes (hauteur + 1 positions u32 depuis le début des lignes, la dernière = leur taille) ; puis les lignes codées par plages (PackBits : un octet c < 0x80 annonce c + 1 indices tels quels, c ≥ 0x80 annonce (c & 0x7F) + 1 fois l'indice qui suit). Une ligne fait 484 octets au pire.

**`tiles.art`** : `"OD3V"`, version 1, nombre de thèmes, largeur et hauteur des vignettes (220 × 94), puis une position u32 par thème et une de fin ; chaque vignette est un `.art` complet ; Classique n'en a pas (position égale à la suivante).

**Lecture** (`theme_od3d.cpp`) : la palette de l'image et une ligne décodée sont **statiques** (1,2 Ko), les couleurs des couches calculées pixel par pixel. Le premier pixel d'illustration d'un dessin prend au tas un tampon (`Cache`) : table des lignes et une **fenêtre de lignes codées** de 20, 12, 6 ou 2 Ko, la plus grande que le tas permet en gardant sa réserve. **Deux réserves** (09/12) : 20 et 12 Ko se prennent en gardant **32 Ko** libres (la place du TLS de Prusa Connect, comme les caches gardés de la grille) ; 6 et 2 Ko en gardant **16 Ko**, la réserve transitoire, car le tampon est rendu à la fin du dessin (moins de 0,3 s) et mbedTLS prend ses tampons (1 Ko, 512 o) par `calloc_fallible` : un tas court fait échouer une connexion, pas un écran bleu. Pendant un transfert réseau (envoi de PrusaSlicer), 32 Ko pour toutes. Il faut donc 23,3 Ko libres pour 6 Ko et 19,3 Ko pour 2 Ko (avec la table des lignes, 1,3 Ko), au lieu de 39,3 et 35,3 : avec ~61 Ko de tas en tout, l'accueil se lisait ligne par ligne. Simulé pour tout l'accueil de Légende : ~8 700 lectures ligne par ligne, 166 avec 2 Ko, 35 avec 6 Ko. La fenêtre s'allonge en descendant (l'écran se peint de haut en bas) par des lectures de plus en plus grandes (2, 4, 8 puis 16 Ko), garde sa moitié basse quand elle est pleine, et repart de la ligne en remontant ou en sautant (coins d'une carte, pastille, heure) par une petite lecture. `Screens::Draw` et `Screens::Loop` rendent le tampon (`theme::release`). **Sans place au tas, chaque ligne se lit seule** (sa place, puis ses octets par 64) : plus lent, mais les mêmes pixels. Avant (retour du 08/12 la nuit, « le tour des blocs n'est plus transparent »), l'illustration était alors montrée unie : un redessin partiel pendant une session TLS de Prusa Connect peignait le tour et le verre d'une carte unis au milieu de l'illustration. Le test « un redessin partiel donne les pixels d'un redessin complet » le vérifie, tas plein, vide ou juste.

**Mesure** : `OD3D_UI.CSV` (M2010) donne pour chaque dessin `art_reads` et `art_bytes` (lectures et octets de l'illustration), `whole` = 1 pour un écran entier (changement de page), puis `res_reads` et `res_us` (09/12 : lectures des icônes dans `/system/res/qoi.data` et temps passé à les chercher et les lire, pour les pages sans illustration). `draw_us` moins `dma_wait_us` est le calcul ; un `dma_wait_us` proche de `draw_us` montre un écran lent (21 MHz) ou des envois trop petits. `utils/od3d/decode_ui_csv.py` nomme les écrans et aligne un fichier commencé par un firmware plus ancien (colonnes ajoutées à la fin, cases vides). Un petit rectangle (marge, coin) part d'un seul envoi DMA (`ili9488_draw_bands`).

**Budget** : toutes les illustrations et les vignettes ≤ 2,2 Mo de flash externe, ≤ 80 Ko par image. Au 11/12 (T109) : ~0,69 Mo pour les 27 illustrations (écuries 20 à 30 Ko, Aurore 53 Ko au plus) et ~0,36 Mo de vignettes, soit ~1,04 Mo (1,03 Mo le 08/12 au soir, 2,0 Mo avant). Une image lourde se relit davantage (ses rangées dépassent la fenêtre) : garder les dégradés verticaux et les aplats, éviter les dégradés horizontaux sur toute la largeur.

### 5.5 Thèmes personnels

Faits dans PrintForge ou par `utils/od3d/theme_perso.py` : un fichier `.od3t` (palette de 5 couleurs, fond, vignette, image de démarrage, sons, LED), rangé dans la flash externe. Le contrat complet (format à l'octet près, PrusaLink, erreurs, limites) est dans [THEME_PERSO.md](THEME_PERSO.md). Mis en place par `od3d::apply_perso_theme(emplacement)` puis `theme::apply(External)` : même palette, mêmes clés, même lecture que nos thèmes ; leur image se lit dans le fichier du thème (`theme::External::art`).

### 5.6 Droits (dépôt public, GPL)

- Illustrations originales, dessinées par le script.
- **Aucun** logo, écusson, sponsor, numéro déposé, casque réel, portrait ni élément de Nintendo : ni Triforce, ni blason, ni épée, ni personnage, ni nom.
- Les noms des écuries et des pilotes ne servent que de libellé.
- Palmarès (`titles` dans `THEMES`) : des étoiles à cinq branches génériques, dorées sur un halo, une par titre (titres mondiaux des pilotes, Coupes du monde de l'équipe de France de football). Jamais la forme d'un trophée réel ni un écusson. Nombres vérifiés le 09/12/2026 ; à revoir après chaque saison. Écuries et rugby : rien (pas de palmarès simple).
- Décors des écuries : formes génériques de circuit (vibreur, cases de grille, portique de cinq paires de feux rouges, garage, ville). Aucun numéro, aucun texte, aucune forme de circuit réel.
- Les livrées et les couleurs des drapeaux sont approchées.

## 6. Pièges connus

- `fprintf` vide les décimales sur l'imprimante (newlib-nano) : utiliser `snprintf`.
- Un écran migré ne peint jamais par `display::` : il marque (`mark`) et sa page recompose. Une fenêtre directe se peint après le flux, dans un bloc `// style-debut` déclaré.
- Les illustrations ne sont installées qu'avec les ressources, au 1er démarrage après une mise à jour. Le thème est donc remis en place après cette installation (`guimain.cpp`). Si l'illustration manque, le thème s'affiche uni, sans erreur.
- La place des ressources est mesurée au moment de la compilation, pas sur l'imprimante : surveiller la taille du `.bbf` et la place libre de `/system`.

## 7. Histoire : couleurs clés et détourage (21/11 au 10/12/2026)

Avant le moteur, chaque élément peignait lui-même son rect, directement à l'écran, et l'écran peignait le fond entre eux (`draw_whole`, `paint_top_down`). Pour poser du verre sur une illustration sans relire l'écran, les éléments peignaient avec une couleur clé (`canvas`, `glass`, `glass_focus`, `tab_bar`, puis `screen` pour le dégradé) que le pilote remplaçait à l'envoi par l'illustration mélangée ; les lettres et les coins posés sur une clé étaient refaits contre l'illustration (`note_glyphs`, `note_colors`, `patch`). Une carte relevait d'abord ce que son contenu peignait (`Record`, `Parts`) pour ne peindre son corps qu'autour, sans clignoter ; une fenêtre posée sur un écran s'ouvrait en 4 images sur un voile (`frost`). Chaque défaut (liseré d'1 px, coins repeints, texte qui clignote au focus, verre devenu opaque sous la molette) demandait sa règle. Le moteur par bandes (décembre 2026) a rendu ces règles inutiles : une page se compose en mémoire, du fond vers le dessus, et part d'un flux. Le nettoyage B7 (T108) a retiré ce qui n'avait plus d'appelant ; ce qui en reste est listé au § 0.

## 8. La barre LED sous l'écran (17/12)

- **Matériel, lu dans le code** (`src/leds/led_manager.cpp`) : une chaîne de 4 adresses sur le SPI de l'écran. Les 3 premières sont la barre, la 4e est le rétroéclairage. Si on voit 5 LED allumées, plusieurs partagent donc une adresse : rien n'est envoyé au-delà de la 4e. Le bandeau sous le plateau n'a qu'une couleur (carte d'extension, Modbus). La barre de la chambre est blanche.
- **Qui la pilote** : la tâche de l'écran (`LEDManager::update()`, dans `gui_loop`), 25 fois par seconde au plus. Les LED ne reçoivent quelque chose que si une couleur change. La tâche de Marlin n'y fait rien.
- **Règles** : `feature/od3d/led_bar_math_od3d.hpp` (pur, testé par `led_bar_test.cpp`). Lecture de l'imprimante : `gui/od3d/led_bar_od3d.cpp`.

| Moment | La barre |
|---|---|
| Changement d'outil, chargement | se remplit de la couleur de la bobine qui entre : FINDA, roues, capteur, buse |
| Déchargement | se vide, de la couleur de celle qui sort |
| Purge | pleine, une vague la parcourt |
| Chauffe | se remplit du bleu au rose, selon l'écart à la température |
| Impression | l'avancement, discret, de la couleur de la bobine |
| Terminée | le vert de Prusa |
| Pause, question, avertissement, erreur | le signal de Prusa, avant tout le reste |
| Repos | la couleur du thème si elle est demandée (§ T96), sinon éteinte |

- **Pas de faux avancement** : le MMU ne publie que ses étapes. Une LED par étape finie, et celle de l'étape en cours respire.
- **Seul un signal de Prusa fait clignoter toute la barre** : un filament orange ou rouge ne passe pas pour lui.
- Une bobine noire est un blanc doux, plus faible qu'une grise ou une blanche.
- LED d'état coupées, veille, atténuation et `M150` gardent leur effet. Réglage : Lumières › « Animations de la barre » (`od3d_led_bar`).
