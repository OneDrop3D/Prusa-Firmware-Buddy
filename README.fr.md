<p align="center">
  <img src="doc/od3d/fr/banner.webp" alt="PrintForge OS, firmware personnalisé OneDrop3D pour Prusa CORE One et MMU3. Projet non officiel, code ouvert. Trois écrans : Accueil, Avant l'impression, Impression." width="880">
</p>

# PrintForge OS : firmware personnalisé pour Prusa CORE One

**[Site : les écrans, une démonstration et le téléchargement](https://onedrop3d.github.io/PrintForge/)** · [Guide d’installation](https://onedrop3d.github.io/PrintForge/installer/) · [Thèmes](https://onedrop3d.github.io/PrintForge/themes/) · [MMU3](https://onedrop3d.github.io/PrintForge/mmu3/) · [Écriture au stylo](https://onedrop3d.github.io/PrintForge/stylo/) · [Essuie-buse](https://onedrop3d.github.io/PrintForge/essuie-buse/) · [Comparer avec celui de Prusa](https://onedrop3d.github.io/PrintForge/comparatif/)

<p align="center">
  <a href="README.md"><img src="doc/od3d/fr/language.webp" alt="Read this page in English" height="46"></a>
</p>

<p align="center">
  <a href="https://github.com/OneDrop3D/Prusa-Firmware-Buddy/releases/latest"><img src="https://img.shields.io/github/v/release/OneDrop3D/Prusa-Firmware-Buddy?label=stable&color=fa6831" alt="Dernière version stable"></a>
  <a href="https://github.com/OneDrop3D/Prusa-Firmware-Buddy/releases"><img src="https://img.shields.io/github/v/release/OneDrop3D/Prusa-Firmware-Buddy?include_prereleases&label=la%20plus%20r%C3%A9cente&color=0097d4" alt="Version la plus récente, bêta comprise"></a>
  <a href="LICENSE.md"><img src="https://img.shields.io/badge/licence-GPLv3-44444d" alt="Licence : GPLv3"></a>
</p>

**PrintForge OS** (l’ancien « firmware OneDrop3D ») est un firmware personnalisé (custom firmware), libre et non officiel, pour les Prusa CORE One, CORE One+, One+ Gen2 et CORE One L. C’est le firmware de Prusa (Prusa-Firmware-Buddy), avec des ajouts :

- une nouvelle interface tactile ;
- des calibrations guidées à l'écran ;
- beaucoup plus de contrôle sur le MMU3.

> [!CAUTION]
> **Ce projet n'est pas officiel. Il n'a aucun lien avec Prusa Research. Vous l'installez à vos propres risques.** Lisez d'abord l'[avertissement](#avertissement).

**Sur cette page :** [Versions](#deux-versions) · [Écrans](#les-écrans) · [Fonctions](#les-fonctions) · [Compatibilité](#compatibilité) · [Installer](#installer) · [Revenir à Prusa](#revenir-au-firmware-officiel) · [Avertissement](#avertissement) · [Compiler](#compiler)

## Deux versions

| | Stable | Bêta |
|---|---|---|
| **Version** | [od3d-9.2.1.55](https://github.com/OneDrop3D/Prusa-Firmware-Buddy/releases/tag/od3d-9.2.1.55) | [od3d-9.2.1.64](https://github.com/OneDrop3D/Prusa-Firmware-Buddy/releases/tag/od3d-9.2.1.64) |
| **Base** | Prusa 9.2.1-alpha | Prusa 9.2.1-alpha |
| **À choisir** | pour commencer | seulement pour tester |
| **Langues** | français, anglais, allemand, espagnol, italien, polonais, tchèque | les mêmes |

Une bêta est publiée **avant** d'avoir été essayée sur une imprimante. Restez près de la machine pour les premières impressions, et lisez les notes de la version.

## Les écrans

Le vrai code du firmware a dessiné ces écrans, sur un ordinateur, avec des données d'exemple. Ce ne sont pas des photos. Depuis, les boutons de l'écran Impression ont changé : une icône et un mot sur chacun, et un bouton Veille.

### Accueil et fichiers

<p align="center">
  <img src="doc/od3d/fr/home.webp" width="410" alt="Accueil : cinq bobines du MMU, l'emplacement 1 dans la buse, l'emplacement 5 bientôt vide, le dernier fichier avec son image et le bouton Imprimer, puis Fichiers, Températures et Contrôle.">
  <img src="doc/od3d/fr/files.webp" width="410" alt="Fichiers de la clé USB : quatre fichiers avec leur image, leur durée, leur poids et les couleurs des bobines utilisées.">
</p>

**L'accueil** montre vos bobines, le dernier fichier et les températures.<br>
**Les fichiers** s'affichent avec leur image, leur durée, leur poids et leurs bobines.

### Avant et pendant une impression

<p align="center">
  <img src="doc/od3d/fr/before-printing.webp" width="410" alt="Avant l'impression : le fichier utilise l'emplacement 1 pour 33 g et l'emplacement 4 pour 21 g. Options : vitesse, plateau, absorption du plateau, stabilisation de la buse, maillage.">
  <img src="doc/od3d/fr/printing.webp" width="410" alt="Impression : 47 %, reste 1 h 52, fin à 21:35, emplacement 4 en cours, prochain changement dans 12 minutes. Boutons : Vitesse, Live Z, Ajuster, Pause, Arrêter.">
</p>

**Avant l'impression**, l'imprimante choisit les bobines. Dans cet exemple, les emplacements 2 et 4 ont le même PLA bleu. Elle prend le 4 : il est déjà entamé, et il en reste assez.<br>
**Pendant l'impression**, la partie du modèle qui reste à imprimer est grise.

### Bobines et MMU3

<p align="center">
  <img src="doc/od3d/fr/spool.webp" width="410" alt="Fiche de l'emplacement 1, PLA blanc, dans la buse, environ 640 g. Boutons : Décharger, PA 0.035, Changer la bobine, Matière et couleur, Utilisation, Précharger, Éjecter, Couper.">
  <img src="doc/od3d/fr/rub-test.webp" width="410" alt="Résultat du test de frottement du MMU : 25 cycles, aucune erreur, 1 réessai. Le filament glisse à l'aller. Conseil : remettre 95 mm/s dans Vitesse de la poulie.">
</p>

**Fiche de bobine** : tout ce qu'on peut faire avec une bobine, au même endroit.<br>
**Test de frottement** : le MMU3 pousse puis ramène le filament plusieurs fois, et dit où il glisse.

### Calibration

<p align="center">
  <img src="doc/od3d/fr/calibration.webp" width="410" alt="Assistant de calibration : 17 tests avec une pastille de couleur, vert pour fait, orange pour à faire, jaune pour à la main. Deux séries : Accéléromètre et Chauffe.">
  <img src="doc/od3d/fr/pressure-advance.webp" width="410" alt="Pressure advance de l'emplacement 1 : 0.0350 mesuré, confiance 87 sur 100, avec trois courbes de force.">
</p>

**Assistant** : vert, c'est fait ; orange, c'est à faire ; jaune, c'est à faire à la main.<br>
**Pressure advance (PA)** : la cellule de charge mesure la bonne valeur pour chaque bobine.

### Thèmes et erreurs

<p align="center">
  <img src="doc/od3d/fr/themes.webp" width="410" alt="Importer des thèmes depuis la clé USB : trois thèmes personnels, Aube, Forêt et Mon atelier, et le bouton Tout importer.">
  <img src="doc/od3d/fr/error.webp" width="410" alt="Écran d'erreur du MMU : la FINDA ne s'est pas déclenchée, pendant le chargement de l'emplacement 3, avec le lien prusa.io/04101. Boutons : Réessayer, Lentement, Arrêter l'impression.">
</p>

**Thèmes** : mettez vos couleurs et vos images. Le texte reste clair sur fond sombre dans tous les thèmes.<br>
**Erreurs** : ce qui s'est passé, à quelle étape, et ce que vous pouvez faire.

### Mode stylo (CORE One seulement, expérimental)

<p align="center">
  <img src="doc/od3d/fr/pen-drawing.webp" width="410" alt="Dessin au stylo : la feuille avec une étoile bleue, 47 %, reste 4 minutes, stylo 2 sur 3, bleu. Boutons : Vitesse, Appui, Pause, Arrêter.">
  <img src="doc/od3d/fr/pen-guide.webp" width="410" alt="Guide du mode stylo : poser la base sur les deux pions du fond et la feuille A5 contre la barre du haut.">
</p>

L'imprimante tient un stylo et dessine sur une feuille A5. L'écran guide chaque étape.

## Les fonctions

✅ = vérifié sur l'imprimante du projet. **Tout ce qui n'a pas cette marque est encore en test.** Les notes de chaque [version](https://github.com/OneDrop3D/Prusa-Firmware-Buddy/releases) disent quoi essayer.

Tout ce qui suit est dans les deux versions, sauf la dernière liste.

### Les bases

**Interface**
- Quatre onglets : Accueil, Imprimer, Atelier, Réglages. Au doigt ou à la molette.
- L'en-tête suit la tâche en cours pendant que vous regardez d'autres écrans.
- Mode veille : écran et lumières éteints. Ils se rallument quand vous touchez l'écran ou tournez la molette.
- Les moteurs peuvent jouer un fichier MIDI de la clé USB.

**Calibration**
- Un assistant enchaîne les tests, puis montre les chiffres.
- ✅ Pressure advance mesuré par la cellule de charge sur des lignes imprimées, pour chaque bobine.
- Débit maximal et température minimale de chaque bobine.
- Avec un accéléromètre : vitesses critiques, amortissement, et vérification du filtre de l'input shaper.
- Dilatation de la buse, réponse du ventilateur de pièce, accélération du filament, équerrage XY.
- Régulation MPC de la température de la buse. Facultative et expérimentale : le PID de Prusa reste le réglage d'origine.

**MMU3**
- Une fiche par bobine : charger, précharger, éjecter, couper, matière, couleur, filament restant.
- L'imprimante mesure la longueur du tube PTFE avant. Elle peut aussi chercher une vitesse de poulie plus rapide, sans erreur.
- Le filament reste dans la buse après une impression. Si la suivante commence avec lui, il n'y a pas de rechargement et la ligne de purge est courte.
- Relais de bobine : quand une bobine est vide, une autre prend la suite.
- Erreur de chargement pendant une impression : vous pouvez arrêter l'impression depuis l'écran d'erreur.
- Mise à jour du MMU3 par le port USB avant de l'imprimante, par [PrintForge](#installer), ou par un ordinateur branché sur le MMU3 (✅ avec PrusaSlicer).

**Impression**
- Cinq vitesses : Silencieux, Normal, Rapide, Très rapide, Ultra rapide. Ou un réglage à la main, jusqu'à 300 %.
- Annuler un objet en le touchant sur un plan du plateau.
- Changer la température de la chambre à tout moment, même pendant la chauffe.
- Reprendre le dernier maillage du plateau pour partir plus vite (facultatif).
- Modifier les préréglages de filament de Prusa, et revenir aux valeurs de Prusa quand vous voulez.
- Sécurité collision : la cellule de charge met l'impression en pause quand la buse tape la pièce (coupée d'origine).
- Installer une nouvelle version par le réseau, depuis PrintForge.

### Depuis la version 9.1

**Interface**
- Tous nos écrans redessinés, avec un bandeau d'état en haut : l'action, son étape, et Annuler quand c'est possible.
- Des réglages en 12 blocs.
- Des thèmes illustrés, et vos propres thèmes (fichiers `.od3t`) : couleurs, image, image de démarrage, sons, couleur des LED.
- Sept langues. Les traductions n'ont pas encore été relues par des personnes dont c'est la langue.
- Écran et lumières éteints pendant l'impression : appui long sur la molette, depuis Accueil ou Impression. L'impression continue.

**Bobines et MMU3**
- Bobines choisies au départ d'une impression : même matière et même couleur que dans le trancheur. Entre deux bobines pareilles, l'imprimante prend celle qui est déjà entamée, s'il en reste assez.
- Si aucune bobine n'a la bonne couleur, l'ordre du trancheur est gardé et l'écran vous prévient.
- Vous pouvez encore changer de bobine pendant la chauffe, jusqu'au premier chargement.
- Le relais de bobine se met en place tout seul à chaque impression, entre deux bobines de même matière et de même couleur.
- À chaque bobine neuve, l'imprimante demande combien il reste de filament.
- Test de frottement du MMU3.

**Impression et calibration**
- Vitesse, plateau, absorption de chaleur et maillage sur une seule page avant d'imprimer.
- Choix du plateau : Prusa, Bambu 257 mm ou CryoGrip. Avec un CryoGrip, la température du lit suit le plateau.
- Alerte de plateau : « Bosse X… Y… : nettoyer la plaque » quand un point est bien plus haut que les autres. L'impression continue.
- Calibration rapide : seulement les tests essentiels, avec un seul bouton.

**Plantages et erreurs**
- Un plantage affiche sa vraie cause et un code, de 60901 à 60907. La page [onedrop3d.github.io/e](https://onedrop3d.github.io/e/) explique chaque code.
- Après le redémarrage, un rapport est écrit sur la clé USB : `OD3D_ERR.TXT`. Il ne contient ni mot de passe, ni numéro de série, ni nom de fichier imprimé.
- Un plantage fait un son doux, et aucun son en mode Silencieux. Une erreur de chauffe garde l'alarme de Prusa 10 secondes, puis un petit bip.

**Mode stylo** (CORE One seulement, expérimental)
- L'imprimante dessine sur une feuille A5, avec un ou plusieurs stylos.
- Vous préparez le dessin dans l'onglet Stylo de PrintForge : images, formes, texte.
- L'imprimante vous guide : poser la feuille, monter le stylo, régler sa hauteur, changer de stylo.
- Il faut une base pour la feuille et un porte-stylo sur la tête d'impression.

<p align="center">
  <img src="doc/od3d/fr/printforge-pen.webp" width="760" alt="Onglet Stylo de PrintForge : une étoile bleue et deux vagues rouges dans un cadre noir sur une feuille A5, trois stylos, environ 4 minutes 30.">
</p>

### Depuis la version 9.2

- **Basée sur Prusa 9.2.1-alpha** : origine X et Y plus fiable, et plusieurs plantages corrigés. La calibration de l'input shaper est plus précise et n'échoue plus sur une bonne mesure.
- **Vos préréglages de filament passent devant** : cochez une case à côté de la buse, du plateau ou de la chambre, et votre valeur remplace celle du fichier. Pour le PLA, la chambre s'arrête à 38 °C.
- **Une pause dit toujours pourquoi** à l'écran, et dans `OD3D_PAUS.CSV` sur la clé USB.
- **Sécurité collision** moins sensible : 1 000, 600 ou 400 g.
- **Écran Impression** : une icône et un mot sur chaque bouton, et un bouton Veille qui éteint l'écran et les lumières.
- **Bobines** : la couleur demandée par le trancheur à côté de la bobine utilisée.
- **Barre LED** : elle se remplit de la couleur du filament pendant le chargement. Le menu Lumières permet de revenir aux lumières de Prusa.

### Seulement dans la bêta

Les dernières bêtas n’ont encore été essayées sur aucune machine : lisez les notes de la version.

- **Essuie-buse** : des modèles à imprimer connus se choisissent dans une liste.
- **Volets du haut** : automatiques, à la main ou coupés, avec la place de votre levier.
- **Copier une imprimante** : exporter les réglages sur une clé USB et les importer sur une autre imprimante du même modèle.
- **Pression d’avance** : une valeur plus régulière, et sa courbe à l’écran.
- **Maison connectée** : changer le thème et les lumières par le réseau local.
- **SimplyPrint** : l’imprimante peut s’y relier, à la place de Prusa Connect.

- **Vitesse** (CORE One) : plafonds X/Y plus hauts, jusqu'à 600 mm/s et 25 000 mm/s², seulement pour un fichier qui les demande. Pas encore essayé sur une imprimante.
- **Bobines** : températures d'impression et de ramming de chaque bobine, réglables pendant l'impression.
- **MMU3** : la longueur du tube a son écran et se mesure à froid ; « Annuler » sort d'un filament bloqué.
- **Veille** : la veille automatique marche de nouveau.
- **Mises à jour automatiques** : cette version sait chercher les suivantes toute seule (Réglages, Système, Mise à jour).
- **Corrections** : 45 défauts trouvés par notre audit du 20 décembre, l'écran bleu du mode stylo, et les courbes de l'input shaper, en direct et au bilan.

## Compatibilité

Chaque imprimante a son fichier. Prenez celui qui a exactement ce nom.

| Imprimante | Fichier à télécharger | État |
|---|---|---|
| **CORE One**, One+, One+ Gen2, avec ou sans MMU3 | Stable : `coreone_release_boot_9.2.1-OD3D.55.bbf`<br>Bêta : `coreone_release_boot_9.2.1-OD3D.64.bbf` | l'imprimante du projet est une CORE One avec MMU3 |
| **CORE One L**, avec ou sans MMU3 | Stable : `coreonel_release_boot_9.2.1_OD3D.55.bbf`<br>Bêta : `coreonel_release_boot_9.2.1_OD3D.64.bbf` | pas encore essayé sur une imprimante |
| **CORE One INDX** | Stable : `coreone_indx_release_boot_9.2.1_OD3D.55.bbf`<br>Bêta : `coreone_indx_release_boot_9.2.1_OD3D.64.bbf` | pas encore essayé sur une imprimante |
| **CORE One L INDX** | Stable : `coreonel_indx_release_boot_9.2.1_OD3D.55.bbf`<br>Bêta : `coreonel_indx_release_boot_9.2.1_OD3D.64.bbf` | pas encore essayé sur une imprimante |
| MK4, MK3.5, MK3.9, XL, MINI | aucun | non prises en charge |

- GitHub compile les quatre fichiers à chaque version et lance les tests automatiques. Cela ne remplace pas un essai sur une vraie imprimante.
- **Sans MMU3**, les fonctions du MMU3 ne servent simplement pas.
- **L'INDX** n'a pas de MMU3 : le changeur d'outils de Prusa le remplace. Les fonctions du MMU3 n'y sont donc pas, ni les mesures de chaque bobine à la cellule de charge, ni la sécurité collision.
- Les tests à l'accéléromètre demandent un accéléromètre. Sans lui, les autres fonctions marchent quand même.

## Installer

> [!IMPORTANT]
> La première fois, il faut casser l'appendice, un petit sceau sur la carte xBuddy. **Ce geste est irréversible.** Lisez d'abord l'[article de Prusa](https://help.prusa3d.com/article/flashing-custom-firmware-core-one-l-core-one-mk4-s-mk3-9-s-mk3-5-s_814967) (en anglais) : il montre comment faire. Prusa y écrit que casser le sceau n'annule pas la garantie, mais décline toute responsabilité pour les dommages causés par une imprimante dont le sceau est cassé.

### Avec OneDrop PrintForge (le plus simple)

[PrintForge](https://github.com/OneDrop3D/PrintForge) est notre application gratuite pour Mac (Apple Silicon), Windows et Linux. Elle choisit le bon fichier, puis prépare la clé USB ou envoie le firmware par le réseau. Elle met aussi le MMU3 à jour. Pour voir les bêtas, cochez « Autoriser les versions bêta ».

**[Télécharger PrintForge](https://github.com/OneDrop3D/mises-a-jour/releases?q=printforge&expanded=true)**

<p align="center">
  <img src="doc/od3d/fr/printforge-firmware.webp" width="760" alt="Onglet Firmware de PrintForge : choix de l'imprimante, de la version, et la case Autoriser les versions bêta.">
</p>

### À la main

1. Téléchargez le fichier de votre imprimante : [stable](https://github.com/OneDrop3D/Prusa-Firmware-Buddy/releases/tag/od3d-9.2.1.55) ou [bêta](https://github.com/OneDrop3D/Prusa-Firmware-Buddy/releases/tag/od3d-9.2.1.64). Les noms sont dans [Compatibilité](#compatibilité).
2. Copiez-le sur une clé USB en FAT32 (schéma MBR). Ce doit être le **seul** fichier `.bbf`, et pas dans un dossier.
3. La première fois seulement : éteignez l'imprimante, débranchez-la et cassez l'appendice.
4. Branchez la clé et allumez l'imprimante. Choisissez **FLASH**.
5. Même version ou version plus ancienne : appuyez sur reset, puis une fois sur la molette dès que le logo apparaît. Choisissez **FLASH**.
6. Vérifiez la version : Réglages, puis Info. Elle finit par `OD3D.55` pour la version stable, `OD3D.64` pour la bêta.

## Revenir au firmware officiel

Vous pouvez revenir en arrière à tout moment.

1. Prenez le fichier de Prusa. Nos versions le contiennent : ce sont les fichiers qui commencent par `COREONE_` ou `COREONEL`. Il est aussi sur le [site de Prusa](https://help.prusa3d.com/downloads).
2. Mettez-le seul sur la clé USB.
3. Appuyez sur reset, puis une fois sur la molette dès que le logo apparaît. Choisissez **FLASH**.

## Avertissement

Ce firmware est un projet **non officiel**, indépendant de Prusa Research. Prusa Research ne le soutient pas et ne le vérifie pas.

- Il est fourni **« tel quel », sans aucune garantie**, comme le prévoit la licence GNU GPL v3 (articles 15 et 16). Rien ne garantit qu'il fonctionne, ni qu'il convienne à un usage particulier.
- **Vous l'installez et l'utilisez à vos propres risques.** OneDrop3D et les contributeurs ne pourront être tenus responsables d'aucun dommage, direct ou indirect : à l'imprimante, au MMU3, aux impressions, aux biens ou aux personnes. Cela comprend une éventuelle perte de garantie.
- Casser l'appendice est irréversible (voir [Installer](#installer)).
- Les protections de Prusa sont conservées : emballement thermique, températures minimales et maximales, surveillance du ventilateur de la buse. Elles ne remplacent pas votre attention. Ne laissez pas l'imprimante fonctionner sans surveillance.

## Compiler

Comme le firmware de Prusa, avec Python 3.8 ou plus récent. Le préréglage choisit l'imprimante : `coreone`, `coreonel`, `coreone_indx` ou `coreonel_indx`.

```bash
python utils/build.py --preset coreone --build-type release --bootloader yes \
  --version-suffix=+0.OD3D --version-suffix-short=-OD3D+0 \
  -DDEVELOPMENT_ITEMS_ENABLED:BOOL=NO -DTRANSLATIONS_LIST:STRING='cs;de;es;fr;it;pl'
```

- La branche `od3d/main` est la version stable. Pour la bêta, prenez son tag, `od3d-9.2.1.64`.
- GitHub Actions compile et teste les versions publiées ([od3d.yml](.github/workflows/od3d.yml)).
- Les guides de Prusa n'ont pas changé : [doc/](doc/) et [tests/unit/README.md](tests/unit/README.md).
- Nos notes : [mode stylo](https://github.com/OneDrop3D/Prusa-Firmware-Buddy/blob/od3d-9.2.1.64/doc/od3d/STYLO.md), [thèmes personnels](https://github.com/OneDrop3D/Prusa-Firmware-Buddy/blob/od3d-9.2.1.64/doc/od3d/THEME_PERSO.md), [erreurs](https://github.com/OneDrop3D/Prusa-Firmware-Buddy/blob/od3d-9.2.1.64/doc/od3d/ERREURS.md).

## Crédits et licence

- [Prusa Research](https://github.com/prusa3d/Prusa-Firmware-Buddy) : le firmware d'origine.
- [Marlin](https://marlinfw.org/) : le cœur de l'impression 3D.
- [Klipper](https://www.klipper3d.org/) : le code de l'input shaper.

Code source sous GNU GPL v3.0. Graphismes et design sous CC BY-NC-SA 4.0. Les polices ont leur propre licence. Voir [LICENSE](LICENSE.md).

Prusa, CORE One et MMU3 sont des noms utilisés par Prusa Research. Ils servent seulement ici à dire pour quelles machines ce firmware est fait.
