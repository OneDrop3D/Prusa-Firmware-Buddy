#!/usr/bin/env python3
"""Textes du bandeau d'état (UI-03, audit du 11/12) : combien tiennent en entier, par langue.

Le bandeau écrit « action · étape » (en cours) ou « Échec : action · étape » (échec), sur une ligne de la police
font_body (9 px par caractère). Ce script compose les 16 actions × les étapes de op_status_gui_od3d.cpp dans chaque
langue et compte ceux qui tiennent sans « ... » dans l'en-tête :
  - en cours, avec « Annuler » (la place la plus courte : chargement, préchargement…) : 34 caractères ;
  - en cours, sans « Annuler » : 43 caractères ;
  - échec ou question (chevron à droite) : 41 caractères.
Largeurs de ui::status_band et ui::header_parts (ui_od3d.cpp) : bandeau de x 40 à 472, anneau 16 à 6 px du bord,
texte à 8 px de lui, marge droite de 12 ; « Annuler » 9 caractères + 2 × 2 ; chevron 10 + 8.

  mesure     le tableau, par langue
  verifier   échoue si une langue passe sous le plancher (PLANCHERS : la mesure du 11/12 après correction), ou si un mot
             d'un bloc de l'écran Impression est coupé (17/12 : 12 caractères par ligne, deux lignes au plus, une seule
             au-dessus d'une valeur)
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
PLACES = {'annuler': 34, 'en_cours': 43, 'echec': 41}
# Pourcentage de textes entiers au moins, par langue et par place (verifier)
PLANCHERS = {
    'en': (74, 99, 74), 'cs': (81, 98, 69), 'de': (79, 98, 75), 'es': (69, 99, 69),
    'fr': (50, 90, 45), 'it': (64, 95, 59), 'pl': (63, 93, 68),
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


def mesure():
    lignes = {}
    for langue in LANGUES:
        en_cours, echecs = textes(langue)
        def part(liste, place):
            return 100 * sum(len(t) <= place for t in liste) // len(liste)
        lignes[langue] = (part(en_cours, PLACES['annuler']), part(en_cours, PLACES['en_cours']), part(echecs, PLACES['echec']), len(en_cours))
    return lignes


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else 'mesure'
    lignes = mesure()
    print('langue  avec Annuler  en cours  échec   (% de textes entiers ; textes par colonne : ' + str(next(iter(lignes.values()))[3]) + ')')
    for langue, (a, b, c, _n) in lignes.items():
        print(f'{langue:6}  {a:11}%  {b:7}%  {c:5}%')
    if cmd == 'verifier':
        sous = [f'{langue} : {lignes[langue][:3]} sous {p}' for langue, p in PLANCHERS.items() if any(v < m for v, m in zip(lignes[langue], p))]
        for s in sous:
            print(f'::error::Bandeau : moins de textes entiers qu\'avant (raccourcir le texte ou la traduction) : {s}')
        coupes = list(blocs_coupes())
        for b in coupes:
            print(f"::error::Bloc de l'écran Impression coupé : {b}")
        if sous or coupes:
            sys.exit(1)


if __name__ == '__main__':
    main()
