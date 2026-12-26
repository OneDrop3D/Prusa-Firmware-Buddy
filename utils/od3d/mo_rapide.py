#!/usr/bin/env python3
"""OneDrop3D : un .mo de msgfmt, préparé pour la mémoire externe de l'imprimante. Il reste un .mo ordinaire.

    mo_rapide.py fr.mo                                      # réécrit le fichier : la table rapide seulement
    mo_rapide.py fr.mo --binary firmware.bin --po fr.po     # et les textes qui ne sont pas dans le firmware
    mo_rapide.py en.mo --binary firmware.bin                # écrit le fichier de l'anglais

Ajouté à la fin du .mo :
  - une table pour les textes restés dans le firmware : empreinte du texte anglais (FNV-1a, 32 bits) et position de sa
    traduction, à adressage ouvert ; une seule lecture donne la position (gettext_string_hash.cpp). Deux textes anglais de
    même empreinte : erreur ;
  - les textes que le firmware ne connaît que par leur adresse (src/lang/texts_od3d.hpp ; firmware.bin.texts les donne dans
    l'ordre des adresses). La place d'une traduction se calcule depuis l'adresse, sans rien lire : elle a une fois et demie
    la longueur de l'anglais. Une traduction plus longue est après les autres, et sa place porte 1 puis sa position. Un
    texte sans traduction y est en anglais. Les textes d'une même page se suivent : une lecture en ramène plusieurs ;
  - la fin : marque, position et nombre de places de la table, position des textes, octets du fichier pour 2 d'adresse.
"""
import argparse
import struct
from pathlib import Path

import polib

FIN = b'OD3U'
BLOC = 512  # une lecture de la mémoire externe
VIDE = struct.pack('<7I', 0x950412DE, 0, 0, 28, 28, 0, 28)  # un .mo sans texte


def empreinte(texte):
    h = 0x811C9DC5
    for c in texte:
        h = (h ^ c) * 0x01000193 & 0xFFFFFFFF
    return h


def table_rapide(mo):
    """empreinte -> position, en autant de places qu'une puissance de 2"""
    magie, _, n, originaux, traductions = struct.unpack_from('<5I', mo)
    assert magie == 0x950412DE and FIN not in mo[-20:], 'pas un .mo de msgfmt'
    taille = 1
    while 3 * taille < 4 * n:
        taille *= 2
    table = [(0, 0)] * taille
    vues = {}
    for i in range(n):
        t, p = struct.unpack_from('<2I', mo, originaux + 8 * i)
        anglais = mo[p:p + t]
        if not anglais:  # l'en-tête du .mo
            continue
        h = empreinte(anglais)
        assert vues.setdefault(h, anglais) == anglais, f'même empreinte : {vues[h]} et {anglais}'
        k = h % taille
        while table[k][1]:
            k = (k + 1) % taille
        table[k] = (h, struct.unpack_from('<2I', mo, traductions + 8 * i)[1])
    return b''.join(struct.pack('<2I', *place) for place in table), taille


def lire_textes(section):
    """(décalage, texte) : des textes finis par un zéro, chacun à une adresse multiple de 4"""
    p = 0
    while p < len(section):
        fin = section.index(b'\0', p)
        yield p, section[p:fin]
        p = fin // 4 * 4 + 4


def ranger(section, traduire, debut):
    """les textes du fichier, qui commencent à la position `debut`, et leur échelle"""
    textes = [(p, traduire(t) + b'\0', len(t) // 4 * 4 + 4) for p, t in lire_textes(section)]
    assert not any(t[0] == 1 for _, t, _ in textes)
    echelle = 2 if all(len(t) <= place for _, t, place in textes) else 3
    sortie = bytearray((len(section) + 3) // 4 * 4 * echelle // 2)
    for p, t, place in textes:
        if len(t) > place * echelle // 2:
            sortie += t
            t = struct.pack('<I', 1 | debut + len(sortie) - len(t) << 8)
        sortie[p * echelle // 2:p * echelle // 2 + len(t)] = t
    return sortie, echelle


def prepare(mo, section=b'', traduire=lambda anglais: anglais):
    table, taille = table_rapide(mo)
    au_bord = lambda b: b + b'\0' * (-len(b) % BLOC)
    mo = au_bord(mo)
    avant = au_bord(mo + table)
    textes, echelle = ranger(section, traduire, len(avant))
    return bytes(avant + textes + FIN + struct.pack('<4I', len(mo), taille, len(avant), echelle))


if __name__ == '__main__':
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('mo', type=Path)
    a.add_argument('--binary', type=Path)
    a.add_argument('--po', type=Path)
    a = a.parse_args()
    section = Path(f'{a.binary}.texts').read_bytes() if a.binary else b''
    traductions = {e.msgid.encode(): e.msgstr.encode() for e in (polib.pofile(str(a.po)) if a.po else []) if not e.obsolete and 'fuzzy' not in e.flags}
    mo = VIDE if a.binary and not a.po else a.mo.read_bytes()
    a.mo.write_bytes(prepare(mo, section, lambda t: traductions.get(t) or t))
