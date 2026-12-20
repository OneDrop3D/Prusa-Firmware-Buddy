#!/usr/bin/env python3
"""Textes du bandeau d'état (UI-03, audit du 11/12) : combien tiennent en entier, par langue.

Le bandeau écrit « action · étape » (en cours) ou « Échec : action · étape » (échec), sur une ligne de la police
font_body (9 px par caractère). Ce script compose les 16 actions × les étapes de op_status_gui_od3d.cpp dans chaque
langue et compte ceux qui tiennent sans « ... » dans l'en-tête :
  - en cours, échec ou question (chevron à droite) : 41 caractères.
Largeurs de ui::status_band et ui::header_parts (ui_od3d.cpp) : bandeau de x 40 à 472, anneau 16 à 6 px du bord,
texte à 8 px de lui, marge droite de 12 ; chevron 10 + 8.

  mesure     le tableau, par langue
  verifier   échoue si une langue passe sous le plancher (PLANCHERS : la mesure du 11/12 après correction), ou si un mot
             d'un bloc de l'écran Impression est coupé (17/12 : 12 caractères par ligne, deux lignes au plus, une seule
             au-dessus d'une valeur), ou un titre d'en-tête (TEST-3, 20/12), ou le nom ou
             l'étape d'une opération dans la pastille de l'en-tête (GUI-4, 20/12)
"""

import re
import sys
import textwrap
from pathlib import Path

import polib

RACINE = Path(__file__).resolve().parents[2]
SOURCE = RACINE / 'src' / 'gui' / 'od3d' / 'op_status_gui_od3d.cpp'
PO = RACINE / 'src' / 'lang' / 'po'
LANGUES = ['en', 'cs', 'de', 'es', 'fr', 'it', 'pl']
SEP = ' · '
PLACE = 41
# Pourcentage de textes entiers au moins, par langue et par place (verifier)
PLANCHERS = {
    'en': (97, 74), 'cs': (98, 69), 'de': (98, 75), 'es': (97, 69), 'fr': (83, 45), 'it': (90, 59), 'pl': (89, 68),
}


def msgids_de(fonction_debut, fonction_fin):
    texte = SOURCE.read_text(encoding='utf-8')
    corps = texte[texte.index(fonction_debut):texte.index(fonction_fin)]
    vus = []
    for m in re.findall(r'N_\("((?:[^"\\]|\\.)*)"\)', corps):
        if m not in vus:
            vus.append(m)
    return vus


def traducteur(langue):
    if langue == 'en':
        return lambda s: s
    table = {e.msgid: e.msgstr for e in polib.pofile(str(PO / langue / f'Prusa-Firmware-Buddy_{langue}.po'), wrapwidth=0)
             if e.msgstr and not e.fuzzy and not e.obsolete}
    return lambda s: table.get(s, s)


def textes(langue):
    _ = traducteur(langue)
    etapes = msgids_de('const char *step_text(', 'void action_text(')
    actions = [_(a).replace('%d', '2') for a in msgids_de('void action_text(', 'const char *text(')]
    en_cours = [a + SEP + _(e) for a in actions for e in etapes]
    echecs = [_('%s failed').replace('%s', a) + SEP + _(e) for a in actions for e in etapes]
    return en_cours, echecs


# Blocs de l'écran Impression (page_printing_od3d : 152 px, l'icône, 114 px de texte)
COLONNES = 12
AVEC_VALEUR = ['Speed', 'Live Z', 'Pressure']


def blocs_coupes():
    ecran = (RACINE / 'src' / 'gui' / 'od3d' / 'screen_printing_od3d.cpp').read_text(encoding='utf-8')
    mots = re.findall(r'assign\(model\.(?:adjust|pause|stop), ui::tr\(N_\("([^"]+)"\)\)\)', ecran)
    assert len(mots) > 10, 'libellés des blocs introuvables'
    for langue in LANGUES:
        _ = traducteur(langue)
        for m in sorted({*mots, *AVEC_VALEUR, 'Sleep'}):
            lignes = textwrap.wrap(_(m), COLONNES, break_long_words=False, break_on_hyphens=False)
            if len(lignes) > (1 if m in AVEC_VALEUR else 2) or any(len(ligne) > COLONNES for ligne in lignes):
                yield f'{langue} : « {_(m)} »'


# Titre d'en-tête à côté des trois températures (header_parts, heure sur 24 h : 178 px, 9 px par caractère)
TITRE = 19


