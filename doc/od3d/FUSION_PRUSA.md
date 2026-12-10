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
9. Sous-dépôts (`lib/Prusa-Error-Codes`) : prendre la version de Prusa.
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
8. `python3 utils/od3d/surface_prusa.py ecrire` : la liste se compare maintenant à `vX.Y.Z`.
9. Relire le diff de `doc/od3d/surface_prusa.txt`. Un fichier qui sort de la liste : Prusa a repris notre changement.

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
- Le « lot 5 » (audit du 26/11) sortira notre code des 5 plus gros, après les chantiers d'interface.
