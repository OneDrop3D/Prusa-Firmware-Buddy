#!/usr/bin/env python3
"""OneDrop3D (lot UI-0) : nomme les écrans de OD3D_UI.CSV, la mesure de l'écran écrite sur la clé par M2010.

La colonne screen est l'adresse de la fonction qui crée l'écran dessiné (ScreenFactory::Screen<T>), ou celle de la
vtable du dialogue du dessus. Le script la cherche dans l'ELF du même firmware (artefact « elf-pile » de la CI : le
fichier sans extension) et ajoute la colonne screen_name. Les lignes « # » (un vidage, avec la version du firmware)
sont recopiées telles quelles (« # stack … » comprises). Un fichier commencé par un firmware plus ancien (13, 15 colonnes :
M2010 ajoute à la suite sans réécrire l'en-tête) est aligné : en-tête complet, cases vides là où la mesure n'existait pas.
Pour un écran entier repeint (whole=1), deux colonnes de plus après screen_name : le débit apparent du lien avec l'écran
(bytes × 8 / dma_wait_us, en Mbit/s) et le temps hors fil (draw_us − dma_wait_us, en µs) (T111).

    python3 utils/od3d/decode_ui_csv.py OD3D_UI.CSV coreone_release_boot_8.0.2-OD3D > OD3D_UI_noms.csv
    python3 utils/od3d/decode_ui_csv.py --test
"""
import bisect
import csv
import shutil
import struct
import subprocess
import sys


def symbols(elf: bytes):
    """[(adresse, taille, symbole)] des fonctions et objets d'un ELF 32 bits petit-boutiste, triés par adresse"""
    if elf[:4] != b'\x7fELF' or elf[4] != 1 or elf[5] != 1:
        raise ValueError('ELF 32 bits petit-boutiste attendu (firmware de la CI)')
    (shoff, ) = struct.unpack_from('<I', elf, 32)
    shentsize, shnum = struct.unpack_from('<HH', elf, 46)
    sections = [struct.unpack_from('<10I', elf, shoff + i * shentsize) for i in range(shnum)]
    found = []
    for sh in sections:
        if sh[1] != 2:  # SHT_SYMTAB
            continue
        strtab = sections[sh[6]]
        names = elf[strtab[4]:strtab[4] + strtab[5]]
        for off in range(sh[4], sh[4] + sh[5], 16):
            name, value, size, info = struct.unpack_from('<3IB', elf, off)
            if size and info & 0xf in (1, 2):  # STT_OBJECT, STT_FUNC (adresse avec le bit Thumb, comme le pointeur)
                found.append((value, size, names[name:names.index(b'\0', name)].decode()))
    return sorted(found)


def lookup(table, starts, address):
    """Symbole qui contient address (un objet pointe 8 octets après le début de sa vtable), ou None"""
    i = bisect.bisect_right(starts, address) - 1
    if i >= 0 and address < table[i][0] + table[i][1]:
        return table[i][2]
    return None


def demangle(names):
    """{symbole: nom lisible} ; sans c++filt, le symbole brut"""
    tool = shutil.which('c++filt') or shutil.which('arm-none-eabi-c++filt') or shutil.which('llvm-cxxfilt')
    if not tool or not names:
        return {s: s for s in names}
    out = subprocess.run([tool], input='\n'.join(names), capture_output=True, text=True, check=True).stdout.split('\n')
    return {s: pretty(n) for s, n in zip(names, out)}


def pretty(name):
    """« vtable for X » → X ; « … ScreenFactory::Screen<X>(PrimitiveAny<4u> const&) » → X"""
    name = name.removeprefix('vtable for ')
    if 'ScreenFactory::Screen<' in name:
        name = name.split('ScreenFactory::Screen<', 1)[1].rsplit('>(', 1)[0]
    return name


# Colonnes de M2010 (perf_od3d.cpp), dans l'ordre : chaque lot n'en ajoute qu'à la fin (art_reads, art_bytes, whole le
# 08/12 ; res_reads, res_us le 09/12 ; black_ms le 10/12, plus écrite depuis le 11/12 (T135) : gardée pour lire un ancien
# fichier, vide dans un nouveau)
COLUMNS = ['t_ms', 'screen', 'cause', 'input_ms', 'draws', 'span_ms', 'draw_us', 'bytes', 'windows', 'dma_wait_us', 'art_reads',
           'art_bytes', 'whole', 'res_reads', 'res_us', 'black_ms']
