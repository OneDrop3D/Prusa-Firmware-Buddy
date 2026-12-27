# Feuille de style v2, moteur par bandes, composants : la référence pour écrire une page

Ce document reprend, en forme de référence, les §2 à §4 de `PLAN_2026-12-10_interface.md` tels qu'ils sont codés.
Il suffit pour écrire une page sans lire `ui_od3d.cpp` ; l'exemple complet est `src/gui/od3d/page_demo_od3d.cpp`
(les 7 pages de la maquette, à copier). **Le premier vrai écran migré est l'onglet Réglages** (`page_settings_od3d.*` +
`screen_settings_od3d.*`, T102) : c'est lui qu'il faut copier pour un écran (§6 bis). Fichiers du socle (gelé pour B2 à
B6 : on le lit, on ne le modifie pas) : `style_od3d.hpp` (jetons), `layout_od3d.hpp` (disposition), `canvas_od3d.hpp`
(moteur), `ui_od3d.hpp` (composants), `page_screen_od3d.hpp` (l'écran : `PageScreen`, `Zone`, `Sheet`).

## 1. Le principe

- Une **page** = un modèle (`struct XModel`, qui commence par `ui::Chrome chrome;`) + une fonction de dessin **pure**
  `void draw_x(ui::Canvas &c, const XModel &m)`, dans `page_<nom>_od3d.hpp/.cpp`. Elle compile sur l'hôte : le banc
  d'images la dessine avec un modèle d'exemple.
- Le **moteur** (`ui::render`) rappelle la fonction pour chaque bande de quelques lignes (jusqu'à 160 fois par page) :
  la bande est composée du fond vers le dessus, chaque point mélangé au vrai point dessous, puis toute la page part
  d'un seul flux. L'écran retient ce qu'il montre (`screen_tiles_od3d.hpp`) : les bandes qui n'ont pas changé ne repartent
  pas ; repeindre la même chose ne coûte que son calcul. La fonction sert aussi de repérage, sans rien peindre, pour lire
  d'avance les textes et les icônes des lignes suivantes. Donc la fonction ne garde rien d'un appel à l'autre, ne lit que son modèle, ne lit
  ni réglage ni Marlin, n'appelle ni `_()` ni `snprintf`, n'a aucun `static` non `constexpr`.
- L'**écran** (`screen_<nom>_od3d.*`) lit l'imprimante, remplit le modèle, pose les cibles (`ui::Zone`, chantier A5),
  répond aux clics, et marque ce qui change.
- Ordre d'une fonction de page : `c.background(…)`, le contenu, puis une feuille s'il y en a une. **Un vrai écran ne
  peint ni l'en-tête ni les onglets** : ce sont ses fenêtres `Header` et `TabBar`, qui se peignent elles aussi par le
  moteur (`ChromeView`, `ui::header`, `ui::tab_bar`) ; sa page ne peint que `style::page_area` (§6 bis). Les pages d'essai (`page_demo_od3d`) et le
  banc ajoutent `ui::header(c, m.chrome)` et `ui::tab_bar(c, m.chrome)` pour montrer l'écran entier.

```cpp
void draw_settings(ui::Canvas &c, const SettingsModel &m) {   // page_settings_od3d.cpp
    c.background(ui::Ground::page);
    for (uint8_t i = 0; i < m.count && i < m.blocks.size(); ++i) {
        const SettingsModel::Block &b = m.blocks[i];
        ui::tile(c, settings_block(i), { .icon = b.icon, .tile = *b.tile, .title = b.title, .subtitle = b.state, .subtitle_tone = b.tone }, ui::state(m.chrome.focus, i));
    }
}
```
Une couleur du modèle se garde en pointeur sur son jeton (`const Color *tile = &style::tile_heat`), lu au dessin : le
thème change la palette.

## 2. Les jetons (`od3d::style`, `style_od3d.hpp`)

Un écran migré ou une page n'écrit **ni couleur ni cote** : des jetons, des nombres d'éléments, des fractions à petits
entiers, une place réservée en lettres (`n * style::char_w(style::font_body)`), un texte connu mesuré (`text::width("Imprimer")`,
même à la compilation). Le contrôle (§8) le vérifie.

### Couleurs par rôle (lues au dessin : le thème change la palette)

| Rôle | Jeton | Emploi |
|---|---|---|
| Fond de page | `screen` | (clé : le dégradé du thème) |
| Fond illustré | `canvas` | accueil (clé : l'illustration) |
| Carte | `surface` ; `glass`, `glass_focus` sur l'illustration | cartes, lignes, panneaux, feuilles |
| Relief | `secondary` | bouton secondaire, pastille, bandeau d'état en cours |
| Puits | `thumb_back` | derrière une image, une courbe, un plan |
| Tuile d'icône | `tile`, `tile_heat`, `tile_filament`, `tile_motion`, `tile_network` | carré derrière une icône, par famille |
| Trait | `line` | séparateurs, filet de section, contour neutre, pistes |
| Accent | `accent`, `on_accent`, `accent_focus` | action principale, onglet actif, sélection, avancement |
| Sélection | `choice` | choix courant, ligne en réglage |
| Textes | `text_strong` (titres, valeurs), `text` (libellés), `text_soft` (notes), `text_muted` (étiquettes, sous-titres), `text_faint` (**inactif seulement**) | |
| États | `ok`/`ok_fill`, `warning`/`warning_fill`, `danger`/`text_danger`/`danger_fill` | coche, à faire, échec ; `warning` est orange dans un thème jaune ou doré (`style::alert`) |
| Courbes | `curve_blue`, `curve_green`, `curve_grey`, `target` | dans un puits seulement |

`style::Tone { neutral, accent, ok, warning, danger }` et `tone_color(t)` (pastille, contour), `tone_text(t)` (un
texte de ce ton), `tone_fill(t)` (fond d'un bandeau).

### Les espaces : un seul rythme, 4, 8, 12, 16

| Où | Combien | Jeton |
|---|---|---|
| Bord de la page ; entre deux cartes | 8 (4 dans une grille dense, partout dans la page) | `margin`, `gap` (`gap_s`) |
| Dans une carte, à gauche et à droite ; chevron, interrupteur → bord ; entre deux groupes | 12 (8 : bouton, puce, petite carte) | `pad` (`pad_s`) |
| Dans une feuille | 16 | `pad_l` |
| Au-dessus et au-dessous d'un texte | 8 dans une carte, jamais moins de 6 (petite tuile, deux lignes dans un bouton) | `pad_s`, `pad_min` |
| Icône → son texte ; repère → son texte | 8 | `pad_s` |
| Icône → son libellé dessous ; carré de légende → son texte | 4 | `gap_s` |
| Étiquette → sa valeur dessous | 5 entre leurs encres (la queue d'un « p » en prend 3) | `ui::value` le fait |

- **On mesure l'encre**, pas la boîte : du haut des capitales au bas des lettres sans queue (`ink_top`, `ink_bottom`). Un bloc de
  texte a autant de vide au-dessus qu'au-dessous, à 1 point près : `c.text` et `ui::label` centrés le font ; plusieurs lignes :
  `layout::lines(corps, n)` ou `style::middle`. Jamais `(hauteur - line_h) / 2`.
- **Ça ne tient pas** : retirer une répétition, mettre deux choses courtes sur une ligne, raccourcir un mot. Ni serrer, ni couper.
- **Pas de chevron sur une tuile** : toute la tuile se touche. Il reste sur une ligne de liste.
- Le banc le mesure sur chaque page (`marges_test.cpp`, § 9).

### Hauteurs, rayons, polices

| Jeton | px | | Jeton | px |
|---|---|---|---|---|
| `h_chrome` | 26 : retour, températures, pastille, bandeau d'état | | `radius`, `radius_small` | 12, 8 : choisis par `radius_for(h)` |
| `h_chip` | 24 : puce (pas de déplacement) | | `pill(h)` | h / 2 : pastilles, barres |
| `h_button_s` | 34 : bouton d'une rangée serrée, une ligne | | `ring` | 2 : marge du focus |
| `h_button` | 42 : **le** bouton (pied, feuille), une ou deux lignes | | `line_w`, `border_w` | 1, 2 : trait ; contour d'état |
| `h_button_l` | 48 : action principale isolée | | `icon`, `icon_tile`, `dot` | 16, 24, 8 |
| `h_row` | 42 : pas d'une ligne de liste (`h_row_min` 38, `h_row_max` 60) | | `h_bar`, `h_track` | 6, 12 : barre, frise |
| `h_tile`, `h_tile_l` | 48, 58 : tuile, carte de bobine | | `toggle_w`/`_h`, `marker_w`/`_h` | 36 × 18, 44 × 3 |
| `h_key` | 52 : touche carrée, « − » « + » | | | |

Bobines : `spool_xs` 12, `spool_s` 16, `spool_m` 24, `spool_l` 32, `spool_xl` 40, `spool_xxl` 64, `spool_hero` 104.
Leurs teintes : une seule table, `spool::tint` (`spool_draw.hpp` : couleur d'une matière, couleurs de l'assistant).
Vignettes du modèle (tailles fixes) : `thumb_xs_w/h` 62 × 34 (« Avant l'impression »), `thumb_s_w/h` 104 × 57
(fichiers), `thumb_m_w/h` 156 × 86 (impression), `thumb_l_w/h` 187 × 103 (accueil).

Polices (`style::FontRole`, `font_od3d.hpp`) : Atkinson Hyperlegible Next, dessinée pour se lire facilement. `font_body` 17 px de
haut (libellés, boutons, notes), `font_title` gras 20 (titres, noms), `font_value` gras 22 (valeur clé), `font_hero` 53
(chiffres seuls : le temps qui reste de l'écran Impression) : `line_h(f)`. Chaque lettre a sa chasse, les dix chiffres la même.
- **Mesurer** : `text::width(texte, police)` (`text_od3d.hpp`), `ui::width(c.frame().chars(t), police)` dans une page. Jamais un
  nombre de caractères × une largeur : `style::char_w(f)` réserve une place, il ne mesure rien.
- **Couper** : `text::wrap`, `text::next_line`, `text::ellipsize`, `print_info::part_name` reçoivent une largeur en points.
- **Refaire les lettres** : `utils/od3d/polices_od3d.py` (corps, graisses, licence OFL dans `utils/od3d/polices/`). Un signe nouveau dans une
  traduction : le relancer (`--verifier` le dit).
Jamais `Font::small` ni `width(Font…)` dans une page.

Zone de page : `style::page` = {8, 46, 464, 226} (y 46 à 271, x 8 à 471), où sont tous les corps. `style::page_area` =
{0, 41, 480, 234} : ce que peint la page d'un vrai écran (toute la largeur, entre le trait de l'en-tête et celui des
onglets). `style::content` = y 44 à 274 (ce que voit une liste qui défile).

### Les trois choix de la maquette (`style::choices`) : l'utilisateur a choisi A, B, A (11/12)

| Choix | Retenu | Écarté |
|---|---|---|
| `selection_notch` | `false` (A) : contour accent de 2 px | encoche accent de 3 px à gauche |
| `section_rule` | `false` (B) : sans filet ; le titre est collé à sa carte (`gap_s` au-dessus d'elle), la place libre au-dessus de lui, en `text_soft` | filet jusqu'au bord, titre au milieu de sa ligne, estompé |
| `card_edge` | `false` (A) : aplat seul | aplat + liseré `line` de 1 px |

Changer de variante = changer la valeur par défaut d'un champ de `style::Choices` (une ligne). Le banc rend aussi les
variantes écartées, pour comparer : planches `choix-retenus`, `choix-ecartes`, pages `ecartes-*`.

## 3. Les états (une seule façon de les montrer)

| État | Rendu | Qui |
|---|---|---|
| Repos | les couleurs de l'aspect | `ui::skin()` |
| Ciblé (molette) | le corps un ton plus clair (`style::focused`), sans anneau ; le verre reste du verre ; la 2e ligne passe en `text_soft`. `primary` garde tout son `accent` et prend un filet de `border_w`, de la couleur de son texte, à `ring` du bord (`Skin::frame`) : plus pâle, il avait l'air éteint | `ui::skin()`, `ui::body()` |
| Sous le doigt | comme ciblé, tant que le doigt reste posé sans glisser (l'action part au lever) ; dans une liste qui défile, au bout de 30 ms : un défilement commence comme un toucher | `ui::Zone`, `od3d::finger_on`, `Targets::focus()` |
| Inactif | textes `text_faint`, icône atténuée ; `primary` → corps `secondary` ; contour de ton → `line`. **Jamais caché**, et un toucher dit pourquoi dans l'en-tête : `zone.enable(faux, ui::why::…)`, deux lignes de 178 points (`why_od3d.hpp`). Dans une liste, `enable_or_say(ligne, actif, raison)` à la construction et dans `Loop()` : la raison remplace l'explication de la ligne, sans la toucher (`turn_on_above` : l'interrupteur du dessus est coupé) | `ui::skin()`, `ui::state(focus, tag, false)` |
| Sélectionné | fond `choice` + contour 2 px `style::chosen()` : l'accent, blanc dans un thème rouge où un choix avait l'air d'un échec (ou encoche, choix B) ; dans une liste, une coche à droite en plus | `Look::selected`, `RowSpec::selected` |
| En réglage | fond `choice` + 2e ligne « Molette : régler, clic : OK » en accent | `RowSpec::edited` |
| Attention / danger | contour 2 px `warning` / `danger`, texte du ton, icône si la place existe | `Look::warning`, `Look::danger` |
| Réussi, échoué, à faire | coche `ok`, icône d'erreur, anneau éteint | `ui::steps`, `ui::dot`, `ui::tone_icon` |
| Occupé | anneau qui tourne (un quart accent sur `line`) | `ui::spinner` |

Au doigt : un toucher à 6 px (1 mm) d'une cible active la prend (`Targets::touched`), sauf sur une cible éteinte. Une
action qui efface, arrête ou coûte cher demande d'abord `od3d::confirm(question, ton, oui, non)` (`confirm_od3d.hpp`) : une
feuille à la hauteur de son texte, le bouton qui agit en `danger` quand il efface ou arrête, la molette alors sur l'autre.
La question s'écrit `"Question ?\nExplication."` : une ligne de titre, puis 4 lignes (240 octets en tout,
valeurs comprises, dans les 7 langues). Les deux boutons disent toujours ce qu'ils font : « Démarrer » / « Pas maintenant »,
« Oublier » / « Garder », « Valeur Prusa » / « Garder la mesure » ; jamais « Oui » / « Non » dans nos écrans.

Toujours une **forme** en plus de la couleur. `ui::state(focus, tag, enabled)` rend l'état du composant de numéro
`tag` (`m.chrome.focus` est le tag de la cible qui a le focus, `ui::no_focus` sinon).

## 4. La disposition (`od3d::layout`, `layout_od3d.hpp`)

On part de `style::page` et on découpe ; une taille qui ne tient pas donne un rectangle vide.

| Fonction | Rend |
|---|---|
| `inset(r, d)` | r rétréci de d de chaque côté |
| `top(r, h)`, `bottom(r, h)`, `left(r, w)`, `right(r, w)` | la bande du haut, du bas… |
| `below(r, h, gap = gap)`, `above(r, h, gap)`, `after(r, w, gap)`, `before(r, w, gap)` | ce qui reste sous `top(r, h)`… |
| `column(r, n, i, gap)`, `row(r, n, i, gap)`, `cell(r, cols, rows, i, gap)` | la i-ème de n parts égales (les px en trop aux premières) |
| `share(r, {2, 3, 2}, i, gap)`, `share_rows(…)` | parts proportionnelles aux poids |
| `join(a, b)`, `centered(r, w, h)` | englobant ; un w × h au milieu |
| `text_line(body, i, font, pad)` | i-ème ligne de texte à pad des bords |
| `lines(r, n, font)` | la place de n lignes, leur encre au milieu de la hauteur de r |
| `text_indent` = 44 | où commence le texte d'une ligne, d'une note, d'une tuile : après sa tuile d'icône |
| `footer` = {8, 230, 464, 42}, `footer_button(i, n = 3)` | le pied de page |
| `list` = {8, 46, 470, 229}, `list_tall` (jusqu'en bas de l'écran) | la zone d'une liste : lignes de la largeur de la page, piste à droite |
| `row_pitch(count, height)` | 42 quand la liste défile ; si elle tient entière à 38 ou plus, elle remplit sa hauteur (6 lignes : 38, 5 : 45, 4 : 57, 3 et moins : 60) |
| `list_row(list, pitch, i)`, `list_track(list)` | la place i d'une liste ; la piste du curseur (4 px) |
| `note(lines)` | au-dessus du pied, à `gap_s` (note(2) = {8, 192, 464, 34}) |
| `body(note_lines)` | de `page.Top()` à la note (body(2) = {8, 46, 464, 142}) |

Repères : `column(page, 3, i)` = x 8, 166, 323 ; `share(bottom(page, h_tile), {2, 3, 2}, i)` = 128, 192, 128 ;
`cell(page, 3, 4, i)` = hauteurs 51, 51, 50, 50.

## 5. Le Canvas (`canvas_od3d.hpp`) : le seul moyen de peindre

Tout est en coordonnées de l'écran, coupé à `clip()`, mélangé au point dessous ; l'ordre des appels est l'ordre des
couches. Une page l'emploie directement pour ce qu'aucun composant ne fait (carte de bobine, curseur de la frise).

```cpp
c.background(ui::Ground::page | ui::Ground::illustration); // tout le clip
c.touches(r);                                    // r coupe le clip : sinon rien à faire
c.fill(r, color, alpha = 255);                   // aplat (une couleur clé montre ce qu'elle montre : verre, dégradé)
c.round(r, radius, color, alpha, corners);       // rectangle arrondi lissé (MIC_TOP_LEFT…)
c.border(r, radius, color, width);               // contour arrondi
c.text(r, ui::Text, font, color, align);         // une ligne, coupée au caractère (préférer ui::label)
c.icon(at, img::xxx, ui::IconLook::plain | black | dimmed); // l'orange de Prusa y prend l'accent du thème (Classique : tel quel)
c.icon(at, img::xxx, tint);                      // teintée : une icône blanche devient tint (onglets, états)
c.spool(at, spool::Look, d, ring);               // bobine, anneau de 2 px autour
c.ring(box, width, track, arc, from_deg, sweep); // anneau
c.line(a, b, width, color);                      // trait de a à b, bouts ronds, lissé (chevrons, courbes)
c.pixels(r, fn, ctx);                            // point par point : fn(ctx, x, y, dessous) (petit dessin propre)
c.rows(r, fn, ctx);                              // une image, rangée par rangée : fn(ctx, octets, x0, x1, y), 4 fois plus rapide
c.within(r);                                     // le même Canvas coupé à r (encoche, page sous une feuille)
```
`ui::render(rect, paint, model, sink)` envoie rect d'un flux ; `ui::render(rect, paint, model, sink, ui::Holes{rects,
paint_hole, ctx})` le même sauf sous les trous (fenêtres directes prêtes, §6 bis), peints à leur tour par `paint_hole`.

Textes (`ui::Text`) : `ui::tr(N_("Files"))` (un libellé, traduit une fois par dessin), `ui::raw(tampon)` (une donnée
mise en forme par l'écran : « 47 % », un nom de fichier, terminée par '\0'), `ui::of(string_view_utf8)` (libellé d'un
élément de Prusa). Deux `Text` se comparent (`==`) : même msgid, même tampon. Lignes séparées par `'\n'`.

Un texte marqué (`N_`, `_`) n'est pas dans le firmware : son adresse n'est qu'un numéro, ses caractères sont dans les
fichiers de langue, l'anglais compris (`src/lang/texts_od3d.hpp`). Jamais de `strlen`, `strcmp`, `%s`, `std::string_view`
ni `MakeCPUFLASH` dessus : le traduire d'abord (`_(texte).copyToRAM(…)`). S'il doit être lu directement, ou montré quand
la mémoire externe peut manquer (plantage, réinitialisation d'usine) : `od3d::texts::InFlash(N_("…"))`.

## 6. Les composants (`od3d::ui`, `ui_od3d.hpp`)

Règles : un composant reçoit un rectangle (le **corps**, sans l'anneau ; la cible tactile est le corps + 2 px), une
`…Spec` et un `State` ; ni couleur ni rayon (un `Look`, un `Tone`, une teinte `style::tile*`, et dans un puits la
couleur d'une courbe). Il sort tout de suite si son corps ne coupe pas la bande. Un texte tient, se replie en
`font_body` (`fit`) ou finit par « ... », jamais coupé net. Construire une `…Spec` ne coûte rien.

### Aspects (`ui::Look`) et peau

| Aspect | Corps | Contour | Texte | Emploi |
|---|---|---|---|---|
| `card` | `surface` (verre sur l'illustration) | – (liseré au choix B) | `text` | carte, tuile, ligne, bouton neutre |
| `raised` | `secondary` | – | `text` | bouton secondaire, bouton sur une carte ou une feuille |
| `primary` | `accent` | – | `on_accent`, icône noire | **l'**action principale, une par page, en bas à gauche |
| `outline` | aucun | `line` 1 px | `text_soft` | Annuler, Fermer, repli |
| `selected` | `choice` | `chosen()` 2 px : accent, blanc dans un thème rouge (encoche au choix B) | `text_strong` | choix courant |
| `warning` | aucun | `warning` 2 px | `warning` | à faire, bientôt vide |
| `danger` | aucun | `danger` 2 px | `text_danger` | arrêter, effacer |
| `well` | `thumb_back` | – | `text_muted` | puits (jamais actif) |

```cpp
Skin skin(Look look, State state, Ground ground);                 // fill, fill_alpha, border, border_w, fg, fg_soft, icon, notch
void body(Canvas &c, Rect16 r, const Skin &skin, bool disc = false); // corps (rayon radius_for(h)), encoche, contour
style::FontRole fit(Canvas &c, const Text &t, uint16_t width);     // font_title s'il tient, sinon font_body
void label(Canvas &c, Rect16 r, const Text &t, FontRole f, Color fg, Align_t a = LeftCenter()); // une ligne, « ... » si trop long
```

### Signatures, en une ligne chacune

| Composant | Signature | Dessin |
|---|---|---|
| Bouton | `button(c, corps, ButtonSpec{label, icon, spool, spool_d = spool_s, dot, look = raised, disc, font = font_body, accessory}, state)` | icône (ou bobine de `spool_d`) et texte centrés ensemble, écart `pad_s`, à `pad_s` des bords au moins ; trop long : l'icône puis 2 lignes coupées aux espaces, puis « ... » ; puce (< 34 px) : une ligne ; `dot` : texte à gauche, pastille à droite ; `accessory` : un réglage oui/non, l'interrupteur à `pad` du bord droit, le texte à gauche (2 lignes au plus) ; `disc` : corps rond. Sur `primary`, l'icône prend toute la couleur `on_accent`. Hauteurs : `h_chip`, `h_button_s`, `h_button`, `h_button_l`, `h_key` |
| Tuile | `tile(c, corps, TileSpec{icon, tile = style::tile, title, subtitle, subtitle_tone, stacked, look = card, plain}, state)` | tuile d'icône 24 à `pad`, titre à `pad_s` d'elle ; un long titre va jusqu'à `pad_min` du bord (`tile_text(corps)`), plutôt que coupé ou maigre : gras s'il tient et si le corps fait `h_tile` ou plus ; `plain` : toujours normal, pour qu'une grille garde une police ; sous-titre estompé ou de son ton. `stacked` : icône au-dessus, libellé dessous, sans tuile d'icône ; sans libellé, l'icône au milieu |
| Valeur | `value(c, corps, ValueSpec{label, value, sub, icon, mark, tone, big, plain, accessory, accessory_on_value, look = card}, state)` | **étiquette au-dessus, valeur dessous**, au milieu du corps, à `pad` des bords : 5 entre leurs encres (`font_title`, `font_value` si `big`), `sub` en texte doux. `plain` : toujours normale, pour que deux cartes voisines gardent la même police (gras si les deux tiennent). `mark` : carré de légende (couleur d'une courbe) avant l'étiquette. Accessoire au milieu du corps ; `accessory_on_value` : sur la ligne de la valeur, l'étiquette sur toute la largeur (« Avant l'impression ») |
| Valeurs à icônes | `icon_values(c, ligne, std::span<const IconValue{icon, text}>, fg, align = LeftTop)` | « [buse] 215°  [plateau] 60°  [chambre] 35° » : icône, `gap_s`, valeur, `pad_s` entre deux, un peu moins si trois chiffres ne laissent pas la place ; à gauche ou centrée (`Center…`) ; l'en-tête |
| Paragraphe | `uint8_t paragraph(c, zone, Text, police, fg, lines = 255, align = LeftCenter, soft = {})` | le texte coupé aux espaces et aux `'\n'` (`text::next_line`) pour tenir dans la largeur, au plus `lines` lignes et ce que la zone tient ; reste du texte : la dernière ligne finit par « ... » (un mot plus long qu'une ligne aussi) ; `soft` : la couleur des lignes après le premier `'\n'`. Rend les lignes peintes, même hors de la bande |
| Lignes d'une valeur | `int16_t value_lines(c, zone, ValueSpec, skin, centred = false)` | le contenu seul, en haut d'un panneau (`pad_s`) ou au milieu, rend la hauteur prise |
| Ligne de liste | `row(c, ligne, RowSpec{icon, tile, label, value, accessory, tone, value_w, edited, selected}, state, Edge)` | pas `h_row` ; trait du haut sauf `Edge::first` ; coins selon `Edge` (`first`, `middle`, `last`, `single`) ; tuile 24 à `pad`, texte à `pad_s` d'elle (`layout::text_indent`) (`icon = nullptr` : pas de tuile, le libellé à `pad` ; une liste s'en passe quand plus de la moitié de ses lignes n'ont pas d'icône à elles) ; `selected` : contour et coche ; libellé « Titre\nExplication » (2e ligne estompée) ; valeur (estompée ou de son ton) et accessoire calés à `pad` du bord droit ; `value_w` : place laissée à la valeur de Prusa ; `cut` (posé par `list`) : coupée en bas de la liste, son titre remonte pour se lire en entier |
| Titre de section | `section(c, ligne, Text)` | gras, `text_soft`, à `pad`, collé au bas de sa ligne (`gap_s` au-dessus de la carte qu'il annonce), sans filet (choix retenu) |
| Liste | `list(c, ListSpec{rect, pitch, places, count, first, shown, item, ctx})` | place par place : `item(ctx, i, ListItem&)` décrit la place i au dessin (`ListItem{kind = row / section / note, row = RowSpec, state, edge}`) ; rien n'est gardé ni copié (une liste de 40 lignes ne coûte qu'une place sur la pile) ; la dernière place est coupée net ; le curseur si `count > shown`. Le fond est déjà peint |
| Note | `note(c, zone, Text, Tone = neutral, lines = 2)` | icône du ton à la place de la tuile, la phrase en paragraphe de `lines` lignes, en texte doux (ou du ton) |
| Note d'avancement | `progress_note(c, layout::note(n), Text, percent, spin, lines = 2)` | anneau (tourne si `percent < 0`), la phrase en paragraphe de `lines - 1` lignes, une barre dessous si `percent >= 0` |
| Défilement | `scrollbar(c, piste 4 px, shown, count, offset)` | piste `line`, curseur `text_muted` d'au moins 24 px |
| Panneau, puits | `Rect16 panel(c, zone, PanelSpec{title, note, note_tone, look = card | well})` | corps, titre estompé (il s'arrête avant la note, « ... » s'il la touche), note calée à droite ; rend l'intérieur. **Aucun pointillé** : un seuil est un trait plein de 1 px |
| Intérieur, ligne du titre | `constexpr Rect16 panel_inner(zone, head = true)`, `constexpr Rect16 panel_head(zone)` | ce que `panel` rend (sans le dessiner : pour poser des cibles) ; la ligne du titre, pour y caler `legend` |
| Légende | `legend(c, ligne, std::span<const Legend{mark, text}>)` | « ■ X  ■ Y », calée à droite |
| Étapes | `steps(c, zone, std::span<const StepSpec{text, mark}>)` | repère 16 px + texte, pas de 19 px : fait (coche `ok`, texte estompé), en cours (disque accent), à venir (anneau éteint), échoué (disque `danger`, texte rouge), sauté (tiret) |
| Bandeau d'étapes | `step_band(c, zone h_chip, steps)` | une puce par étape, en colonnes, l'étape en cours entourée d'accent, une étape sautée éteinte (`text_faint`) |
| Barre | `bar(c, zone h_bar, percent, Tone = accent)` | piste `line`, remplissage du ton, bouts en pastille |
| Accessoire | `accessory(c, {x gauche, y milieu}, Accessory, state)` ; `accessory_w(a)` | interrupteurs 36 × 18 de Prusa (`toggle_on/off/mid`), chevron 10 × 16, coche verte ; interrupteur allumé : plein et blanc, éteint : creux et gris |
| Pastille | `dot(c, coin haut gauche, Tone)` | disque de `style::dot` |
| Anneau | `spinner(c, boîte, step, percent = -1)` | 16 px : un quart qui tourne (`step` = `spinner::step_at(ticks)`, mis dans le modèle) ou l'arc de l'avancement |
| Icône d'un ton | `tone_icon(c, at, Tone)` | info, coche verte, avertissement jaune, erreur rouge |
| Image de l'impression | `print_image(c, zone, PixelFn, ctx, cut)` ; `Color print_point(image, dessous, y, cut)` | au-dessus de la ligne `cut` : gris sombre (moitié de la luminance) ; sur `cut` : trait de l'accent de 1 px sur toute la largeur ; dessous : tel quel ; au-dessus, un point de fond (image == dessous) ne change pas. La règle de `PrintThumb` (écran Impression, qui la peint par `ScaledQoiReader` et `display::fill_rect`) : le banc la reproduit. `cut` : entre la première et la dernière rangée non transparentes de la vignette, selon la hauteur atteinte |

### Feuille (`SheetSize::small` {0, 154, 480, 166}, `large` {0, 114, 480, 206})

```cpp
constexpr Rect16 sheet_rect(s), sheet_inner(s), sheet_title(s), sheet_text(s), sheet_button(s, i, n), sheet_above(s);
void sheet(Canvas &c, SheetSize s, const SheetSpec &spec); // SheetSpec{tone, title, text} : corps, poignée, repère, titre, texte
```
`SheetSize` est une hauteur : `sheet_fit(hauteur du texte)` donne la feuille juste assez haute, entre une ligne et `large`.
Ton `neutral` : le titre au bord, sans repère. Sans titre, pas de repère (la fiche d'une bobine a sa tête à la place : `ui::sheet(c, s, {})`). Le texte est un paragraphe
coupé aux espaces : la 1re phrase en texte, celles après un `'\n'` en texte doux.
La page dessine d'abord ce qui est dessous **par `c.within(ui::sheet_above(s))`** (le reste est caché ; les coins de la
feuille laissent voir la vraie page), puis `ui::sheet(c, s, spec)`, puis ses boutons par `ui::button(c,
ui::sheet_button(s, i, n), …)` (`raised`, `primary`, `outline`). Exemple : `draw_print` (feuille de l'échec),
`draw_workshop` (feuille de la question). Cinq façons de fermer, les mêmes partout : un bouton, l'appui long, le
balayage de côté, la poignée tirée vers le bas (le doigt posé dans les 40 px du haut), un toucher au-dessus.

### Bandeau d'état (`ui::Status`, rempli depuis `od3d::op_status`)

```cpp
struct Status { Kind kind; int8_t percent = -1; bool opens; uint8_t spin, serial; const char *text; };
void status_band(Canvas &c, Rect16 corps, const Status &s, State band);
```
| `kind` | Corps | Repère | Texte | À droite |
|---|---|---|---|---|
| `info` (écran Impression seulement) | carte | – | texte doux | – |
| `busy` | `secondary` | anneau (tourne, ou avancement) | « action » fort, « · étape » doux | « 45 % », puis chevron |
| `ask` | `warning_fill` | avertissement jaune | fort | chevron |
| `failed` | `danger_fill` | erreur rouge | « Échec : action · étape », fort | chevron |

Une seule cible : le bandeau entier ouvre la feuille de l'opération (`OperationSheet`), où sont « Arrêter » et « Masquer »
(19/12 : dans le bandeau, l'arrêt était petit, et la molette le perdait quand l'étape changeait).

`text` est un tampon qui vit plus longtemps que le `Status` (celui d'`op_status`, 128 o, ou celui de l'écran) : la
comparaison passe par `serial`, qui change avec lui. Trop long, le texte est coupé aux espaces et finit par « ... » (UI-03).
Deux places : dans l'en-tête (`header` le montre à la place du titre, de la pastille, des températures, du réseau et
de l'heure quand `chrome.status.kind` vaut `busy`, `ask` ou `failed`) ; sur l'écran Impression, {8, 158, 464, 26}.

### En-tête et onglets (cotes de `od3d::Header` et `od3d::TabBar`, au point près)

```cpp
struct Chrome { Text title; bool has_back, compact; int16_t nozzle, bed, chamber; const img::Resource *network;
    bool network_up; std::array<char, 9> clock; island::Face island; std::array<char, 16> island_text; uint8_t spin;
    Status status; std::array<char, 48> notice; uint8_t tab; uint8_t focus; };
void header(Canvas &c, const Chrome &chrome);  // retour, titre (gras s'il tient) ou alerte, pastille, températures, réseau, heure, trait
void tab_bar(Canvas &c, const Chrome &chrome); // trait, 4 onglets (icône teintée accent ou estompée), repère de l'actif
HeaderParts header_parts(has_back, compact, clock_chars); // corps de chaque élément (pour poser les ui::Zone)
constexpr Rect16 tab_rect(i);
inline constexpr uint8_t tag_back, tag_temps, tag_island, tag_status, tag_tab /* + 0 à 3 */, no_tab, no_focus;
```
Retour {8, 7, 26, 26} ; titre à x 42 (8 sans retour) ; pastille {62, 7, 158, 26} ; températures {228, 7, 176, 26} ;
réseau à x 408 ; heure calée à x 471 ; trait en y 40 (31 en compact). Onglets : trait en 275, cases de 120, icône à +6,
libellé à +24, repère 44 × 3 à +38. `island_text` est écrit par l'écran (`island::text`, qui traduit) ; `tab = no_tab` :
pas de barre. Une page numérote ses cibles à partir de 0 (`enum Tag`), l'en-tête et les onglets prennent 0xf0 et plus.

## 6 bis. L'écran : `ui::PageScreen`, `ui::Zone`, `ui::Sheet` (`page_screen_od3d.hpp`)

```cpp
class ScreenSettings final : public ui::PageScreen {          // screen_settings_od3d.hpp : l'exemple à copier
    Header header;                                              // en premier : l'ordre de la molette
    SettingsModel model;                                        // la page (commence par ui::Chrome)
    std::array<std::array<char, 24>, 12> states {};             // les textes que le modèle montre (ui::raw)
    ui::Zone zones[12];                                         // les cibles, dans l'ordre de la molette
    TabBar tabs;                                                // en dernier
};
ScreenSettings::ScreenSettings(…)
    : ui::PageScreen(true, ui::paint<SettingsModel, draw_settings>, &model, &model.chrome, style::page_area)
    , header(this, _("Settings"), true)
    , zones { ui::Zone(this, settings_block(I), I)... }         // corps du composant, tag
    , tabs(this, TabBar::Tab::settings) { … remplir model … }
```
- `area = style::page_area` : la page ne peint que le contenu ; l'en-tête et les onglets sont des fenêtres. Un dessin
  entier se fait de haut en bas : les fenêtres au-dessus de la page (l'en-tête) et le fond entre elles, **la page d'un
  seul flux** à sa place, les fenêtres dessous (les onglets), puis les fenêtres directes de la page (courbe, vignette),
  puis les dialogues. Un en-tête déjà à l'écran n'est pas renvoyé (`chrome::kept`).
- **Vignette : `ui::Direct`** (pas `window_t`). Une fenêtre directe qui peut couvrir **tout** son rectangle d'une passe
  avec une image gardée dérive de `ui::Direct(this_screen, rect)` et donne `bool ready()` (l'image est gardée, en RAM ou
  en flash externe : pas de lecture de la clé) ; son `unconditionalDraw()` écrit `covered = true` quand l'image couvre
  le rectangle. Quand un flux passe sur elle et qu'elle est prête, **le flux saute son rectangle** (`ui::render` avec des
  trous : bandes coupées à ses bords, morceaux de gauche à droite) et elle s'y peint à son tour, de haut en bas : rien
  n'est envoyé dessous avant son image (ni l'aplat du puits, ni l'icône d'attente). Pas prête : la page peint dessous et
  elle vient ensuite. Gardée mais illisible à l'instant (`covered` faux) : la page est peinte dans
  le trou juste après. Exemples : `Thumb` (grille, accueil, « Avant l'impression »), `PrintThumb` (Impression), `ObjectMap` (le
  plan de « Annuler des objets »). 12 trous au plus par rectangle recomposé (`ui::max_holes`).
- **Image d'un G-code : `Thumb` (`thumb_od3d.hpp`)**, préparée d'avance en mémoire externe (`thumb_prep`), dessinée dans le
  flux de la page. `show(chemin, date)`, puis `refresh()` à chaque LOOP : vrai, la page fait `mark()` de la carte entière.
  La page peint le puits **vide** tant que `waiting()` ; l'icône est un état final (pas de vignette, fichier illisible).
- `ui::Zone(this, corps, tag)` : ne peint rien ; prend le focus et le toucher ; un clic ou un toucher arrive à l'écran en
  `CHILD_CLICK` avec `param` = le tag. Son état change (focus, `enable`, `move`) : elle marque son rectangle. `Hide()`
  la retire (bloc absent). La page lit `ui::state(m.chrome.focus, tag, actif)`. `ui::WideZone(this, corps, tag,
  toucher)` : le toucher prend un rectangle plus grand que le corps (« Imprimer » de l'accueil : toute la carte).
- Accueil illustré : `PageScreen(…, style::page_area, ui::Ground::illustration)` pose le fond de l'écran sur l'illustration
  avant l'en-tête et les onglets (ils en prennent le verre).
- Une valeur change (LOOP) : mettre à jour le modèle, puis `mark(rectangle du composant)` (8 rectangles au plus avant
  leur enveloppe) ; la page le recompose au prochain dessin, d'un flux. Rien d'autre.
- `ui::PageScreen::is_current_page()` : vrai si l'écran courant est migré. `frost::close()` (une fenêtre de l'ancien
  dessin refermée) ne fait alors rien : la page recompose elle-même la place que la fenêtre couvrait. Une valeur qui
  change sous une feuille ou un dialogue se marque comme d'habitude : ce qui coupe le dialogue attend sa fermeture.
- `ui::Sheet(SheetSize, paint, model, under = nullptr, under_model)` : une feuille (un dialogue) dont le dessin est un
  flux ; sur un écran non migré, `under = nullptr` (le fond du thème dans ses coins). Fermer : appui long, balayage,
  poignée tirée, toucher au-dessus (`on_dismiss`), ou un bouton (à la classe dérivée). Exemple sans cibles (la molette règle une
  valeur, les touchers sont lus par rectangle) : `ValueEditor` (`value_editor_od3d.cpp`) ; avec cibles :
  `DemoSheet` (`screen_demo_od3d.cpp`). Feuille bloquante : la construire, puis `od3d::loop_until_closed_or_fsm()`.

## 6 ter. Ce qui bouge (`od3d::motion`, `motion_od3d.hpp`)

Une horloge, une courbe (départ vif, arrivée douce), trois durées : `quick` 80 ms, `medium` 140, `slow` 220 ; 16 mouvements
au plus, sans allocation. Une cible s'allume et s'éteint d'un coup. Une page n'a **rien à faire** : les composants s'en chargent.

| Quand | Ce qu'on voit | Qui | Octets par image |
|---|---|---|---|
| Autre onglet | le repère s'étire vers le nouvel onglet, puis se resserre | `tab_bar` | 4 320 au plus |
| Interrupteur | une goutte : le bord de devant d'abord | `accessory` (listes de Prusa : `draw_switch`) | 1 944 |
| Avancement | la barre, l'anneau et le chiffre avancent ensemble | `bar`, `spinner`, `percent` | les colonnes qui changent |
| Réussi | la coche se trace | `tone_icon(ok)`, `steps`, `Accessory::check` | 768 |
| Feuille | elle monte du bas (`motion::rise`) ; fermée, la page revient de haut en bas | `ui::Sheet` | aucun de plus |
| Filament qui avance ou recule | sa bobine tourne, dans un sens ou dans l'autre | `motion::turn(écran.moves(), carte, sens)` au LOOP | la bobine, toutes les 80 ms |
| Autre modèle (« Modèle », Matériel) | l'ancienne machine s'éteint, la nouvelle s'imprime, chaque pièce neuve s'enclenche, elle est prête : son (`ui_sounds::PassCue`) et lumière de l'enceinte à chaque temps | `ScreenPrinterPass` ; `What::rows` (à vitesse constante) et `What::burst` | 240 Ko au plus, 33 images par seconde |

- Un composant qui veut bouger : `motion::follow(What, rectangle, valeur, durée)` rend la valeur de l'instant ; le rectangle est
  tout ce qu'il peint quand elle change. Un dessin entier est posé d'un coup ; une valeur changée doit être marquée par
  l'écran, comme toujours.
- Un dessin est animé s'il est fait sous un `motion::Drawing` (page, feuille, liste, en-tête, onglets) ; son propriétaire
  appelle `motion::forget(this)` à sa destruction.
- Un nouveau contact finit tout. Rien ne bouge si « Animations » est coupé (Réglages › Écran), si l'écran est éteint, ou si
  l'impression a moins de 8 mouvements d'avance ; une image en retard de plus de 120 ms saute à la fin.
- L'image finale est le dessin sans animation, point pour point : `banc/motion_test.cpp` le vérifie, coupures comprises.

## 7. Gabarits de page et règle du retour

- Tout écran a l'en-tête de 40 px avec retour et la barre d'onglets ; exceptions : l'accueil (pas de retour), l'aperçu
  de l'image de démarrage (plein écran), la veille.
- **Revenir** : la flèche, le balayage et l'appui long font la même chose (fermer ; dans Fichiers : dossier parent).
  Exceptions gardées : accueil (appui long = Déplacer Z de Prusa), onglet Réglages (appui long = réglages
  expérimentaux de Prusa). « Annuler » dans un pied arrête une opération, ne quitte jamais l'écran ; « Fermer »
  n'existe que dans une feuille. Exceptions gardées (NAV-16) : la fin d'un résultat ou d'un assistant (« Fermer » de
  l'input shaper et de l'assistant de calibration, « Terminer » du MMU par l'USB, qui rend le MMU, « Quitter » d'un arrêt du guide
  du stylo : « Fermer » y parlerait de la porte) et « Annuler » de « Nouvelle bobine » (matière, couleur et poids ne sont pas
  enregistrés) ferment l'écran.
- **Liste** : toutes les listes G (menus de Prusa et les nôtres) passent par `menu_od3d.cpp` : `ui::list` dans
  `layout::list` (la dernière ligne coupée net au-dessus des onglets), au pas `layout::row_pitch`, tranche par tranche de haut
  en bas, chaque ligne suivie de sa valeur peinte par l'élément de Prusa (T135 ; un seul bloc `style-debut` déclaré) ; plus de 6 lignes : des titres de section
  (`MI_SECTION`) ; 6 lignes tiennent sans défiler (pas de 38). Le dialogue de choix a la même forme : flèche dans
  l'en-tête (elle le ferme), pas de ligne « Retour », appui long = fermer, `layout::list_tall` (pas d'onglets).
- **Écran de mesure** (`page_calibrations_od3d.hpp`) : corps `measure_body(n)`, coupé en deux moitiés (`half(n, i)`) : les valeurs à
  gauche, la courbe dans son puits à droite. Note `draw_note` (n lignes au plus, coupées par la page), au milieu entre le corps et le
  pied. Pied **toujours plein** (`foot_button(foot, i)` : un bouton prend la rangée, deux ses moitiés, trois ses tiers), dans l'ordre :
  l'action (`primary`, qui devient « Annuler » `outline` pendant la mesure), une autre action (`raised`), le repli (`outline` :
  « Valeur Prusa », « Oublier », « Fermer »). `foot.next` : la suite logique (« Appliquer ») ; active, elle prend `primary` et
  « Démarrer » passe en `raised`. Une note à ton : le verdict seul sur la 1re ligne, en couleur, puis `'\n'`, le chiffre et le
  geste en texte doux. Pas encore mesuré : « Non mesuré » en toutes lettres, éteint (`unmeasured`) ; « -- » seulement dans un
  tableau ou pour une lecture qui attend. Un puits vide dit à quoi sert la mesure (`well`). Une mesure longue : « 45 %, reste ~6 min » (`minutes_to_go()`, durée de `calib_registry`).
  Exemples : `draw_foot`, `draw_damping`.
- **Guide** (stylo) : le schéma à gauche (4 parts sur 9), où la couleur montre la pièce dont parle la phrase et la flèche le geste, le
  reste en gris ; à droite l'icône, le titre et la consigne, au milieu de la hauteur, une phrase par ligne quand elle y tient (`stylo_page::even`) ; pied
  `h_button_l`, « Arrêter » toujours à la même place, dans le troisième tiers ; sous lui le bandeau d'étapes, ou, hors d'un travail, le
  pied tout en bas.
- **Trois panneaux** (moteurs du MMU, musique) : `layout::row(style::page, 3, i)`, une rangée de boutons `h_button_s`.
- **Grille** (Réglages, catégories) : `layout::cell(style::page, cols, rows, i)`. Les thèmes : `themes_tile(i, n)`, de 1 × 2 à 3 × 4 cases
  selon leur nombre, sans trou au bout de la dernière rangée.
- **Pied à actions** (avant l'impression, températures) : `layout::footer` ou `bottom(page, h_button_l)`,
  l'action principale à gauche.
- **Blocs de l'écran Impression** (17/12) : deux rangées de trois, `printing_button(tag)`, 152 × 40 ; l'icône dans sa tuile,
  un mot (deux lignes de 96 points au plus) ou un mot et sa valeur. `bandeau_od3d.py verifier` le contrôle dans
  les 7 langues. « Arrêter » reste dans le coin, loin de Pause et du bandeau.

## 8. Le contrôle en CI (`utils/od3d/controle_style.py`)

Une page (`page_*_od3d.*`) et un écran migré (son `.cpp` contient `PageScreen`) ont **C1 à C4 à zéro** hors exceptions
déclarées :

| Règle | Refuse |
|---|---|
| C1 couleur | `Color::from_raw(`, `from_rgb(`, `COLOR_…`, littéral `0x` de 6 chiffres |
| C2 dessin direct | `display::…`, `ili9488_…`, `render_text_align(`, anciennes primitives sans Canvas |
| C3 cote | un entier ≥ 3 sur une ligne de géométrie (`Rect16`, `point_i16_t`, `.Left()`…, `radius`, déclaration d'un entier `w`, `h`, `x`, `y`, `gap`, `pad`…) ; permis : 0, 1, 2, un entier ≤ 12 (ou 100) collé à `*`, `/`, `%`, les poids de `share`, les nombres ≤ 12 passés à `column`, `row`, `cell`, `footer_button`, `note`, `body`, `text_line`, `n * style::char_w(…)` |
| C4 police | `Font::small`… , `width(Font`, `height(Font` |
| C5 gabarit | un écran sans `Header` ou sans `TabBar` ; un onglet en dur hors des racines (`ScreenHome`, `ScreenFiles`, `ScreenMMU`, `ScreenSettings`, et `ScreenPrinting`, qui remplace `ScreenFiles` pendant une impression) |
| C6 page pure | dans `page_*` : `#include` hors liste (`ui_od3d.hpp`, `canvas_od3d.hpp`, `style_od3d.hpp`, `layout_od3d.hpp`, `spool_draw.hpp`, `text_od3d.hpp`, `island_face_od3d.hpp`, `print_info_od3d.hpp`, `page_*_od3d.hpp`, `<img_resources.hpp>`, std), `_(`, `snprintf`, Marlin, réglages, `window_t`, `ticks_ms`, `static` non `constexpr` |

Exceptions, toujours écrites : `// style: <raison>` en fin de ligne (une teinte de bobine d'exemple) ; un bloc
`// style-debut: <raison>` … `// style-fin` pour un dessin propre (courbe, vignette, plan) : C2 et C3 n'y comptent pas,
C1 et C4 toujours. Chaque exception est comptée dans `utils/od3d/controle_style_base.txt` (`… ecrire`, à commiter).
Avant de pousser : `python3 utils/od3d/controle_style.py verifier`. Depuis le nettoyage B7 (T108), la base ne contient
plus que des exceptions déclarées (fenêtres directes, valeurs des éléments de Prusa, ancien dessin encore appelé, chacun
avec sa raison) ; le choix du thème en est sorti (T109 : `page_themes_od3d.*`, `screen_themes_od3d.*`) : un écart
nouveau se voit tout de suite.

## 9. Le banc d'images (`tests/unit/feature/od3d/banc/`)

- Une page de famille : `tests/unit/feature/od3d/banc/pages_<famille>.cpp`, pris tel quel (glob ; exemple :
  `pages_reglages.cpp`, l'onglet Réglages, les listes et la feuille de valeur) :
  `banc::page("reglages", draw_settings, exemple_reglages());`. Elle est rendue dans Classique, Légende et Ferrari, en
  français (le `.po` du dépôt), et vérifiée : 20 redessins partiels = dessin complet, bandes de 1, 2 et 6 lignes, tas
  plein, tas court (`Frame` de 3 Ko), les mêmes redessins avec des textes trop longs (~150 octets : un composant ne
  peint jamais hors de son rectangle, même quand son texte n'y tient pas), **contraste 4,5:1** de chaque texte actif
  (3:1 en gras sur l'accent), coût, **marges** : `<page>.marges.txt` liste ce qui est trop près d'un bord ou d'un voisin, ou pas au
  milieu (tout le banc, le pire d'abord : `sort -n classique/*.marges.txt`) ; l'essai échoue, sauf une exception écrite avec sa
  raison (`wanted`) et les familles pas encore reprises (`to_redo`, à vider), dans `marges_test.cpp`. Un composant : une planche,
  `banc::Planche p("nom"); p.cell("légende", w, h, [](ui::Canvas &c, Rect16 r) { … });` (sur les deux fonds, et une case
  ne peint pas hors de son rectangle + 2 px).
- Sur le Mac : `python utils/build_tests.py` n'est pas possible ; un lanceur clang (hors dépôt) compile le banc et
  `utils/od3d/banc_images.py <dossier> <sortie>` fait les PNG. En CI : l'artefact `banc-images` (`index.html`,
  `contrastes.txt`, `cout.txt`) : `gh run download <id> -R OneDrop3D/Prusa-Firmware-Buddy -n banc-images -D <dossier>`.
- **Regarder** les images (outil Read sur les PNG), les comparer à la maquette
  (`~/Desktop/Prusa Firmware/maquettes/refonte/captures/`).

## 10. Migrer un écran (règle 6 du §7.0 du plan), dans cet ordre

1. Écrire `page_<nom>_od3d.hpp/.cpp` : le modèle (`ui::Chrome chrome;` d'abord, puis des `ui::Text`, des nombres, des
   `spool::Look`), un `enum Tag` des cibles, les rectangles par `layout::`, la fonction de dessin. Copier la forme de
   `page_demo_od3d.cpp`.
2. Écrire son modèle d'exemple et sa page dans `tests/unit/feature/od3d/banc/pages_<famille>.cpp` ; pousser ;
   **regarder l'image** ; `contrastes.txt` sans texte actif.
3. Seulement alors l'écran : `PageScreen`, les `ui::Zone` (dans l'ordre de la molette : en-tête, contenu, onglets),
   le remplissage du modèle au LOOP avec `mark()` de ce qui change, les clics.
4. Garder en fenêtres directes les dessins propres (bloc `// style-debut`).
5. Supprimer de l'écran les classes locales devenues inutiles. Les classes partagées de l'ancien dessin qui restent
   (`draw_whole`, `GapFrame`…) ont encore un appelant : `doc/od3d/DESIGN.md` § 0.

Un texte à couper en lignes : `ui::paragraph`, `ui::note`, `ui::sheet` le font au dessin. Un écran qui doit compter les
lignes (hauteur de sa note) coupe son tampon par `text::wrap(tampon, colonnes, lignes_max)` (`text_od3d.hpp`, la même
coupure, `text::next_line`) : plus de copie locale (`measure::wrap`, `print_info::wrap_lines` et le `wrap` des
calibrations sont partis).

Il manque un composant, une variante, un jeton : ne pas l'inventer dans l'écran ; l'écrire dans le rapport (« demande au
socle ») et le dessiner en attendant dans la page par le Canvas, dans un bloc `// style-debut: en attente du socle`.

## 11. Pièges

- `Frame::chars()` : le texte est copié dans le bloc du dessin, sans limite de longueur, et y reste jusqu'à la fin du
  dessin. Le bloc plein ou absent (tas trop bas) : il passe par un tampon de 160 octets, coupé à 159 octets à la fin
  d'un caractère, valable jusqu'au prochain `chars()` ; un composant dessine donc un texte avant de lire le suivant
  (`ui::label` le fait). Le banc vérifie « tas plein = mêmes points » : un texte de plus de 159 octets dans une page y
  échouerait (aucun aujourd'hui).
- Pile de l'interface (6 Ko) : un composant ne met pas de tampon sur la pile (pas de copie d'un texte : « ... » est
  écrit à côté du texte coupé) ; le décodeur des icônes est dans le bloc du dessin (`Frame::Work`, 520 o). Un tableau
  de rects n'est jamais sur la pile pendant un flux : `PageScreen::draw_outside` et `paint_rows` (`draw_whole`, la
  liste d'un menu de Prusa peinte à part) ne sont pas en ligne et rendent leurs tableaux avant la page ou la liste.
- Une couleur clé (`glass`, `glass_focus`, `canvas`, `screen`, `tab_bar`) passée au Canvas montre ce qu'elle montre
  (l'illustration sous la carte, le dégradé) : c'est ainsi que `Look::card` fait du verre sur l'accueil.
- L'accent comme couleur de texte n'atteint pas toujours 4,5:1 sur le relief (`secondary`) : un état « chargé » sur une
  carte en relief s'écrit en texte fort, l'anneau et le repère portent l'accent.
- Les textes d'exemple en français : seulement des caractères de nos lettres (pas de « … », « – »,
  « » » hors des `.po`).
- Les tests se compilent comme une MINI : jamais `Font::large` dans le socle.
