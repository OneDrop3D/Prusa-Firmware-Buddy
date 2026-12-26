# Mode stylo (traceur) — CORE One

Un stylo monté dans une bague fixée à la tête (sans ressort) trace sur une feuille A5 posée dans une base sur le
plateau (cadre, rond de calage X/Y, poche de calage Z). Le fichier est écrit par PrintForge (onglet Stylo) ; le
firmware fait l'origine, la mesure du plateau et les calages, guidé à l'écran. CORE One seulement : les trois autres
firmwares refusent le fichier (« Mode stylo : CORE One seulement. »).

## 1. Le contrat

> Texte du contrat entre le firmware et PrintForge (plan du 10/12, §1). Toute divergence se règle en changeant ce texte d'abord.

### 1.1 Principe

Un fichier stylo est un G-code ordinaire, en millimètres, dans le repère de la feuille. Il passe par l'impression normale (onglet Imprimer, PrusaLink, pause, arrêt, progression). Il ne contient **aucune** commande de chauffe, d'extrusion, d'origine ni de palpage : le firmware fait l'origine, la mesure du plateau et les calages, guidé à l'écran.

### 1.2 Repère

- Origine : **coin bas gauche** de la feuille telle qu'elle est posée (devant à gauche). **X vers la droite, Y vers le fond** : le même sens que l'imprimante. A5 : X de 0 à 148, Y de 0 à 210. Le haut de la feuille (Y = 210) est contre la barre du haut de la base.
- La feuille est **toujours posée en portrait**. « Paysage » est une rotation du dessin faite par PrintForge : un point (u ; v) du dessin en paysage (210 × 148, v vers le haut) va en (x ; y) = (v ; 210 − u). Le bord gauche du dessin est donc au fond.
- **Z du fichier = 100 + hauteur de la pointe au-dessus de la feuille.** Z100 : contact. Z102 : levé de 2 mm. Z99,8 : appui de 0,2 mm. Raison : un firmware qui ignore le mode stylo exécute le fichier 100 mm en l'air, sans rien toucher. L'épaisseur du papier (0,10 mm) est ajoutée par le firmware.

### 1.3 En-tête (commentaires, pour l'humain et les outils ; le firmware ne lit que les codes M)

```
; od3d-stylo 1
; genere_par = <application et version>
; feuille = A5
; feuille_mm = 148.00 x 210.00
; orientation = portrait | paysage
; boite_mm = <xmin> <ymin> <xmax> <ymax>
; stylos = <n>
; stylo_<i> = <nom> ; <RRGGBB> ; <profil> ; vitesse <mm/s> ; levee <mm> ; appui <mm>
; longueur_mm = <total tracé>
; estimated printing time (normal mode) = <1h 2m 3s>      (format de PrusaSlicer ; toute la séance : origine et plateau, calages par le capteur, tracé ; sans les gestes)
```

**Vignettes** (facultatives, écrites par PrintForge depuis le 11/12 ; des commentaires au format de PrusaSlicer) : après
les dernières lignes de l'en-tête (les `; reglage_…` de PrintForge), juste avant `M862.3`, dans cet ordre :

```
; thumbnail_QOI begin 313x173 <n>        (n : caractères de base64 du bloc)
; <78 caractères de base64>              (la dernière ligne : le reste)
; thumbnail_QOI end
; thumbnail begin 16x16 <n>              (PNG)
; thumbnail end
; thumbnail begin 380x285 <n>            (PNG)
; thumbnail end
```

| Bloc | Lu par |
|---|---|
| 313 × 173 QOI | nos écrans (`stream_thumbnail_start(313, 173, QOI)`, réduite au décodage) : grille Imprimer ÷ 3, accueil × 3/5, Avant l'impression ÷ 5, Impression ÷ 2 |
| 16 × 16 PNG | PrusaLink : l'icône du fichier (`/thumb/s`, 16 × 16 exactement) |
| 380 × 285 PNG | PrusaLink (`/thumb/l`) et Prusa Connect : le premier PNG de 17 × 17 ou plus |

L'image est cadrée sur le dessin : la boîte de ses traits (pointes comprises) agrandie de 8 % de chaque côté, étendue aux
proportions de l'image et gardée dans la feuille si elle y tient (un dessin vide ou d'un seul point : la feuille entière) ;
la feuille A5 blanche dans le sens du dessin (paysage : le dessin à l'endroit), transparente au-delà ; chaque trait à la
couleur et à la largeur de la pointe de son stylo (1,5 pixel au moins dans la 313 × 173, toujours vue réduite ; 1 pixel
ailleurs), lissé ; les encres multipliées. Pourquoi là : le firmware cherche une
vignette dans les 2 048 premières lignes (`gcode_reader_plaintext.cpp`, une vignette d'une autre taille sautée d'un bond)
et ne relève les métadonnées que jusqu'au premier code ; après les lignes `; stylo_i`, qu'« Avant l'impression » lit sans
traverser les vignettes ; avant `M862.3`, que `GCodeInfo` lit toujours (ses 200 premiers codes ne comptent pas les
commentaires). Pas de 480 × 240 ni de 440 × 240 : seul l'écran Impression de Prusa, remplacé par le nôtre, les lit. Poids :
21 Ko de texte pour un dessin à 3 stylos, 120 Ko pour une feuille entière hachurée. Essais sur l'hôte avec un fichier écrit
par PrintForge (`tests/unit/common/gcode/reader/od3d_stylo_vignettes.gcode`) : `od3d_read_test.cpp` (vignettes trouvées,
la 313 × 173 décodée par le décodeur de l'écran), `od3d_stylo_info_test.cpp` (toujours un fichier stylo, mêmes contrôles
des `M862` que sans vignettes, stylos lus avant la première vignette).

### 1.4 Codes

| Code | Rôle |
|---|---|
| `M862.3 P "COREONE"` | contrôle du modèle par le firmware (Prusa) |
| `M862.6 P"OD3D Stylo"` | fonction requise : un firmware qui ne l'a pas affiche « Fonctions non prises en charge » avant de partir |
| `M2020 V1 W<l> H<h> X<xmin> Y<ymin> I<xmax> J<ymax> P<n>` | **entrée en mode stylo**. V : version du contrat. W, H : feuille en mm. X Y I J : boîte du dessin. P : nombre de stylos. Le firmware contrôle, coupe toute chauffe, guide l'origine et la mise en place. |
| `M2021 S<i> P<n> N"<nom>" C"<RRGGBB>" [Q<g>] [X<x> Y<y>]` | **stylo i sur n** (aussi pour le premier). Le firmware lève, va à la position d'échange, fait changer le stylo, refait le calage Z (X/Y au choix), puis laisse la pointe 14 mm au-dessus du coin (xmin ; ymin) de la boîte. Q (facultatif, 11/12) : pression visée au calage Z par le capteur, en grammes, ramenée dans 10 → 200 ; sans Q, le réglage de l'écran (80 g par défaut) : un fichier sans Q marche comme avant. X Y (facultatifs, 13/12, T176) : point de calage de la hauteur sur la feuille, en mm de la feuille, avec 2 décimales : **le premier point du premier trait de ce stylo** (là où sa pointe se pose la première fois) ; le calage Z par le capteur y touche la feuille (§3), et le petit point du toucher est recouvert par le trait. Sans X Y (anciens fichiers), avec un seul des deux, ou hors de la boîte du dessin : calage dans la poche, comme avant. |
| `M204 P<a> T<a>` | **accélération du tracé** (T187, 15/12), en mm/s², facultative : après `M2021`, et en cours de tracé (essais d'accélération). PrintForge l'écrit juste après chaque `M2021`, mais ce n'est pas requis : `M2021` fait ses calages à 1500, puis rend l'accélération qu'il a trouvée, un `M204` écrit avant lui compris. Les mouvements du stylo n'ont pas d'E : le planificateur prend T (P à la même valeur). T n'est pas borné lui-même : l'accélération l'est par axe cartésien, par `M201 X` et `M201 Y`, que `M2020` remet à la valeur d'office de Prusa (10 000 mm/s², T187d), 2 500 en mode silencieux. Une trajectoire à 45° peut donc accélérer jusqu'à √2 × M201 si T le demande (14 142 mm/s² ; 3 536 en mode silencieux), et chaque moteur (CoreXY) voit la somme des deux axes : à 45° avec T10000, 7 071 par axe et 14 142 aux moteurs (relecture S1). Un défaut vu en diagonale ne donne donc pas la limite d'un axe. Sans `M204` : 1500 mm/s², comme avant. `M2022` et un arrêt remettent l'accélération d'avant `M2020`. |
| `M2022 [H1]` | **fin**. Levée, position d'échange, « retirez le stylo », tout est remis comme avant. H1 (facultatif, T187f, 15/12) : ce travail a poussé les limites (essais de vitesse et d'accélération) : des pas ont pu sauter sans choc détecté ; X et Y passent à « origine imprécise », et la feuille suivante refait l'origine X/Y (« Retirez le stylo », puis `G28 X Y`), même base gardée. PrintForge ne l'écrit qu'à la fin de ses fichiers d'essais de vitesse et d'accélération. Un firmware sans T187f ignore H : son `M2022` ne lit aucun paramètre. |
| `G0` / `G1 X Y Z F` | déplacements. Absolus (`G90` implicite). Pas de `E`. |
| `G4 P<ms>` | attente (encre des marqueurs) |
| `M73 P<%> R<min>` | progression : juste avant et juste après chaque `M2021`, puis tous les 5 % du tracé ; R : le tracé et les calages à venir, celui du `M2021` qui suit compris |

`M2020 S2`, `M2020 S3` et `M2020 S4` sont internes (suite après l'origine, point suivant de la mesure du plateau, vis du
stylo demandée au départ d'une impression 3D) : jamais dans un fichier. M2023 à M2029 sont réservés.

### 1.5 Bornes

| Grandeur | Borne | Si le fichier dépasse |
|---|---|---|
| Version `V` | 1 | refus au départ |
| Feuille | 148 × 210 seulement | refus au départ |
| Boîte du dessin | dans la feuille, à 5 mm au moins des côtés (X 5 → 143 : les barres du cadre, STY-11) ; zone utile conseillée X 6 → 142, Y 6 → 170 | hors feuille : refus au départ ; hors d'atteinte du stylo après calage : refus, avec le nombre de mm en trop |
| X, Y d'un mouvement | dans la boîte déclarée | ramené sur le bord de la boîte (butées logicielles) |
| Z d'un mouvement | 99,40 → 114,00 | sous 99,40 : ramené à 99,40 (butée logicielle) ; au-dessus de 114 : permis (plus haut n'est jamais dangereux, et la pause de Prusa doit pouvoir descendre le plateau de 50 mm) |
| Vitesse X/Y | jusqu'à la limite de la machine (T187) : `M2020` remet `M203 X Y` à la valeur d'office de Prusa (350 mm/s), quel que soit le dernier G-code 3D (T187d), à 160 mm/s en mode silencieux. Les limites de vitesse des Réglages peuvent monter jusqu'à 600 mm/s et 25 000 mm/s² (T228) : pendant un fichier stylo, `Planner::apply_settings` garde le niveau de Prusa, 350 mm/s et 10 000 mm/s², même si le dessin écrit `M203` ou `M201`. CoreXY : seul `M203 X` compte (le `M203 Y` n'est jamais lu), par moteur : \|vx\| + \|vy\| sous cette limite, soit 350 mm/s sur X ou sur Y et 247 mm/s au plus sur une diagonale à 45° (relecture S1). Un firmware sans T187 plafonne à 150 mm/s | ramenée par le planificateur |
| Vitesse Z | 20 mm/s (F1200) ; 12 mm/s en mode silencieux | plafonnée |
| Accélération X/Y | 1500 mm/s² sans `M204` ; `M204 T` : par axe cartésien, jusqu'à `M201 X` et `M201 Y` (10 000 mm/s², 2 500 en mode silencieux) ; sur une diagonale, jusqu'à √2 fois plus sur la trajectoire si T le demande (14 142, 3 536 en mode silencieux) | ramenée par le planificateur |
| Stylos | 1 à 8 | refus au départ |
| Point de calage (`M2021 X Y`, T176) | dans la boîte du dessin, bords compris (le papier est dessous : les barres du cadre restent hors de la boîte) | calage dans la poche (port série : « pen M2021 X Y outside the drawing box ») |
| Nom d'un stylo (`M2021 N`) | 23 octets UTF-8 au plus (PrintForge coupe là) | coupé à 23 octets, entre deux caractères. L'écran montre les lettres accentuées (police « latin + accents » : é, è, ç, ü, ł…) ; un autre caractère s'affiche « ? » |
| Porte | ouverte pour l'origine, la mesure du plateau, les échanges et les calages (la vis du stylo dépasse devant) ; pendant le tracé, fermée tant que la buse reste à 138 mm de l'avant (T172, A7, T187e) | voir §4 |
| Chauffe (`M104`, `M109`, `M140`, `M190`…) | interdite | consigne remise à 0 aussitôt |

