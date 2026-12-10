#!/usr/bin/env python3
"""Banc d'images OneDrop3D : PPM du banc (tests/unit/feature/od3d/banc) -> PNG agrandis 2 fois et index.html.

    python3 utils/od3d/banc_images.py build/tests/banc-od3d banc-images

Le banc écrit <thème>/<image>.ppm, avec <image>.contrastes.txt (textes sous le seuil de contraste) et
<image>.cout.txt (points écrits) ; ce script les réunit dans contrastes.txt et cout.txt. Bibliothèque standard
seulement (zlib, struct).
"""

from __future__ import annotations

import html
import struct
import sys
import zlib
from pathlib import Path


def read_ppm(path: Path) -> tuple[int, int, bytes]:
    """Un PPM binaire (P6, 255) : largeur, hauteur, points RGB"""
    data = path.read_bytes()
    fields = []
    i = 0
    while len(fields) < 4:
        while data[i:i + 1].isspace():
            i += 1
        j = i
        while not data[j:j + 1].isspace():
            j += 1
        fields.append(data[i:j])
        i = j
    if fields[0] != b"P6" or int(fields[3]) != 255:
        raise ValueError(f"{path} : pas un PPM P6 de 255")
    w, h = int(fields[1]), int(fields[2])
    pixels = data[i + 1:i + 1 + 3 * w * h]
    if len(pixels) != 3 * w * h:
        raise ValueError(f"{path} : image tronquée")
    return w, h, pixels


def png_bytes(w: int, h: int, rgb: bytes, scale: int) -> bytes:
    """PNG RGB 8 bits de l'image agrandie scale fois (chaque point devient un carré)"""
    rows = []
    for y in range(h):
        line = rgb[3 * w * y:3 * w * (y + 1)]
        wide = b"".join(line[3 * x:3 * x + 3] * scale for x in range(w))
        rows.extend([b"\x00" + wide] * scale)

    def chunk(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)

    head = struct.pack(">IIBBBBB", w * scale, h * scale, 8, 2, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", head) + chunk(b"IDAT", zlib.compress(b"".join(rows), 6)) + chunk(b"IEND", b"")


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    src, out = Path(sys.argv[1]), Path(sys.argv[2])
    if not src.is_dir():
        print(f"{src} : pas de dossier du banc", file=sys.stderr)
        return 1
    out.mkdir(parents=True, exist_ok=True)
    themes: dict[str, list[str]] = {}
    contrasts, costs, gaps = [], [], []
    for ppm in sorted(src.glob("*/*.ppm")):
        theme, name = ppm.parent.name, ppm.stem
        w, h, rgb = read_ppm(ppm)
        (out / theme).mkdir(exist_ok=True)
        (out / theme / f"{name}.png").write_bytes(png_bytes(w, h, rgb, 2))
        if name.endswith(".ecart"):
            gaps.append(f"{theme}/{name}")
            continue
        themes.setdefault(theme, []).append(name)
        for suffix, into in ((".contrastes.txt", contrasts), (".cout.txt", costs)):
            text = ppm.with_name(name + suffix)
            if text.exists():
                into.append(text.read_text(encoding="utf-8"))
    (out / "contrastes.txt").write_text("".join(contrasts) or "Aucun texte sous le seuil.\n", encoding="utf-8")
    (out / "cout.txt").write_text("".join(costs), encoding="utf-8")

    page = ["<!doctype html><meta charset='utf-8'><title>Banc d'images OneDrop3D</title>",
            "<style>body{background:#111;color:#eee;font:15px sans-serif;margin:24px}h2{margin-top:40px}"
            "figure{display:inline-block;margin:0 16px 24px 0}figcaption{margin-top:6px;color:#bbb}"
            "img{display:block;border:1px solid #444}a{color:#9cf}</style>",
            "<h1>Banc d'images OneDrop3D</h1>",
            "<p>Dessinées par le vrai code du moteur (canvas_od3d.cpp), agrandies 2 fois. "
            "<a href='contrastes.txt'>contrastes.txt</a> · <a href='cout.txt'>cout.txt</a></p>"]
    if gaps:
        page.append("<p><b>Écarts trouvés par les vérifications :</b> " + ", ".join(
            f"<a href='{html.escape(g)}.png'>{html.escape(g)}</a>" for g in gaps) + "</p>")
    for theme in sorted(themes):
        page.append(f"<h2>{html.escape(theme)}</h2>")
        for name in themes[theme]:
            ref = html.escape(f"{theme}/{name}.png")
            page.append(f"<figure><img src='{ref}' width='960' height='640' alt=''><figcaption>{html.escape(name)}</figcaption></figure>")
    (out / "index.html").write_text("\n".join(page) + "\n", encoding="utf-8")
    print(f"{sum(len(v) for v in themes.values())} images dans {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
