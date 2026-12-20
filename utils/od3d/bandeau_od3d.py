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
             l'étape d'une opération dans la pastille de l'en-tête (GUI-4, 20/12), ou une ligne de texte d'une
             ligne de menu (DIV-1, 20/12)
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


# Lignes de menu (DIV-1, 20/12) : ui::row écrit le libellé de x = 56 à la valeur (ligne de 460 px, 9 px par caractère).
# Un texte « titre\nexplication » ne se recoupe pas aux mots : sa fin passe en « ... ». Interrupteur 36 px, chevron 16 px
ACCESSOIRE = {'WI_ICON_SWITCH_OFF_ON_t': 36, 'MI_SLEEP_SWITCH': 36, 'IWindowMenuItem': 16}
# Lignes dont la valeur est un texte : leurs valeurs les plus longues (msgid), traduites comme à l'écran
VALEURS = {
    'Speed limits\nMost a file can ask for': ['A bit unlocked', 'No one believes', 'Normal (Prusa)'],
    'Plate on the bed\nCold plates: cooler bed': ['CryoGrip Glacier', 'Bambu 257 mm', 'Prusa'],
    'Sensitivity\nThresholds 1000 / 600 / 400 g': ['Low', 'Normal', 'High'],
    'Action\nOn repeated hits': ['Pause the print', 'Warn only'],
    'Interface sounds\nStartup, buttons, alerts, print end': ['Muted', 'Low', 'Normal'],
    'Control\nPID (Prusa) or MPC, experimental': ['PID', 'MPC'],
    'Automatic PA\nShort test before printing': ['Disabled', 'New spool'],
    'Reuse bed mesh\nCan be changed before each print': ['Disabled', '%d h max'],
    'Bar animations\nBelow the display': ['Filament color', 'Like Prusa'],
    'Accelerometer available\nIts tests are offered': ['Yes', 'No'],
    'Z motor hold\nLower is quieter; Off: the bed may drop': ['100 %', 'Off'],
    'Slow cool-down\nTouch to stop it': ['100°C 240 min', 'Off'],
    'Fan lead\nPrint fan speeds up to 1 s early': ['0.8 s', 'Off'],
    'Last hit\nPeak above the normal force': ['1234 g'],
    'PLA bed\nLimit, or exact for a Cold file': ['60 °C'], 'PETG bed\nLimit, or exact for a Cold file': ['60 °C'],
    'Delay\nNo touch, knob or job, 1 to 240 min': ['240 min'], 'Heaters delay\nAfter falling asleep, 0: immediately': ['240 min'],
    'Step\nBed drop at each step': ['20 °C'], 'Step length\nMinutes between two steps': ['30 min'],
    'Down to\nBelow it: bed off, cool-down over': ['60 °C'],
    'Purge\nSmall, inside the infill': ['10.0 mm'], 'Retraction\nPushed back exactly on return': ['10.0 mm'],
    'Flow threshold\nThe temperature rises above it': ['30 mm3/s'], 'Maximum rise\n+1 °C per mm3/s above the threshold': ['20 °C'],
}
# shortcut: de, cs et pl pas encore raccourcis (audit du 20/12 au soir, passage final des traductions) : à vider ensuite
EN_ATTENTE = {
    ('de', '3D prints with pen holder\nOff if it touches on the right at homing'),
    ('de', 'My filaments\nYour own, order and visibility (Prusa)'),
    ('de', 'Nozzle expansion\nFixes Z as the hot nozzle grows longer'),
    ('de', 'Z motor hold\nLower is quieter; Off: the bed may drop'),
    ('cs', 'Z motor hold\nLower is quieter; Off: the bed may drop'),
    ('pl', '3D prints with pen holder\nOff if it touches on the right at homing'),
    ('pl', 'Chamber climate\nMaterial recipes, slow bed cool-down'),
    ('pl', 'Flow temperature\nHotter before fast moves, MPC only'),
    ('pl', 'Large PA pattern\nManual: numbered lines, pick by eye'),
}


def lignes_de_menu():
    # Constructeurs « MI_X::MI_X(...) : BASE(_("…") » et classes « label = N_("…") » de nos écrans et des menus de Prusa
    for f in [p for d in ('od3d', '') for p in sorted((RACINE / 'src' / 'gui' / d).glob('*.[ch]pp'))]:
        t = re.sub(r'"\s*\n\s*"', '', f.read_text(encoding='utf-8', errors='replace'))
        for m in re.finditer(r'(MI_\w+)::\1\([^)]*\)\s*(?://[^\n]*\s*)*:\s*([\w:<>]+)\s*\(((?:[^;{"]|"(?:[^"\\]|\\.)*")*)', t):
            if s := re.search(r'_\("((?:[^"\\]|\\.)*)"\)', m.group(3)):
                yield m.group(2), s.group(1)
        for m in re.finditer(r'class (MI_\w+)[^{;]*?:\s*public\s+([\w:<>]+)[^{]*\{(.{0,400}?)\};', t, re.S):
            if s := re.search(r'label\s*=\s*N_\("((?:[^"\\]|\\.)*)"\)', m.group(3)):
                yield m.group(2), s.group(1)


def menus_coupes():
    vus = {}
    for base, brut in lignes_de_menu():
        vus[brut.encode().decode('unicode_escape').encode('latin1').decode('utf-8')] = base
    assert len(vus) > 200, 'lignes de menu introuvables'
    absents = set(VALEURS) - set(vus)
    assert not absents, f'VALEURS à mettre à jour (texte changé dans le code) : {absents}'
    attendus = set(EN_ATTENTE)
    for langue in LANGUES:
        _ = traducteur(langue)
        for k, base in sorted(vus.items()):
            e = ACCESSOIRE.get(base, 0)
            places = [(460 - 56 - 8 - 9 * len(_(v))) // 9 for v in VALEURS.get(k, [])] or [(460 - 56 - (e + 8 if e else 0)) // 9]
            lignes, w = _(k).split('\n'), min(places)
            if len(lignes) == 1 and len(lignes[0]) > 2 * w or len(lignes) > 1 and any(len(p) > w for p in lignes[:2]):
                if (langue, k) in attendus:
                    attendus.discard((langue, k))
                else:
                    yield f'{langue} : « {_(k)} » ({w} caractères par ligne)'.replace('\n', '\\n')
    for langue, k in sorted(attendus):
        yield f'{langue} : « {k} » tient : à retirer de EN_ATTENTE'.replace('\n', '\\n')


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
        menus = list(menus_coupes())
        for t in menus:
            print(f"::error::Ligne de menu coupée (raccourcir le texte ou la traduction) : {t}")
        if sous or coupes or titres or pastilles or menus:
            sys.exit(1)


if __name__ == '__main__':
    main()
