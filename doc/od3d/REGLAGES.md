# Organisation des Réglages (interface G)

Demande du 08/12/2026 : « refais complètement tous les paramètres, l'entièreté de l'organisation. Maintenant je veux des
blocs pour les paramètres, donc il faut des titres courts ».

## L'onglet Réglages

L'onglet Réglages (`od3d::ScreenSettings`, `src/gui/od3d/screen_settings_od3d.*`) affiche une grille de blocs :
- chaque bloc mesure 150 × 48 px (la carte Fichiers de l'accueil fait 128 × 48) ;
- 3 blocs par rangée, 4 rangées, sans défilement (`layout::settings_block`, testé dans `layout_od3d_test.cpp`).

Un bloc contient une icône, un titre court (10 caractères tiennent en gras, sinon le titre passe en petit) et une valeur
d'état de 12 caractères au plus. La molette passe d'un bloc à l'autre, puis à l'en-tête et aux onglets. L'appui long
ouvre les réglages expérimentaux de Prusa, comme son menu Réglages.

| Bloc (fr / msgid) | Valeur d'état | Ouvre |
|---|---|---|
| Calibrage / Tuning | « n à faire » ou « À jour » (calibrations essentielles) | `ScreenMenuFeatures` |
| Impression / Printing | Fonctions | `ScreenSetPrinting` |
| Filament | Préréglages | `ScreenSetFilament` |
| MMU (avec MMU) | Activé / Désactivé | `ScreenSetMMU` |
| Matériel / Hardware | Tête, buse | `ScreenMenuHardware` (Prusa) |
| Chambre / Chamber | Air, lumière | `ScreenSetChamber` |
| Écran / Display | le thème choisi | `ScreenSetDisplay` |
| Son / Sound | le mode sonore | `ScreenSetSound` |
| Réseau / Network | Wi-Fi, Ethernet ou Hors ligne | `ScreenMenuNetwork` (Prusa) |
| Langue / Language | la langue | `ScreenMenuLangAndTime` (Prusa) |
| Système / System | Diagnostic | `ScreenMenuSystem` (Prusa) |
| Info | la version (9.1.0) | `ScreenMenuInfo` (Prusa) |

## L'arbre complet (CORE One avec MMU3)

- **Calibrage** :
  - Calibration rapide ;
  - les calibrations essentielles avec leur état : pose de l'accéléromètre, vibrations des moteurs (phase stepping), ondulations des pièces (input shaper), chauffe de la buse (MPC, en mode MPC), longueur du tube du MMU ;
  - **Calibrations avancées** :
    - l'assistant complet, angles nets (PA) et débit maximal par bobine, accéléromètre disponible ;
    - les réglages du PA : le PA de l'imprimante prime, PA automatique, grand motif ;
    - limiter au débit mesuré ;
    - vitesses critiques, amortissement, ventilateurs, dilatation de la buse, accélération du filament, équerrage ;
    - les menus Input shaper et Phase stepping de Prusa (couper, revenir aux valeurs d'origine).
- **Impression** :
  - absorption du plateau, stabilisation de la buse ;
  - maillage gardé, refaire le maillage ;
  - température de la buse (dilatation, PID ou MPC) ;
  - ventilation anticipée, reprise propre, collisions ;
  - **Fonctions de l'imprimante** de Prusa : mode furtif, chargement automatique, rétraction, filament coincé, interruptions, contrôles et vérification du G-code, ventilateurs, collisions de Prusa.
- **Filament** : préréglages, capteurs de filament, préchauffer tout au changement, demander la couleur au chargement, OpenPrintTag.
- **MMU** : MMU activé, coupe-filament, relais de bobine, répartition des outils, matériel du MMU, MMU par l'USB avant, résultat du chargeur de démarrage.
- **Matériel** (menu de Prusa) :
  - tête d'impression en premier (diamètre et type de buse, chaussette) ;
  - type et variante d'imprimante, courroies 1.5GT, nettoyeur de buse (INDX) ;
  - le reste de ce que Prusa y met.
- **Chambre** : filtration, climat de la chambre, lumières (avec la luminosité et l'atténuation de l'écran), caméra.
- **Écran** : thème, luminosité et atténuation de l'écran, mode veille, pied de page, écran de progression, fermeture auto des menus, tri des fichiers, toucher.
- **Son** : mode sonore (le volume seulement sur les écrans ST7789, comme chez Prusa).
- **Réseau** (menu de Prusa) : interface, état, Wi-Fi, Ethernet, Prusa Connect, PrusaLink, et l'association de PrintForge.
- **Langue** (menu de Prusa) : langue, fuseau horaire, heure d'été, format de l'heure.
- **Système** (menu de Prusa) :
  - charger les réglages, chiffrement, réinitialisation d'usine ;
  - **Diagnostic** : vidage mémoire, journal, empreinte dans le QR, métriques, vitesse de l'écran, correctif du toucher, mesure de l'écran sur la clé.
- **Info** (menu de Prusa) : version, statistiques, capteurs…

## Ranger un nouveau réglage

1. Choisissez le bloc par sujet, pas par origine (Prusa ou OneDrop3D) :
   - ce qui agit pendant ou au départ d'une impression → Impression ;
   - une mesure ou une calibration → Calibrage. Si elle n'est pas essentielle (résultat non appliqué tout seul, ou trop longue), elle va dans Calibrations avancées ;
   - le filament en général → Filament ; ce qui est propre au MMU → MMU ;
   - l'apparence et l'écran → Écran ; les sons → Son ;
   - les outils de support (journaux, mesures pour le débogage) → Système › Diagnostic.
2. Quand un menu de Prusa forme déjà un sujet entier (Matériel, Réseau, Langue, Système, Info), le bloc l'ouvre tel quel. On y ajoute notre élément sous `#if HAS_OD3D_UI()` en touchant le moins possible au fichier de Prusa.
3. Pas de nouveau bloc tant que la grille a ses 12 places prises. Un 13e bloc obligerait à faire défiler la grille.
4. Les feuilles (interrupteurs, valeurs) restent des lignes d'une liste G : un titre court, puis l'explication en
   seconde ligne (« Titre\nExplication »). Les textes sont traduits dans les 7 langues (`utils/od3d/traductions_od3d.py`).
5. **Rien ne disparaît sans l'accord de l'utilisateur.** `utils/od3d/inventaire_reglages.txt` liste les 260 éléments que l'onglet atteignait le 08/12.
   - `python3 utils/od3d/inventaire_reglages.py verifier` (bloquant en CI) échoue si l'un d'eux n'est plus atteint.
   - Après un ajout voulu : `python3 utils/od3d/inventaire_reglages.py ecrire` met la liste à jour. Retirer une ligne revient à retirer un réglage.
   - Le script évalue les `#if` avec les options de la CORE One avec MMU3 (`OPTIONS` en tête du fichier).
