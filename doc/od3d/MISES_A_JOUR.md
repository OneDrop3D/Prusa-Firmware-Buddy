# Mettre à jour le firmware OneDrop3D

Ce document explique comment reprendre une nouvelle version de Prusa, réunir nos branches et publier une version, sans rien casser.
Il sert aux personnes comme aux agents. Le dessin de l'interface est décrit dans [DESIGN.md](DESIGN.md).

## 1. Le dépôt en bref

| Élément | Rôle |
|---|---|
| `od3d/main` | La pile publiée. On la fait avancer **sans jamais la forcer**, et sa CI ne doit pas être annulée : elle remplit les caches (ccache, dépendances) que lisent toutes les branches. |
| `od3d/integ-N` | Une version en préparation, où l'on réunit les branches d'un lot. |
| `od3d/<sujet>` | Une fonction ou une correction, une branche par sujet. |
| Tag `od3d-<version Prusa>.N` | Publie une release (par exemple `od3d-9.1.0.45`). N continue d'une version de Prusa à l'autre. |
| `.github/workflows/od3d.yml` | Contrôles (traductions, `fprintf`, menus), tests unitaires de Prusa et les nôtres, firmware `coreone`, `coreonel`, `coreone_indx` et `coreonel_indx`, puis la release sur un tag. |

L'imprimante affiche la version `9.1.0+<build>.OD3D.N`. Le numéro de build compte les commits : il faut donc un historique complet. Ne jamais faire de clone superficiel qu'on réécrit, et ne jamais réécrire le commit le plus ancien d'un clone superficiel : git en ferait un commit racine.

## 2. Reprendre une nouvelle version de Prusa

Depuis la 9.1.0 (08/12/2026), on **fusionne le tag de Prusa** (`git merge`), au lieu de recopier ses commits un par un.

1. **Lire les notes de version** (`gh api repos/prusa3d/Prusa-Firmware-Buddy/releases`), et noter :
   - pour quelles imprimantes la version est publiée : la 9.1.0 ne l'était que pour les INDX ;
   - ce qui touche nos fonctions : menus, lumières, veille, prise d'origine, chargement du filament, MMU, config_store.
2. **Préparer la branche** :
   ```sh
   git remote add prusa https://github.com/prusa3d/Prusa-Firmware-Buddy.git   # une seule fois
   git fetch --filter=blob:none prusa tag vX.Y.Z
   git switch -c od3d/prusa-X.Y origin/od3d/main
   git merge --no-ff --no-commit vX.Y.Z
   ```
   Vérifier avant que le preset `coreone` existe toujours (`git show vX.Y.Z:utils/presets/presets.json`).
3. **Traductions** (`.pot` et les 8 `.po`) : ne jamais les résoudre à la main.
   ```sh
   B=$(git merge-base HEAD vX.Y.Z)
   for l in pot cs de es fr it ja pl uk; do python utils/od3d/fusion_po_prusa.py $B HEAD vX.Y.Z $l; done
   git add src/lang
   python utils/od3d/traductions_od3d.py etat       # doit donner 0
   python utils/od3d/traductions_od3d.py controle   # 0 erreur
   ```
   Le script garde le texte de Prusa, nos corrections du français que Prusa n'a pas touchées, et nos textes à nous. Il refuse un doublon (un msgid en double casse la compilation).
   Pour la 9.1.0, il a donné exactement le résultat vérifié à la main.
4. **C++ : lire chaque zone en conflit des deux côtés.** Ne jamais résoudre automatiquement du C++.
   - Quand notre côté n'était qu'un correctif de Prusa repris plus tôt (pile USB, OTP, OpenPrintTag…), prendre le côté de Prusa.
   - Quand notre côté est un crochet OneDrop3D, le garder et l'adapter à la nouvelle API de Prusa. En 9.1, par exemple : la palette de glyphes par ligne de texte, `buddy::LightDimmer`, le menu `ScreenMenuPrinterFunctions`.
   - Compter les accolades. Une accolade de trop a déjà fermé un `switch`.