# Légende (dans le CSV lui-même jusqu'au 26/12) :
# - art_reads, art_bytes : illustration du thème lue dans la flash externe ; whole=1 : écran entier (changement de page).
#   Un fichier commencé avant n'a pas ces colonnes dans son en-tête
# - res_reads, res_us : lectures des icônes de /system/res/qoi.data, et temps passé à les chercher et à les lire
# - lignes « u », screen = étape (STEPS) + 256 × lectures coupées : draw_us = travail, input_ms = tranche la plus longue,
#   draws = tranches, bytes = lus, windows = lectures USB, dma_wait_us = attente de la clé ; étapes 3 et 10 : input_ms =
#   plus longue attente entre deux tours de l'interface
# - lignes « u » 3, 11, 12, 13, du geste aux images (22/12) : span_ms = du doigt à toutes les images, draw_us = du doigt au
#   début de la page, input_ms = plus long tour, bytes et windows = USB depuis le doigt
# - lignes « h » : bytes = tas libre avant, dma_wait_us = après, windows = 1 dossier 2 informations 4 vignettes, draws = Ko
#   de vignettes
# - lignes « b », essai de l'affichage (T101) : screen = page, draws = dessins complets, draw_us = médiane, art_bytes = min
#   µs, res_us = max µs, dma_wait_us = attente médiane du DMA, windows = par dessin, res_reads = octets par image (0 : pas de
#   tas, chemin lent), bytes = tas libre
# - « # touch » : ghosts = contacts rejetés depuis le démarrage (tactile coupé 5 s chacun)
# Calculées ici, pour les lignes whole=1 seulement (T111)
DERIVED = ['mbit_s', 'off_wire_us']


def derived(row):
    """[débit apparent en Mbit/s, temps hors fil en µs] d'un écran entier repeint ; cases vides sinon"""
    at = {name: i for i, name in enumerate(COLUMNS)}
    if len(row) <= at['whole'] or row[at['whole']] != '1':
        return [''] * len(DERIVED)
    draw_us, data, wait_us = (int(row[at[k]]) for k in ('draw_us', 'bytes', 'dma_wait_us'))
    return [f'{data * 8 / wait_us:.1f}' if wait_us else '', str(draw_us - wait_us)]


def aligned(row, width):
    """La ligne complétée de cases vides jusqu'à width colonnes : screen_name tombe dans la même colonne partout"""
    return row + [''] * (width - len(row))


# Onglet Imprimer (AUDIT_PERF_IMPRIMER.md) : lignes « u » (lecture de la clé) et « h » (tas), screen = étape
STEPS = {0: 'tas', 1: 'dossier', 2: 'carte', 3: 'page', 4: 'aperçu', 5: "image de l'aperçu",
         6: 'vignettes de la page (flash externe)', 7: 'vignette écrite (tâche de fond)', 8: "lecture d'avance",
         9: 'onglet ouvert (noms à l\'écran)', 10: 'plus longue attente (en quittant)',
         11: 'accueil : du geste à l\'image', 12: "Avant l'impression : du geste à l'image", 13: "Impression : du geste à l'image"}


def is_step(row):
    return len(row) > 2 and row[2] in ('u', 'h', 'b')


def step_name(row):
    """L'étape, et pour « u » les demandes d'un secteur dues à un tampon décalé (256 × dans la colonne screen) ; « b » :
    la page de l'essai de l'affichage (T101), dessinée draws fois"""
    value = int(row[1], 16)
    if row[2] == 'b':
        return f"essai de l'affichage : page {value}"
    name = STEPS.get(value & 0xff, '?')
    return f'{name} ({value >> 8} décalées)' if row[2] == 'u' and value >> 8 else name


def decode(lines, table, out):
    starts = [t[0] for t in table]
    rows = []
    for line in lines:
        if line.startswith('#') or not line.strip():
            rows.append(line.rstrip('\n'))
        else:
            rows.append(next(csv.reader([line])))
    found = sorted({lookup(table, starts, int(r[1], 16)) for r in rows if isinstance(r, list) and r[0] != 't_ms' and not is_step(r)} - {None})
    names = demangle(found)
    width = max([len(COLUMNS)] + [len(r) for r in rows if isinstance(r, list)])
    writer = csv.writer(out, lineterminator='\n')
    for r in rows:
        if isinstance(r, str):
            out.write(r + '\n')
        elif r[0] == 't_ms':
            writer.writerow(aligned(COLUMNS if COLUMNS[:len(r)] == r else r, width) + ['screen_name'] + DERIVED)
        elif is_step(r):
            writer.writerow(aligned(r, width) + [step_name(r)] + [''] * len(DERIVED))
        else:
            symbol = lookup(table, starts, int(r[1], 16))
            writer.writerow(aligned(r, width) + [names[symbol] if symbol else '?'] + derived(r))


