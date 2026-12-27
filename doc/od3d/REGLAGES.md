# Organisation des Réglages (interface G)

Demande du 08/12/2026 : « refais complètement tous les paramètres, l'entièreté de l'organisation. Maintenant je veux des
blocs pour les paramètres, donc il faut des titres courts ».

## L'onglet Réglages

L'onglet Réglages (`od3d::ScreenSettings`, `src/gui/od3d/screen_settings_od3d.*`) affiche une grille de blocs, dessinée
par le moteur par bandes d'un seul flux (page `page_settings_od3d.*`, T102 ; une cible `ui::Zone` par bloc) :
- chaque bloc mesure 149 × 50 ou 51 px (la carte Fichiers de l'accueil fait 128 × 48) ;
- 3 blocs par rangée, 4 rangées, sans défilement (`layout::cell(style::page, 3, 4, i)`, testé dans `layout_od3d_test.cpp`) ;
- sans MMU, 11 blocs : ceux qui suivent MMU remontent d'une case ;
- une question par bloc (27/12) : Matériel, qu'est-ce qui est monté ? Impression, que fait-elle en imprimant ? Sécurité, qu'est-ce
  qui l'arrête ? Système, l'appareil lui-même ? Info, sa version et ses mises à jour ;
- pendant une impression, tous les blocs s'ouvrent ; dans Matériel et Système, les lignes qui ne doivent pas changer sont éteintes.

Un bloc contient une icône, un titre court (10 caractères tiennent en gras, sinon le titre passe en petit) et une valeur
d'état de 12 caractères au plus. La molette passe d'un bloc à l'autre, puis à l'en-tête et aux onglets. L'appui long
ouvre les réglages expérimentaux de Prusa, comme son menu Réglages.

| Bloc (fr / msgid) | Valeur d'état | Ouvre |
|---|---|---|
| Calibration / Tuning | « n à faire » ou « À jour » (calibrations essentielles) | `ScreenMenuFeatures` |
| Impression / Print jobs | Départ, buse | `ScreenSetPrinting` |
| Filament | Matières | `ScreenSetFilament` |
| MMU (avec MMU) | Activé / Désactivé | `ScreenMenuMMUSettings` (« Réglages MMU », la page de l'Atelier) |
| Matériel / Hardware | Tête, plaque | `ScreenSetHardware` |
| Sécurité / Safety | Chocs, porte | `ScreenSetSafety` |
| Chambre / Chamber | Air, lumière | `ScreenSetChamber` |
| Écran / Display | le thème choisi | `ScreenSetDisplay` |
| Son / Sound | le mode sonore | `ScreenSetSound` |
| Réseau / Network | Wi-Fi, Ethernet ou Hors ligne | `ScreenMenuNetwork` (Prusa) |
| Système / System | la langue | `ScreenSetSystem` |
| Info | « À installer » (une version trouvée) ou la version (9.2.1.58) | `ScreenMenuInfo` (Prusa) |

## Les listes ouvertes par un bloc

Retour du 08/12 au soir : « les sous-catégories des paramètres peuvent être mieux faites », « le sound design n'est pas clair ».
Toutes les listes ont la même forme (`menu_od3d.*`, gabarit « liste » de `doc/od3d/STYLE.md` §7, T102), celles de
Prusa comprises : chaque liste est recomposée par le moteur par bandes (`ui::list`), d'un seul flux, puis chaque élément de
Prusa peint sa valeur à droite de sa ligne. La molette ne recompose que la ligne quittée et la ligne atteinte.
- **Titres de section** (`MI_SECTION<N_("…")>`, avant les lignes qu'ils regroupent) : en gras, gris clair, sans filet
  (choix de l'utilisateur du 11/12), collés à la carte qu'ils annoncent, la place libre au-dessus d'eux. Ni la molette ni
  le doigt ne s'y arrêtent (`MenuWithSections::is_item_focusable`) ; quand la molette remonte sur la 1re ligne d'un
  groupe, son titre reste visible. **Une liste de plus de 6 lignes a des titres de section.**
- **Une carte par groupe** : coins arrondis en haut et en bas de chaque groupe, traits de séparation entre les lignes.
- **Notes** (`MI_NOTE<N_("…")>`) : une phrase d'aide ou un avertissement (icône jaune), sur une ou deux lignes de
  44 caractères au plus, pas sélectionnable.
- **Lignes** : titre court à gauche, valeur à droite ; la 2e ligne d'explication reste là où elle évite une erreur. Pour un
  interrupteur, elle dit à quoi il sert, pas ce qui se passe quand il est coupé (22/12).
- **Ligne éteinte** : sa raison remplace l'explication, sans qu'on la touche (`enable_or_say`, `lock_while_printing` ;
  `turn_on_above` quand elle dépend d'un interrupteur placé au-dessus dans la même liste).
- **Icônes** : une icône à elle, qui distingue la ligne. Une liste dont plus de la moitié des lignes n'en ont pas est
  dessinée sans tuiles : le même engrenage partout n'aide pas (`menu_od3d.cpp`).
- **Pages courtes** : une liste qui tient entière au pas de 38 px ou plus ne défile pas et remplit l'écran
  (`layout::row_pitch` : 6 lignes à 38 px, 5 à 45, 4 à 57, 3 et moins à 60 ; sinon 42 px et la liste défile). La règle
  vaut pour toutes les listes, celles de Prusa comprises.
- **Valeurs à droite** : en gris (`style::text_muted`), la valeur en cours de réglage dans l'accent du thème.
- **Revenir** : la flèche de l'en-tête, le balayage et l'appui long ferment la liste ; la ligne « Retour » de Prusa est
  cachée.
- **Ligne à choix** (une liste de Prusa qui ouvre ses choix, le plateau d'« Avant l'impression ») : le dialogue de choix
  a la même forme (en-tête avec la flèche, qui le ferme ; pas de ligne « Retour » ; l'appui long le ferme aussi ; lignes
  étirées ; la liste descend jusqu'en bas de l'écran, sans onglets).
- **Régler une valeur** (une ligne à nombre touchée) : la grande feuille de l'éditeur (`ValueEditor`,
  `page_value_editor_od3d.*`) : « - » et « + » grisés en butée ; clic ou OK = garder, appui long, balayage, Annuler ou
  un toucher au-dessus de la feuille = annuler.

Les titres et notes sont du texte : l'inventaire (`inventaire_reglages.py`) les ignore.

## L'arbre complet (CORE One avec MMU3)

Les titres de section sont entre crochets.


- **Calibration** :
  - [Essentielles] Calibration rapide ;
  - les calibrations essentielles avec leur état : pose de l'accéléromètre, vibration des moteurs (phase stepping), ondulation des pièces (input shaper), chauffe de la buse (MPC, en mode MPC), longueur du tube du MMU ;
  - [Avancées] **Autres calibrations** :
    - [Mesures] l'assistant complet, avance PA par bobine, accéléromètre disponible ;
    - [Avance PA (angles nets)] utiliser l'avance PA mesurée, avance PA automatique, grand motif ;
    - [Machine] vitesses critiques, amortissement, ventilateurs, dilatation de la buse, accélération du filament, équerrage ;
    - [Fonctions de Prusa] ondulation des pièces (menu Input shaper de Prusa), vibration des moteurs (son menu Phase stepping) : couper, revenir aux valeurs d'origine.
- **Impression** :
  - [Au départ] attente du plateau, attente de la buse, mesure du plateau gardée, la refaire ;
  - [Pendant l'impression] **température de la buse** ([Régulation] PID ou MPC, calibration du MPC ; [Débit] chauffe selon le débit, seuil, hausse maximale, hausse ; [Dilatation] compensation, correction, mesure de la dilatation), ventilation anticipée, reprise propre ;
  - [Vitesse et bruit] mode furtif, et **Limites de vitesse** (T228, CORE One seulement), 3 niveaux : Normal (Prusa), 350 mm/s et 10 000 mm/s², au départ ; Un peu débridé, 450 et 15 000 ; Personne n'y croit, 600 et 25 000, après un avertissement. Un niveau est un plafond (`speed_limits_od3d.hpp`) : un fichier qui ne demande pas plus que Prusa n'accélère pas ;
- **Filament** : [Matières] préréglages ([Buse], [Plateau], [Chambre] : chaque valeur et sa case « Prioritaire sur le fichier » — règles dans `preset_priority_math_od3d.hpp` ; rétablir la valeur de Prusa), OpenPrintTag ; [Chargement et capteurs] capteurs de filament, chargement automatique, préchauffer tout au changement, demander la couleur au chargement, réaction en fin de filament, rétraction automatique et avant de nettoyer la buse.
- **MMU** : [Fonctionnement] MMU activé, coupe-filament, relais de bobine, répartition des outils ; [Matériel] matériel du MMU, MMU par l'USB avant, résultat du chargeur de démarrage.
- **Matériel** :
  - [Machine] tête d'impression en premier (diamètre et type de buse, chaussette), modèle, courroies 1.5GT, joints de dilatation, volets, tube du MMU, calibration précise de la prise d'origine : les lignes du menu de Prusa, éteintes pendant une impression ;
  - [Accessoires] **plaque** (celle qui est posée ; hauteur de la première couche ; températures des plaques froides), **essuyeur de buse** (T226 : type, toutes les N couches, sa place réglée pas à pas, essuyage ; la case « Brosse Prusa » de Prusa est son type « Brosse Prusa »), **bac de purge** (27/12, CORE One seulement : posé, place en X, recul du filament), porte-stylo monté, impressions 3D avec le porte-stylo (B1 du 13/12 : Oui au départ ; Non, une impression 3D est refusée tant que le porte-stylo est déclaré monté).
- **Sécurité** : [Pendant l'impression] collisions, chocs de Prusa et leur sensibilité, filament coincé, capteur de porte, ventilateurs ; [Avant l'impression] compatibilité du fichier, fichier abîmé. Ce sont les lignes du menu « Fonctions de l'imprimante » de Prusa, que « Ajuster » ouvre toujours entier pendant une impression.
- **Chambre** : [Air] filtration, refroidir la pièce (ventilateurs de l'enceinte après l'impression, jusqu'à 45 °C), **climat de la chambre** ([Recettes] recettes par matière ([Matières], [Mes filaments]), chambre par filament ; [Descente douce] état, palier, durée d'un palier, jusqu'à, démarrer) ; [Lumières et caméra] lumières (avec la luminosité et l'assombrissement de l'écran, et les animations de la barre sous l'écran), caméra.
- **Écran** :
  - [Apparence] thème, luminosité et atténuation de l'écran ;
  - [Utilisation] **mode veille** ([Quand] veille, délai ; [Ce qui s'endort] écran, lumière, chauffes et leur délai, moteurs, maintien de Z, ventilateurs ; [Maintenant] mettre en veille maintenant), fermeture auto des menus, toucher (PAGES-9, 20/12 : « Print Progress Screen » et « Sort Files » de Prusa retirés, nos écrans ne les lisent pas ; leurs valeurs restent enregistrées) ;
  - [Image de démarrage] une phrase d'aide (préparer OD3D_IMG.QOI avec le convertisseur, le copier à la racine de la clé), importer depuis la clé USB, voir, image d'origine. Rangée sous Son jusqu'au 08/12 au soir.
- **Son**, sur un seul niveau (« Démarrage et sons » n'existe plus) :
  - un bandeau jaune en haut en mode Silencieux : il coupe aussi les sons de l'interface ;
  - [Alertes de l'imprimante] le mode sonore de Prusa (le volume seulement sur les écrans ST7789, comme chez Prusa), et dessous ce qu'il fait, d'après `sound.cpp` :
    - Silencieux : aucun bip, sauf les erreurs graves (`critical_alert` est forcé) ;
    - Une fois : chaque alerte sonne une seule fois ;
    - Fort : les alertes sonnent jusqu'à la réponse (`waiting_beep` toutes les 2 s) ;
    - Fort + tics (« Assist ») : comme Fort, et un tic à chaque cran de la molette ;
  - [Interface] sons de l'interface (Coupés, Faible, Normal), clic au toucher ;
  - [Écouter les sons] une ligne par son, qui le joue : démarrage, confirmation, retour, erreur, alerte, impression terminée, calibration réussie (`ui_sounds::preview` : même coupés ou en Silencieux, au niveau Faible s'ils sont coupés).

  L'écran est refait quand le mode sonore change, pour la phrase et le bandeau.
- **Réseau** (menu de Prusa) : connexion utilisée, état (l'adresse affichée), Wi-Fi, Ethernet, Prusa Connect, PrusaLink, et l'association de PrintForge.
- **Système** :
  - langue et heure (menu de Prusa) : langue, fuseau horaire, heure d'été, format de l'heure ;
  - charger les réglages ;
  - **Diagnostic** : [Journaux et rapports] rapport de plantage, journal, empreinte dans le QR, métriques ; [Écran] vitesse de l'écran, correctif du toucher, mesure de l'écran sur la clé, essai de l'affichage (T101 : les 7 pages du moteur par bandes et leur temps de dessin).
  - chiffrement, remise à zéro (usine).
- **Info** (menu de Prusa) : **mise à jour** (chercher ou installer maintenant, et la version installée ; automatique ou non ; versions bêta), statistiques, réseau, capteurs, versions. L'aide de Prusa à la mise à jour, un tutoriel, n'y est plus (27/12).

## Ranger un nouveau réglage

1. Choisissez le bloc par sujet, pas par origine (Prusa ou OneDrop3D) :
   - ce qui est monté sur l'imprimante → Matériel ; ce qu'elle fait au départ ou pendant une impression → Impression ; ce qui l'arrête ou refuse le fichier → Sécurité ;
   - une mesure ou une calibration → Calibration. Si elle n'est pas essentielle (résultat non appliqué tout seul, ou trop longue), elle va dans Autres calibrations ;
   - le filament en général → Filament ; ce qui est propre au MMU → MMU ;
   - l'apparence et l'écran → Écran ; les sons → Son ;
   - les outils de support (journaux, mesures pour le débogage) → Système › Diagnostic.
2. Quand un menu de Prusa forme déjà un sujet entier (Réseau, Info), le bloc l'ouvre tel quel. On y ajoute notre élément sous `#if HAS_OD3D_UI()` en touchant le moins possible au fichier de Prusa.
3. Pas de nouveau bloc tant que la grille a ses 12 places prises. Un 13e bloc obligerait à faire défiler la grille.
4. Les feuilles (interrupteurs, valeurs) restent des lignes d'une liste G : un titre court, puis une explication en
   seconde ligne (« Titre\nExplication ») seulement si elle évite une erreur. La ligne va sous le titre de section de son
   sujet ; un nouveau groupe a son titre (`MI_SECTION`). Les textes sont traduits dans les 7 langues
   (`utils/od3d/traductions_od3d.py`).
5. **Rien ne disparaît sans l'accord de l'utilisateur.** `utils/od3d/inventaire_reglages.txt` liste les 297 éléments que l'onglet atteint (22/12).
   - `python3 utils/od3d/inventaire_reglages.py verifier` (bloquant en CI) échoue si l'un d'eux n'est plus atteint.
   - Après un ajout voulu : `python3 utils/od3d/inventaire_reglages.py ecrire` met la liste à jour. Retirer une ligne revient à retirer un réglage.
   - Retraits voulus par l'utilisateur : « Pied de page » de Prusa (`MI_FOOTER_SETTINGS`, Écran › Utilisation), le 09/12 (T95, « pied de page ça sert plus à rien, tu peux l'enlever ») : l'interface G ne l'affiche pas. Il reste seulement dans des écrans de Prusa rares (reprise après collision de Prusa, impression par un hôte USB, premier calque de l'autotest), avec les éléments choisis avant ce retrait.
   - Le script évalue les `#if` avec les options de la CORE One avec MMU3 (`OPTIONS` en tête du fichier).
