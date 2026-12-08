"""OneDrop3D : fusion à 3 voies d'un .po quand on fusionne UNE DE NOS BRANCHES od3d/* dans une autre (doc/od3d/MISES_A_JOUR.md).

Garde la forme du fichier de HEAD (pas de reformatage, contrairement à polib.save) : retire les blocs que la branche a
retirés depuis la base, ajoute à la fin, tels quels, ceux qu'elle a ajoutés, reprend les msgstr qu'elle a changés.
Usage, pendant un `git merge origin/od3d/<branche>` en conflit sur les .po, à la racine du dépôt :
  for l in cs de es fr it pl; do python utils/od3d/fusion_po_branches.py src/lang/po/$l/Prusa-Firmware-Buddy_$l.po \
      $(git merge-base HEAD origin/od3d/<branche>) origin/od3d/<branche>; done
puis `git add src/lang` et `utils/od3d/traductions_od3d.py etat` (doit donner 0) et `controle`.
"""
import sys, subprocess, re
path, base_rev, theirs_rev = sys.argv[1:4]
show = lambda rev: subprocess.run(['git','show',f'{rev}:{path}'],capture_output=True,check=True).stdout.decode('utf-8')
def blocks(txt):
    return [b for b in re.split(r'\n\s*\n', txt.strip('\n'))]
def field(b, name):
    m = re.search(r'^' + name + r' ((?:"(?:[^"\\]|\\.)*"\n?)+)', b + '\n', re.M)
    if not m: return None
    return ''.join(re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(1)))
def key(b):
    mid = field(b, 'msgid')
    return None if mid is None else (field(b, 'msgctxt'), mid)
def idx(bs): return {key(b): b for b in bs if key(b) is not None and not b.lstrip().startswith('#~')}
base, ours_txt, theirs = idx(blocks(show(base_rev))), show('HEAD'), idx(blocks(show(theirs_rev)))
ob = blocks(ours_txt)
removed = {k for k in base if k not in theirs and k[1] != ''}
added = [b for k, b in theirs.items() if k not in base]
changed = {k for k in theirs if k in base and field(theirs[k], 'msgstr') != field(base[k], 'msgstr') and k[1] != ''}
okeys = set()
out = []
nrem = nchg = 0
for b in ob:
    k = key(b)
    if k in removed:
        nrem += 1; continue
    if k in changed:
        b = theirs[k]; nchg += 1
    out.append(b); okeys.add(k)
nadd = 0
for b in added:
    if key(b) not in okeys:
        out.append(b); nadd += 1
open(path, 'w', encoding='utf-8').write('\n\n'.join(out) + '\n')
print(path, f'-{nrem} +{nadd} ~{nchg}')
