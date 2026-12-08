#!/usr/bin/env python3
"""OneDrop3D : fusion à 3 voies d'un .po/.pot quand on fusionne une NOUVELLE VERSION DE PRUSA (doc/od3d/MISES_A_JOUR.md).

Résultat = le fichier de Prusa (theirs) tel quel
  + nos corrections de msgstr sur des entrées Prusa que Prusa n'a pas touchées
  + nos entrées OneDrop3D (msgid du .po fr absent de notre .pot) absentes chez Prusa, recopiées telles quelles, à la fin.
Usage, pendant un `git merge <tag Prusa>` en conflit, à la racine du dépôt :
  python utils/od3d/fusion_po_prusa.py <base> <ours> <theirs> <langue|pot>
  ex. : python utils/od3d/fusion_po_prusa.py $(git merge-base HEAD v9.2.0) HEAD v9.2.0 fr
Écrit le fichier dans l'arbre de travail ; ensuite `git add` et `utils/od3d/traductions_od3d.py etat` (doit donner 0).
"""
import subprocess
import sys
import polib

base_rev, ours_rev, theirs_rev, langue = sys.argv[1:5]


def chemin(lang):
    return 'src/lang/po/Prusa-Firmware-Buddy.pot' if lang == 'pot' else f'src/lang/po/{lang}/Prusa-Firmware-Buddy_{lang}.po'


def montre(rev, lang):
    return subprocess.run(['git', 'show', f'{rev}:{chemin(lang)}'], capture_output=True, check=True).stdout.decode('utf-8')


sortie = chemin(langue)


def blocs(texte):
    """[(clé ou None, texte du bloc)] ; clé = (msgctxt, msgid), None pour l'en-tête et l'obsolète"""
    # Des entrées collées sans ligne vide (ajouts de traductions_od3d.py) : un commentaire après un msgstr en ouvre une
    lignes = texte.split('\n')
    texte = '\n'.join(l if not (l.startswith('#') and i and lignes[i - 1].startswith(('msgstr', '"'))) else '\n' + l
                       for i, l in enumerate(lignes))
    res = []
    for b in texte.split('\n\n'):
        if not b.strip():
            continue
        p = polib.pofile(b + '\n', wrapwidth=0)
        es = [e for e in p if not e.obsolete]
        res.append(((es[0].msgctxt, es[0].msgid) if len(es) == 1 and es[0].msgid else None, b))
    return res


def entrees(rev, lang):
    return {(e.msgctxt, e.msgid): e for e in polib.pofile(montre(rev, lang), wrapwidth=0) if not e.obsolete}


B, O, T = (entrees(r, langue) for r in (base_rev, ours_rev, theirs_rev))
nos_ids = set(entrees(ours_rev, 'fr')) - set(entrees(ours_rev, 'pot'))  # nos textes : dans le .po fr, pas dans le .pot

texte_t = montre(theirs_rev, langue)
texte_o = montre(ours_rev, langue)
blocs_o = dict((k, b) for k, b in blocs(texte_o) if k)

a_patcher = {k for k in O if k in B and k in T and O[k].msgstr != B[k].msgstr and T[k].msgstr == B[k].msgstr}
conflits = [k for k in O if k in B and k in T and O[k].msgstr != B[k].msgstr
            and T[k].msgstr != B[k].msgstr and T[k].msgstr != O[k].msgstr]


def msgstr_de(bloc):
    lignes = bloc.split('\n')
    i = next(i for i, l in enumerate(lignes) if l.startswith('msgstr'))
    return lignes[:i], lignes[i:]


sortie_blocs = []
vus = set()
for k, b in blocs(texte_t):
    if k in a_patcher:
        tete, _ = msgstr_de(b)
        _, corps = msgstr_de(blocs_o[k])
        b = '\n'.join(tete + corps)
    if k:
        vus.add(k)
    sortie_blocs.append(b)

ajoutes = 0
for k, b in blocs(texte_o):
    if k and k in nos_ids and k not in vus:
        sortie_blocs.append(b)
        vus.add(k)
        ajoutes += 1

open(sortie, 'w').write('\n\n'.join(sortie_blocs) + '\n')

# Vérifications : relu par polib, pas de doublon, toutes nos entrées présentes
r = polib.pofile(sortie, wrapwidth=0)
cles = [(e.msgctxt, e.msgid) for e in r if not e.obsolete]
assert len(cles) == len(set(cles)), 'msgid en double'
assert set(T) <= set(cles), 'entrée Prusa perdue'
assert all(k in set(cles) for k in nos_ids & set(O)), 'entrée OneDrop3D perdue'
R = {(e.msgctxt, e.msgid): e for e in r}
assert all(R[k].msgstr == O[k].msgstr for k in a_patcher)
print(f'{langue}: {len(a_patcher)} corrections gardées, {ajoutes} entrées OneDrop3D, {len(conflits)} conflits (Prusa gardé) {[k[1][:40] for k in conflits]}')
