// Relais des mises à jour du firmware OneDrop3D : l'imprimante ne sait pas lire les fichiers de GitHub (chiffrement RSA,
// blocs de 16 Ko). Il ne décide de rien et ne garde rien : l'imprimante vérifie la signature du manifeste et l'empreinte du .bbf.
//   GET /v1/<modèle>/<canal>        le manifeste signé de la dernière version
//   GET /v1/<modèle>/<canal>/bbf    son firmware
const DEPOT = 'https://github.com/OneDrop3D/Prusa-Firmware-Buddy';
const MODELES = { coreone: '-', coreonel: '_', coreone_indx: '_', coreonel_indx: '_' }; // séparateur avant « OD3D » (od3d.yml)
const TAG = /\/releases\/tag\/od3d-(\d+\.\d+\.\d+)\.(\d+)(?=["'\s<]|$)/g;

/** La version la plus récente du canal : { version, n } ; la bêta comprend les versions normales */
export async function derniere(canal, aller = fetch) {
  const cf = { cacheTtl: 300, cacheEverything: true };
  let texte;
  if (canal === 'stable') {
    const r = await aller(`${DEPOT}/releases/latest`, { redirect: 'manual', cf });
    texte = r.headers.get('location') ?? '';
  } else {
    const r = await aller(`${DEPOT}/releases.atom`, { cf });
    if (!r.ok) return null;
    texte = await r.text();
  }
  const trouvees = [...texte.matchAll(TAG)].map(([, version, n]) => ({ version, n: Number(n) }));
  return trouvees.sort((a, b) => b.n - a.n)[0] ?? null;
}

export async function repondre(requete, aller = fetch) {
  const [, modele, canal, bbf] = new URL(requete.url).pathname.match(/^\/v1\/([a-z_]+)\/(stable|beta)(\/bbf)?$/) ?? [];
  if (!Object.hasOwn(MODELES, modele ?? '')) return new Response('inconnu', { status: 404 });
  if (requete.method !== 'GET') return new Response('GET seulement', { status: 405 });
  const v = await derniere(canal, aller);
  if (!v) return new Response('indisponible', { status: 503 });
  const fichier = bbf ? `${modele}_release_boot_${v.version}${MODELES[modele]}OD3D.${v.n}.bbf` : `${modele}.maj`;
  const r = await aller(`${DEPOT}/releases/download/od3d-${v.version}.${v.n}/${fichier}`, { cf: { cacheTtlByStatus: { '200-299': 86400, '400-599': 0 }, cacheEverything: true } });
  const taille = Number(r.headers.get('content-length'));
  if (r.status === 404) return new Response('aucune annonce', { status: 404 }); // version sortie sans .maj
  if (!r.ok || !taille) return new Response('indisponible', { status: 503 });
  // L'imprimante ne sait pas lire un corps en morceaux : longueur annoncée
  const tuyau = new FixedLengthStream(taille);
  r.body.pipeTo(tuyau.writable).catch(() => {});
  return new Response(tuyau.readable, { headers: { 'content-type': 'application/octet-stream', 'cache-control': 'no-store' } });
}

export default { fetch: (requete) => repondre(requete) };