Autre imprimante ou autre firmware : CORE One L, INDX : `M2020` répond « Mode stylo : CORE One seulement » et arrête l'impression. Firmware Prusa d'origine : avertissement « fonctions non prises en charge », codes M inconnus ignorés, mouvements 100 mm en l'air.

### 1.6 Exemple complet, deux couleurs (un carré noir de 60 mm, une diagonale rouge)

```
; od3d-stylo 1
; genere_par = OneDrop PrintForge 0.1.14
; feuille = A5
; feuille_mm = 148.00 x 210.00
; orientation = portrait
; boite_mm = 40.00 60.00 100.00 120.00
; stylos = 2
; stylo_1 = Noir ; 000000 ; feutre_fin ; vitesse 50 ; levee 2.00 ; appui 0.10
; stylo_2 = Rouge ; E53935 ; bille ; vitesse 40 ; levee 2.00 ; appui 0.25
; longueur_mm = 325
; estimated printing time (normal mode) = 3m 5s
M862.3 P "COREONE"
M862.6 P"OD3D Stylo"
M2020 V1 W148.00 H210.00 X40.00 Y60.00 I100.00 J120.00 P2
M73 P0 R2
M2021 S1 P2 N"Noir" C"000000" X40.00 Y60.00
M204 P1500 T1500
M73 P0 R2
G0 X40.00 Y60.00 F9000
G1 Z99.90 F1200
G1 X100.00 Y60.00 F3000
G1 X100.00 Y120.00
G1 X40.00 Y120.00
G1 X40.00 Y60.00
G1 Z102.00 F1200
M73 P74 R1
M2021 S2 P2 N"Rouge" C"E53935" X40.00 Y60.00
M204 P1500 T1500
M73 P74 R1
G0 X40.00 Y60.00 F9000
G1 Z99.75 F1200
G1 X100.00 Y120.00 F2400
G1 Z102.00 F1200
M73 P100 R0
M2022
```

La durée de l'en-tête est celle de toute la séance que prévoit le générateur : origine et mesure du plateau, calages par le capteur, tracé tel que le planificateur le joue ; les gestes de l'utilisateur n'y sont pas. Le `R` d'un `M73` est le reste : le tracé et les calages à venir ; juste avant un `M2021`, il compte son calage ; juste après, plus. Ce fichier est le fichier de référence des tests de PrintForge (`tests/stylo-exemple.gcode`) : si le générateur produit autre chose pour cette entrée, on corrige le contrat ou le générateur, pas le test.

### 1.7 Constantes du firmware (dans `stylo_math_od3d.hpp`, nulle part ailleurs)

Modèles mesurés le 11/12 au soir (dossier `core one Ecriture` de l'utilisateur) : base `outils palteau/Base plateau.stl` (19 h 20, SHA-256 `9fb7186590c198b7…`), porte-stylo `outils tete /plaque coté E1.stl` (19 h 14, `922043d116338111…`), vis `outils tete /Vise/vis bloque style.stl` (17 h 08, `d4083e57509fa7ec…`). Coin bas gauche de la feuille par rapport au rond (+20,5 ; −125) : l'ouverture du cadre fait 148,0 (la feuille y tient juste), la barre du haut est à +85. Point du calage Z (+1 ; +30). Rond nominal en machine (31,9 ; 127,0). La base ne tient que par les deux pions du fond (plus de patte ni de vis) ; ses barres de côté (5 mm de haut) longent la feuille de Y 60 à 210. Décalage stylo − buse nominal **(+12,15 ; −29,9)** depuis T182 (13/12, nouvelle pièce « version réduite bêta », `outils tete/beta retrecissement retrecit /plaque coté E1.stl`, versions de 17 h 24 et de 18 h 55, même bague) ; avant, (+13,8 ; −36,9) : porte-stylo recalé sur `tête.step` par ses deux trous M3 (les vis qui le tiennent) et les faces de la plaque de Prusa, axe de la bague à (+13,8 ; −39,75) (−40,0 par le contour), un stylo de Ø 8 à 20 plaqué au fond de la bague entre −33,9 et −39,9 (STY-07 ; le recalage du matin, par sommets, donnait −41,4 : faux de 1,7 mm, la bague n'a pas bougé par rapport aux trous). Mesure de T182 (Python pur, coupes horizontales des STL, boucles fermées, cercle des moindres carrés) : la pièce du 12/12 (`outils tete/plaque coté E1.stl`, même repère que la nouvelle) a son alésage Ø 20 en (23,590 ; 23,490) du fichier, la nouvelle en (25,240 ; 16,489) (cercles à 0,001 mm près) ; les deux trous M3 (axe selon X, Y −59,110, Z 2,861 et 27,861) et la plaque (X 0 → 4,5) n'ont pas bougé, la vis M10 est toujours devant la bague. Recalées sur les deux trous de la plaque de Prusa (25 mm d'écart, Y 42,85 de la buse), l'ancienne pièce redonne l'axe à Y −39,75 (la cote d'avant), la nouvelle à (+12,12 ; −32,75) : écart (−1,65 ; +7,00) en machine (le recalage retourne X et Y), ajouté à l'ancien nominal ; un stylo de Ø 8 à 20 a son axe entre −26,9 et −32,9. Buse au rond nominal : (19,75 ; 156,9). La vis (tête Ø 19 × 6, filet M10 de 25,4) serre un stylo de Ø 3,1 à 20. Hauteur atteignable sur la feuille : Y 189,1 en nominal, 184,1 au pire (stylo de Ø 20, base 2 mm au fond ; 182,1 et 177,1 avec l'ancienne pièce) : **marge du haut de 40 mm conseillée** (zone Y 6 → 170). T182 : la pointe est 7 mm moins devant la buse, la buse descend donc à Y 31,9 pour le bas de la feuille ; C3 (relecture du lot 52) : « buse jamais sous Y » a suivi (28 au lieu de 35) : toute la feuille est atteinte en nominal, et la zone conseillée pour tout stylo de Ø 8 à 20, base posée à ± 2 mm. Position d'échange : buse (205 ; 40), Z 120. Survol : pointe à 14 mm (rond 11 + 3). Papier 0,10. Seuils de départ : buse ≤ 50 °C, plateau ≤ 40 °C. Dépassement : 7 mini, 60 maxi. Buse jamais sous Y 28 pendant le tracé (`atteinte_buse` ; C3, relecture du lot 52 : Y 35 avec l'ancienne pièce, avancée de 39 mm vers la porte ; la bague et la vis de la nouvelle ont reculé de 7 mm, 28 garde le même jeu ; STY-19 : pas pendant l'origine, qui va à Y −19, la mesure du plateau, qui va à Y 13,7, ni l'aération automatique, Y −18 : porte ouverte). Pause et fin : Prusa se gare au fond, en (202 ; 211) ; pendant le tracé, le parcage reste dans la boîte du dessin (butées).

---

## 2. Dans le firmware

| Quoi | Où |
|---|---|
| Cotes et calculs purs (testés) | `src/feature/od3d/stylo_math_od3d.{hpp,cpp}`, `tests/unit/feature/od3d/stylo_math_test.cpp` |
| Guide, calages, sûreté (fil de Marlin) | `src/feature/od3d/stylo_od3d.{hpp,cpp}` |
| Codes `M2020` à `M2022` | `src/marlin_stubs/M2020_od3d.cpp` |
| Écran du guide (E1 à E12, refus, calages), en page | `src/gui/od3d/screen_stylo_od3d.{hpp,cpp}`, `page_stylo_od3d.{hpp,cpp}` ; ce que montre chaque étape (textes, boutons, schéma) : `stylo_steps_od3d.hpp` ; images : `tests/unit/feature/od3d/banc/pages_stylo.cpp` |
| Réglages mémorisés | `OD3D Stylo Present`, `OD3D Stylo XY`, `OD3D Porte Stylo`, `OD3D Stylo Vis` (T179), `OD3D Porte Stylo 3D` (B1, Réglages › Impression), `OD3D Stylo Depasse`, `OD3D Stylo Pression`, `OD3D Stylo Doigt 2`, `OD3D Stylo Point Poche` (T183) (`store_od3d.hpp`) |

**L'écran du guide depuis le 22/12.** Mêmes étapes, mêmes gardes, mêmes mouvements ; les mots et le dessin ont changé, et la
suite de ce document cite souvent les anciens :
- en bas, le bandeau « Plateau, Stylo, Réglage, Tracé » ; dans l'en-tête, « Stylo 2 sur 4 » ; boutons de 48 px ;
- « Stylo i sur n : nom » (E6) → « Montez le stylo : nom » ; par gravité « Prenez le stylo : nom » (« Stylo en main »), puis
  « Glissez le stylo : nom » ; essai à blanc « Essai sans stylo : nom » ;
- « Calage automatique » → « Réglage de hauteur » (poche, feuille) et « Centrage du stylo » (rond) ; « Calage : capteur » →
  « Réglage : capteur » ; « À la main » → « Régler à la main » ; « Force » → « Pression » (« 23 / 40 g » au test du capteur) ;
- « Ok » d'un refus → ce qu'il fait : « Recommencer » (retour à E6, à la mesure ou à la recherche) ou « Régler à la main » ;
- « Fini », « Confirmer », « C'est fait », « Oui », « Non » → « Base et feuille en place », « Stylo retiré », « La pointe est au
  centre », « La pointe est au-dessus », « Vis retirée », « Il reste monté », « Je l'ai retiré » ;
- depuis le 26/12 : « Ok » d'un arrêt → « Quitter » (pas « Fermer », sur des pages qui parlent de la porte) ; « Stylo pas senti » et
  « Feuille pas sentie » en titre court, la distance dessous ; « la vitre » → « la porte » ; « Réglage : gravité » → « Réglage : par
  son poids » ; « Arrêtez dès qu'elle touche » → « Dès le contact, appuyez sur « Elle touche » » (« Arrêter » arrête le tracé).