def titres_coupes():
    chaine = r'N?_\("((?:[^"\\]|\\.)*)"\)'
    vus = set()
    for f in sorted((RACINE / 'src' / 'gui' / 'od3d').glob('*_od3d.[ch]pp')):
        source = f.read_text(encoding='utf-8')
        # Nos menus, le titre de leurs listes de choix, puis chaque texte d'un header(…) ou d'un set_title(…)
        vus.update(re.findall(r'(?:BasicScreenMenu|MenuItemSelectMenu)\(' + chaine, source))
        for bloc in re.findall(r'header\(this,[^;{]*?, true\)|set_title\([^;]*;', source):
            vus.update(re.findall(chaine, bloc))
    assert len(vus) > 40, 'titres introuvables'
    for langue in LANGUES:
        _ = traducteur(langue)
        for m in sorted(vus):
            titre = re.sub(r'%[di]', '2', _(m.replace('\\n', '\n').replace('\\xC2\\xB7', '·')).split('\n')[0])
            if len(titre) > TITRE:
                yield f'{langue} : « {titre} » ({len(titre)} caractères, {TITRE} au plus)'


# Pastille de l'en-tête (island_od3d.cpp) : 13 caractères à côté de l'anneau, 15 octets (Chrome::island_text)
PASTILLE, PASTILLE_OCTETS = 13, 15


def pastilles_coupees():
    source = (RACINE / 'src' / 'gui' / 'od3d' / 'island_od3d.cpp').read_text(encoding='utf-8')
    noms = source[source.index('string_view_utf8 process_name('):source.index('const char *stage_word(')]
    mots = re.findall(r'N_\("([^"]+)"\)', source[source.index('const char *stage_word('):source.index('print_tone(')])
    noms = dict(re.findall(r'case Process::(\w+):\s*return (?:_|string_view_utf8::MakeCPUFLASH)\("([^"]+)"\)', noms))
    # Ce que process_face() écrit après chaque nom ; l'assistant : son nom de repli et « 12/15 »
    etapes = {'pa': ['12/15', *mots], 'min_temp': ['12/15', *[m for m in mots if m != 'loading']], 'e_jump': ['12/15', 'heating'],
              'mmu_rub': ['25/50'], 'music': [''], 'hit_test': ['']}
    assert len(noms) >= 11 and len(mots) == 4, 'noms de la pastille introuvables'
    assert '_("Calib.")' in source
    for langue in LANGUES:
        _ = traducteur(langue)
        for cas, nom in {**noms, 'calibration': 'Calib.'}.items():
            for e in (['12/15'] if cas == 'calibration' else etapes.get(cas, ['100%'])):
                t = f'{_(nom)} {_(e)}'.strip()
                if len(t) > PASTILLE or len(t.encode()) > PASTILLE_OCTETS:
                    yield f'{langue} : « {t} »'


def mesure():
    lignes = {}
    for langue in LANGUES:
        en_cours, echecs = textes(langue)
        def part(liste, place):
            return 100 * sum(len(t) <= place for t in liste) // len(liste)
        lignes[langue] = (part(en_cours, PLACE), part(echecs, PLACE), len(en_cours))
    return lignes


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else 'mesure'
    lignes = mesure()
    print('langue  en cours  échec   (% de textes entiers ; textes par colonne : ' + str(next(iter(lignes.values()))[2]) + ')')
    for langue, (a, b, _n) in lignes.items():
        print(f'{langue:6}  {a:7}%  {b:5}%')
    if cmd == 'verifier':
        sous = [f'{langue} : {lignes[langue][:2]} sous {p}' for langue, p in PLANCHERS.items() if any(v < m for v, m in zip(lignes[langue], p))]
        for s in sous:
            print(f'::error::Bandeau : moins de textes entiers qu\'avant (raccourcir le texte ou la traduction) : {s}')
        coupes = list(blocs_coupes())
        for b in coupes:
            print(f"::error::Bloc de l'écran Impression coupé : {b}")
        titres = list(titres_coupes())
        for t in titres:
            print(f"::error::Titre d'en-tête coupé : {t}")
        pastilles = list(pastilles_coupees())
        for t in pastilles:
            print(f"::error::Pastille de l'en-tête coupée : {t}")
        if sous or coupes or titres or pastilles:
            sys.exit(1)


if __name__ == '__main__':
    main()
