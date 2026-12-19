#!/usr/bin/env python3
"""OneDrop3D (refonte du 10/12, D8) : les fichiers de Prusa que nous modifions, pour garder la reprise de Prusa facile.

Compare la branche (HEAD) à l'étiquette de Prusa reprise, notée en tête de doc/od3d/surface_prusa.txt. Pour chaque fichier de Prusa modifié
ou supprimé : lignes ajoutées, lignes retirées, nombre de blocs (git diff -U0). Ne comptent pas :
  - nos fichiers : « od3d » dans le chemin (src/gui/od3d, doc/od3d, utils/od3d, .github/workflows/od3d.yml, *_od3d.cpp…) ;
  - les traductions .po (fusionnées par fusion_po_prusa.py) ;
  - les fichiers que nous avons créés, même sans « od3d » dans le nom : Prusa ne les a pas.

    surface_prusa.py ecrire [étiquette]  # réécrit doc/od3d/surface_prusa.txt (après un choix voulu) ; étiquette : après une
                                         # reprise de Prusa (v9.2.1-alpha), sinon la même qu'avant
    surface_prusa.py verifier   # échoue si la liste des fichiers n'est plus celle de doc/od3d/surface_prusa.txt (CI)
    surface_prusa.py --test     # auto-test sur un petit diff fabriqué

L'étiquette doit être dans le dépôt :
    git fetch --depth=1 --no-tags https://github.com/prusa3d/Prusa-Firmware-Buddy.git refs/tags/v9.1.0:refs/tags/v9.1.0
"""
import os
import re
import subprocess
import sys

RACINE = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
REFERENCE = os.path.join(RACINE, 'doc', 'od3d', 'surface_prusa.txt')


def est_a_nous(chemin):
    return 'od3d' in chemin.lower() or chemin.endswith('.po')


def surface(patch):
    """{chemin: [ajoutées, retirées, blocs]} d'un patch « git diff -U0 » ; un fichier binaire : 0 ligne, 1 bloc"""
    fichiers, courant, entete = {}, None, False
    for ligne in patch.splitlines():
        if ligne.startswith('diff --git '):
            courant, entete = None, True
        elif entete and ligne.startswith(('--- ', '+++ ')):
            chemin = ligne[4:].rstrip('\t')  # git ajoute une tabulation après un nom qui contient une espace
            if courant is None and chemin != '/dev/null':
                courant = fichiers.setdefault(chemin[2:], [0, 0, 0])  # a/… ou b/…
        elif entete and ligne.startswith('Binary files '):
            m = re.match(r'Binary files (?:a/(.*)|/dev/null) and (?:b/(.*)|/dev/null) differ$', ligne)
            fichiers.setdefault(m.group(1) or m.group(2), [0, 0, 0])[2] += 1
        elif courant is not None and ligne.startswith('@@'):
            entete = False  # après l'en-tête, « --- x » est une ligne « -- x » retirée
            courant[2] += 1
        elif courant is not None and not entete and ligne[:1] in ('+', '-'):
            courant[0 if ligne[0] == '+' else 1] += 1
    return fichiers


def etiquette_de(entete):
    return re.search(r'comparés à (v\S+) :', entete).group(1)


def mesurer(etiquette):
    if subprocess.run(['git', 'rev-parse', '-q', '--verify', f'refs/tags/{etiquette}^{{commit}}'], cwd=RACINE,
                      capture_output=True).returncode:
        sys.exit(f"Étiquette {etiquette} absente : git fetch --depth=1 --no-tags "
                 f"https://github.com/prusa3d/Prusa-Firmware-Buddy.git refs/tags/{etiquette}:refs/tags/{etiquette}")
    # M, D, T : fichiers de l'étiquette modifiés, supprimés ou changés de type ; sans renommage (un renommé = retiré + créé)
    patch = subprocess.run(['git', '-c', 'core.quotePath=false', 'diff', '--no-renames', '--no-ext-diff', '--no-color',
                            '-U0', '--diff-filter=MDT', etiquette, 'HEAD'], cwd=RACINE, capture_output=True, check=True,
                           text=True, encoding='utf-8', errors='replace').stdout
    return etiquette, {c: v for c, v in surface(patch).items() if not est_a_nous(c)}


def texte(etiquette, fichiers):
    a, r, b = (sum(v[i] for v in fichiers.values()) for i in range(3))
    lignes = [f'# Fichiers de Prusa modifiés par OneDrop3D, comparés à {etiquette} : {len(fichiers)} fichiers, +{a} -{r} lignes, {b} blocs.',
              '# Produit par utils/od3d/surface_prusa.py ecrire ; la CI vérifie la liste, pas les chiffres. Voir doc/od3d/FUSION_PRUSA.md.',
              '# ajoutées\tretirées\tblocs\tchemin']
    lignes += [f'{v[0]}\t{v[1]}\t{v[2]}\t{c}' for c, v in sorted(fichiers.items())]
    return '\n'.join(lignes) + '\n'


