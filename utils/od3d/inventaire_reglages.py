#!/usr/bin/env python3
"""Inventaire des Réglages (demande du 08/12 : « redessiner sans rien perdre »).

Parcourt, dans les sources, tout ce que l'onglet Réglages atteint sur la CORE One (MMU3) : les listes BasicScreenMenu<…>,
les MI_SCREEN<…, Écran> et les click() qui ouvrent un écran, depuis l'écran racine. Les « feuilles » sont les éléments
qui n'ouvrent pas une autre liste (interrupteurs, valeurs, écrans à nous ou de Prusa qui ne sont pas des listes).

  inventaire_reglages.py lister            # les feuilles atteintes, une par ligne
  inventaire_reglages.py verifier          # échoue si une feuille de utils/od3d/inventaire_reglages.txt n'est plus atteinte
  inventaire_reglages.py ecrire            # réécrit utils/od3d/inventaire_reglages.txt (après un ajout voulu)

Préprocesseur simplifié : les #if sont évalués avec les options de la CORE One ci-dessous ; une option inconnue vaut vrai.
"""
import os, re, sys

RACINE = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
REFERENCE = os.path.join(RACINE, 'utils', 'od3d', 'inventaire_reglages.txt')
ECRAN_RACINE = 'ScreenSettings'  # od3d::ScreenSettings, l'onglet Réglages (blocs)
# Éléments atteints autrement que par une liste : appui long de la molette dans l'onglet Réglages
EXTRAS = {'ScreenSettings': ['ScreenMenuExperimentalSettings'], 'ScreenMenuSettings': ['ScreenMenuExperimentalSettings']}

# CORE One + MMU3, interface OneDrop3D, versions publiées (sans DEVELOPMENT_ITEMS)
OPTIONS = {
    'HAS_OD3D_UI': 1, 'HAS_MMU2': 1, 'HAS_INDX': 0, 'HAS_TOOLCHANGER': 0, 'HAS_LOADCELL': 1, 'DEVELOPMENT_ITEMS': 0,
    'PRINTER_IS_PRUSA_MINI': 0, 'PRINTER_IS_PRUSA_iX': 0, 'PRINTER_IS_PRUSA_XL': 0, 'PRINTER_IS_PRUSA_MK3_5': 0,
    'HAS_ST7789_DISPLAY': 0, 'HAS_ILI9488_DISPLAY': 1, 'HAS_TOUCH': 1, 'HAS_WASTEBIN_COUNTER': 0, 'HAS_WASTEBIN_FILL_TRACKING': 0,
    'HAS_MODULAR_BED': 0, 'HAS_EMERGENCY_STOP': 1, 'OD3D_PURGE_BIN': 1, 'HAS_ANFC': 1, 'HAS_NOZZLE_CLEANER_LITE': 1, 'HAS_EXTENDED_PRINTER_TYPE': 1,
    'HAS_SIDE_FSENSOR_REMAP': 0, 'HAS_SHEET_PROFILES': 0, 'HAS_CHAMBER_VENTS': 1, 'HAS_15GT_BELTS': 1, 'HAS_PRINTER_VARIANT': 1,
    'HAS_E2EE_SUPPORT': 1, 'HAS_INTERNAL_STORAGE_FLASH': 0, 'HAS_ESP': 1, 'BUDDY_ENABLE_CONNECT': 1, 'HAS_TRANSLATIONS': 1,
    'HAS_SIDE_LEDS': 1, 'HAS_LEDS': 1, 'HAS_LIGHT_DIMMING': 1, 'HAS_ATTACHABLE_ACCELEROMETER': 1, 'HAS_PHASE_STEPPING': 1,
    'HAS_INPUT_SHAPER_CALIBRATION': 1, 'HAS_MANUAL_BELT_TUNING': 1, 'HAS_TOOL_MAPPING': 1, 'HAS_SWITCHABLE_AUTO_RETRACT': 1,
    'HAS_AUTO_RETRACT': 1, 'HAS_CRASH_DETECTION': 1, 'HAS_EXPANSION_JOINTS_GEN_2': 1, 'HAS_SWITCHABLE_HOMING_CALIBRATION': 1,
    'OD3D_MESH_MEMORY': 1, 'HAS_MMU2_OVER_UART': 0, 'HAS_CHAMBER_FILTRATION_API': 1, 'HAS_LIGHTS_MENU': 1,
    'XBUDDY_EXTENSION_VARIANT_IS_STANDARD': 1, 'HAS_FILAMENT_SENSORS_MENU': 1, 'HAS_NOZZLE_THERMAL_COMPENSATION': 1,
}