Déroulé : `M2020` contrôle le fichier, coupe les chauffes, fait retirer le stylo, attend le refroidissement (buse
≤ 50 °C, plateau ≤ 40 °C), fait vider le plateau (STY-05 : « Retirez la base et la feuille. La buse va toucher le plateau nu. », schéma de la base qui sort par l'avant, « Le plateau est vide »), puis met en file d'injection `G28`, `G29 I-1` (maillage vidé) et
`M2020 S3` (rien d'imbriqué dans un code M). Chaque `M2020 S3` met en file un seul point à palper
(`G29 P1 C X… W2 Y… H2`, la zone de 2 mm autour d'un point majeur de Prusa) suivi d'un nouveau `M2020 S3` ; après le
dernier, `G29 P3.13` (Prusa remplit le reste du maillage) et `M2020 S2`. T180 (bêta .51 : « le ventilateur de devant se
met à fond pendant le maillage ») : chaque `G29` coupe la régulation du ventilateur du heatbreak et le met à fond sans PWM
(le PWM bruite la cellule ; buse chaude, du filament coulerait) ; en mode stylo il le met **éteint** à la place, si la
régulation de Prusa le veut éteint à cet instant (heatbreak froid) et la buse sous 45 °C
(`HEATBREAK_FAN_ALWAYS_ON_NOZZLE_TEMPERATURE`, le seuil au-dessus duquel Prusa ne l'éteint jamais ; le mode stylo part dès
50 °C : entre 45 et 50 °C, à fond comme avant) : pendant `G29`, il fait ce que la régulation ferait hors de `G29`
(`stylo_math::ventilateur_eteint_g29`, testé ; crochet d'une ligne dans `ubl_G29.cpp`). Les points (`stylo_math::choisir`, testé) :
parmi les 7 × 7 points majeurs de Prusa (tous les 36,9 mm en X, 32,1 en Y), ceux qui encadrent la zone de la pointe (la
boîte du dessin sur la feuille au rond nominal, ± 3 mm), et entre eux le moins de points pour ne jamais laisser plus de
140 mm entre deux voisins : 4 points pour un dessin de 60 mm, 9 pour la feuille entière (30 avant : X 15 → 205, Y 0 →
190, environ 1 min 30 ; à 3 s par point, 12 s et 27 s). Prusa ne permet pas un autre pas de grille : on choisit ses
points majeurs. Le bas (Y < 13,7) et le haut (Y > 206,3) de la feuille n'ont pas de point au-delà : ils sont
extrapolés par Prusa sur 12 mm au plus, comme ses propres bords. Les points ne sont pas gardés par la mémoire du
maillage (F44). Mesure ratée ou arrêtée (STY-08) : `M2020 S3` et `M2020 S2` le voient (arrêt en cours, `G29` en échec,
points manquants, maillage incomplet) : rien n'est décalé, le raccourci « plusieurs feuilles » est oublié, le tracé
s'arrête. `M2020 S2` décale le maillage du vecteur
stylo − buse (la correction lue sous la buse est celle du plateau sous la pointe), active le nivellement sans fondu,
plafonne Z à 20 mm/s, règle l'accélération à 1500 mm/s² (T187 : X et Y ne sont plus plafonnés ; T187d, relecture C2 :
`M203 X Y` et `M201 X Y` remis aux valeurs d'office de Prusa, pas à celles que le dernier G-code 3D a laissées : PrusaSlicer
les écrit en tête, et Prusa ne les remet jamais), laisse la détection de choc de Prusa (STY-06), baisse le plateau à
Z 120 et demande la base. Chaque `M2021` : échange, calage X/Y au rond (ou
« Garder »), calage Z dans la poche, décalages (`position_shift`) et butées logicielles réduites à la boîte du dessin ;
ses trajets à 150 mm/s (`vitesse_xy`, sans le pourcentage de vitesse), Z à 20, ses calages à 1500 mm/s², puis il rend
l'accélération du fichier (T187). `M2022` remet tout comme avant (M203 X Y Z, M201 X Y, M204 P T compris), et un arrêt aussi
(`on_print_end`).

**T186 : le nivellement pendant le tracé (vérifié dans le code, rien de changé).** Retour sur la bêta .51 : « dans les
phases où il écrivait en ligne droite le plateau ne bougeait pas ; malgré le nivelage, je pense que le plateau n'est pas
vraiment nivelé ; sur le Bic j'ai fait −0,04 mm et ça n'a rien changé ». Le chemin d'un `G1` du dessin :
`prepare_move_to()` (`motion.cpp`) le coupe en segments de 5 mm (`LEVELED_SEGMENT_LENGTH`) dès que
`planner.leveling_active` et `leveling_active_at_z(z)` (vrai sans fondu : `z_fade_height` = 0), puis chaque segment passe
par `to_machine_pos()` (`machine_pos_conv.cpp`), qui ajoute `ubl.get_z_correction()` en entier (pas de fondu) : la
correction du maillage décalé de stylo − buse, donc celle du plateau sous la pointe. Rien ne coupe le nivellement entre
`M2020 S2` et `M2022` (ni `M2021`, ni nos trajets, ni les calages : leurs Z sont nivelés aussi, le dépassement est donc
pris dans le même repère). Ordre de grandeur (non mesuré sur la machine : le maillage de l'utilisateur n'est pas connu) :
la correction suit la planéité du plateau, quelques centièmes à 0,1 mm d'un bout à l'autre d'un trait de 100 mm, par pas
de moins de 0,01 mm tous les 5 mm : le plateau bouge bien, mais trop peu pour se voir. Le maillage est décalé du vecteur
nominal, pas du vecteur mesuré au calage X/Y : l'écart (quelques mm, 7 mm avec l'ancienne cote et la nouvelle pièce)
déplace la lecture d'autant : sur un plateau qui varie de 0,1 mm sur 100 mm, quelques millièmes de mm. −0,04 mm d'appui
font environ 80 g de plus sur 2000 g/mm : peu visible sur un Bic.

Écran du guide (T129) : à gauche un schéma (la base vue de dessus, avec le rond, la poche ou la feuille en évidence ;
le stylo vu de côté avec son dépassement ; la poche vue de côté ; l'imprimante vue de face, sa porte ouverte ou fermée, ou sa tête
qui bouge ; le porte-stylo de près, avec sa vis) où seule la pièce dont parle la phrase est en couleur, à droite le titre, la
consigne et la valeur en direct (force, et hauteur aux calages à la main) ; en bas le bouton principal à gauche, le second, puis « Arrêter ». Une flèche avance sur le
schéma quand un geste est demandé (retirer le stylo, glisser la feuille, descendre la pointe). Le calage X/Y à la main
reprend la croix de « Déplacer », le rond au milieu. La couleur du stylo (`M2021 C"RRGGBB"`) donne la pastille de
« Stylo i sur n » ; mal écrite ou absente : pas de pastille.

Écran Impression d'un fichier stylo (T129, partie 2, `stylo_gui::printing`) : la pastille du stylo à la place de la
bobine, « Stylo 2 sur 3 : Rouge » sous l'état, le temps qui reste sans le Z (celui du fichier ne dit rien), le dessin entier,
sans gris ni trait d'avancement (un tracé n'avance pas de bas en haut ; la vignette 313 × 173 du fichier, §1.3 : lue au
départ, avant que le guide ne s'ouvre, `stylo_gui::step` attend cette
lecture de moins d'une seconde, puis gardée en flash externe pour tout le tracé ; sans elle, M2020 ouvrait le guide tout
de suite et la lecture était coupée) ou un stylo couché si le fichier n'a pas de vignette, le bandeau « Tracé · stylo 2
sur 3 » (ou l'étape du guide). Dans les blocs (essai du
11/12) : « Vitesse » comme pour une impression (pourcentage ; T187 : jusqu'à la limite de la machine, Z 20 mm/s), puis
« Appui » (l'appui réglé) à la place de Paramètres, qui ouvre sa feuille (l'éditeur de valeur : − et +, de −0,2 à +0,2 mm
par 0,02, appliqué pas à pas par les babysteps de Prusa, remis comme avant si on annule) ; rien à la place de Live Z ;
« Pause », « Veille », « Arrêter ». Plus d'appui rapproche la pointe de la feuille (babystep négatif) ; total borné à ± 0,2 mm, défait à chaque `M2021` et à la fin (STY-12 : les babysteps décalent les moteurs sans changer
la position connue ; sans cela ils s'ajoutaient d'un stylo et d'une feuille à l'autre) ; boutons éteints en butée, et hors du tracé (`stylo::trace()` : décalages posés, guide fini ; ni pause, ni
calage). « Avant l'impression » (`; stylos = n` et `; stylo_i = nom ; RRGGBB ; …` de l'en-tête) : les stylos avec leur
pastille et leur nom à la place des bobines, le dessin (la vignette, sinon un stylo couché), « Tracé au stylo », « Feuille A5 », le rappel « Porte ouverte. Retirez le
stylo avant de lancer. », « Tracer » sur tout le pied (départ de Prusa sans déchargement, maillage ni vitesse choisis) ;
ni options, ni association des couleurs. Rien de cela sur les trois autres firmwares.

Dessins enchaînés (raccourci « plusieurs feuilles », §4 du plan du 11/12) : origine Z connue (ni extinction ni moteurs
coupés depuis : `HOME_AFTER_DEACTIVATE`), maillage de la séance stylo encore dans Marlin (aucune impression normale
depuis) et zone du nouveau dessin dans la zone mesurée : une seule question, « Même base, nouvelle feuille ? Ni origine
ni mesure du plateau. » ; « Même base » : pas d'origine ni de mesure, on commence à « Posez la base » ; « Base
déplacée » : tout est refait. Le calage du stylo, lui, se refait toujours (Z, et X/Y par le capteur). L'origine X/Y
n'est sautée que si X et Y sont à « origine précise » (`AxisHomeLevel::full`) ; depuis le 22/12, leurs moteurs restent tenus
à la fin d'un tracé (Prusa les coupait, et l'origine était refaite à chaque dessin malgré la question) jusqu'à la veille.
Après un arrêt (Prusa les marque sans origine), une coupure des moteurs ou un `M2022 H1` (T187f, relecture S2 : X et Y passent à « origine imprécise »), la question dit « Origine X et Y refaite, pas de mesure du plateau. », et « Même base » fait retirer le
stylo (E1), puis `G28 X Y`, qui les remet à « précise ». Sur la CORE One, rien d'autre ne demande « précise ».

Sûreté (crochets dans le code de Prusa, une ligne chacun) :
- aucune chauffe : consignes remises à 0 tant que le mode est actif ; les températures sont seulement lues ; pas de
  `M109` du MMU au départ, pas de rétraction automatique à la fin (elle chauffe), pas de mesure du PA ;
- stylo peut-être monté (de « Stylo en place » à « Stylo retiré », mémorisé ; STYLO-1 : aussi après un arrêt ou une coupure
  de courant sur « Stylo i sur n », la vis se serre avant l'appui) : toute origine est refusée (`G28_no_parser`,
  l'impression en cours s'arrête), une coupure de courant n'est jamais reprise, les moteurs X/Y restent alimentés, et
  l'écran « Un stylo est peut-être encore monté » bloque dès que le tracé n'est plus en cours ;
- reprise après pause : 14 mm au-dessus du point (5 chez Prusa) ; parcage : pointe remontée à 14 mm au moins ;
- sécurité collision (F38) coupée pour un fichier stylo : la pointe appuie sur la feuille.
- porte (§4, T171, T172, T179) : `G28_no_parser` (l'origine du travail attend la porte ; une impression 3D, vis montée,
  fait d'abord retirer la vis), `apply_motion_limits` (`motion.cpp` : avant toute butée logicielle, un tracé qui irait
  dans la zone avant, porte fermée, attend la porte au lieu d'être rogné), `print_resume` (pas de reprise porte fermée,
  en mode stylo ou vis montée).
- Prusa Connect (T177) : `printer_state::get_state` rend `DeviceState::Attention` pendant nos attentes d'un geste
  (`stylo::attend_utilisateur`) : changer de stylo, ouvrir ou rouvrir la porte, calage à la main, « Retirez le stylo et
  sa vis. », « Retirez la vis du stylo. » avant une impression 3D, « Porte ouverte. Reprendre ? », un refus à lire.
  Connect prévient le téléphone ; aucun dialogue envoyé, donc aucun bouton à distance (pause et reprise y sont refusées
  avec Attention) ; « Arrêter » à distance reste permis. Pas pour ce qui avance seul (refroidissement, origine et mesure,
  calages automatiques, décompte), ni pour les messages hors impression.
