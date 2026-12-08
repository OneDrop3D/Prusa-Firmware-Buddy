#!/usr/bin/env python3
"""Dessine les images (originales, sans logo ni marque) des deux thèmes d'exemple, puis les fabrique avec
theme_perso.py. Les .od3t produits sont relus par le test C++ (tests/unit/feature/od3d/theme_perso_test.cpp).

    venv/bin/python utils/od3d/themes_perso/dessiner_exemples.py
"""
import json
import math
import subprocess
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

HERE = Path(__file__).resolve().parent
W, H = 480, 320


def gradient(top, bottom):
    im = Image.new("RGB", (W, H))
    d = ImageDraw.Draw(im)
    for y in range(H):
        t = y / (H - 1)
        d.line([(0, y), (W, y)], fill=tuple(round(a + (b - a) * t) for a, b in zip(top, bottom)))
    return im


def aube():
    """Aube sur des collines : ciel dégradé, soleil levant, trois plans de collines"""
    im = gradient((58, 36, 88), (236, 132, 84))
    d = ImageDraw.Draw(im)
    d.ellipse([300, 150, 400, 250], fill=(255, 214, 140))
    for k, (color, base, amp) in enumerate([((96, 58, 92), 210, 26), ((66, 40, 72), 240, 20), ((38, 24, 48), 270, 14)]):
        pts = [(x, base - amp * math.sin(x / (60 + 25 * k) + k)) for x in range(0, W + 1, 4)]
        d.polygon(pts + [(W, H), (0, H)], fill=color)
    return im.filter(ImageFilter.GaussianBlur(0.6))


def aube_demarrage():
    im = gradient((24, 16, 40), (120, 64, 70))
    d = ImageDraw.Draw(im)
    for r in range(90, 0, -6):
        c = 255 - r
        d.ellipse([240 - r, 150 - r, 240 + r, 150 + r], outline=(c, 150 + r // 2, 110), width=2)
    return im


def circuit():
    """Lignes de lumière sur fond nuit : un tracé de piste imaginaire"""
    im = gradient((10, 14, 34), (4, 6, 14))
    d = ImageDraw.Draw(im)
    for k in range(7):
        y = 40 + 38 * k
        d.line([(0, y), (W, y + 60 - 20 * (k % 3))], fill=(30 + 10 * k, 90 + 18 * k, 200), width=2)
    d.arc([60, 120, 420, 300], 200, 340, fill=(0, 220, 200), width=6)
    return im.filter(ImageFilter.GaussianBlur(1.2))


def main():
    aube().save(HERE / "aube.png")
    aube_demarrage().save(HERE / "aube_demarrage.png")
    circuit().save(HERE / "circuit.png")
    tool = HERE.parent / "theme_perso.py"
    for spec in ("aube.json", "circuit.json"):
        out = HERE / spec.replace(".json", ".od3t")
        subprocess.run([sys.executable, str(tool), "make", str(HERE / spec), "-o", str(out)], check=True, stdout=subprocess.DEVNULL)
        print(out.name, out.stat().st_size, "octets")


if __name__ == "__main__":
    main()
