#!/usr/bin/env python3
"""Textes du bandeau d'état (UI-03, audit du 11/12) : combien tiennent en entier, par langue.

Le bandeau écrit « action · étape » (en cours) ou « Échec : action · étape » (échec), sur une ligne de la police
font_body (chasses de polices_od3d.py). Ce script compose les 16 actions × les étapes de op_status_gui_od3d.cpp dans chaque
langue et compte ceux qui tiennent sans « ... » dans l'en-tête :
  - en cours, échec ou question (chevron à droite) : 372 px.
Largeurs de ui::status_band et ui::header_parts (ui_od3d.cpp) : bandeau de x 42 à 472, anneau 16 à 8 px du bord,
texte à 8 px de lui, marge droite de 12 ; chevron 10 + 4.

  mesure     le tableau, par langue
  verifier   échoue si une langue passe sous le plancher (PLANCHERS : la mesure du 25/12, nouvelle police), ou si un mot
             d'un bloc de l'écran Impression est coupé (17/12 : deux lignes au plus, une seule
             au-dessus d'une valeur), ou un titre d'en-tête (TEST-3, 20/12 ; ceux de Prusa, 26/12), ou le nom ou
             l'étape d'une opération dans la pastille de l'en-tête (GUI-4, 20/12), ou une ligne de texte d'une
             ligne de menu (DIV-1, 20/12) ou d'une note de liste (26/12)
"""

import re
import sys
from pathlib import Path

import polib
from polices_od3d import largeur