- détection de choc de Prusa (pas perdus) laissée comme elle est (STY-06 ; avant : coupée) : un choc en mode stylo
  arrête l'impression (crochet d'une ligne au début de `CrashRecovery_Begin`) au lieu de la reprise après choc, qui
  referait une origine ; puis « Choc détecté : tracé arrêté. Retirez le stylo. ». À vérifier sur la machine : pas de faux
  choc à la vitesse du tracé (T187 : jusqu'à 350 mm/s et 10 000 mm/s², §4).

## 3. Calage par le capteur de force (F1b ; réglage par défaut, §4 du plan du 11/12)

Premier essai sur la machine (11/12) : la cellule sent le stylo nettement, la pointe qui appuie donne une force
**négative** (−80 g : la bonne pression ; −230 g : trop). Le calage d'alors ne comptait que les forces positives : il ne
voyait jamais le contact, descendait jusqu'à la buse à Z 7, puis « Le capteur ne sent pas le stylo » (calage à la main).

Bouton « Calage : capteur / à la main / gravité » et pression visée (10 à 200 g, 80 g par défaut, par pas de 10) sur
l'écran « Stylo i sur n » (`OD3D Stylo Pression`) ; un fichier peut donner la pression pour chaque stylo (`M2021 Q`).
**Chaque travail part du capteur** (T170, bêta .50 : « il faut que ce soit activé de base ») : `M2020` remet le calage
au capteur ; le bouton le change pour ce travail seulement, rien n'est gardé (l'ancien réglage `OD3D Stylo Calage`, qui
restait sur « à la main » après les essais de la .49, est retiré : `DeprecatedStore`). Le repli sur la main, quand le
capteur ne peut pas servir, reste, avec sa raison à l'écran, pour le stylo en cours. Le seuil du contact reste 30 g (`OD3D Stylo Seuil`, plus à
l'écran). Stylo monté, mémorisé (`OD3D Stylo Doigt`) et refait à chaque premier calage (C1) : le test du doigt (§4). Par le capteur :
- **Z** (§5 du plan du 11/12, après la mine cassée à 2000 g par l'ancien firmware) : avec un dépassement connu (le
  dernier calage réussi, `OD3D Stylo Depasse`), comme ci-dessous ; sans lui, **premier calage par le capteur** (T178,
  13/12, plus de « Premier calage à la main ») : la descente rapide s'arrête à Z 91 (`z_libre(0)` : la pointe du plus
  long stylo admis, 60 mm, y est à 31 mm de la tôle, aucun stylo de 7 à 60 mm n'y touche), zéro pris pointe en l'air,
  puis un seul mouvement surveillé jusqu'au contact, Z 7 au plus bas (R7 : sans attendu, c'est la seule course qui ne
  dépend pas de la cellule), puis la passe fine depuis le contact jusqu'à la pression visée ; mêmes seuil, pression,
  limite depuis le zéro en l'air et course après le contact que le calage connu (`stylo_math::palpage_premier`, testé
  contre un ressort). C1 (seconde relecture du 13/12 : sans la cellule, seule Z 7 borne, jusqu'à 53 mm dans un stylo de
  60 mm) : le test du doigt est refait avant chaque premier calage, même mémorisé, et plus exigeant (§4) ; l'approche
  est plafonnée à 3 mm/s (`premier_vitesse_max`) : l'arrêt dépasse le seuil d'environ 90 g sur 2000 g/mm, au lieu
  d'atteindre la limite. L'écran dit « Premier calage : c'est plus long. » (jusqu'à 84 mm d'approche : 28 s à 80 g, 47 s
  à 20 g, plus la passe fine). Rien senti jusqu'à Z 7 : « Rien senti jusqu'à Z 7. Calage à la main. » (T185 : la borne en
  clair ; avant, « Le capteur ne sent pas le stylo »). Le
  dépassement trouvé sert au calage suivant. Calage connu : pointe au-dessus de la poche (Z 91), puis vite jusqu'à `z_libre` (le plus haut de « attendu + 20 » et Z 35 :