def lire_reference():
    with open(REFERENCE, encoding='utf-8') as f:
        return {l.rstrip('\n').split('\t')[3] for l in f if l.strip() and not l.startswith('#')}


def ecarts(attendus, actuels):
    """(nouveaux fichiers de Prusa touchés, fichiers redevenus ceux de Prusa)"""
    return sorted(actuels - attendus), sorted(attendus - actuels)


def self_test():
    patch = '\n'.join([
        'diff --git a/src/common/marlin_server.cpp b/src/common/marlin_server.cpp',
        'index 1111111..2222222 100644',
        '--- a/src/common/marlin_server.cpp',
        '+++ b/src/common/marlin_server.cpp',
        '@@ -10,0 +11 @@ void a() {',
        '+    od3d::x::step();',
        '@@ -20,2 +21 @@ void b() {',
        '--- un commentaire Lua retiré, pas un en-tête',
        '-    old();',
        '+    new();',
        '\\ No newline at end of file',
        'diff --git a/lib/old file.c b/lib/old file.c',
        'deleted file mode 100644',
        '--- a/lib/old file.c\t',
        '+++ /dev/null',
        '@@ -1,2 +0,0 @@',
        '-int a;',
        '-int b;',
        'diff --git a/res/logo.png b/res/logo.png',
        'index 3333333..4444444 100644',
        'Binary files a/res/logo.png and b/res/logo.png differ',
        'diff --git a/src/gui/od3d/screen_od3d.cpp b/src/gui/od3d/screen_od3d.cpp',
        '--- a/src/gui/od3d/screen_od3d.cpp',
        '+++ b/src/gui/od3d/screen_od3d.cpp',
        '@@ -1 +1 @@',
        '-a',
        '+b',
        '',
    ])
    s = surface(patch)
    assert s['src/common/marlin_server.cpp'] == [2, 2, 2], s
    assert s['lib/old file.c'] == [0, 2, 1], s
    assert s['res/logo.png'] == [0, 0, 1], s
    assert est_a_nous('src/gui/od3d/screen_od3d.cpp') and est_a_nous('.github/workflows/od3d.yml')
    assert est_a_nous('src/lang/po/fr/Prusa-Firmware-Buddy_fr.po') and est_a_nous('src/marlin_stubs/M2010_od3d.cpp')
    assert not est_a_nous('src/common/marlin_server.cpp') and not est_a_nous('src/lang/po/Prusa-Firmware-Buddy.pot')
    t = texte('v9.1.0', {c: v for c, v in s.items() if not est_a_nous(c)})
    assert '3 fichiers, +2 -4 lignes, 4 blocs' in t and t.splitlines()[3] == '0\t2\t1\tlib/old file.c', t
    assert etiquette_de(t) == 'v9.1.0' and etiquette_de(texte('v9.2.1-alpha', {})) == 'v9.2.1-alpha'
    assert ecarts({'a', 'b'}, {'b', 'c'}) == (['c'], ['a'])
    print('surface_prusa : auto-test OK')


def main():
    action = sys.argv[1] if len(sys.argv) > 1 else ''
    if action == '--test':
        return self_test()
    if action not in ('ecrire', 'verifier'):
        sys.exit(__doc__)
    if action == 'ecrire' and len(sys.argv) > 2:
        etiquette = sys.argv[2]
    else:
        with open(REFERENCE, encoding='utf-8') as f:
            etiquette = etiquette_de(f.readline())
    etiquette, fichiers = mesurer(etiquette)
    a, r = sum(v[0] for v in fichiers.values()), sum(v[1] for v in fichiers.values())
    if action == 'ecrire':
        with open(REFERENCE, 'w', encoding='utf-8') as f:
            f.write(texte(etiquette, fichiers))
        print(f'{len(fichiers)} fichiers de Prusa (+{a} -{r} lignes) écrits dans {os.path.relpath(REFERENCE, RACINE)}')
        return
    nouveaux, rendus = ecarts(lire_reference(), set(fichiers))
    if nouveaux or rendus:
        for c in nouveaux:
            print(f'::error file={c}::Fichier de Prusa touché, absent de doc/od3d/surface_prusa.txt')
        for c in rendus:
            print(f'::error::{c} redevient celui de Prusa (ou n\'existe plus) : à retirer de doc/od3d/surface_prusa.txt')
        print('Si ce choix est voulu : python3 utils/od3d/surface_prusa.py ecrire, puis commiter doc/od3d/surface_prusa.txt')
        sys.exit(1)
    print(f'Surface de Prusa : {len(fichiers)} fichiers touchés (+{a} -{r} lignes), liste à jour')


if __name__ == '__main__':
    main()