def evaluer(cond):
    c = re.sub(r'//.*', '', cond).strip()
    c = re.sub(r'defined\s*\(\s*(\w+)\s*\)', lambda m: str(int(m.group(1) in OPTIONS or True)), c)
    c = re.sub(r'(\w+)\s*\(\s*\)', lambda m: str(OPTIONS.get(m.group(1), 1)), c)
    c = re.sub(r'\b(\w+)\s*\(\s*[\w\s,]+\)', lambda m: str(OPTIONS.get(m.group(1), 1)), c)  # ENABLED(X), HAS_DRIVER(X)
    c = c.replace('&&', ' and ').replace('||', ' or ')
    c = re.sub(r'!(?!=)', ' not ', c)
    c = re.sub(r'\b([A-Z_][A-Z0-9_]*)\b', lambda m: str(OPTIONS.get(m.group(1), 1)), c)
    try:
        return bool(eval(c, {}, {}))
    except Exception:
        return True


def pretraiter(texte):
    sortie, pile = [], []  # pile : (branche active, une branche déjà prise, parent actif)
    for ligne in texte.split('\n'):
        s = ligne.strip()
        m = re.match(r'#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)', s)
        if m:
            k, reste = m.groups()
            actif_parent = all(p[0] for p in pile)
            if k in ('if', 'ifdef', 'ifndef'):
                v = evaluer(reste) if k == 'if' else True
                pile.append([actif_parent and v, v, actif_parent])
            elif k == 'elif' and pile:
                p = pile[-1]
                v = (not p[1]) and evaluer(reste)
                p[0] = p[2] and v
                p[1] = p[1] or v
            elif k == 'else' and pile:
                p = pile[-1]
                p[0] = p[2] and not p[1]
                p[1] = True
            elif k == 'endif' and pile:
                pile.pop()
            sortie.append('')
            continue
        sortie.append(ligne if all(p[0] for p in pile) else '')
    return '\n'.join(sortie)


def args_chevrons(texte, debut):
    """Contenu entre le < à debut et son > fermant"""
    n, i = 0, debut
    while i < len(texte):
        if texte[i] == '<':
            n += 1
        elif texte[i] == '>':
            n -= 1
            if n == 0:
                return texte[debut + 1:i]
        i += 1
    return ''


def couper(args):
    args = re.sub(r'//[^\n]*', '', args)
    args = re.sub(r'/\*.*?\*/', '', args, flags=re.S)
    parts, n, cur = [], 0, ''
    for ch in args:
        if ch == '<':
            n += 1
        elif ch == '>':
            n -= 1
        if ch == ',' and n == 0:
            parts.append(cur)
            cur = ''
        else:
            cur += ch
    parts.append(cur)
    out = []
    for p in parts:
        p = re.sub(r'//[^\n]*', '', p)
        p = ' '.join(p.split()).replace('od3d::', '').replace('buddy::openprinttag::', '').replace('::', '')
        # Titres de section et notes (menu_od3d.hpp) : du texte, pas des réglages
        if p and p != 'MI_ALWAYS_HIDDEN' and not p.startswith(('MI_SECTION', 'MI_NOTE')):
            out.append(p)
    return out


