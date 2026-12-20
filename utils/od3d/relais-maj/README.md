# Mises à jour automatiques

L'imprimante cherche une version au démarrage, à la sortie de veille et toutes les 40 minutes, la télécharge sur la clé USB, puis
l'installe quand elle est froide et que personne ne s'en sert (`src/feature/od3d/update_*`).

Elle ne sait pas lire GitHub elle-même : les fichiers des releases passent par un serveur dont elle n'a pas le chiffrement. Ce relais
Cloudflare (`index.mjs`) les lui donne en HTTP simple. Il n'a aucun secret et ne garde rien. L'origine est garantie par la signature :
la CI signe une annonce par modèle (`signer_maj.py`), et l'imprimante la vérifie avec la clé publique de `update_key_od3d.hpp`.

Fait le 20/12/2026 ; pour recommencer :

1. créer une clé P-256, mettre sa partie publique dans `update_key_od3d.hpp` et sa partie privée dans le secret `OD3D_MAJ_CLE` ;
2. dans ce dossier, `npx wrangler deploy`. L'adresse est `host` dans `update_od3d.cpp`.

Le canal (officiel ou bêta) n'est pas signé : quelqu'un qui détournerait le relais pourrait proposer une bêta, authentique, à une
imprimante réglée sur les versions officielles. Rien d'autre : ni un autre fichier, ni une version plus ancienne.

Clé perdue ou volée : en mettre une nouvelle et publier une version, à installer une fois à la main.

Essais : `node --test utils/od3d/relais-maj/index.test.mjs`
