#!/usr/bin/env python3
"""OneDrop3D (25/12) : un .mo de msgfmt, préparé pour la mémoire externe de l'imprimante. Il reste un .mo ordinaire.

Chaque texte affiché se cherchait par 6 à 7 lectures au hasard (table de hachage, texte anglais, table des traductions,
texte) ; une page en affiche 20 à 30. Ici :
  - les traductions sont rangées dans l'ordre où le firmware contient leurs textes anglais (--binary) : celles d'une même
    page se suivent, une lecture en ramène plusieurs ;
  - une table est ajoutée à la fin : empreinte du texte anglais (FNV-1a, 32 bits) et position de sa traduction, à adressage
    ouvert ; une seule lecture donne la position (gettext_string_hash.cpp). Deux textes anglais de même empreinte : erreur.

    mo_rapide.py fr.mo                         # réécrit le fichier
    mo_rapide.py fr.mo --binary firmware.bin   # dans l'ordre du firmware
"""
import argparse
import struct
from pathlib import Path

FIN = b'OD3T'  # 12 derniers octets du fichier : cette marque, position de la table, nombre de places


def empreinte(texte):
    h = 0x811C9DC5
    for c in texte:
        h = (h ^ c) * 0x01000193 & 0xFFFFFFFF
    return h


def prepare(mo, binaire=b''):
    magie, _, n, originaux, traductions = struct.unpack_from('<5I', mo)
    assert magie == 0x950412DE and mo[-12:-8] != FIN, 'pas un .mo de msgfmt'
    lignes = lambda table: [struct.unpack_from('<2I', mo, table + 8 * i) for i in range(n)]
    anglais = [mo[p:p + t] for t, p in lignes(originaux)]
    textes = lignes(traductions)
    sortie = bytearray(mo)

    # Les traductions, dans la même zone du fichier, dans l'ordre du firmware ; l'en-tête du .mo (texte vide) reste devant
    debut = min(p for _, p in textes)
    rang = lambda i: (anglais[i] != b'', binaire.find(anglais[i]) if anglais[i] else 0, i)
    zone = bytearray()
    places = [0] * n
    for i in sorted(range(n), key=rang):
        t, p = textes[i]
        places[i] = debut + len(zone)
        zone += mo[p:p + t] + b'\0'
        struct.pack_into('<2I', sortie, traductions + 8 * i, t, places[i])
    assert debut + len(zone) == len(mo), 'les traductions ne finissent pas le fichier'
    sortie[debut:] = zone

    taille = 1
    while 3 * taille < 4 * n:
        taille *= 2
    table = [(0, 0)] * taille
    vues = {}
    for i in range(n):
        if not anglais[i]:
            continue
        h = empreinte(anglais[i])
        assert vues.setdefault(h, anglais[i]) == anglais[i], f'même empreinte : {vues[h]} et {anglais[i]}'
        k = h % taille
        while table[k][1]:
            k = (k + 1) % taille
        table[k] = (h, places[i])
    sortie += b'\0' * (-len(sortie) % 512)  # au bord d'un bloc de lecture
    position = len(sortie)
    for h, p in table:
        sortie += struct.pack('<2I', h, p)
    return bytes(sortie + FIN + struct.pack('<2I', position, taille))


if __name__ == '__main__':
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('mo', type=Path)
    a.add_argument('--binary', type=Path)
    a = a.parse_args()
    a.mo.write_bytes(prepare(a.mo.read_bytes(), a.binary.read_bytes() if a.binary else b''))