def charger():
    listes, bases, ouvre = {}, {}, {}
    for d, _, fichiers in os.walk(os.path.join(RACINE, 'src', 'gui')):
        for f in fichiers:
            if not f.endswith(('.hpp', '.cpp', '.h')):
                continue
            t = pretraiter(open(os.path.join(d, f), encoding='utf-8', errors='replace').read())
            for m in re.finditer(r'(?:using\s+(\w+)\s*=\s*|class\s+(\w+)[^;{]*?public\s+)BasicScreenMenu\s*<', t):
                nom = m.group(1) or m.group(2)
                listes[nom] = couper(args_chevrons(t, m.end() - 1))
            for m in re.finditer(r'class\s+(\w+)\s+(?:final\s+)?:\s*public\s+(\w+)\s*\{', t):
                bases.setdefault(m.group(1), m.group(2))
            for m in re.finditer(r'using\s+(\w+)\s*=\s*MI_SCREEN\s*<', t):
                a = couper(args_chevrons(t, m.end() - 1))
                if len(a) >= 2:
                    ouvre[m.group(1)] = a[1].replace('class ', '').strip()
            for m in re.finditer(r'(?:void|bool)\s+(?:\w+::)*?(MI_\w+)::(?:click|on_item_selected)\s*\([^)]*\)[^{]*\{', t):
                corps = t[m.end():m.end() + 1500].split('\n}\n')[0]
                cibles = re.findall(r'(?:open_screen|ScreenFactory::Screen|open_section)\s*<\s*(?:::)?([\w:]+)\s*>', corps)
                if cibles:
                    ouvre.setdefault(m.group(1), cibles[0].split('::')[-1])
            # Blocs de l'onglet Réglages : les open_screen<…> de la table des blocs
            for m in re.finditer(r'constexpr\s+Block\s+block_defs\s*\[\s*\]\s*=\s*\{(.*?)\n\s*\};', t, re.S):
                listes['ScreenSettings'] = re.findall(r'open_screen\s*<\s*(?:::)?([\w:]+)\s*>', m.group(1))
    return listes, bases, ouvre


def liste_de(ecran, listes, bases):
    vus = set()
    while ecran and ecran not in listes and ecran not in vus:
        vus.add(ecran)
        ecran = bases.get(ecran)
    return listes.get(ecran)


def parcourir(racine):
    listes, bases, ouvre = charger()
    feuilles, vus = set(), set()

    def visiter(ecran, chemin):
        if ecran in vus:
            return
        vus.add(ecran)
        elements = liste_de(ecran, listes, bases)
        if elements is None:
            feuilles.add(ecran)  # écran qui n'est pas une liste : une feuille
            return
        for e in list(elements) + EXTRAS.get(ecran, []):
            e = e.split('::')[-1]
            cible = ouvre.get(e)
            if cible is None and e.startswith('Screen'):
                cible = e
            if cible:
                visiter(cible.split('::')[-1], chemin + [e])
            else:
                feuilles.add(e)

    visiter(racine, [])
    return feuilles


def main():
    action = sys.argv[1] if len(sys.argv) > 1 else 'lister'
    racine = sys.argv[2] if len(sys.argv) > 2 else ECRAN_RACINE
    feuilles = parcourir(racine)
    if action == 'lister':
        print('\n'.join(sorted(feuilles)))
        print(f'{len(feuilles)} feuilles', file=sys.stderr)
    elif action == 'ecrire':
        open(REFERENCE, 'w', encoding='utf-8').write('\n'.join(sorted(feuilles)) + '\n')
        print(f'{len(feuilles)} feuilles écrites dans {REFERENCE}')
    elif action == 'verifier':
        attendues = {l.strip() for l in open(REFERENCE, encoding='utf-8') if l.strip() and not l.startswith('#')}
        manquantes = sorted(attendues - feuilles)
        if manquantes:
            print('Réglages devenus inaccessibles depuis l\'onglet Réglages :\n  ' + '\n  '.join(manquantes))
            sys.exit(1)
        print(f'Inventaire des Réglages : {len(attendues)} éléments, tous accessibles ({len(feuilles - attendues)} de plus)')


if __name__ == '__main__':
    main()