aucun stylo de la consigne n'y touche), **zéro pris pointe en l'air** ; puis un seul mouvement surveillé (7,8 mm/s
  pour 80 g, 1,8 pour 20 g) jusqu'à 2 mm au-dessus du contact attendu, puis la passe fine (§5 bis, idée de l'utilisateur pour les pointes fragiles) : pas de
  0,01 mm, 40 ms d'attente (la cellule donne 320 échantillons/s, le plateau se pose), moyenne de 4 échantillons frais,
  jusqu'à la pression visée (10 à 200 g, 80 par défaut, `M2021 Q`) ; le dépassement est pris là, puis la pointe remonte
  de 2 mm. Calage Z : environ 22 s à 80 g, dont 16 s de passe fine. Le zéro en l'air est une moyenne de 0,5 s avec le bruit : seuil de contact = 3 écarts-types, 5 g au moins,
  la moitié de la pression visée au plus ; bruit au-delà du quart de la pression visée : 1,5 s de plus, puis « Capteur
  trop agité pour N g. Calage à la main. ». Bornes : **limite depuis le zéro en l'air**, le plus petit de 250 g et du
  plus grand de 3 × la pression visée et 60 g (arrêt, remontée de 1 mm, « Trop de pression : N g. La pointe a été
  relevée. ») ; **3 mm sous le
  contact attendu, sans la cellule** (Z 7 pour un stylo qui dépasse de moins de 10 mm) ; 2 mm sous le premier contact
  sans la pression (« Pression pas atteinte 2 mm après le contact ») ; Z 7. Après une course au bout ou une limite de
  force, le test du doigt et (course) le dépassement connu sont oubliés. **T185** (bêta .51 : « il a échoué une fois car
  il n'est pas monté assez haut ») : course au bout = le stylo est sans doute remonté dans la bague depuis le calage
  précédent ; plus « à la main » : « Stylo pas senti 3 mm sous le contact attendu. Recherche complète, test du capteur
  d'abord. » (le nombre : la course faite ; R6, relecture du lot 52 : sous 1 mm, « moins d'1 mm », au lieu de « 0 mm »),
  puis, sans repasser par « Stylo i sur n », la tête revient à l'échange, le test
  du doigt, et le premier calage (T178). Chaque échec dit sa borne : 3 mm (ou moins) sous le contact attendu dans la poche,
  1 mm sous la hauteur attendue sur la feuille, 2 mm après le premier contact, Z 7 (premier calage ; à la main, R7). **T183**
  (bêta .51 : « avec un feutre ça use rapidement la feuille, donc la déplacer souvent ») : le point de la poche change à
  chaque calage (les trois modes), sur 5 points de (+1 ; +30) à (+1 ; +50) du rond, 5 mm d'écart (`stylo_math::point_poche`,
  `OD3D Stylo Point Poche`). Poche mesurée dans `Base plateau.stl` (coupe à Z 0,5, ouverte sur la tôle) : intérieur X −13 → +15,
  Y +12 → +68 du rond ; marge aux murs : le corps d'un stylo de Ø 20, plus l'incertitude avant le calage X/Y et la pose de
  la base (X ± 13,5, Y ± 17) : X ne peut pas bouger, Y va de +29 à +51. La zone mesurée du plateau (D-E) couvre les 5
  points : un dessin sur cinq environ palpe 3 points de plus (environ 9 s ; banc sur l'hôte). Les touchers du rond ne sont
  pas décalés : le centre resterait juste (le milieu de toute corde est sur le diamètre perpendiculaire), mais une corde
  décalée de h raccourcit la demi-corde (√(r² − h²)) et sort de l'encadrement de 3 à 7 mm de la recherche rapide pour les
  plus petits ronds admis : plus de recherches complètes, donc plus de touchers ; l'encre sur le dessus du rond ne déplace
  pas ses bords. La force montrée part toujours du
  zéro en l'air. Toute sortie sans contact voulu (« À la main », course) relève la pointe de 2 mm ; à l'arrêt, l'arrêt de
  Prusa lève le plateau ;
- **X/Y**, à chaque stylo (§4 du plan du 11/12 : le stylo a peut-être bougé dans la bague) : d'abord la recherche
  rapide (`chercher_rond_rapide`, testée) depuis le dernier centre : un toucher sur lui, puis chaque bord en X, puis en Y
  par le milieu trouvé, encadré entre 3 et 7 mm puis trois dichotomies : 21 touchers, environ 9 s à 80 g (19 s à 20 g). Un encadrement
  faux (le rond n'est pas à ± 1 mm de l'endroit attendu) : la recherche complète ci-dessous ;
- **X/Y**, recherche complète : toucher du dessus du rond (attendu à 11 mm ± 1,5), recherche en spirale (3 × 3 points à ± 4 mm) si le
  premier toucher le manque, puis les bords : cordes en X, en Y par le milieu trouvé, de nouveau en X par le centre
  (pas de 1 mm, puis 0,25 mm entre le dernier contact et le premier vide). Diamètre attendu 10 ± 1,5 mm dans les deux
  axes, sinon « Calage à refaire » une fois. Environ 45 touchers. Autour du rond, la pointe ne descend
  jamais sous « dessus − 1,5 mm » ;
- **T182b** (bêta .51 : « il fait une ligne et ne touche même pas le rond ») : chaque toucher du rond prend sa tare
  pointe en l'air, à « haut », juste avant de descendre (16 échantillons, environ 50 ms) ; avant, tous comptaient depuis
  le zéro du début de la recherche, et un reste de force après un contact (stylo ou pièce imprimée) ou la dérive de la
  cellule au-delà du seuil faisait voir un contact en l'air à chaque toucher : la recherche d'un bord avançait de 1 mm en
  1 mm sur une ligne sans descendre (12 touchers alignés), puis « Calage à refaire », puis à la main (mécanisme testé sur
  `chercher_rond` ; l'explication la plus probable du retour, sans trace pour la prouver). Pas de trait d'encre possible
  pendant la recherche avec un dépassement juste : tous les X/Y s'y font à « haut », 1 mm au-dessus du plus haut dessus
  possible du rond avant le premier contact, 1 mm au-dessus du dessus senti ensuite, et rien de la base n'est plus haut
  que le rond. **R4 (relecture du lot 52)** : la tête se pose 200 ms après chaque trajet X/Y, avant la tare du toucher
  (`toucher_pose_ms` ; elle venait 30 ms après ; Prusa attend 300 ms avant un palpage) ; un contact impossible, plus haut
  que le plus haut dessus possible du rond avant le premier contact, ou à moins de 0,5 mm sous « haut » ensuite
  (`stylo_math::contact_impossible`, testé), fait refaire ce toucher, deux fois au plus, puis arrête la recherche (calage
  à la main) : un faux contact en l'air ne fixe plus « haut » et « bas » pour toute la recherche. Environ 4 à 9 s de plus
  par calage (21 à 45 touchers) ;
- **T182c** : toujours introuvable après ces recherches (nouvelle pièce, base déplacée) : « Rond introuvable. Amenez la
  pointe au-dessus du rond, puis confirmez. », avec la croix du calage à la main (pointe 2 mm au-dessus du plus haut dessus
  possible du rond, jamais plus bas) ; la même recherche repart du point montré, une fois ; le centre trouvé est gardé
  (`OD3D Stylo XY`, le départ de la recherche suivante). Toujours introuvable : « Rond introuvable. Calage à la main. »,
  puis le calage à la main. **R5 (relecture du lot 52)** : un centre trouvé par le capteur seul n'est admis qu'à 12 mm du
  nominal (R6) ; un centre confirmé par l'utilisateur (le rond qu'il a montré ; le calage X/Y à la main, où il centre la
  pointe), jusqu'à 25 mm (`plausible_aide_mm` : une future pièce, sans nouveau firmware) ; les croix de ces deux étapes
  vont jusque-là (15 mm avant) ; le dernier centre gardé sert de départ (à la recherche et au point de la poche) s'il est
  dans cette marge. Un rond trouvé mais trop loin n'est plus dit « introuvable » : « Rond trouvé loin de sa place prévue. »
  (puis « Amenez la pointe… » ou « Calage à la main »). Limite : au-delà de 12 mm, la poche peut sortir de la zone mesurée
  du plateau (D-E la couvre à 12 mm) ; le maillage y est alors complété par Prusa, et le calage sur la feuille (T176)
  corrige la hauteur.
- **Z sur la feuille** (T176, 13/12 : le « carré blanc » de l'utilisateur est la feuille) : si `M2021` donne X Y (le
  premier point du premier trait, dans la boîte), après le Z dans la poche (il donne le contact attendu) et le X/Y, la
  buse va au-dessus de ce point avec le décalage mesuré (`stylo_math::buse_sur_feuille`, le passage de `butees()`),
  pointe à 14 mm du papier, puis le même palpage que dans la poche (`palper`, `stylo_math::palpage_feuille`) : zéro en
  l'air, mouvement surveillé jusqu'à 0,5 mm au-dessus du contact attendu (dépassement de la poche + papier 0,10), pas
  fins jusqu'à la pression visée, limite de force, **jamais plus d'1 mm sous le contact attendu** (`feuille_course` ;
  3 mm dans la poche : ici la tôle est sous le papier, et la poche vient de donner l'attendu) ; puis la pointe remonte de
  2 mm. Le dépassement retenu est celui de la feuille, papier déduit (`stylo_math::depassement_feuille` : contact −
  0,10, car le fichier pose Z100 sur le papier), s'il est à moins d'1 mm de l'attendu. **A6 (relecture du 13/12) :
  jamais la valeur de la poche en silence** quand la feuille n'est pas où on l'attend (avec elle, une feuille 1,2 mm plus
  haute ferait appuyer la pointe 1,2 mm de plus : 2,4 kg sur 2000 g/mm, la mine casse) : feuille plus d'1 mm plus haute
  (carton, pile, pas à plat) : « La feuille est N mm plus haute que prévu. Est-elle à plat ? » ; rien senti 1 mm sous
  l'attendu (stylo remonté dans la bague, feuille absente) : « La pointe n'a pas senti la feuille. Le stylo a-t-il
  bougé ? » ; trop de pression : « Trop de pression » ; dans les trois cas, « Ok » revient à « Stylo i sur n » et le
  calage de ce stylo est refait (à la main, on peut tracer sur un carton). « Arrêter » pendant le toucher arrête d'abord
  la descente, puis revient aussi à « Stylo i sur n » (STYLO-2 : le tracé ne part pas pendant la question « Êtes-vous
  sûr ? »). Pression pas atteinte, cellule agitée ou muette au zéro : celui de la poche reste (port série :
  `pen paper touch …`), comme pour un fichier sans X Y. R4 : l'atteinte (R5) et le dégagement (R8) sont vérifiés avant
  le toucher (un stylo trop court y amènerait le carénage contre le cadre), puis R7 à R9 de nouveau avec le dépassement
  de la feuille. Le petit point du toucher est recouvert par le premier trait. Seulement par le capteur (pas à la main
  ni par gravité), et pas pour l'essai sans stylo. Environ 5 s de plus par stylo (0,5 mm de passe fine au lieu de 2).

Le palpage n'utilise pas les butées de la cellule de Prusa : leurs seuils sont des constantes (`Loadcell::thresholdStatic`
-125 g, `thresholdContinuous` -40 à -50 g, hystérésis 80 g) qu'on ne peut pas baisser pour un seul palpage sans changer
leur code. Ici : une tare à nous (16 échantillons bruts, pointe en l'air, avant chaque passe et chaque toucher ; de
nouveau vrai pour les touchers du rond depuis T182b), puis un
court déplacement, deux échantillons frais (`Loadcell::WaitBarrier`, `get_raw_value`, `GetScale`), et ainsi de suite.
La tare et les seuils de Prusa ne sont pas touchés. La force est montrée en direct pendant les calages ; « À la main »
interrompt le calage automatique à tout moment. Une pointe feutre peut marquer le rond : c'est normal.

## 4. Porte, porte-stylo et poids du stylo (F1c)

**La porte.** Porte-stylo monté, la tête tout à l'avant tapait la porte fermée de 5 à 10 cm (mesure de l'utilisateur du
11/12, T120). **Depuis le 13/12 (T179)**, avec la pièce modifiée de l'utilisateur, le porte-stylo seul ne touche ni à
droite ni la porte : **seule la vis du stylo** (tête Ø 19, 32 mm de long) touche la vitre quand la tête est devant. La
règle de la porte suit donc la vis :
- **la vis** (`OD3D Stylo Vis`, mémorisé comme le porte-stylo, Oui au départ : le sens sûr) passe à Oui dès qu'un stylo
  est monté (« Stylo en place », sa vis serrée ; par gravité, quand la tête va au-dessus de la poche) et à Non seulement
  quand l'utilisateur confirme l'avoir retirée : à la fin d'un dessin (« Retirez le stylo et sa vis. », un seul bouton,
  « Stylo et vis retirés », C3 ; après un essai sans stylo, « Retirez la vis du stylo. », « Vis retirée »), avant une impression 3D (« Retirez la vis du stylo. », « C'est fait »), ou en déclarant
  le porte-stylo retiré (« Je l'ai retiré », « Non » à « Le porte-stylo reste-t-il monté ? » ; le test du doigt est alors
  oublié aussi, C1). Retirer un stylo seul (E1, E10, E12) ne la retire pas ; déclarer le porte-stylo monté la remet à Oui
  (il revient peut-être avec elle, 22/12) ;
- **en mode stylo** (vis montée) : la zone avant (`zone_avant_porte`, 138 mm) et les règles de T171 et T172 ci-dessous
  restent ;
- **hors du mode stylo, vis montée** (porte-stylo déclaré monté) : butée avant porte fermée, origine refusée porte fermée
  hors d'une impression (« Vis du stylo montée : ouvrez la porte, ou retirez la vis. », « Ok », « Vis retirée »), reprise
  refusée porte fermée ;
- **vis retirée** : plus aucune règle de porte hors du mode stylo, ni butée, ni attente, ni pause : l'origine se fait porte
  fermée.

L'origine Y de la CORE One se fait à l'avant : porte fermée, la vis taperait la vitre et l'origine serait fausse. D'où, en
mode stylo :
- en mode stylo, la porte est **ouverte** pour l'origine, la mesure du plateau, les échanges (buse en Y 40) et les
  calages : étape « Ouvrez la porte » avant la première origine (capteur absent : l'utilisateur confirme « Elle est
  ouverte »). A1 (relecture du 13/12) : porte refermée pendant le refroidissement, elle est attendue avant le premier
  mouvement ; refermée avant l'origine (après « Le plateau est vide »), l'origine en file l'attend : l'étape « mesure »
  n'arrête net qu'une fois l'origine partie (avant, rien ne bouge, et l'arrêt perdait le travail). Porte fermée pendant
  l'origine et la mesure du plateau (STY-09), ou pendant un de nos trajets (STY-03) :
  **arrêt net** (`planner.quick_stop()`, puis l'arrêt de l'impression de Prusa) : les segments en file ne s'exécutent
  pas, la position est perdue (X/Y sans origine), donc ni nouvelle origine ni parcage ; seule la levée du plateau de
  l'arrêt de Prusa a lieu (la pointe s'écarte de la feuille) ; puis « Porte fermée : tracé arrêté. Retirez le stylo. ».
  Porte fermée pendant une attente (un bouton du guide) : nos trajets attendent (« Rouvrez la porte ») ; en pause, la
  reprise est refusée tant qu'elle est fermée (STYLO-6 : « Reprendre » à l'écran le dit ; à distance, rien). **Tout départ automatique** (T175 ; T179 : il n'y en a plus en impression
  3D) : porte ouverte, « Départ dans 3 s » avec « Annuler » (`porte_decompte_ms`) : la main de l'utilisateur est encore à
  la porte ; refermée pendant le décompte, on recommence (une porte qui rebondit ne relance rien). A2 (relecture du
  13/12) : **le décompte ne compte que s'il est à l'écran** : l'écran du guide le confirme à chaque tour (100 ms) où il
  le montre, dessiné, sans dialogue par-dessus, écran allumé (`stylo::decompte_vu`) ; sans confirmation depuis 500 ms
  (`decompte_visible`), il reste à 3 s et repartira de 3 s : sous une boîte de message, une machine à états de Prusa ou
  l'écran éteint, rien ne part. « Annuler » pendant le décompte, ou « Arrêter » pressé sur « Ouvrez la porte »,
  « Rouvrez la porte » ou « Porte ouverte. Reprendre ? » (l'écran l'envoie avant sa question « Êtes-vous sûr ? »),
  retiennent le départ : plus rien ne part avant « Reprendre », appuyé porte ouverte, même si la porte se referme
  entre-temps. R-a (seconde relecture) : à 0 s, le départ n'a lieu que si l'écran a confirmé le décompte il y a moins
  de 150 ms (`decompte_frais`) ; sinon il affiche « 1 s » jusqu'à la confirmation suivante (la traîne de 500 ms laissait
  partir la tête 0,4 s sous une boîte de Prusa). R7 : cette étape dit « Porte ouverte. Reprendre ? » (avant : « Ouvrez la
  porte », porte ouverte). Puis la butée avant tombe, avant le mouvement suivant. R8 et C6 : le capteur de porte est lu
  brut (`door_sensor.cpp`) ; `stylo_math::FiltrePorte` (testé) en donne deux lectures, chacune dans son sens sûr. Pour les
  protections (butée, attentes, refus d'origine et de reprise), « fermée » est prise dès la première lecture, et
  « ouverte » (ou capteur absent) seulement après 3 lectures pareilles couvrant 30 ms : c'est aussi ce qui lève la butée
  et lance le décompte ; un capteur intermittent garde la porte vue fermée (C6 : avant, il la laissait vue ouverte, plus
  de butée ni d'attente). Pour l'arrêt net (STY-03, STY-09), « fermée » lue sans interruption pendant 30 ms en 3 lectures
  (R8 : une lecture parasite n'arrête pas un tracé) ; une fermeture pas encore stable sur un départ déjà dans la zone fait
  attendre ce mouvement, et step() arrête net si elle le reste ;
- **départ porte fermée** (T171, bêta .50 : « il faudrait qu'il relance l'impression automatiquement ») : un fichier
  stylo n'est plus mis en pause avant son `M2020` (la pause de Prusa vidait la file et restait une fois la porte
  ouverte) ; `M2020` montre « Ouvrez la porte » et continue seul. Porte refermée avant l'origine : l'origine mise en
  file par `M2020` attend « Ouvrez la porte » (avec « Arrêter »), puis part seule (`refuse_origine`, au début de
  `G28_no_parser`, dans un G-code de l'impression ; ailleurs, et stylo monté, refus comme avant) ;
- **porte fermée pendant le tracé** (T172, bêta .50 : « si la tête d'impression va jusque-là il faut stopper, sinon ne
  pas stopper ») : zone avant = Y natif de la buse sous `Y_MIN_POS + zone_avant_porte` (119 mm, A7, T187e), là où la butée avant
  est posée. La tête et tout ce qui est déjà parti hors de la zone : le tracé continue. Un mouvement qui entrerait dans
  la zone attend « Rouvrez la porte » : la file (hors de la zone) se finit, puis il repart seul, à la même place ; la
  butée ne le rogne jamais (crochet en tête de `apply_motion_limits`, seul endroit où elle rogne). La tête, ou un
  mouvement déjà donné au planificateur, dans la zone : arrêt net (STY-03). Décision pure et testée :
  `stylo_math::decider_porte`. Ce qui est déjà parti : la file du planificateur, relue depuis sa tête
  (`stylo_math::y_min_file` : chaque bloc donne son déplacement en Y, cartésien, depuis `Planner::position_float` ;
  PreciseStepping ne libère un bloc qu'en commençant le suivant, la file tient donc tout le chemin pas encore fait),
  et le reste du mouvement en cours de découpe (de la tête de file à son but). Pendant une pause du tracé, la même
  règle ; pendant la reprise (trajets de Prusa qui ne peuvent pas attendre), arrêt comme avant. R5 (relecture du 13/12) :
  pendant l'attente, la pointe ne reste pas sur le papier (un feutre y ferait une tache) : la file finie, elle se lève
  de 2 mm (`levee_attente`, la levée par défaut de PrintForge : le fichier ne donne pas la sienne), puis, porte rouverte
  et décompte passé, elle se repose exactement au même Z avant le mouvement qui attendait ; C2 (seconde relecture) : porte
  refermée pendant la repose, on recommence (lever, « Rouvrez la porte ») : la butée ne rogne jamais ce trait. A3 : un mouvement que la
  butée avant ramène à son bord compte borné (le but noté est celui d'après la butée), il n'arrête plus rien à tort ;
  et l'arrêt net (STY-03) est relancé à chaque tour tant qu'il n'a pas pris (une pause en cours le retarde), porte
  rouverte ou non : sinon le planificateur restait bloqué. La tête suit le chemin prévu à quelques millimètres près
  (lissage de l'input shaper) : la marge se mesure (ci-dessous) ;
- **A7 (relecture du 13/12) : la zone avant porte seule la sûreté du tracé porte fermée.** Elle vient du fichier 3D
  (62 mm devant la buse, plus gros stylo et vis) ; l'utilisateur a mesuré « 5 à 10 cm ». En attendant sa mesure,
  `zone_avant_porte` = **138 mm** depuis T187e (120 avant ; butée et zone en Y natif 119 sur la CORE One), le sens sûr.
  **Cette valeur sera recalculée quand l'utilisateur aura mesuré Y_c.** **Comment la mesurer** :
  hors impression, le plus gros stylo prévu monté et sa vis serrée, **porte ouverte** (la butée avant ne vaut que porte
  fermée) ; écran « Déplacer » : X au milieu, Z assez haut pour ne rien toucher, puis Y vers l'avant (Y qui baisse) par
  pas de 1 mm ; à chaque pas, fermer doucement la porte à la main, sans forcer, puis la rouvrir (porte fermée, rien ne
  bouge : la butée ne borne que les mouvements suivants). Au premier Y où la porte ne se ferme plus (la vis touche la
  vitre), noter le Y affiché, Y_c. `zone_avant_porte` = Y_c − Y_MIN_POS + 20 mm de marge (lissage de l'input shaper,
  jeu de la porte) + v_max × (30 ms + un tour de boucle) + recul de l'arrêt net (T187e, relecture C1 : la course d'un
  mouvement déjà parti vers la zone avant son arrêt net, sans freinage), soit Y_c + 39 + 18 sur la CORE One (Y_MIN_POS
  = −19 ; 18 mm : l'estimation haute de cette course à 350 mm/s, la vitesse maximale du tracé). Exemple : Y_c = 62
  donne 119 mm. Une pièce plus courte devant ne change que cette constante ;
- **T187 (15/12) : tracé plus rapide, porte et file du planificateur (vérifié dans le code, rien de changé).** La
  décision ne dépend que des positions (`decider_porte` : la tête, la file, le mouvement en cours de découpe) : la vitesse
  ne la change pas. La butée avant est posée dès la première lecture « fermée » ; elle ne borne que les mouvements
  suivants, qui attendent la porte. La vitesse change la course faite avant l'arrêt net d'un mouvement déjà parti vers la
  zone : la fermeture doit être stable 30 ms (`porte_stable_ms`), relue à chaque tour de `cycle()` ; 4,5 mm à 150 mm/s,
  10,5 mm à 350 mm/s, plus un tour de boucle (au moins 1 ms : `idle()` finit par `delay(1)`) et le recul de l'arrêt net,
  sans freinage : 18 mm au plus à 350 mm/s (relecture C1, calculé). Ce n'était pas dans les 20 mm d'A7 (lissage, jeu de
  la porte) : T187e ajoute ces 18 mm à la zone (138 mm). Second cas, que la zone ne couvre pas : la
  tête déjà dans la zone (porte ouverte) qui va vers l'avant quand la porte se ferme ; elle s'arrête net aussi, mais un
  contact est sûr à moins de ≈ 6 mm de la vitre à 150 mm/s, ≈ 15 mm à 350 : les motifs rapides de PrintForge restent loin
  de l'avant (feuille y ≥ 85 mm en cotes nominales, buse en Y natif 31,9 + y). La position est de toute façon perdue à
  l'arrêt net (STY-03). La file tient au plus 31 blocs de 5 mm (segments du nivellement), environ
  155 mm de chemin : 0,44 s de mouvement à 350 mm/s (1 s à 150) ; c'est aussi le temps que met « Rouvrez la porte » à
  finir la file. Pleine, elle permet 394 mm/s en ligne droite à 500 mm/s² (√(2 a L), le minimum de PrintForge) : elle ne
  bride pas 350 mm/s. Un trait plus court que v²/a n'atteint pas v (82 mm pour 350 mm/s à 1500 mm/s²). `SLOWDOWN` est
  coupé : le temps minimal d'un segment (20 ms) ne ralentit pas les blocs de 5 mm (14 ms à 350 mm/s) ;
- réglage mémorisé « Porte-stylo monté » (`OD3D Porte Stylo`), mis à Oui au premier travail au stylo, demandé à la fin
  (« Le porte-stylo reste-t-il monté ? ») ; « Non » et « Je l'ai retiré » le remettent à Non, la vis avec. Stylo monté,
  toute impression normale est refusée avant toute chauffe (STY-13, puis E12). Porte-stylo et vis montés, porte fermée
  (T179) : une origine hors d'un G-code d'impression est refusée (« Vis du stylo montée : ouvrez la porte, ou retirez la
  vis. »), et la butée logicielle avant est relevée à `zone_avant_porte` (138 mm) de l'avant de la course pour tout
  mouvement d'axes connus, parcages de Prusa compris ;
- **impression 3D avec le porte-stylo monté, sans stylo** (T175, B1, T179) : permise si « Impressions 3D avec le
  porte-stylo » est à Oui (Réglages › Impression, Oui au départ) ; à Non, refusée (STY-10 : « Porte-stylo monté :
  impression refusée. »). Vis encore montée : R-b (seconde relecture), la question est posée au départ, avant toute
  chauffe : `on_print_start` injecte `M2020 S4`, que la file d'injection sert avant toute commande en file (mesure du PA,
  M109 du MMU) et toute ligne du fichier : « Retirez la vis du stylo. Elle toucherait la vitre. » avec « C'est fait » ;
  10 min au plus (R2), puis l'impression s'arrête et « Vis du stylo pas retirée : impression arrêtée. ». Repli, si
  l'injection n'a pas pu se faire : la question vient au début de `G28_no_parser`, après la chauffe du G-code de départ,
  et dit « Buse chaude. ».
  Vis retirée : **aucune règle de porte**, ni zone avant, ni attente de la porte à l'origine, ni pause porte fermée
  (T179 : la pause porte fermée de T175 et la reprise « Porte ouverte. Reprendre ? » de B2 sont retirées pour la 3D). Stylo
  monté : toujours refusée (STY-13, puis E12) ;
- l'arrêt d'urgence de porte de Prusa, s'il est activé, bloquerait tout mouvement porte ouverte : le fichier stylo est
  alors refusé (« Arrêt d'urgence de porte actif… »).

**Le poids du stylo.** Calage par le capteur choisi : à l'échange, bague vide et tête immobile, une référence de la
cellule (0,5 s, moyenne et bruit) ; « Stylo en place », 1 s pour que tout se pose, nouvelle mesure. Écart au-dessus de
4 fois le bruit, et de 3 g au moins : « Stylo détecté : N g », **montré seulement** (STY-01, 11/12) : un écart de
quelques grammes vient aussi de la dérive de la cellule pendant que la buse refroidit, il ne prouve pas que la cellule
sent la pointe. Calcul pur et testé : `stylo_math::detecter`.

**Le poids du porte-stylo et les calibrations (19/12).** Il change la fréquence de la tête, donc l'input shaper. Chaque
montage a ses valeurs (`pen_holder_math_od3d.hpp`) : le porte-stylo monté ou retiré, celles de l'autre montage reviennent ;
jamais calibré avec ce montage, les valeurs restent et la case Input shaper repasse « à faire ». L'imprimante le sait par le
mode stylo, ou par Réglages › Impression › « Porte-stylo monté » : la cellule dérive trop pour le peser toute seule.

**Le test du doigt (STY-01, C1).** Stylo monté, avant la première descente par le capteur ; mémorisé (`OD3D Stylo Doigt`),
mais refait avant chaque premier calage (aucun dépassement connu : la course n'a que la cellule et Z 7 pour bornes) et
oublié quand le porte-stylo est déclaré retiré (une autre pièce peut revenir). **T181** (bêta .51 : « ça ne marche pas
en touchant la pointe du stylo, il faut toucher la buse ») : l'étape s'affiche d'abord, « Test du capteur. Ne touchez pas
le stylo. » pendant 1 s puis pendant le zéro (avant : zéro pris pendant que l'écran montrait encore « Serrez la vis » ou
« Stylo détecté », main peut-être sur le stylo) ; puis « Poussez la pointe du stylo vers le haut (pas la buse) : 40 g.
Puis lâchez. » (la poussée demandée), force en direct ; dès la poussée vue, « Lâchez la pointe. ». La poussée demandée ne
change pas : au moins max(2 × seuil, pression visée / 2), dans un sens ou dans l'autre ; **C2 (relecture du lot 52)** :
tenue au moins 100 ms (`doigt_tenue_ms`), toutes les lectures au-delà, du même côté (avant, une seule lecture suffisait :
une porte claquée, une table heurtée ou un doigt qui frôle la buse faisaient réussir le test). Poussée et relâchement se
comptent depuis le **repos**, la force pointe libre donnée par une première fenêtre calme puis suivie tant que rien ne
pousse (dérive, zéro faussé : aucune poussée comptée avant cette fenêtre). **C1 (relecture du lot 52)** : après la première
fenêtre, le repos ne suit plus que de 2 g/s au plus (`doigt_repos_gps` ; avant, chaque palier calme de 0,3 s le déplaçait :
une poussée montée lentement en regardant le chiffre n'était jamais comptée, le lâcher l'était, « Lâchez » restait sans
fin, et une nouvelle poussée tenue faisait réussir doigt posé) ; la force montrée part du repos ; une poussée vue sans
relâchement pendant 3 s (`doigt_lacher_ms`) fait reprendre le test depuis « Ne touchez pas le stylo », zéro neuf ; le
**relâchement** est la force revenue à
moins de la moitié de la poussée du repos et **calme** : dans une bande de 2 × seuil pendant 0,3 s. Avant (C1), un seul
échantillon sous le seuil (5 g au moins) depuis le zéro : une pointe tenue par une bague imprimée qui garde quelques
grammes après la poussée, ou une cellule qui dérive, ne finissait jamais le test ; une poussée forte sur la buse faisait
traverser zéro à la force et passait. Un doigt qui tremble sur une pointe tenue par une pièce raide (2000 g/mm) ne garde
pas sa force dans la bande de 2 × seuil pendant 0,3 s : rien ne part tant qu'il appuie. **Limite (R1, relecture du lot
52)** : un doigt resté posé qui appuie moins que la moitié de la poussée (20 g pour 80 g visés) sans trembler passe (banc :
15 g, 1 g de tremblement) ; un relâchement sous max(seuil, un quart de la poussée) l'arrêterait, mais bloquerait aussi le
test avec un reste de force de 12 g dans la bague (scénario des tests) : pas pris. La cellule ne distingue pas une poussée sur la buse
d'une poussée sur la pointe (une seule force, même sens) : le texte le dit. `stylo_math::TestDoigt`, testé ; avant C1,
2 × seuil suffisait (10 g possibles) et la tête partait pendant que le doigt appuyait encore. « À la main » à tout moment. Sans test réussi, jamais de calage par le capteur. Pendant les palpages, un contact compte dans les deux sens (`|force| ≥ seuil`,
`stylo_math::contact`).

## 5. Calage par gravité (A1, au choix)

Le moteur ne descend jamais un stylo vers la tôle : c'est le stylo qui descend. Par défaut du 11/12 au premier essai,
puis un choix parmi trois (le capteur redevient le défaut, §4 du plan du 11/12 ; depuis T170, choisi pour le travail
en cours seulement). Par gravité :
1. « Stylo i sur n » : « Gardez-le en main : la tête va au-dessus de la poche. » (un stylo resté dans la bague : « Retirez
   le stylo de la bague. » d'abord) ;
2. bague vide, la buse va au-dessus de la poche (calage X/Y mémorisé ou nominal), à Z 20 (`z_gravite`) ;
3. « Desserrez la vis. Laissez le stylo toucher le plateau. Resserrez. », avec le schéma : la tête, la bague, la vis, le
   stylo et la flèche vers le bas, la tôle, « 20 mm » ; « Stylo en place » ;
4. dépassement = 20 mm (R7 et R9 ne peuvent pas refuser), la tête remonte hors de la poche (Z 45) ; puis le X/Y comme à la
   main (« Garder » ou la croix), et R8 avec le décalage lu au calage.
Le stylo glisse librement : il appuie de son seul poids, puis la vis le fige. Le tracé appuie de 0,6 mm au plus
(`z_fichier_min`), comme les autres calages.

## 6. Calage à la main (STY-02)

Le dépassement d'abord (pointe au-dessus de la poche, buse à Z 91), puis le X/Y, comme les deux autres modes. Essai
du 11/12 (« le plateau redescend trop ») : avec un dépassement connu (le dernier calage réussi, gardé d'un allumage à
l'autre, `OD3D Stylo Depasse`), l'étape part 5 mm au-dessus du contact attendu : vite jusqu'à `z_libre`, zéro en l'air,
puis par pas de 0,1 mm force surveillée (un stylo plus long que la mémoire s'arrête au contact) ; sans mémoire, de
Z 91 comme avant. Pas de question « Même stylo ? » : le stylo est remonté à chaque dessin, la mémoire ne donne qu'un
point de départ, un stylo plus long s'arrête au contact pendant l'approche, un plus court se descend au bouton (à la
main) ou s'arrête 3 mm sous l'attendu (capteur), et cette mémoire s'oublie alors.

**Un appui = le pas choisi, en un seul mouvement** (bêta .49 : « la montée est saccadée », « quand c'est moi qui
choisis le calibre, il faut faire confiance à l'utilisateur »). 5 mm veut dire 5 mm, partout ; seules restent les bornes
de la machine (Z minimal, R7) et l'arrêt sur la force pendant le mouvement : la cellule en haute précision est lue à
chaque échantillon (320/s) et le mouvement s'arrête net (`planner.quick_stop_and_resume()`, puis la position relue des
moteurs, l'origine gardée) au premier contact (le seuil, depuis la tare prise au début de l'appui) ; après lui, la
limite seule arrête (depuis le zéro en l'air), et l'utilisateur va chercher sa pression. **T184** (bêta .51 : « au bout
d'un moment la vitesse diminue ; je veux qu'elle soit constante ») : la même vitesse (`vitesse_sure`) du début à la fin
du geste (avant : 1 mm/s après le contact). Le prix : l'arrêt partant de la limite et non plus du seuil, la force la
dépasse de ce que la vitesse laisse passer pendant le retard de l'arrêt. **R3 (relecture du lot 52)** : à `vitesse_sure`,
475 g pour 80 g visés sur 2000 g/mm et 15 ms de retard, 710 g sur 4000 g/mm (la nouvelle pièce est sans doute plus
raide) ; une seule vitesse pour tout le geste, la moitié (`vitesse_main`, 1 mm/s au moins) : pic après le contact
limite + (limite − seuil) / 2, soit 358 g pour 80 g visés (475 g sur 4000 g/mm), 373 g pour 200 g, 90 g pour 10 à 20 g
(1 mm/s) ; avant le contact, l'arrêt au seuil : 123 g pour 80 g visés (avant T184 : 270 g après le contact, à 1 mm/s).
Testé. Le mouvement est un seul
bloc du planificateur (sans les segments de 0,05 mm de l'arrêt d'urgence, qui remplissaient la file et faisaient
attendre la boucle de lecture jusqu'aux derniers 1,55 mm : relecture de stylo-main), lancé tout de suite ; la cellule
est lue dès le départ, chaque échantillon une fois d'après son horodatage ; 20 ms sans échantillon, ou la sûreté de la
cellule de Prusa déclenchée (armée pendant le mouvement), et c'est l'arrêt net puis la fin du tracé. Entre le seuil
franchi et l'arrêt : environ 10 ms (un échantillon, son horodatage, un tour d'idle(), l'arrêt), 15 ms comptés
(`arret_latence_s`) ; `vitesse_sure` garde le dépassement sous la limite sur un ressort de 2000 g/mm (7,8 mm/s pour 80 g
visés, 1,8 mm/s pour 20 g) ; à la main, la moitié depuis R3 (3,9 mm/s pour 80 g visés, 1 mm/s au moins). Un appui de
5 mm dure environ 1,4 s (80 g) ou 5 s (20 g), 30 ms de pose de la voie et la tare comprises. Le port série donne, à chaque mouvement, la distance parcourue à la première
lecture et le plus grand écart entre deux lectures (`pen move: …`). Pendant
un appui, les touches sont grisées : un appui de plus ne s'empile pas. Les pas X/Y au rond (10 mm/s) sont surveillés de
même (la limite seule), et refusés au-dessus d'elle. Au rond, la pointe ne descend jamais sous le plus haut dessus
possible du rond (D-F). La force montrée et la limite partent du zéro pris pointe en l'air au début du calage, jamais
de la tare d'un appui ; au-dessus de la limite, le bouton qui monte le plateau ne fait plus rien ; atteinte pendant un
appui : arrêt, remontée de 1 mm, « Trop de pression ». Le palpage automatique approche aussi en un mouvement
surveillé jusqu'à 2 mm au-dessus du contact attendu, et chaque toucher du rond est un mouvement ; seule la passe fine
(0,01 mm, §5 bis) reste par pas.

**Audit du 22/12.** Entre deux étapes, l'écran dit « La tête se déplace. Gardez les mains à distance. » (`Etape::trajet`) au
lieu de garder l'étape finie et ses boutons ; le calage automatique s'affiche avant son trajet, et une demande faite pendant
lui compte. Cellule qui se tait pendant un mouvement surveillé, ou morte quand on demande un pas : arrêt comme avant, mais
dit (« Capteur de force muet : tracé arrêté. », `Etape::arret_capteur`). « Trop de pression » dit quand la suite est à la main ;
trois contacts impossibles de suite sur le rond aussi (« Rond introuvable. Calage à la main. »). « Elle touche » et
« Confirmer » attendent la fin d'un pas ; une touche au bout de sa course est grisée. La force s'affiche sans signe. La vitesse
choisie à l'écran tient jusqu'à la fin du dessin (elle revenait à 100 % à chaque stylo).

**Essai à blanc (STY-04).** « Essai sans stylo » demande d'abord « Essai sans stylo. La bague doit être vide : la buse
passe à 65 mm de la feuille. » (« La bague est vide » ou « Retour »). L'essai se joue comme un stylo qui dépasse de
65 mm (`depassement_essai` = dépassement maximal + 5) : un stylo oublié dans la bague ne touche ni la feuille ni le rond.

**Boutons du plateau (essai du 11/12).** Sur la CORE One, c'est le plateau qui bouge en Z : le bouton du haut (flèche
vers le haut au-dessus d'un trait, le plateau) fait **monter le plateau** vers la pointe (Z machine −), celui du bas le
fait descendre ; plus de « Z+ / Z− ». E8 dit « Montez le plateau jusqu'à la pointe. », la flèche du schéma monte avec la
plaque. Les gardes de STY-02 suivent : elles portent sur le Z machine qui baisse, c'est-à-dire le plateau qui monte. La
croix X/Y est juste vue de devant : X+ à droite, Y+ vers le haut de l'écran = vers le fond (la tête va au fond), comme le
schéma vu de dessus (l'avant en bas).

**Avant de tracer, les contrôles de Prusa (essai du 11/12 : « il dit qu'il n'y a pas d'input shaper, un clic en plus »).**
Pour un fichier stylo sur la CORE One, le chemin est « Tracer », puis le guide. Ce que fait chaque contrôle :

| Contrôle de Prusa | Fichier stylo, avant | Après |
|---|---|---|
| Modèle (`M862.3 P "COREONE"`) | passe | passe (gardé) |
| Niveau du G-code, version minimale du firmware (`M862.5`, `M862.4`) | non écrits : passent | gardés |
| Input shaper (`M862.6 P"Input shaper"` absent) | **avertissement, un clic** | sauté pour un fichier stylo (`gcode_compatibility.cpp`, une ligne) |
| Fonctions requises (`M862.6 P"OD3D Stylo"`) | passe sur la CORE One ; « non prises en charge » ailleurs | gardé |
| MMU requis, outils en nombre | passent (un seul outil, pas de `M862.6 P"MMU"`) | gardés |
| Buse, filament chargé, type de filament, assez de filament (par outil) | avertissement possible (buse ou filament déclarés, filament absent sans MMU) | sautés pour un fichier stylo (`generate_toolmapping_only_noclear`, une ligne) |
| Présence du filament, déchargement du MMU, association des bobines | sautés depuis F1 (`stateFromFilamentPresence`) | sautés |
| Auto-test pas fini, nouveau firmware annoncé par le fichier | état de la machine : gardés | gardés |
| Fichier pas fini d'envoyer, fichier abîmé, identité non vérifiée | gardés | gardés |

Nos refus (R1 à R11) ne changent pas, ni rien pour un fichier d'impression normal. PrintForge n'a rien à ajouter.

**Trait parasite du premier essai (11/12).** Un point sous le dessin, à gauche, puis un trait en L jusqu'au bas d'un
passage de roue. Le code du guide ne fait aucun X/Y pointe basse : chaque trajet monte d'abord (`plan_park_move_to`),
`M2021` laisse la pointe à 14 mm au-dessus du coin (xmin ; ymin) avant de poser les décalages, `M2022`, la pause et
l'arrêt lèvent avant tout X/Y. Le point est bien à l'endroit où `M2021` laisse la pointe : PrintForge calcule la boîte
(`boite_mm`, donc ce coin) avec tous les traits, y compris ceux qu'il retire ensuite parce qu'ils sont plus courts que
la largeur du trait : le coin peut être hors du dessin. Garde ajoutée : si le trajet vers ce coin ne s'est pas fait
(pointe à moins de 14 mm), le tracé s'arrête au lieu de poser les décalages ; test : la pointe est à 14 mm au-dessus de
la feuille à la fin de `M2021` pour tout dépassement et tout calage, plus haut que toute levée permise (10 mm), donc le
premier `G0` du fichier (sans Z) se fait pointe levée.

## 7. L'origine avec le porte-stylo monté (analyse du 11/12, rien de changé)

**Comment Prusa fait l'origine X/Y de la CORE One.** `G28` lève Z de 4 mm, fait Y d'abord (vers l'avant), va à Y 15,
puis X (vers la droite). Pour chaque axe (`homeaxis`, `motion.cpp`) : recul, course au capteur de calage des moteurs
(stallguard, 70 mm/s), recul de 10 mm, second contact ; les deux contacts doivent tomber à ± 1 mm, sinon jusqu'à
10 essais puis écran rouge « HOMING ERROR » (en impression : la reprise après choc et son dialogue). Puis l'affinage
CoreXY (`homing_corexy.cpp`) : la tête à 5 mm des deux butées, un seul moteur, deux contacts par sens à ½ cycle de
phase près (0,16 mm), arrondi au cycle (0,32 mm) avec la phase gardée en calibration, un point de validation ; échec :
6 essais puis le dialogue « affinage de l'origine raté » (Calibrer, Réessayer, Arrêter, Ignorer). Aucune mesure de la
longueur de l'axe sur la CORE One. Donc un obstacle rigide qui arrête la tête avant la vraie butée donne une **origine
fausse sans message** (l'affinage mesure jusqu'au même obstacle) ; seul un contact mou ou irrégulier fait échouer.

**Ce que dépasse la pièce** (`plaque coté E1.stl` du 11/12 au soir, recalée sur `tête.step` par ses deux trous M3) : à
droite, rien (37,4 mm de la buse pour 41,3 à la tête) : l'origine X n'est pas gênée. Devant, la plaque va à 58,3 mm devant
la buse pour 19,2 à la tête : **39,1 mm de plus** (la tête de vis : 50 mm de plus avec un stylo de Ø 8, 62 avec un Ø 20),
entre 45 et 100 mm au-dessus de la pointe de la buse.
C'est l'origine Y, devant, qui est en jeu : porte ouverte la pièce passe dans l'ouverture (l'origine marche, essai du
11/12) ; porte fermée elle taperait la porte et l'origine serait fausse.

**Pièce modifiée (13/12, T179).** D'après l'utilisateur, sa nouvelle pièce ne touche ni à droite pendant l'origine, ni la
porte ; seule la vis du stylo (tête Ø 19, 32 mm de long) touche la vitre quand la tête est devant. La règle devient : vis
montée (mode stylo, ou vis pas encore retirée), pas d'origine porte fermée (celle du travail au stylo attend la porte,
T171 ; hors d'une impression, refusée ; une impression 3D fait d'abord retirer la vis) ; vis retirée, l'origine se fait
porte fermée ; stylo monté, toujours refusée. Les cotes ci-dessus sont celles de la pièce du 11/12. La nouvelle (« version
réduite bêta ») a été remesurée le 13/12 au soir (T182a) : la bague et la vis ont reculé de 7 mm vers la tête (1,65 mm à
gauche) ; ce qui en dépend a suivi : le décalage du stylo (§1.7) et « buse jamais sous Y », de 35 à 28 (C3) ;
`zone_avant_porte` reste à mesurer sur la machine (A7). À vérifier sur la machine : une
impression 3D, vis retirée, porte fermée, rien ne touche (origine X à droite, origine Y devant).

**Options pour une origine porte fermée** : (a) origine faite avant de monter la pièce, puis plus d'origine : marche,
mais moteurs coupés = pièce à démonter ; (b) origine Y vers le fond en mode « porte-stylo monté » : le sens est fixé à
la compilation (`Y_HOME_DIR`, +1 seulement sur l'INDX, qui a sa butée du fond), il faudrait toucher `G28.cpp`,
`motion.cpp` (position d'origine), l'affinage CoreXY (phase calibrée pour l'avant : origine imprécise ou nouvelle
calibration), et la butée du fond d'une CORE One sans INDX n'est pas connue : pas sans essai sur la machine ; (c) origine
acceptée au contact de la pièce sur la porte avec un décalage connu : refusée (verre, jeu de la porte, contact mou) ;
(d) pas d'origine X/Y, repère par le rond : refusée (Z se fait à X/Y connus, des moteurs coupés perdent tout) ;
(e) déplacer la bague sur le côté gauche de la tête (−X, ce n'est pas un sens d'origine) : plus rien devant le gabarit
de la tête (il faut reculer l'avant de la pièce de 39 mm, 62 avec la vis) ; la course à gauche perd environ 30 à 45 mm,
la feuille reste atteignable. Recommandé : garder la règle actuelle (porte ouverte pour l'origine), et (e) si la porte
doit rester fermée. (b) ne s'écrit pas sans essai sur la machine, le doigt sur l'interrupteur.

**Où la pointe peut encore appuyer (relu le 11/12 au soir, §5).** Touchers du rond : palpage pas à pas, arrêt au contact
(30 g), limite de 250 g depuis le zéro en l'air, jamais sous « dessus − 1,5 mm ». Calage par gravité : le poids du stylo
seul, aucun moteur. Pas à la main : 250 g depuis le zéro en l'air, pas bornés (STY-02). Reprise après une pause : la
pointe revient à 14 mm au-dessus du point, puis au Z du fichier ; la force n'y est pas lue, elle vaut celle du calage
plus l'appui du fichier. « Appui » pendant le tracé : ± 0,2 mm en babysteps (relecture du 11/12), force non lue (pas de zéro récent) ; les
babysteps passent sous la butée du dessin (Z 99,4) : la pointe peut aller jusqu'à 0,6 + 0,2 = 0,8 mm sous la hauteur du
calage (la raideur réelle, seule la machine la dira). Essai sans stylo : buse à 65 mm, rien ne peut toucher. Ce qui ne dépend que de la cellule : la pression
elle-même ; ce qui n'en dépend pas : les 3 mm sous le contact attendu, Z 7, la butée du dessin.

**Relecture indépendante du 11/12 au soir (integ-71), corrigée dans integ-72.** R1 : une demande de l'écran porte
l'étape qu'il montrait ; une tape faite pour une autre étape est ignorée ; `M2020` et `M2021` qui finissent sans avoir
fait leur travail (mesure en file, `poser_dessin()` réussi) arrêtent l'impression. R2 : la descente rapide vers la
poche s'arrête à `z_libre` = le plus haut de « attendu + 20 » et 62 mm (le plus long stylo admis + 2), le reste par pas
surveillés. R3 : le test du doigt prend le zéro et le bruit avant son seuil ; le drapeau mémorisé est oublié une fois
(`OD3D Stylo Doigt 2`). R4 : moins de 100 échantillons en 0,5 s ou un écart-type nul : capteur muet, calage à la main.
R5 : par gravité, le stylo est déclaré monté avant « Stylo en place ». R6 : un appui pressé pendant un pas ne se fait pas
après lui. R7 : « Arrêter » pendant un calage automatique arrête d'abord la descente. D-A : pas loin du contact =
limite / 2000, entre 0,02 et 0,1 mm. D-B : `G29` et `G30` refusés stylo monté (notre mesure se fait bague vide),
`M290` refusé en mode stylo. D-C : la cellule en haute précision pendant le zéro et les palpages, comme les palpages de
Prusa (pas d'échantillon pris par le capteur de filament ; la détection de contact de Prusa reste éteinte hors de ses
palpages). D-E : la poche du calage Z est dans la zone mesurée du plateau. D-F : au calage X/Y à la main, la pointe ne
descend jamais sous le plus haut dessus possible du rond, et un pas X/Y est refusé (pointe relevée) au-delà de la
limite.

**Relecture indépendante du 13/12 (stylo-porte et ui-toucher), corrigée dans od3d/lot-51.** B1 : réglage « Impressions 3D
avec le porte-stylo » (Oui au départ, la pièce de l'utilisateur ne touche plus à droite ; Non : STY-10). B2 : la
reprise automatique d'une impression 3D après une pause de porte est retirée ; depuis T179 il n'y a plus du tout de
pause de porte en 3D. A1 à A7, R4, R5, R7, R8 : ci-dessus (§3, §4). A4 : au départ d'une impression, les refus de la
précédente (porte, STY-10, vis) et leur message hors impression sont oubliés (ils restaient par-dessus l'écran
d'impression, sans « Arrêter »). A5 (capteur de porte débranché, impression 3D sans garde) et R1 (pause de porte en fin
de fichier, chauffes laissées) : sans objet depuis T179 (plus de règle de porte en 3D, vis retirée). R2 : l'attente de
la vis avant une impression 3D dure 10 min au plus, puis arrêt. R3 : l'utilisateur n'utilise pas l'arrêt d'urgence de
porte de Prusa ; M2020 le refuse s'il est allumé, comme avant ; sans règle de porte en 3D, plus de conflit. Tactile :
un toucher posé pendant le dessin d'un nouvel écran ou d'un dialogue (la question « Êtes-vous sûr ? » d'« Arrêter »)
n'y est plus remis (`od3d::gesture::ScreenEpoch`) : un double appui à l'aveugle ne la valide plus. T177 : Prusa Connect
prévenu pendant nos attentes (§2). T178 : premier calage par le capteur (§3). T179 : la règle de la porte suit la vis
du stylo (§4, §7).

**Seconde relecture indépendante du 13/12 (od3d/lot-51), corrigée dans la même branche.** C1 : premier calage, test du
doigt refait et plus exigeant, approche à 3 mm/s (§3, §4). C2 : porte refermée pendant la repose de la pointe, l'attente
recommence (§4). C3 : bouton de fin « Stylo et vis retirés » (§4). C4 : écran éteint par la veille, un toucher n'est plus
jeté par l'époque d'écran, il réveille. C5 : dans le guide, les boutons du pied attendent 400 ms après une nouvelle étape
(toucher et molette) et l'époque d'écran change avec l'étape : un double appui ne passe plus de E1 à E3 ni de E5 à E6.
C6 : lecture asymétrique du capteur de porte (§4). R-a : départ sur une confirmation de moins de 150 ms (§4). R-b : la
vis demandée au départ d'une impression 3D, avant la chauffe (§4).

**Retours sur la bêta .51 (13/12 au soir), od3d/lot-52.** T180 : ventilateur du heatbreak éteint pendant la mesure du
plateau en mode stylo (§2). T181 : test du doigt depuis le repos, relâchement calme, force à atteindre à l'écran (§4).
T182 : nouveau décalage du stylo, mesuré sur la nouvelle pièce (§1.7) ; une tare par toucher du rond (§3) ; rond
introuvable, l'utilisateur montre le rond et la recherche repart (§3). T183 : le point de la poche change à chaque calage
(§3). T184 : calage à la main à vitesse constante (§6). T185 : chaque montée arrêtée dit sa borne ; stylo remonté dans la
bague, recherche complète du premier calage (§3). T186 : nivellement du tracé vérifié, rien de changé (§2).

**Relecture indépendante du lot 52 (13/12 au soir), corrigée dans la même branche.** C1 : le repos du test du doigt ne
suit que de 2 g/s, la force montrée part de lui, une poussée jamais relâchée fait reprendre le test après 3 s (§4). C2 : la
poussée tenue 100 ms (§4). C3 : « buse jamais sous Y » à 28 au lieu de 35 (§1.7, §7). R1 : la limite du doigt resté posé,
dite (§4 ; pas de changement de code). R2 : la cellule en haute précision pendant le test du doigt. R3 : calage à la main à
la moitié de `vitesse_sure` (§6). R4 : 200 ms avant la tare de chaque toucher du rond, contact impossible refait (§3). R5 :
centre confirmé par l'utilisateur admis à 25 mm, « Rond trouvé loin de sa place prévue » (§3). R6 : « moins d'1 mm » (§3).

**T187 (15/12, od3d/lot-53) : plus de plafond de vitesse du tracé.** Demande : « En terme de vitesse de traçage enlève
les limites et fait un test pour connaître les limites en terme d'accélération et de vitesse max. » Le tracé va jusqu'aux
valeurs d'office de Prusa, `M203 X Y` 350 mm/s et `M201 X Y` 10 000 mm/s², remises par `M2020` (T187d), bornées par Prusa
(160 mm/s et 2 500 mm/s² en mode silencieux) ; Z reste à 20 mm/s ;
`M204 P T` jusqu'à 10 000 mm/s² par axe (2 500 en mode silencieux ; jusqu'à √2 fois plus sur une diagonale) ; sans lui,
1500 comme avant (§1.4, §1.5).
Les trajets et calages gardent leur vitesse (`vitesse_xy` 150, `vitesse_z` 20, mouvements surveillés à 10 mm/s au plus)
et, depuis T187, leur accélération de 1500 mm/s² à chaque `M2021`. Le test des limites est tracé par PrintForge.
Détection de choc (STY-06) : les seuils de Prusa ne changent pas (`CRASH_STALL_GUARD` {2, 2} et `CRASH_MAX_PERIOD`
{210, 210}, `Configuration_COREONE_adv.h` ; sous une vitesse minimale par moteur, rien n'est détecté). Plus de vitesse et
d'accélération chargent davantage les moteurs : un faux choc devient plus probable ; il arrête le tracé (le sens sûr),
jamais de nouvelle origine. Porte et file du planificateur : §4. **À vérifier sur la machine** : pas de faux choc à
350 mm/s et 10 000 mm/s², pas de pas perdus (une feuille tracée deux fois doit se superposer).

**À surveiller (seconde relecture, rien de changé).** R-d : au premier calage, le seuil de 3 σ est testé pendant 84 mm ;
au-dessus de σ ≈ 1,7 g, un faux contact au début est presque sûr, puis la passe fine dure 30 à 90 s (pas dangereux).
R-e : un toucher posé pendant le premier dessin d'un nouvel écran est jeté : à mesurer avec perf_od3d. R-f : sur un
support très mou, « La pointe n'a pas senti la feuille » peut venir à tort (sans danger : retour à « Stylo i sur n »).
R-g : capteur de porte débranché = porte ouverte : hors du mode stylo, vis montée, une origine peut se faire porte fermée.

**Capteur écarté à tort (bêta .49, deuxième dessin : « Stylo détecté : 87 g », puis « Le capteur ne sent pas le
stylo »).** Le zéro en l'air lisait la cellule par `WaitBarrier()`, qui attend un échantillon pris après l'appel : un
échantillon toutes les 1,5 période en moyenne, idle() compris, soit environ 100 en 0,5 s au lieu de 160, et la règle de
R4 en exigeait 100 : refus à tort, sur une cellule vivante. Désormais : 30 ms pour que la voie se pose après le passage
en haute précision, puis chaque échantillon frais lu une fois d'après son horodatage (sans attente bloquante : une
cellule qui ne répond plus ne fige pas le guide) ; vivante si ses échantillons ont continué d'arriver pendant 80 % de
la fenêtre, si on en a lu au moins le quart de 320/s, et s'ils varient (`stylo_math::vie_cellule`, testé). Écartée,
l'écran dit pourquoi, en petit sous le titre (« 12 échantillons en 500 ms. », « Valeur figée. », « Bruit 9 g pour
20 g. »), et la même ligne part sur le port série (`pen sensor refused: …`).

**Feutres à pointe courte et à cône (remarque de l'utilisateur du 11/12).** Beaucoup de feutres ont une pointe libre de
1 à 3 mm puis un cône plus large. Au calage X/Y par le capteur, un toucher qui ne sent rien descend désormais juste sous
le dessus du rond : la compression du seuil d'après la souplesse mesurée au calage Z (course du premier contact à la
pression visée), plus 0,2 mm, entre 0,3 et 1,5 mm (`profondeur_toucher`) ; avant, toujours 1,5 mm, et le cône d'une
pointe libre plus courte touchait le bord : rond vu trop large, « Calage à refaire ». Un rond vu plus large mais
symétrique est accepté jusqu'à 13,5 mm (deux cordes à 1 mm près, `rond_plausible`) ; plus petit que 8,5, plus grand que
13,5 ou ovale : refusé. Un feutre pinceau (très mou) qui n'atteint pas la pression visée 2 mm après le contact : « Pression
pas atteinte 2 mm après le contact. Calage à la main. » (viser une pression plus basse). Pendant le tracé, l'enfoncement
sous le contact vaut la course du calage, plus l'appui du fichier (0,6 mm au plus, butée du dessin), plus « Appui »
(0,2 mm au plus) : un réglage par stylo de la pointe libre, envoyé par PrintForge, permettrait de le borner (à décider).