5. `version.txt` = la version de Prusa.
6. **Vérifier ce que Prusa a changé autour de nous** :
   - ses nouveaux menus doivent être accessibles dans notre interface (Réglages, Paramètres) ;
   - ses nouveaux réglages ne doivent pas se battre avec les nôtres. Exemple en 9.1 : l'atténuation de l'écran contre notre veille ; la veille ne doit pas écrire la luminosité de l'utilisateur ;
   - nos crochets dans son code doivent toujours être appelés.
   - Fichiers de Prusa que nous touchons : `git diff --stat vX.Y.Z HEAD -- src lib include ':!src/feature/od3d' ':!src/gui/od3d'`.
7. **Place** : relever, dans le journal de compilation de chaque imprimante :
   - la flash et la RAM (lignes `FLASH:` et `RAM:`) ;
   - le config_store (contrôle `od3d_config_store_used_limit`, limite de 2 550 octets sur la CORE One).
   Nos réglages sont dans `od3d_store()`, dans un fichier de la flash externe, et ne comptent pas dans cette limite.
8. Pousser la branche, attendre la CI verte, puis tester sur la machine (voir §4).

## 3. Réunir nos branches dans une version

```sh
git switch -c od3d/integ-N origin/od3d/<base>
git merge --no-ff --no-commit origin/od3d/<branche>
# .po en conflit :
B=$(git merge-base HEAD origin/od3d/<branche>)
for l in cs de es fr it pl; do python utils/od3d/fusion_po_branches.py src/lang/po/$l/Prusa-Firmware-Buddy_$l.po $B origin/od3d/<branche>; done
git add src/lang && python utils/od3d/traductions_od3d.py etat && python utils/od3d/traductions_od3d.py controle
```

`fusion_po_branches.py` garde la forme du fichier. `polib.save()` reformate tout le fichier : à éviter, car le diff devient illisible.

- **Listes CMake et tests** : garder les deux côtés.
- **Un fichier supprimé d'un côté et modifié de l'autre** : décider qui a raison. Par exemple, les courroies ont été retirées le 08/12 : la suppression gagne.
- **Menus** : si deux branches rangent le même menu, réunir à la main et vérifier qu'aucun élément ne disparaît.
- **Couleurs** : depuis les thèmes, `style::accent` et les autres couleurs du thème sont des références lues au moment du dessin. Une branche plus ancienne qui écrit `constexpr Color x = style::accent;` ne compile plus : remplacer par `const Color &`.

## 4. Vérifier puis publier

1. Récupérer les artefacts de la CI et comparer leur sha256 au `digest` de GitHub.
   Piège : `gh release download` a déjà tronqué des fichiers sans erreur.
2. Lire l'en-tête du `.bbf`. Les 64 premiers octets sont la signature, les 32 suivants le sha256. Puis, en petit-boutiste :
   - la longueur (4 o) ;
   - la version (3 o) ;
   - le build (2 o) ;
   - la pré-version (5 o, « OD3D ») ;
   - un octet ;
   - le type d'imprimante (7 = CORE One).
   Le build doit être plus récent que celui de la version officielle de Prusa, sinon l'imprimante refuse le fichier sans l'appui sur la molette.
