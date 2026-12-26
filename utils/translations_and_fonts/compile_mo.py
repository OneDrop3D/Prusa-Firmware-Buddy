#!/usr/bin/env python3
"""Compile a .po into a .mo, dropping msgids absent from the firmware binary."""

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

import polib


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--input', required=True, type=Path, help='input .po')
    parser.add_argument('--output',
                        required=True,
                        type=Path,
                        help='output .mo')
    parser.add_argument('--binary',
                        type=Path,
                        help='binary gating which strings are kept')
    args = parser.parse_args()

    pofile = polib.pofile(str(args.input))
    if args.binary:
        blob = args.binary.read_bytes()
        pofile[:] = [e for e in pofile if e.msgid.encode() in blob]

    # polib doesn't build a hash table so we need to call msgfmt here.
    with tempfile.NamedTemporaryFile() as tmp:
        pofile.save(tmp.name)
        subprocess.run(['msgfmt', tmp.name, '-o',
                        str(args.output)],
                       check=True)

    # OneDrop3D: the texts that are not in the binary, with few reads of the external flash
    od3d = Path(__file__).resolve().parents[1] / 'od3d' / 'mo_rapide.py'
    subprocess.run([sys.executable, od3d, args.output] +
                   (['--binary', args.binary, '--po', args.input]
                    if args.binary else []),
                   check=True)


if __name__ == '__main__':
    main()
