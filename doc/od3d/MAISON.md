# Maison connectée (T288) et SimplyPrint (T289)

## Routes PrusaLink

Derrière la clé PrusaLink (`X-Api-Key`), comme le reste de `/api/v1`. Rien ici ne chauffe ni ne bouge.

| Requête | Effet |
|---|---|
| `GET /api/v1/od3d/home` | `{"version":1,"theme":3,"theme_waiting":false,"themes_revision":0,"screen":100,"screen_on":true,"light":255,"bar":"auto"}` |
| `GET /api/v1/od3d/home/themes` | `[{"id":0,"name":"Classic"},…]` ; à relire quand `themes_revision` change |
| `PUT /api/v1/od3d/home/theme/<id>` | thème ; pendant une impression il attend la fin (`theme_waiting`) |
| `PUT /api/v1/od3d/home/screen/<10 à 100>` | luminosité de l'écran, en % |
| `PUT /api/v1/od3d/home/screen/off` ou `on` | écran seul, sans rien couper ; un toucher, la porte, une question, une erreur, le début ou la fin d'un travail le rallument |
| `PUT /api/v1/od3d/home/light/<0 à 255>` | éclairage de l'enceinte (blanc seulement sur la CORE One) |
| `PUT /api/v1/od3d/home/bar/<rrggbb>` ou `bar/auto` | barre sous l'écran et bandeau du plateau ; `000000` : éteints |

Réponses : 204, 400 (valeur refusée), 404 (thème inconnu), 405. La couleur de la barre n'est pas gardée après un redémarrage, et une
alerte (avertissement, erreur, coupure de courant) garde toujours ses propres couleurs. La veille éteint tout, comme avant.

## Home Assistant

Intégration `onedrop3d` : la connexion se fait par le code à 6 chiffres de l'imprimante (`POST /api/v1/od3d/pair/<code>`). Apple Home,
Google Home et SmartThings passent par Home Assistant : la puce n'a pas la mémoire pour leurs protocoles (Matter, HomeKit).

## SimplyPrint

SimplyPrint parle le protocole de Prusa Connect. Leur site donne un `prusa_printer_settings.ini` (adresse et jeton), que « Charger les
réglages » lit déjà ; il ne manquait que leur certificat racine (`src/connect/tls/certificate.h`), accepté seulement pour `*.simplyprint.io`.
Une imprimante est chez Prusa Connect **ou** chez SimplyPrint. « Revenir à Prusa Connect » remet l'adresse d'origine et oublie le jeton.
Leur propre firmware ajoute « SP » au numéro de version envoyé ; pas nous, et leur bouton « pièce suivante » n'est pas repris.
