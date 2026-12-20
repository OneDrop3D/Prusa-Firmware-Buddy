#!/usr/bin/env python3
"""Annonces signées des mises à jour automatiques, une par modèle : <dossier>/<modèle>.maj à côté des .bbf.

  OD3D_MAJ_CLE=<clé privée P-256, PEM> signer_maj.py <dossier>

Lues par l'imprimante (src/feature/od3d/update_math_od3d.hpp). Refuse de signer avec une clé qui n'est pas celle du firmware
(update_key_od3d.hpp) : aucune imprimante n'accepterait ces annonces.
"""
import base64
import hashlib
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

NOM = re.compile(r'^(coreone|coreonel|coreone_indx|coreonel_indx)_release_boot_(\d+\.\d+\.\d+)[-_]OD3D\.(\d+)\.bbf$')
CLE = Path(__file__).resolve().parents[2] / 'src/feature/od3d/update_key_od3d.hpp'


def annonce(nom, contenu):
    """La ligne signée pour un .bbf ; None : pas un des nôtres"""
    m = NOM.match(nom)
    if not m:
        return None
    modele, version, n = m.groups()
    if '.'.join(map(str, contenu[100:103])) != version:  # en-tête du .bbf : signature 64, sha 32, longueur 4, version, build
        raise SystemExit(f"{nom} : l'en-tête ne dit pas {version}")
    build = int.from_bytes(contenu[103:105], 'little')
    return modele, f'OD3D-MAJ 1 {modele} {build} {len(contenu)} {hashlib.sha256(contenu).hexdigest()} {version}.{n}'


def cle_du_firmware(texte):
    corps = re.search(r'public_key\s*\{(.*?)\}', texte, re.S).group(1)
    return bytes(int(x, 16) for x in re.findall(r'0x([0-9a-fA-F]{2})', corps))


def main(dossier, pem, cle=None):
    with tempfile.TemporaryDirectory() as tmp:
        prive = Path(tmp) / 'cle.pem'
        prive.touch(mode=0o600)
        prive.write_text(pem.strip() + '\n')
        publique = subprocess.run(['openssl', 'pkey', '-in', prive, '-pubout', '-outform', 'DER'], check=True, capture_output=True).stdout[-65:]
        if publique != (cle_du_firmware(CLE.read_text()) if cle is None else cle):
            raise SystemExit("la clé OD3D_MAJ_CLE n'est pas celle du firmware (update_key_od3d.hpp)")
        faits = 0
        for bbf in sorted(Path(dossier).glob('*.bbf')):
            trouve = annonce(bbf.name, bbf.read_bytes())
            if trouve:
                modele, ligne = trouve
                signature = subprocess.run(['openssl', 'dgst', '-sha256', '-sign', prive], input=ligne.encode(), check=True, capture_output=True).stdout
                (Path(dossier) / f'{modele}.maj').write_text(f'{ligne}\n{base64.b64encode(signature).decode()}\n')
                print(f'{modele}.maj : {ligne}')
                faits += 1
    if not faits:
        raise SystemExit('aucun .bbf OneDrop3D à annoncer')


if __name__ == '__main__':
    main(sys.argv[1], os.environ['OD3D_MAJ_CLE'])
