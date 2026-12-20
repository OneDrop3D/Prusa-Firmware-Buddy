import test from 'node:test';
import assert from 'node:assert/strict';
import { derniere, repondre } from './index.mjs';
globalThis.FixedLengthStream ??= class extends TransformStream { constructor(n) { super(); this.n = n; } };
const D = 'https://github.com/OneDrop3D/Prusa-Firmware-Buddy';
const atom = `<link href="${D}/releases/tag/od3d-9.2.1.9"/> <link href="${D}/releases/tag/od3d-9.2.1.56"/> href="${D}/releases/tag/v9.9.9"`;
const faux = (vues) => async (url) => {
  vues.push(url);
  if (url.endsWith('/releases/latest')) return new Response(null, { status: 302, headers: { location: `${D}/releases/tag/od3d-9.2.1.55` } });
  if (url.endsWith('.atom')) return new Response(atom);
  return new Response('corps', { headers: { 'content-length': '5' } });
};
const get = (chemin, vues = [], methode = 'GET') => repondre(new Request(`http://relais${chemin}`, { method: methode }), faux(vues));
test('stable : la dernière version normale ; bêta : le plus grand numéro', async () => {
  assert.deepEqual(await derniere('stable', faux([])), { version: '9.2.1', n: 55 });
  assert.deepEqual(await derniere('beta', faux([])), { version: '9.2.1', n: 56 });
});
test('fichiers de la version trouvée, au bon nom pour chaque modèle', async () => {
  for (const [chemin, fin] of [
    ['/v1/coreone/stable', 'od3d-9.2.1.55/coreone.maj'],
    ['/v1/coreone/stable/bbf', 'od3d-9.2.1.55/coreone_release_boot_9.2.1-OD3D.55.bbf'],
    ['/v1/coreonel_indx/beta/bbf', 'od3d-9.2.1.56/coreonel_indx_release_boot_9.2.1_OD3D.56.bbf'],
  ]) {
    const vues = [];
    const r = await get(chemin, vues);
    assert.equal(r.status, 200);
    assert.equal(await r.text(), 'corps');
    assert.ok(vues.at(-1).endsWith(fin), vues.at(-1));
  }
});
test('tout le reste est refusé, sans rien demander à GitHub', async () => {
  for (const [c, m, s] of [['/', 'GET', 404], ['/v1/mk4/stable', 'GET', 404], ['/v1/constructor/stable', 'GET', 404], ['/v1/coreone/autre', 'GET', 404], ['/v1/coreone/stable/../x', 'GET', 404], ['/v1/coreone/stable', 'POST', 405]]) {
    const vues = [];
    assert.equal((await get(c, vues, m)).status, s, c);
    assert.equal(vues.length, 0);
  }
});
test('GitHub en panne : 503', async () => {
  const r = await repondre(new Request('http://relais/v1/coreone/beta'), async () => new Response('', { status: 500 }));
  assert.equal(r.status, 503);
});
test("version sortie sans annonce : 404, l'imprimante se dit à jour", async () => {
  const sans = async (url) => (url.endsWith('.atom') ? new Response(atom) : new Response('Not Found', { status: 404 }));
  assert.equal((await repondre(new Request('http://relais/v1/coreone/beta'), sans)).status, 404);
});
