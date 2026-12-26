# Reprendre une version de Prusa, pas à pas

Ce document dit comment fusionner une nouvelle version de Prusa dans OneDrop3D.
Il suit ce qui a été fait pour la 9.1.0, le 08/12/2026.
Il détaille le §2 de [MISES_A_JOUR.md](MISES_A_JOUR.md). La publication est au §4 de ce même document.
`vX.Y.Z` est la nouvelle étiquette de Prusa. `od3d/integ-N` est notre dernière intégration.

## 1. Ce qui a été fait pour la 9.1.0

- Branche `od3d/prusa-9.1`, partie de `od3d/integ-47` (9cc7aac38).
- `git merge` de l'étiquette `v9.1.0` : commit 9c155e3f4, « Fusion de Prusa v9.1.0 ».
- La base commune était un vieux commit de Prusa (3b2ef06e8). Avant, on recopiait ses commits un par un.
- D'où 2 964 fichiers dans la fusion et beaucoup de conflits.
- Traductions (`.pot` et 8 `.po`) : fusionnées par `fusion_po_prusa.py`. Aucun doublon.
- Pile USB, OTP, OpenPrintTag, `puppy_task`, pause, `printer_state`, `warning_type` : côté Prusa. Les nôtres n'étaient que des correctifs de la 8.0.2, repris par la 9.1.
- `M1977` : le nôtre, posé sur le mode « U » de Prusa.
- Lumières : notre veille adaptée à `buddy::LightDimmer`, la nouvelle atténuation de Prusa.
- `README.md` : le nôtre. `version.txt` : `9.1.0`.
- `.github/workflows/od3d.yml` : étiquettes `od3d-9.1.0.N`, firmware officiel joint par modèle.
- Puis deux commits de reprise :
  - f08483f60 : `lib/Prusa-Error-Codes` de Prusa (nos deux « subrepo pull » doublaient un code d'erreur), menu « Fonctions de l'imprimante » rangé dans nos Réglages, veille et toucher ;
  - 9acacb0c5 : compilation (palette de glyphes par ligne de texte, menus renommés par Prusa).
- Intégrée dans `od3d/integ-48`, publiée en bêta `od3d-9.1.0.45` (étiquette hors d'`od3d/main`).

À savoir : `v9.1.0` est maintenant dans notre historique.
Si la nouvelle étiquette descend de `v9.1.0`, la fusion ne portera que sur ce que Prusa a changé depuis.
Le vérifier : `git merge-base --is-ancestor v9.1.0 vX.Y.Z && echo oui`.

## 2. Préparer

1. Lire les notes de version : `gh api repos/prusa3d/Prusa-Firmware-Buddy/releases`.
2. Noter les imprimantes visées. La 9.1.0 ne visait que les INDX.
3. Noter ce qui touche nos fonctions : menus, lumières, veille, prise d'origine, filament, MMU, `config_store`.
4. Récupérer l'étiquette : `git fetch --filter=blob:none prusa tag vX.Y.Z`.
5. Vérifier que la CORE One existe encore : `git show vX.Y.Z:utils/presets/presets.json | grep coreone`.
6. Voir ce que Prusa a changé dans les fichiers que nous touchons (les conflits viendront de là) :
   `git diff --stat v9.1.0 vX.Y.Z -- $(awk -F'\t' '!/^#/{print $4}' doc/od3d/surface_prusa.txt)`
7. Compter nos marques dans ces fichiers, pour comparer après la fusion :
   `git grep -c OneDrop3D HEAD -- $(awk -F'\t' '!/^#/{print $4}' doc/od3d/surface_prusa.txt) | awk -F: '{s+=$NF} END {print s}'`
8. Créer la branche : `git switch -c od3d/prusa-X.Y origin/od3d/integ-N`.

## 3. Fusionner

1. `git merge --no-ff --no-commit vX.Y.Z`
2. `git status` : la liste des conflits.
3. Traductions, jamais à la main :
   ```sh
   B=$(git merge-base HEAD vX.Y.Z)
   for l in pot cs de es fr it ja pl uk; do python utils/od3d/fusion_po_prusa.py $B HEAD vX.Y.Z $l; done
   git add src/lang
   ```
4. Le script garde le texte de Prusa, nos corrections que Prusa n'a pas touchées et nos textes. Il refuse un doublon.
5. C++ : lire chaque conflit des deux côtés. Jamais de résolution automatique (`-X ours`, `--theirs`, outil de fusion).
6. Notre côté n'est qu'un correctif de Prusa repris plus tôt : prendre le côté de Prusa.
7. Notre côté est un crochet OneDrop3D : le garder, et l'adapter à la nouvelle API de Prusa.
8. Compter les accolades. Une accolade de trop a déjà fermé un `switch`.
9. Sous-dépôts (`lib/Prusa-Error-Codes`) : prendre la version de Prusa, puis remettre `InFlash` dans
   `generate_buddy_headers.py` (sans lui, le texte d'une erreur fatale serait illisible ; l'essai `fatal_texts_od3d_test` le dit).
10. `README.md` : le nôtre. `version.txt` : la version de Prusa.
11. Commit : « Fusion de Prusa vX.Y.Z (…) ». Lister chaque conflit et le choix fait, comme 9c155e3f4.
12. La suite, en commits séparés « X.Y : … », comme f08483f60 et 9acacb0c5.

## 4. Contrôler sur le Mac (sans compiler)

1. `python utils/od3d/traductions_od3d.py etat` : 0 partout.
2. `python utils/od3d/traductions_od3d.py controle` : 0 erreur.
3. `python3 utils/od3d/inventaire_reglages.py verifier` : aucun réglage perdu.
4. Un nouveau menu de Prusa doit être atteint depuis nos Réglages. En 9.1 : « Fonctions de l'imprimante ».
5. Après un ajout voulu au menu : `inventaire_reglages.py ecrire`, et le commit le montre.
6. `python3 utils/od3d/check_window_events.py` : chaque menu de Prusa relaie encore ses événements à sa base (BUG-2).
7. Refaire le compte du §2.7 : même total de marques `OneDrop3D`. S'il en manque, trouver le crochet perdu (ou repris par Prusa).
8. `python3 utils/od3d/surface_prusa.py ecrire vX.Y.Z` : la liste se compare maintenant à cette étiquette (la CI la lit là ;
   une alpha s'écrit en entier : `v9.2.1-alpha`, alors que `version.txt` dit `9.2.1`).
9. Relire le diff de `doc/od3d/surface_prusa.txt`. Un fichier qui sort de la liste : Prusa a repris notre changement.
10. Relire chaque `N_("…")` ajouté par Prusa : lu sans passer par `_()` (`log_*`, `SERIAL_ECHO`, `strlen`, `%s`), il
   donnerait des octets au hasard. Il lui faut `od3d::texts::InFlash(N_("…"))` (STYLE.md §5).

## 5. Compiler et tester sur GitHub

1. Pousser : `git push origin HEAD:refs/heads/od3d/prusa-X.Y`.
2. La CI fait les contrôles, les tests et les 4 firmwares. Compter 15 à 25 min.
3. La suivre : `gh run list -R OneDrop3D/Prusa-Firmware-Buddy --branch od3d/prusa-X.Y --limit 1`.
4. Puis `gh run view <id> -R OneDrop3D/Prusa-Firmware-Buddy --json status,conclusion,jobs`, toutes les 5 minutes au plus.
5. Jamais `gh run watch` : le quota de GitHub est partagé.
6. Relever `FLASH:` et `RAM:` dans le journal de chaque firmware.
7. `od3d_config_store_used_limit` arrête la compilation si le `config_store` de Prusa déborde.
8. Corriger jusqu'au vert.

## 6. Réunir, essayer, puis publier en bêta

1. Réunir les branches en cours sur la nouvelle base, dans `od3d/integ-N+1`. En 9.1 : `od3d/integ-48`.
2. `.po` en conflit pendant ces fusions : `fusion_po_branches.py` (MISES_A_JOUR.md §3), pas `fusion_po_prusa.py`.
3. Écrire la fiche de test dans `ETAPES.md` : nouveautés de Prusa, et nos fonctions qu'elles touchent.
4. Sur la machine : les nouveaux menus de Prusa sont atteints, ses réglages ne se battent pas avec les nôtres.
5. Exemple en 9.1 : l'atténuation de l'écran de Prusa contre notre veille.
6. Publier seulement quand l'utilisateur dit « publie » (MISES_A_JOUR.md §4).
7. Étiquette `od3d-X.Y.Z.N` sur l'intégration. N continue : la 9.1.0.45 a suivi la 8.0.3.44.
8. Étiquette hors d'`od3d/main` : la CI publie une pré-version (bêta).
9. Passer la bêta en version normale : avancer `od3d/main` sans forcer, puis `gh release edit <étiquette> --prerelease=false --latest`.

## 7. Garder la reprise facile

- Notre code va dans nos fichiers : `src/feature/od3d/`, `src/gui/od3d/`, `src/marlin_stubs/*_od3d.cpp`.
- Chez Prusa : un appel d'une ligne, avec un commentaire `// OneDrop3D (…)`.
- Pas de reformatage d'un fichier de Prusa. Pas de `clang-format` sur tout le fichier, pas de `polib.save()`.
- Nos réglages vont dans `od3d_store()`, jamais dans `config_store()` de Prusa.
- Toucher un nouveau fichier de Prusa est un choix. La CI le refuse tant que `doc/od3d/surface_prusa.txt` ne le liste pas.
- Pour l'accepter : `python3 utils/od3d/surface_prusa.py ecrire`, puis commiter le fichier avec le changement.
- La CI vérifie la liste des fichiers, pas les chiffres. Rafraîchir les chiffres avec `ecrire` de temps en temps.
- Les 10 plus gros fichiers touchés : `awk -F'\t' '!/^#/{print $1+$2, $4}' doc/od3d/surface_prusa.txt | sort -rn | head`.
- Un bloc à nous au milieu d'un fichier de Prusa : il va dans un fichier `<fichier>_<endroit>_od3d.inc`, à côté.
- Chez Prusa, il n'en reste qu'une ligne, à la même place : `#include "<fichier>_<endroit>_od3d.inc" // OneDrop3D : …`.
- Le préprocesseur recopie le texte à cet endroit : le code compilé est le même, même dans un corps de fonction ou de classe.
- Le « lot 5 » (socle-5, 11/12, T133) l'a fait pour les 11 plus gros fichiers : voir le §8.

## 8. Où sont nos crochets (socle-5, 11/12)

Chaque ligne de la table est une ligne `#include "…_od3d.inc"` dans le fichier de Prusa. Le `.inc` est dans le même dossier.
À la fusion :
- un conflit autour d'un crochet : garder la ligne du crochet, au même endroit par rapport au code de Prusa ;
- si Prusa déplace ou renomme ce que le `.inc` lit (colonne « lit »), l'erreur de compilation s'affiche dans le `.inc` : l'adapter là ;
- un `.inc` « dans un corps » est un morceau de fonction ou de classe : ses `return` sortent de la fonction de Prusa.

| Fichier de Prusa | Crochet (où) | Notre fichier | Lit |
|---|---|---|---|
| `src/gui/dialogs/DialogHandler.cpp` | liste des `#include` | `DialogHandler_includes_od3d.inc` | |
| | corps de `FSMScreenDef`, à la fin | `DialogHandler_screen_def_od3d.inc` | `screen`, `open_base`, `change` |
| | début de `FSMPrintDef::close()` | `DialogHandler_print_close_od3d.inc` | `shown` ; `return` |
| | avant `FSMEndDef` | `DialogHandler_od3d.inc` (`FSMLoadUnloadDef`, `FSMWaitDef`, `FSMAssistantDef`) | `FSMScreenDef`, `FSMDialogDef` |
| | début de `update_screen()` | `DialogHandler_update_screen_od3d.inc` | `new_top`, `current_fsm_top`, `visit_display_config` |
| `src/common/marlin_server.cpp` | liste des `#include`, après `skippable_gcode.hpp` | `marlin_server_includes_1_od3d.inc` | |
| | liste des `#include`, après `filament_tracker.hpp` | `marlin_server_includes_2_od3d.inc` | |
| | `cycle()`, avant `safety_timer().step()` | `marlin_server_cycle_od3d.inc` | |
| | début de `finalize_print()` | `marlin_server_finalize_print_od3d.inc` | `finished` |
| | fin de `settings_load()` | `marlin_server_settings_load_od3d.inc` | |
| | `_server_print_loop()`, départ, après `was_print_time_saved = false` | `marlin_server_print_start_od3d.inc` | `server.print_is_serial` |
| | même endroit, après `feedrate_percentage = 100` | `marlin_server_speed_mode_od3d.inc` | `feedrate_percentage` |
| | `Resuming_ExecutingGCodeInterrupt`, avant `unpark_head_XY()` | `marlin_server_clean_resume_od3d.inc` | `crash_s`, `server.resume` |
| | `Finishing_ParkHead`, après `finalize_print(true)` | `marlin_server_print_finished_od3d.inc` | |
| `src/marlin_stubs/gcode.cpp` | `switch` de `process_parsed_command_custom()`, après `case 1987` | `gcode_od3d.inc` (nos codes M) | |
| `src/marlin_stubs/M1959.cpp` | entre `check_result()` et `computing()` | `M1959_find_best_shaper_od3d.inc` | `FrequencyRangeSpectrum`, `frequency_range` |
| | entre `computing()` et `results()` | `M1959_note_results_od3d.inc` | `Context` |
| `src/common/marlin_print_preview.cpp` | après les `#include` | `marlin_print_preview_od3d.inc` (`od3d_only_slot()`) | |
| | `stateFromPrinterCheck()`, avant le rapport de compatibilité | `marlin_print_preview_tool_slot_od3d.inc` (la bobine de chaque outil : `spool_assign::apply()`) | `GCodeInfo`, `tool_mapper`, `spool_join` |
| `src/common/gcode/gcode_reader_interface.hpp` | corps de `GcodeReaderCommon`, section `public:` | `gcode_reader_interface_od3d.inc` | `file`, `read_buffer` |
| `src/guiapi/src/display_ex.cpp` | espace `display`, avant `resource_fd` | `display_ex_resource_time_od3d.inc` (`ResourceTime`) | |
| `src/guiapi/src/ili9488.cpp` | après `ili9488_get_block()` | `ili9488_read_rect_od3d.inc` | `ili9488_buff` |
| | après `ili9488_draw_from_buffer()` | `ili9488_draw_bands_od3d.inc` | variables `static` du pilote |
| `src/marlin_stubs/pause/pause.cpp` | après le `#if HAS_MMU2()` des `#include` | `pause_includes_od3d.inc` | |
| | début de `color_correct_ask_process()` | `pause_color_correct_od3d.inc` | `set` ; `return` |
| `src/gui/dialogs/dialog_menu_virtual.cpp` | corps de `Menu`, section `protected:` | `dialog_menu_virtual_skip_od3d.inc` | `Config` |
| | corps de `Dialog`, avant `private:` | `dialog_menu_virtual_event_od3d.inc` (appui long ; `draw()` de haut en bas, T135) | |
| `src/gui/screen_fsm.hpp` | corps de `ScreenFSM`, section `protected:` | `screen_fsm_draw_od3d.inc` (`draw()` de haut en bas, T135) | `getFirstNormal`, `getLastNormal` |
| `src/guiapi/src/gui.cpp` | liste des `#include` (définit `OD3D_SLEEP()`) | `gui_includes_od3d.inc` | |
| | `gui_handle_touch()`, après `ResetTimeout()` | `gui_handle_touch_od3d.inc` | `gui_redraw_timer` ; `return` |
| | `gui_loop()`, avant `gui_redraw()` | `gui_loop_od3d.inc` | |

Ce qui reste écrit chez Prusa dans ces fichiers, et pourquoi :
- les lignes de Prusa que nous changeons (une condition, une valeur, un `#if HAS_OD3D_UI()` … `#else` autour de leur ligne) : on ne peut pas les sortir sans réécrire la leur ;
- les appels d'une ligne déjà en place (`od3d::…::step();`, `od3d::perf::…`), et les `#include` isolés.
- Liste complète : `git grep -n OneDrop3D -- <fichier>`.
