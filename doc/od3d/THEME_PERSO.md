# Thèmes personnels : le contrat entre PrintForge et l'imprimante

Ce document suffit pour écrire un éditeur de thèmes (PrintForge) sans lire le firmware. L'imprimante a le dernier mot : elle refuse tout fichier qui ne suit pas ces règles, avec un code d'erreur (§ 5).

- **Outil de référence** : `utils/od3d/theme_perso.py` fabrique un fichier à partir d'un JSON et d'images PNG, et relit un fichier comme l'imprimante (mêmes contrôles, même résumé).
- **Exemples** : `utils/od3d/themes_perso/aube.od3t` (fond, vignette, image de démarrage, sons, LED, catégorie « Paysages ») et `circuit.od3t` (fond seul, sans catégorie). Ils sont relus par le test C++ `tests/unit/feature/od3d/theme_perso_test.cpp`. Leurs images sont dessinées par `dessiner_exemples.py` : ni logo ni image de marque.
- **Côté imprimante** : `src/gui/od3d/theme_perso_od3d.*` (format, contrôles, rangement), `lib/WUI/nhttp/theme_upload.*` (PrusaLink), `src/gui/od3d/screen_themes_od3d.*` (écrans).

## 1. Ce qu'est un thème personnel

| Élément | Obligatoire | Où on le voit |
|---|---|---|
| Nom (31 octets UTF-8 au plus) | oui | tuile du thème, catégorie « … » de l'en-tête |
| Catégorie (23 octets UTF-8 au plus) | non : vide = « Mes thèmes » | tuile de catégorie, créée à la volée |
| 5 couleurs : accent, haut et bas du fond des pages, cartes, barre d'onglets | oui | partout ; le reste de la palette en est dérivé (§ 3.2) |
| Image de fond 480 × 320 | non (sans elle : couleurs unies) | accueil, sous des cartes de verre |
| Vignette 220 × 94 | non (sans elle : les couleurs du thème) | choix du thème |
| Image de démarrage 480 × 320 | non (sans elle : l'image de fond) | écran de démarrage du firmware |
| Sons : une mélodie par moment | non (moment sans mélodie : le son d'origine) | sons de l'interface |
| Couleur des LED | non (sans elle : l'accent) | barre d'état et bandeau sous le plateau, au repos (§ 7) |

Les textes de l'interface restent blancs et gris clair dans tous les thèmes (lisibilité, l'utilisateur est dys) : un thème choisit les fonds et l'accent, et l'imprimante vérifie que les textes restent lisibles dessus (§ 3.3).

## 2. Le fichier `.od3t`

Un seul fichier par thème, **400 Ko au plus** (409 600 octets). Tous les entiers sont **petit-boutistes**. Extension `.od3t`.

### 2.1 En-tête (128 octets)

| Octets | Taille | Champ | Valeur |
|---|---|---|---|
| 0 | 4 | magie | `"OD3T"` (4F 44 33 54) |
| 4 | 1 | version | `1` |
| 5 | 1 | réservé | `0` |
| 6 | 2 | taille de l'en-tête | `128` |
| 8 | 4 | taille du fichier | exactement la taille du fichier, en-tête compris |
| 12 | 4 | somme | CRC-32 de zlib (IEEE 802.3, réfléchi, `zlib.crc32`) des octets **16 à la fin** |
| 16 | 32 | nom | UTF-8, terminé par 0, puis des 0 jusqu'au bout du champ ; au moins 1 caractère |
| 48 | 24 | catégorie | UTF-8, terminé par 0, puis des 0 ; vide permis |
| 72 | 3 | accent | R, G, B |
| 75 | 3 | fond, haut | R, G, B (`page_top`) |
| 78 | 3 | fond, bas | R, G, B (`page_bottom`) |
| 81 | 3 | cartes | R, G, B (`surface`) |
| 84 | 3 | barre d'onglets | R, G, B (`tab_bar`) |
| 87 | 1 | options | bit 0 : couleur des LED présente ; autres bits à 0 |
| 88 | 3 | LED | R, G, B ; `0 0 0` si le bit 0 est à 0 |
| 91 | 5 | réservé | `0` |
| 96 | 8 | section fond | position u32, taille u32 |
| 104 | 8 | section vignette | position u32, taille u32 |
| 112 | 8 | section démarrage | position u32, taille u32 |
| 120 | 8 | section sons | position u32, taille u32 |

Textes : UTF-8 valide (pas de séquence trop longue), sans caractère de contrôle (< 0x20, 0x7F). La police de l'imprimante dessine le latin et ses accents (U+0020 à U+024F) ; un autre caractère s'affiche en « ? ».

Sections : une section absente a **position 0 et taille 0**. Une section présente commence après l'en-tête (position ≥ 128), finit dans le fichier, et ne chevauche aucune autre. L'outil de référence les met dans l'ordre fond, vignette, démarrage, sons, collées.

**Identifiant** d'un thème (pour PrusaLink) : CRC-32 de zlib de `nom + octet 0 + catégorie` (sans les 0 de remplissage), en 8 chiffres hexadécimaux minuscules. Même nom et même catégorie = même thème : un nouvel envoi **remplace** l'ancien.

### 2.2 Images `.art` (fond, vignette, démarrage)

Le format des illustrations de nos thèmes (`doc/od3d/DESIGN.md` § 5.4), version 2 :

| Octets | Taille | Champ |
|---|---|---|
| 0 | 4 | `"OD3A"` |
| 4 | 1 | version `2` |
| 5 | 1 | bits par pixel `8` |
| 6 | 2 | largeur (480 pour le fond et le démarrage, 220 pour la vignette) |
| 8 | 2 | hauteur (320, ou 94 pour la vignette) |
| 10 | 2 | nombre de couleurs n, 1 à 256 |
| 12 | 3 n | palette : R, G, B par couleur |
| 12 + 3 n | 4 (h + 1) | table des lignes : position u32 de chaque ligne codée depuis le début des lignes ; la 1re vaut 0, la dernière (h + 1e) = taille de toutes les lignes |
| … | | les lignes codées, à la suite |

Chaque ligne est codée par plages (PackBits) en w indices : un octet c < 0x80 annonce c + 1 indices tels quels ; c ≥ 0x80 annonce (c & 0x7F) + 1 fois l'octet qui suit. Une ligne codée fait au plus `w + ⌈w / 128⌉` octets (484 pour 480). Les positions de la table ne décroissent jamais, et la section se termine exactement à la fin de la dernière ligne. Un indice ≥ n est lu comme 0.

- **Vignette** : 32 Ko au plus. L'outil la prend dans la case d'aperçu de l'accueil (x 12, y 112, 187 × 103), mise à 220 de large.
- **Fond** : les textes de l'accueil y sont posés. L'image doit les laisser lisibles (§ 3.3) : l'outil assombrit en douceur les « zones calmes » sous ces textes (`calm_image()` de `utils/od3d/themes_od3d.py`), comme pour nos thèmes. Une image envoyée sans ce passage peut être refusée (`low_contrast_image`).
- **Démarrage** : affichée telle quelle sur les 276 premières lignes ; les 44 du bas sont une bande noire où s'écrit la progression.

### 2.3 Sons

Pour chacun des 8 moments, dans cet ordre : `boot` (fin du démarrage), `confirm` (bouton principal), `back` (retour), `error` (calibration ratée), `alert` (avertissement avant l'impression), `print_done` (impression terminée), `calib_done` (calibrations réussies), `tap` (clic au toucher) :

- 1 octet : nombre de notes k (0 = le son d'origine) ;
- k fois : fréquence u16 en Hz (0 = silence, sinon 100 à 8 000), durée u16 en ms (1 à 2 000).

Limites : 16 notes par moment, 64 en tout, 4 s par moment ; aucun octet après le 8e moment. Le buzzer sonne net entre 392 et 2 637 Hz. Le volume suit le réglage « Sons de l'interface », et le mode Silencieux de Prusa coupe tout.

## 3. Couleurs

### 3.1 Les 5 couleurs données

`accent` (boutons principaux, onglet actif), `page_top` et `page_bottom` (le fond des pages est un dégradé vertical de l'un à l'autre ; égaux : fond uni), `surface` (cartes, boutons), `tab_bar` (barre d'onglets de l'accueil, mélangée à l'image).

### 3.2 La palette dérivée (comme `derive()` de `themes_od3d.py`)

`mix(a, b, w)` = a + ((b − a) × w >> 8) par canal (décalage arithmétique) ; `add(c, dr, dg, db)` borné à 0..255 ; `key(c)` = c avec bleu + 4 (bleu − 4 au-dessus de 251).

| Rôle | Calcul |
|---|---|
| screen | mix(page_top, page_bottom, 128) |
| secondary, tile, line | add(surface, 10, 11, 12), add(surface, 14, 15, 17), add(surface, 20, 21, 23) |
| thumb_back | mix(screen, surface, 140) |
| on_accent | noir si contraste(noir, accent) ≥ contraste(blanc, accent), sinon blanc |
| accent_focus | mix(accent, blanc, 64) |
| choice, crosshair, grid | mix(screen, accent, 36), mix(thumb_back, accent, 115), add(thumb_back, 10, 12, 12) |
| veil | mix(noir, screen, 115) |
| canvas, glass, glass_focus | key(screen), key(surface), key(add(surface, 14, 15, 17)) |

Le verre de l'accueil = mix(image, surface, 150) ; sous la molette, mix(image, add(surface, 14, 15, 17), 150) ; la barre d'onglets = mix(image, tab_bar, 160).

### 3.3 Contrôles de lisibilité (refus : `low_contrast`, `bad_colors`, `low_contrast_image`)

Contraste WCAG calculé sur les couleurs telles que l'écran les montre (6 bits par canal : `c & 0xFC`). Texte estompé = #A9ADB3.

1. Texte estompé ≥ 4,5:1 sur `page_top`, `page_bottom`, `surface` et `tab_bar`.
2. Accent ≥ 4,5:1 sur `surface` et sur `page_top` ; texte sur l'accent (on_accent) ≥ 4,5:1.
3. Les cinq couleurs clés (canvas, glass, glass_focus, tab_bar, screen) diffèrent entre elles et de toute autre couleur de la palette et des textes (#FFFFFF, #F2F2F2, #C9CCD0, #A9ADB3, #6B6F75, #E74626, et l'alerte : #F2C14E, ou #FF8C1A si l'accent est jaune ou doré), à 6 bits par canal. En pratique : fond et cartes assez différents.
4. Image de fond : dans chaque zone de texte de l'accueil, le pixel le plus clair, vu sur sa couche (image, verre, verre sous la molette, onglets), laisse au texte son contraste (4,5:1, 3:1 pour l'accent). Zones : table `ZONES` de `themes_od3d.py`, copiée dans `theme_table_od3d.inc` (section `OD3D_THEME_ZONES`).

**À la fabrication seulement** (`theme_perso.py make`, à reprendre dans PrintForge ; audit du 20/12) : l'accent ≥ 3:1 sur `tab_bar` (il écrit l'onglet actif) et sur `page_bottom`, le texte estompé et le texte rouge ≥ 4,5:1 sur la carte ciblée (`surface` éclaircie) et sur le relief (`secondary`), sinon `low_contrast` ; des cartes moins de deux fois plus lumineuses que `page_top` donnent un avertissement. L'imprimante ne fait pas ce contrôle : un thème déjà rangé reste valable.

## 4. Envoi par le réseau (PrusaLink)

Même adresse et même clé que le reste de PrusaLink (`X-Api-Key: <clé>`, ou le Digest de PrusaLink). La clé s'obtient par l'association (`POST /api/v1/od3d/pair/<code à 6 chiffres>`, déjà en place). Sans clé valable : `401`.

### 4.1 Lister et lire la place : `GET /api/v1/od3d/themes`

Réponse `200`, `application/json` :

```json
{"version":1,"budget":2097152,"used":54256,"free":2042896,"max":32,"count":2,
 "themes":[{"id":"19cc98a3","slot":0,"name":"Aube","category":"Paysages","size":27510,"crc":"b67270c7","active":true},
           {"id":"716f7e5b","slot":1,"name":"Circuit de nuit","category":"","size":26746,"crc":"64ece554","active":false}]}
```

- `used` : octets pris par les thèmes rangés ; `free` : ce qu'un nouveau thème peut encore prendre (budget restant, borné par la place libre de la flash ; un thème remplacé rend d'abord la sienne) ; `max` : nombre de thèmes au plus.
- `crc` : la somme du fichier rangé (champ « somme » de l'en-tête). Pour synchroniser : un thème de PrintForge dont l'`id` existe avec le même `crc` est déjà à jour.
- `active` : thème en place sur l'imprimante.

### 4.2 Envoyer : `PUT /api/v1/od3d/themes` (ou `POST`)

- Corps : le fichier `.od3t`, tel quel (`Content-Type: application/octet-stream`).
- **`Content-Length` obligatoire** (sinon `411`), 128 à 409 600 octets.
- L'imprimante écrit le corps à côté, le vérifie en entier (§ 2, § 3), puis le range par un renommage : jamais de thème à moitié écrit. Un thème de même `id` est remplacé à sa place (il reste en place s'il l'était, avec ses nouvelles couleurs).
- Réponse `201` : `{"title":"201: Created","message":"<id>"}` (avec `Accept: application/json`, sinon le même texte en clair).
- Un seul envoi à la fois : un second pendant le premier reçoit `409 busy`.
- Durée : quelques secondes pour 400 Ko (écriture en flash externe). Prévoir un délai d'attente de 60 s.

### 4.3 Retirer : `DELETE /api/v1/od3d/themes/<id>`

`204` ; `404 not_found` si l'`id` n'existe pas. Le thème en place peut être retiré : l'imprimante repasse alors en Classique.

### 4.4 Par la clé USB

Copier les fichiers `.od3t` dans le dossier **`OD3D_THEMES`** à la racine de la clé. Sur l'imprimante : Réglages › Écran › Thème › **Importer de la clé** : chaque fichier apparaît en tuile (nom, couleurs ; grisé s'il est refusé, avec la raison au toucher), un toucher l'importe, « Tout importer » les prend tous. 11 fichiers au plus sont montrés. Le nom du fichier sur la clé ne compte pas : c'est le nom écrit dans l'en-tête.

## 5. Erreurs

Le `message` de la réponse (JSON) donne le code ; l'écran de l'imprimante donne la phrase traduite.

| Code | HTTP | Cause |
|---|---|---|
| `too_small`, `bad_magic`, `bad_version`, `bad_size`, `bad_layout` | 422 | pas un fichier de thème de cette version, taille annoncée fausse, section hors du fichier ou chevauchante, octet réservé non nul |
| `too_big` | 413 | plus de 409 600 octets |
| `bad_crc` | 422 | somme fausse (fichier coupé ou abîmé) |
| `bad_name`, `bad_category` | 422 | texte vide (nom), sans 0 final, UTF-8 faux, caractère de contrôle |
| `low_contrast` | 422 | une règle du § 3.3, 1 ou 2 |
| `bad_colors` | 422 | règle 3 du § 3.3 |
| `bad_art`, `bad_tile`, `bad_boot` | 422 | image : en-tête, dimensions, nombre de couleurs, table des lignes, taille |
| `low_contrast_image` | 422 | règle 4 du § 3.3 |
| `bad_sounds` | 422 | sons hors des limites du § 2.3 |
| `full_count` | 507 | déjà 32 thèmes (un remplacement reste possible) |
| `full_space`, `no_space` | 507 | budget de 2 Mo atteint, ou flash externe pleine |
| `busy` | 409 | un autre thème est en train d'être rangé, ou la mémoire de travail (~1,8 Ko, en gardant 32 Ko au réseau) manque un instant : réessayer quelques secondes plus tard |
| `write_failed`, `read_failed` | 500 | écriture ou relecture impossible dans la flash externe |
| `not_found` | 404 | `DELETE` d'un `id` inconnu |

Un envoi coupé avant la fin : `400 truncated`, rien n'est rangé.

## 6. Limites

| | |
|---|---|
| Un fichier | 409 600 octets |
| Tous les thèmes personnels | 2 Mo (2 097 152 octets) de flash externe, et 32 thèmes |
| Catégories montrées | 5 tuiles ; au-delà, les thèmes des autres catégories vont dans « Mes thèmes » |
| Thèmes montrés par catégorie | 12 (les suivants, dans l'ordre des emplacements, ne sont pas montrés : utiliser d'autres catégories) |
| Fichiers montrés par « Importer » | 11 |

Rangement : `/system/od3d_theme_NN.t` (NN = emplacement, 00 à 31). Le réglage « OD3D Theme » vaut 200 + emplacement quand un thème personnel est en place ; un firmware plus ancien le lit comme Classique.

## 7. Image de démarrage et LED

- **Écran de démarrage du firmware** (la barre de progression) : l'image importée à la main (`OD3D_IMG.QOI`, Réglages › Écran) passe d'abord ; sinon celle du thème en place (section démarrage, sinon le fond) ; nos thèmes montrent leur illustration ; Classique, l'écran de Prusa.
- **Le tout premier écran, « ORIGINAL PRUSA », est celui du bootloader de Prusa : il ne change jamais.** Y toucher risquerait de bloquer la carte.
- **LED** (Réglages › Écran › Thème › LED du thème, coupé par défaut) : au repos seulement, la barre d'état et le bandeau sous le plateau prennent la couleur LED du thème, sinon son accent. La barre principale de la chambre est blanche seulement. Les signaux de Prusa (impression, fin, avertissement, erreur) passent toujours avant, ainsi que la veille et l'atténuation.

## 8. Contenu

L'imprimante accepte toute image que l'utilisateur lui donne : c'est son appareil. Le dépôt et la galerie d'exemples de PrintForge ne contiennent que des images originales ou sous licence libre : ni logo, ni écusson, ni image de marque.

## 9. Fabriquer avec l'outil

```sh
python3 utils/od3d/theme_perso.py make mon_theme.json -o mon_theme.od3t   # Pillow et numpy
python3 utils/od3d/theme_perso.py read mon_theme.od3t [--png fond.png]
```

```json
{
 "name": "Aube", "category": "Paysages",
 "colors": {"accent": "#FFB36B", "page_top": "#241E2C", "page_bottom": "#120E18", "surface": "#3C3247", "tab_bar": "#0E0B13"},
 "led": "#FF8A3C",
 "background": "aube.png", "boot": "aube_demarrage.png",
 "sounds": {"boot": [[659, 90], [784, 90], [988, 140], [1319, 220]], "confirm": [[1175, 40], [1568, 70]]}
}
```

Les images sont recadrées au centre puis mises à 480 × 320 (remplissage), réduites à 256 couleurs sans tramage. `read` affiche le résumé (dont l'`id`) ou `refusé : <code>: <détail>`.