RACINE = Path(__file__).resolve().parents[2]
SOURCE = RACINE / 'src' / 'gui' / 'od3d' / 'op_status_gui_od3d.cpp'
PO = RACINE / 'src' / 'lang' / 'po'
LANGUES = ['en', 'cs', 'de', 'es', 'fr', 'it', 'pl']
SEP = ' · '
PLACE = 372
# Pourcentage de textes entiers au moins, par langue et par place (verifier)
PLANCHERS = {
    'en': (100, 97), 'cs': (100, 97), 'de': (98, 96), 'es': (100, 92), 'fr': (95, 70), 'it': (98, 90), 'pl': (97, 91),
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


# Blocs de l'écran Impression (page_printing_od3d : 152 px, l'icône, 96 px de texte : ui::tile_text)
BLOC = 96
AVEC_VALEUR = ['Speed', 'Live Z', 'Pressure']


def couper(texte, place):
    """Les lignes de texte sur place px, coupé aux espaces (text::next_line)"""
    lignes = ['']
    for mot in texte.split():
        essai = f'{lignes[-1]} {mot}'.strip()
        if lignes[-1] and largeur(essai) > place:
            lignes.append(mot)
        else:
            lignes[-1] = essai
    return lignes


def blocs_coupes():
    ecran = (RACINE / 'src' / 'gui' / 'od3d' / 'screen_printing_od3d.cpp').read_text(encoding='utf-8')
    mots = re.findall(r'assign\(model\.(?:adjust|pause|stop), ui::tr\(N_\("([^"]+)"\)\)\)', ecran)
    assert len(mots) > 10, 'libellés des blocs introuvables'
    for langue in LANGUES:
        _ = traducteur(langue)
        for m in sorted({*mots, *AVEC_VALEUR, 'Sleep', 'Turn off the screen'}):
            lignes = couper(_(m), BLOC)
            if len(lignes) > (1 if m in AVEC_VALEUR else 2) or any(largeur(ligne) > BLOC for ligne in lignes):
                yield f'{langue} : « {_(m)} »'


# Titre d'en-tête à côté des trois températures (header_parts, heure sur 24 h), dans la petite police
TITRE = 178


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
            if largeur(titre) > TITRE:
                yield f'{langue} : « {titre} » ({largeur(titre)} px, {TITRE} au plus)'


# Titres en capitales des écrans de Prusa, écrits en minuscules par MenuHeader (title_case) ; sans retour, 34 points de plus.
# Ceux des autres imprimantes, et de l'ancien en-tête de Prusa (screen_opt_*), ne sont pas à nous
PAS_LES_NOTRES = {'BED LEVEL CORRECTION', 'ENCLOSURE SETTINGS', 'GANTRY SQUARENESS', 'INTERNAL STORAGE', 'MULTITOOL FILAMENT CHANGE',
                  'NOZZLE CLEANER CALIBRATION', 'SELECT STORAGE', 'TOOL CHANGES', 'TOOL MISMATCH', 'TOOL OFFSETS CALIBRATION', 'TOOLS SETTINGS',
                  'OPENPRINTTAG DETECTED', 'OPENPRINTTAG REMOVED', 'OPENPRINTTAG READER'}
SANS_RETOUR = {'FIRST LAYER CALIBRATION', 'PRINTER SETUP', 'Z AXIS MOVE'}  # leur en-tête est dans un autre fichier que leur titre


def titres_de_prusa_coupes():
    vus = {}
    for f in sorted(p for d in ('gui', 'feature') for p in (RACINE / 'src' / d).rglob('*.[ch]pp') if p.parent.name != 'od3d'):
        source = f.read_text(encoding='utf-8', errors='replace')
        for m in re.findall(r'N?_\("([A-Z0-9%][A-Z0-9\' &./%()-]+)"\)', source):
            vus[m] = vus.get(m) or m in SANS_RETOUR or bool(re.search(r'ScreenFSM|false, true\)', source))
    assert len(vus) > 80, 'titres de Prusa introuvables'
    for langue in LANGUES:
        _ = traducteur(langue)
        for m, sans_retour in sorted(vus.items()):
            titre, place = re.sub(r'%[dic]', '2', _(m)), TITRE + 34 * sans_retour
            if titre == titre.upper():
                titre = titre.title() if langue == 'de' else titre.capitalize()
            if m not in PAS_LES_NOTRES and largeur(titre) > place + 1:  # une lettre finit un point avant sa chasse
                yield f'{langue} : « {titre} » ({largeur(titre)} px, {place} au plus)'


# Pastille de l'en-tête (island_od3d.cpp) : 126 px à côté de l'anneau, 15 octets (Chrome::island_text)
PASTILLE, PASTILLE_OCTETS = 126, 15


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
                if largeur(t) > PASTILLE or len(t.encode()) > PASTILLE_OCTETS:
                    yield f'{langue} : « {t} »'


# Lignes de menu (DIV-1, 20/12) : ui::row écrit le libellé de x = 52 à la valeur (ligne de 460 px).
# Un texte « titre\nexplication » ne se recoupe pas aux mots : sa fin passe en « ... ». Interrupteur 36 px, chevron 16 px
ACCESSOIRE = {'WI_ICON_SWITCH_OFF_ON_t': 36, 'MI_SLEEP_SWITCH': 36, 'IWindowMenuItem': 16}
# Lignes dont la valeur est un texte : leurs valeurs les plus longues (msgid), traduites comme à l'écran
VALEURS = {
    'Speed limits\nTop speed allowed': ['A bit unlocked', 'No one believes', 'Normal (Prusa)'],
    'Plate on the bed\nCold plates: cooler bed': ['CryoGrip Glacier', 'Bambu 257 mm', 'Prusa'],
    'Sensitivity\nThresholds 1000 / 600 / 400 g': ['Low', 'Medium', 'High'],
    'Action\nOn repeated hits': ['Pause the print', 'Warn only'],
    'Interface sounds\nStartup, buttons, alerts, print end': ['Muted', 'Low', 'Normal'],
    'Control\nPID (Prusa) or MPC, experimental': ['PID', 'MPC'],
    'Automatic PA\nShort test before printing': ['Never', 'New spool'],
    'Reuse bed mesh\nCan be changed before each print': ['Not kept', '%d h max'],
    'Bar animations\nBelow the display': ['Filament color', 'Like Prusa'],
    'Accelerometer available\nIts tests are offered': ['Yes', 'No'],
    'Bed hold (Z motor)\nLower: quieter. Released: it drops': ['100 %', 'Released'],
    'Slow cool-down\nBed drops in steps': ['100°C, 240 min', 'Off'],
    'Fan lead\nPrint fan speeds up to 1 s early': ['0.8 s', 'Off'],
    'Last pulse\nPeak above the normal force': ['1234 g'],
    'PLA bed\nLimit, or exact for a Cold file': ['60 °C'], 'PETG bed\nLimit, or exact for a Cold file': ['60 °C'],
    'Delay\nNo touch, knob or job, 1 to 240 min': ['240 min'], 'Heaters delay\nAfter falling asleep, 0: immediately': ['240 min'],
    'Step\nBed drop at each step': ['20 °C'], 'Step length\nMinutes between two steps': ['30 min'],
    'Down to\nBelow it or after 3 h: bed off': ['60 °C'],
    'Purge\nSmall, inside the infill': ['10.0 mm'], 'Retraction\nPushed back exactly on return': ['10.0 mm'],
    'Flow threshold\nThe temperature rises above it': ['30 mm3/s'], 'Maximum rise\n+1 °C per mm3/s above the threshold': ['20 °C'],
}
# (langue, msgid) d'une ligne trop longue laissée à raccourcir : vide depuis le passage final des traductions du 20/12
EN_ATTENTE = set()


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
            places = [460 - 52 - 8 - largeur(_(v)) for v in VALEURS.get(k, [])] or [460 - 52 - (e + 8 if e else 0)]
            lignes, w = _(k).split('\n'), min(places)
            if len(lignes) == 1 and len(couper(lignes[0], w)) > 2 or len(lignes) > 1 and any(largeur(p) > w for p in lignes[:2]):
                if (langue, k) in attendus:
                    attendus.discard((langue, k))
                else:
                    yield f'{langue} : « {_(k)} » ({w} px par ligne)'.replace('\n', '\\n')
    for langue, k in sorted(attendus):
        yield f'{langue} : « {k} » tient : à retirer de EN_ATTENTE'.replace('\n', '\\n')


# Note d'une liste (MI_NOTE, ui::note) : deux lignes au plus, de x = 52 à 460 ; plus longue, elle se recoupe et perd sa fin
def notes_coupees():
    for f in sorted((RACINE / 'src' / 'gui' / 'od3d').glob('*_od3d.[ch]pp')):
        for brut in re.findall(r'MI_NOTE<N_\("((?:[^"\\]|\\.)*)"\)', f.read_text(encoding='utf-8')):
            for langue in LANGUES:
                for ligne in traducteur(langue)(brut.replace('\\n', '\n')).split('\n'):
                    if largeur(ligne) > 408:
                        yield f'{langue} : « {ligne} » ({largeur(ligne)} px, 408 au plus)'


def mesure():
    lignes = {}
    for langue in LANGUES:
        en_cours, echecs = textes(langue)
        def part(liste, place):
            return 100 * sum(largeur(t) <= place for t in liste) // len(liste)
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
        titres = [*titres_coupes(), *titres_de_prusa_coupes()]
        for t in titres:
            print(f"::error::Titre d'en-tête coupé : {t}")
        pastilles = list(pastilles_coupees())
        for t in pastilles:
            print(f"::error::Pastille de l'en-tête coupée : {t}")
        menus = [*menus_coupes(), *notes_coupees()]
        for t in menus:
            print(f"::error::Ligne de menu coupée (raccourcir le texte ou la traduction) : {t}")
        if sous or coupes or titres or pastilles or menus:
            sys.exit(1)


if __name__ == '__main__':
    main()
