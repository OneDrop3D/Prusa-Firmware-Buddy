"""Un faux firmware.bin et ses textes, rangés comme par l'éditeur de liens : texts_section.py <fr.po> <firmware.bin>"""
import sys

import polib

DANS_LE_FIRMWARE = 'Emergency stop invoked by G-code (M112).'
section = b''
for texte in ['OD3D test: never translated', *[e.msgid for e in polib.pofile(sys.argv[1]) if not e.obsolete], '', 'a']:
    if texte != DANS_LE_FIRMWARE:
        section += b'\0' * (-len(section) % 4) + texte.encode() + b'\0'
with open(sys.argv[2], 'wb') as f:
    f.write(DANS_LE_FIRMWARE.encode() + b'\0')
with open(sys.argv[2] + '.texts', 'wb') as f:
    f.write(section)