3. Copier le `.bbf` dans `~/Desktop/Prusa Firmware/builds-<nom>/` : la CORE One à la racine, les autres imprimantes dans `autres-imprimantes/`.
4. Écrire la fiche de test dans `ETAPES.md` (ce que ça fait, où, étapes, résultat attendu, retour arrière). Rien n'est « validé » sans l'essai de l'utilisateur sur sa machine.
5. **Publier, seulement quand l'utilisateur dit « publie »**. Pour une version normale, faire d'abord avancer `od3d/main` jusqu'à `od3d/integ-N`, sans forcer (`od3d/integ-N` doit descendre de `od3d/main`) ; un commit hors d'`od3d/main` sort en bêta. Puis, au choix :
   - **poser l'étiquette** `od3d-<version>.N` et la pousser : les quatre imprimantes ;
   - **lancer la chaîne à la main** sur la branche : `gh workflow run od3d.yml --ref <branche> -f version=od3d-<version>.N -f 'imprimantes=["coreone","coreonel"]'`. L'étiquette est créée à la publication, sur le commit compilé. Sans `imprimantes` : les quatre ; sans `version` : compiler seulement. Une imprimante non compilée ne reçoit rien de cette version, et le relais ne lui annonce plus aucune mise à jour jusqu'à la suivante qui la contient.
   Dans les deux cas, la CI de release joint nos `.bbf`, plus, pour chaque modèle compilé, le dernier firmware officiel de Prusa qui ne dépasse pas notre version (pour revenir en arrière). Vérifier les empreintes des fichiers de la release.
   Si un essai échoue sur un délai réseau de `bootstrap.py` : `gh run rerun <id> --failed`.

## 5. Règles et pièges

- **Compiler** : sur GitHub seulement, avec `-DDEVELOPMENT_ITEMS_ENABLED:BOOL=NO` (comme les versions de Prusa).
- **Version** : le suffixe court du `.bbf` est limité à 5 caractères.
- **Quota de GitHub** (5 000 requêtes/heure, partagé entre agents) : jamais `gh run watch`, `gh run view` toutes les 5 minutes au plus. Le reste du quota se lit avec `gh api rate_limit`.
- **Textes** : anglais dans le code, traduits en cs, de, es, fr, it, pl (`traductions_od3d.py ajouter`) : vouvoiement en français, tutoiement en espagnol et en italien (comme Prusa). Polices « latin + accents » : pas de japonais ni d'ukrainien dans nos versions.
- **Fichiers sur la clé** : pas de `fprintf` dans notre code, car newlib-nano y laisse les décimales vides. Utiliser `snprintf` ou `od3d::force_probe::csv_printf`.
- **Réglages** :
  - les nôtres vont dans `od3d_store()` (fichier `/system/od3d_reglages.bin`), jamais dans `config_store()` ;
  - exception : ce qui s'écrit pendant l'impression depuis la tâche Marlin (poids des bobines, filament chargé), car un effacement de la flash externe peut prendre ~0,4 s ;
  - aucun `set()` avant `od3d::store::init()`.
- **RAM** : le tas doit garder environ 32 Ko pour le TLS de Prusa Connect. Pas de gros tampon permanent.
- **Accéléromètre** : il ne se fixe sur la buse que le temps d'une calibration. Aucune fonction permanente ne doit compter sur lui.
- **Calibrations** : la version d'une entrée de `calib_registry_od3d.hpp` augmente quand ce que mesure le test change. Ne jamais renuméroter `Test` (indice enregistré).
- **Shell** : zsh lit `$H:refs/...` comme un modificateur, il faut écrire `"${H}:refs/..."`. zsh ne coupe pas non plus `set -- $a` en mots : utiliser bash pour ces boucles.
- **Accord de l'utilisateur** obligatoire pour :
  - publier (« publie ») ;
  - créer un dépôt ;
  - toucher au MMU réel ;
  - reconstruire OneDrop3D.

## 6. Où trouver quoi

| Quoi | Où |
|---|---|
| Notre code | `src/feature/od3d/` (logique, testée), `src/gui/od3d/` (écrans), `src/marlin_stubs/*_od3d.cpp` (G-codes M19xx/M20xx) |
| Tests | `tests/unit/feature/od3d/`, `tests/unit/persistent_stores/` |
| Scripts | `utils/od3d/` : traductions, fusion des `.po`, lecture des CSV de l'interface |
| Dessin et thèmes | [DESIGN.md](DESIGN.md) |
| Suivi et tests de l'utilisateur | `~/Desktop/Prusa Firmware/ETAPES.md` et `RESTE_A_FAIRE.md` (sur le Mac de l'utilisateur) |