def self_test():
    # ELF minimal : en-tête, sections nulle, symtab, strtab ; une vtable, une fonction de création, une étiquette
    creator = b'_ZN13ScreenFactory6ScreenIN4od3d10ScreenHomeEJEEE17static_unique_ptrI8screen_tERK12PrimitiveAnyILj4EE'
    strtab = b'\0_ZTV8MsgBoxOk\0' + creator + b'\0label\0'
    entries = ((0, 0, 0, 0), (1, 0x08100100, 0x30, 1), (15, 0x08100041, 0x20, 2), (16 + len(creator), 0x08100000, 0x40, 0))
    syms = b''.join(struct.pack('<3IBBH', n, v, size, info, 0, 1) for n, v, size, info in entries)
    shoff = 52 + len(strtab) + len(syms)
    header = b'\x7fELF\x01\x01\x01' + bytes(9) + struct.pack('<2H5I6H', 2, 40, 1, 0, 0, shoff, 0, 52, 0, 0, 40, 3, 2)
    sections = bytes(40) + struct.pack('<10I', 0, 2, 0, 0, 52 + len(strtab), len(syms), 2, 0, 4, 16) + struct.pack(
        '<10I', 0, 3, 0, 0, 52, len(strtab), 0, 0, 1, 0)
    table = symbols(header + strtab + syms + sections)
    assert [t[2] for t in table] == [creator.decode(), '_ZTV8MsgBoxOk'], table  # pas l'étiquette (STT_NOTYPE)
    starts = [t[0] for t in table]
    assert lookup(table, starts, 0x08100041) == creator.decode()  # pointeur de fonction Thumb
    assert lookup(table, starts, 0x08100108) == '_ZTV8MsgBoxOk'  # vptr = vtable + 8
    assert lookup(table, starts, 0x08100080) is None  # entre les deux
    assert pretty('static_unique_ptr<screen_t> ScreenFactory::Screen<od3d::ScreenHome>(PrimitiveAny<4u> const&)') == 'od3d::ScreenHome'
    assert pretty('vtable for MsgBoxOk') == 'MsgBoxOk'

    class Out:
        text = ''

        def write(self, s):
            Out.text += s

    pad = ',' * (len(COLUMNS) - 3)  # lignes d'essai de 3 colonnes, complétées
    end = ',' * len(DERIVED)  # débit et temps hors fil : vides hors des lignes whole=1
    header = ','.join(COLUMNS + ['screen_name'] + DERIVED)
    decode(['t_ms,screen,cause\n', '# dump\n', '12,0x08100041,k\n', '13,0x00000004,-\n', '14,0x00000f02,u\n', '15,0x00000001,u\n',
            '16,0x00000000,h\n', '17,0x00000004,b\n'], table, Out())
    lines = Out.text.splitlines()
    assert lines[0] == header and lines[1] == '# dump', lines
    assert lines[2].startswith('12,0x08100041,k' + pad + ',') and lines[2] != '12,0x08100041,k' + pad + ',?' + end, lines
    assert lines[3] == '13,0x00000004,-' + pad + ',?' + end, lines
    assert lines[4] == '14,0x00000f02,u' + pad + ',carte (15 décalées)' + end, lines
    assert lines[5] == '15,0x00000001,u' + pad + ',dossier' + end, lines
    assert lines[6] == '16,0x00000000,h' + pad + ',tas' + end, lines
    assert lines[7] == '17,0x00000004,b' + pad + ",essai de l'affichage : page 4" + end, lines

    # Fichier commencé par la .47 (13 colonnes), puis des lignes du 09/12 (15) et du 10/12 (16) : screen_name dans la
    # même colonne ; débit et temps hors fil des lignes whole=1 (460 800 o en 9 000 µs : 409,6 Mbit/s, 31 000 µs hors fil)
    Out.text = ''
    old = '13,0x00000004,-,,1,40,40000,460800,30,9000,35,57000,1'
    decode([','.join(COLUMNS[:13]) + '\n', old + '\n', old + ',120,8000\n', old + ',120,8000,430\n'], table, Out())
    lines = Out.text.splitlines()
    assert lines[0] == header, lines
    assert lines[1] == old + ',,,,?,409.6,31000', lines
    assert lines[2] == old + ',120,8000,,?,409.6,31000', lines
    assert lines[3] == old + ',120,8000,430,?,409.6,31000', lines
    assert len({len(next(csv.reader([line]))) for line in lines}) == 1, lines

    # Fichier du 10/12 (16 colonnes) : une page entière, une animation, sans attente du DMA, et les lignes « # stack »
    # que M2010 ajoute à la fin d'un vidage (T132) : recopiées, jamais comptées comme des dessins
    Out.text = ''
    page = '20,0x00000004,t,450.00,1,440,440000,401760,330,96000,0,0,1,12,9000,445'
    still = '21,0x00000004,-,,1,1,800,2000,4,100,0,0,0,0,0,0'
    no_dma = '22,0x00000004,t,90.00,1,88,88000,8,1,0,0,0,1,0,0,0'
    decode([','.join(COLUMNS) + '\n', page + '\n', still + '\n', no_dma + '\n', '# stack GUI: lowest free 912 B\n'], table, Out())
    lines = Out.text.splitlines()
    assert lines[0] == header, lines
    assert lines[1] == page + ',?,33.5,344000', lines
    assert lines[2] == still + ',?' + end, lines
    assert lines[3] == no_dma + ',?,,88000', lines
    assert lines[4] == '# stack GUI: lowest free 912 B', lines
    assert len({len(next(csv.reader([line]))) for line in lines[:4]}) == 1, lines
    print('decode_ui_csv: self-test OK')


if __name__ == '__main__':
    if sys.argv[1:] == ['--test']:
        self_test()
    elif len(sys.argv) == 3:
        with open(sys.argv[2], 'rb') as f:
            table = symbols(f.read())
        with open(sys.argv[1], encoding='utf-8', errors='replace') as f:
            decode(f.readlines(), table, sys.stdout)
    else:
        sys.exit(__doc__)
