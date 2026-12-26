"""fatal_error() écrit lui-même le texte de l'erreur, sans la mémoire externe : il doit être resté dans le firmware (InFlash,
src/lang/texts_od3d.hpp ; generate_buddy_headers.py choisit lesquels). fatal_texts_test.py <error_list.hpp>"""
import re
import sys
from pathlib import Path

RACINE = Path(__file__).resolve().parents[4]
liste = Path(sys.argv[1]).read_text(encoding='utf-8')
tous = set(re.findall(r'ErrCode::(\w+)', liste))
gardes = set(re.findall(r'InFlash\(N_\(".*"\)\),\n\s*ErrCode::(\w+)', liste))
code = ''.join(f.read_text(encoding='utf-8', errors='replace') for d in ('src', 'lib/Marlin') for f in (RACINE / d).rglob('*.[ch]pp'))
fatales = set(re.findall(r'\bfatal_error\(ErrCode::(\w+)', code)) | {'WARNING_DIFFERENT_FW_REQUIRED'}  # src/buddy/main.cpp
manquent = sorted(fatales & tous - gardes)
if manquent or len(fatales & gardes) < 20:
    sys.exit(f'textes hors du firmware : {manquent} ; gardés : {len(gardes)}')
# Le titre d'une erreur du MMU part aussi tel quel sur le port série (MMU2::ReportError)
if len(sys.argv) > 2:
    titres = re.findall(r'\{\n\s*(.*)\n', Path(sys.argv[2]).read_text(encoding='utf-8'))
    if dehors := [t for t in titres if 'N_(' in t and 'InFlash(' not in t]:
        sys.exit(f'titres du MMU hors du firmware : {dehors}')
print(f'{len(fatales & tous)} erreurs fatales, toutes dans le firmware')
