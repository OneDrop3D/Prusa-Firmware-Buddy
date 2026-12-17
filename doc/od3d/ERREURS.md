# Plantages et écrans d'erreur

Ce que fait notre firmware quand il plante ou s'arrête sur une erreur, et nos codes.
Code : `src/feature/od3d/crash_od3d.*` (accès à la flash, son), `crash_math_od3d.hpp` (logique pure),
`src/gui/od3d/error_layout_od3d.hpp` (places et textes), `lib/WUI/link_content/od3d_error*` (PrusaLink). L'écran reste
celui de Prusa, `src/gui/screen_error.cpp`.
Tests : `crash_od3d_test.cpp`, `crash_report_test.cpp` et `error_layout_test.cpp`, dans `tests/unit/feature/od3d`.

## 1. Le déroulement

1. **Le plantage.** Les chauffes sont coupées, puis le buzzer. Le message part en flash externe, la RAM aussi, et la
   carte redémarre.
2. **Premier redémarrage : l'écran d'erreur.** Ni USB, ni PrusaLink, ni Marlin, ni nos réglages (`od3d_store`). Le code
   qui tourne là doit rester minimal : un plantage sur cet écran cache la vraie erreur.
3. **Second redémarrage : l'imprimante normale.**

Règles à garder :

- Un message déjà affiché ne sert plus à rien décider (`message_fresh()`). Une réinitialisation d'usine ne part donc
  qu'une fois par demande.
- Un défaut du processeur (bus, instruction invalide, division par zéro) ne passe pas par `bsod()` et n'écrit aucun
  message. `prepare_message()` en écrit un avant l'écran : cause, PC, LR, adresse fautive, tâche. Son titre est
  `HardFault`.
- Une réinitialisation d'usine marque son message **avant** d'effacer, comme chez Prusa. Si le courant coupe au milieu,
  elle n'est pas reprise : l'imprimante démarre avec ce qui reste, et il faut la redemander.

## 2. Nos codes

Déduits du type, du titre et du message : aucun appel de `bsod()` n'est modifié (`shown_code()`).

| Code | Sens | Reconnu par |
|---|---|---|
| 60901 | Plantage dans un de nos fichiers | le nom du fichier contient `od3d` |
| 60902 | Plantage dans un fichier de Prusa | autre nom de fichier |
| 60903 | Défaut du processeur | titre `HardFault` |
| 60904 | Programme bloqué (chien de garde) | type `IWDGW` |
| 60905 | Pile d'une tâche dépassée ; le titre est la tâche | type `STACK_OVF` |
| 60906 | Plus de mémoire | message « Out of heap memory » (`heap.cpp`) |
| 60907 | Écran rouge sans code de Prusa | type `RSOD`, code 0 |

- Lien et QR code : `https://onedrop3d.github.io/e/#<code>`. Le QR code ne porte ni l'empreinte de l'imprimante ni sa
  version, même si ce réglage de Prusa est actif.
- Les erreurs codées de Prusa gardent leur code et leur page.
- Le code dit où le programme casse, pas qui est coupable : nos changements dans un fichier de Prusa donnent 60902.
- La flash garde le code de Prusa. Prusa Connect ne reçoit donc jamais les nôtres.
- Nouveau code : l'ajouter ici, dans `crash_math_od3d.hpp`, dans son test et sur la page.

## 3. Le son

| Erreur | Son | Mode Silencieux |
|---|---|---|
| Plantage du firmware, ou erreur sans rapport avec une chauffe | deux notes, trois fois, à 6 % de rapport cyclique | rien |
| Chauffe, température, carte qui pilote une chauffe, `bsod()` dans un fichier de chauffe, écran rouge sans code, code inconnu | l'alarme de Prusa 10 s (17,5 %), puis un bip doux toutes les 30 s | l'alarme de 10 s, puis rien |
| Coupure de courant | l'alarme de Prusa, inchangée | pareil |

- La molette coupe tout. L'écran le dit tant qu'il reste un son à couper.
- `thermal()` choisit. Au moindre doute, elle répond oui. Un nouveau code de Prusa qui parle de chauffe et qui ne
  garderait pas l'alarme fait échouer `crash_od3d_test.cpp`.

## 4. L'affichage

- Petite police (9 × 16), 32 caractères par ligne à gauche du QR code.
- Plantage : notre texte (4 lignes), puis le message technique (5 lignes), puis « BSOD fichier:ligne » en bas.
- `error_layout_test.cpp` vérifie tous ces textes et tous les écrans rouges de Prusa, dans nos 7 langues. Il est
  bloquant. Un titre trop long se raccourcit dans le `.po`.

## 5. Le rapport : clé USB et PrusaLink

La dernière erreur reste en flash jusqu'à la suivante. Écrans rouges, plantages, chien de garde et piles dépassées ; ni
les réinitialisations d'usine, ni l'écran « mauvais firmware ».

**Ce qui est gardé.** À 256 octets du début du bloc du message de Prusa : l'heure (UTC), la version du firmware, puis au
démarrage normal un identifiant au hasard et le repère « écrit sur la clé ». Un nouveau message efface tout le bloc, donc
ces repères aussi. Une erreur d'un firmware d'avant n'a pas cette note : elle n'est jamais rapportée.

**Jamais dans un rapport** : clé PrusaLink, Wi-Fi, numéro de série, empreinte, adresse IP ou MAC, nom de l'imprimante,
nom d'un fichier imprimé.

**`/usb/OD3D_ERR.TXT`**
- Écrit par l'accueil après un démarrage normal, quand la clé est là : jamais pendant une impression, une reprise après
  coupure ou un transfert.
- Une fois par erreur, à la suite du fichier. Au-delà de 64 Ko, il repart de zéro.
- Clé pleine ou protégée : un seul essai, puis un autre à la prochaine clé.

```
=== OneDrop3D error 60901 ===
Date: 2026-12-17 15:03
Type: BSOD
Title: screen_home_od3d.cpp:120
Message: …
Firmware: 9.1.0+17900.OD3D.52
Printer: CORE One
Id: 123457
Help: https://onedrop3d.github.io/e/#60901
```

**`GET /api/v1/od3d/error`**, derrière la clé PrusaLink, comme les thèmes ; 204 s'il n'y a pas d'erreur, 404 avec un
firmware d'avant :

```json
{"id":123457,"time":1797516180,"type":"BSOD","code":60901,"title":"screen_home_od3d.cpp:120","message":"…","version":"9.1.0+17900.OD3D.52","model":"CORE One"}
```

- `id` change à chaque erreur : PrintForge retient le dernier vu, rien à acquitter.
- `time` est en secondes UTC ; 0 si l'imprimante n'a jamais eu l'heure. Dans le fichier, l'heure est celle du fuseau réglé.
- `type` : `RSOD`, `BSOD`, `IWDGW` ou `STACK_OVF`. `code` : le nôtre, sinon celui de Prusa pour ce modèle.
- `title` et `message` : toujours en anglais, en ASCII, sur une ligne.

**Le vidage complet** (`dump_buddy.bin`, proposé par Prusa au démarrage) ne demande plus d'écrire à Prusa. Sans clé, il
le dit et sera proposé de nouveau.
