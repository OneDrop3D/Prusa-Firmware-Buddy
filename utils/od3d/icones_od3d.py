#!/usr/bin/env python3
"""OneDrop3D : les icônes de 16 px que Prusa n'a pas, tracées ici (traits de 1,5 px, bords lissés) -> src/gui/res/png.

    icones_od3d.py            # réécrit les images ; une icône neuve s'ajoute aussi aux src/gui/res/CORE*_used_imgs.txt
"""
import math
from pathlib import Path

from PIL import Image, ImageDraw

PNG = Path(__file__).resolve().parents[2] / 'src/gui/res/png'
K = 32  # points de dessin par pixel


class Trait:
    """Un masque de 16 px de côté, en unités de l'icône ; vide : efface"""

    def __init__(self):
        self.im = Image.new('L', (16 * K, 16 * K))
        self.d = ImageDraw.Draw(self.im)

    def ligne(self, *p, w=1.5, vide=False):
        c = 0 if vide else 255
        self.d.line([(x * K, y * K) for x, y in p], fill=c, width=round(w * K), joint='curve')
        for x, y in p:
            self.rond(x, y, w / 2, vide=vide)

    def rond(self, x, y, r, vide=False):
        self.d.ellipse([(x - r) * K, (y - r) * K, (x + r) * K, (y + r) * K], fill=0 if vide else 255)

    def arc(self, x, y, r, a, b, w=1.5):
        n = max(2, int(abs(b - a) / 4))
        self.ligne(*((x + r * math.cos(math.radians(a + (b - a) * i / n)), y + r * math.sin(math.radians(a + (b - a) * i / n))) for i in range(n + 1)), w=w)

    def forme(self, *p):
        self.d.polygon([(x * K, y * K) for x, y in p], fill=255)

    def cadre(self, x0, y0, x1, y1, r=1, w=0.0, vide=False):
        box = [x0 * K, y0 * K, x1 * K, y1 * K]
        if w:
            self.d.rounded_rectangle(box, r * K, outline=255, width=round(w * K))
        else:
            self.d.rounded_rectangle(box, r * K, fill=0 if vide else 255)


def ampoule(t):
    t.arc(8, 6.3, 4.7, 128, 412)
    t.ligne((5.6, 9.9), (6.2, 11.4), (9.8, 11.4), (10.4, 9.9))
    t.ligne((6.6, 14.2), (9.4, 14.2))


def camera(t):
    t.cadre(1, 4, 15, 14, 2, 1.5)
    t.cadre(5.2, 1.9, 10.8, 5, .8)
    t.arc(8, 9, 2.5, 0, 360)


def ciseaux(t):
    t.arc(4, 12.4, 2.1, 0, 360, 1.4)
    t.arc(12, 12.4, 2.1, 0, 360, 1.4)
    t.ligne((5.2, 10.6), (11.2, 1.6), w=1.6)
    t.ligne((10.8, 10.6), (4.8, 1.6), w=1.6)


def horloge(t):
    t.arc(8, 8, 6.5, 0, 360)
    t.ligne((8, 4.2), (8, 8), (10.8, 9.7))


def doigt(t):
    t.cadre(5.4, .8, 8.2, 12, 1.4)
    t.cadre(7.4, 5.6, 13.6, 11, 1.6)
    t.cadre(5.4, 8, 13.6, 15.2, 2.4)
    t.ligne((3.2, 8.8), (6.4, 12.4), w=2.4)


def haut_parleur(t):
    t.forme((1.4, 5.6), (4.4, 5.6), (8.6, 2), (8.6, 14), (4.4, 10.4), (1.4, 10.4))
    t.arc(8, 8, 3.4, -42, 42, 1.4)
    t.arc(8, 8, 6.3, -46, 46, 1.4)


def soleil(t):
    t.rond(8, 8, 3.2)
    for i in range(8):
        a = math.radians(45 * i)
        t.ligne((8 + 5.3 * math.cos(a), 8 + 5.3 * math.sin(a)), (8 + 6.9 * math.cos(a), 8 + 6.9 * math.sin(a)), w=1.5)


def palette(t):
    t.rond(8, 8, 7)
    t.rond(12.6, 12.4, 3, vide=True)
    for x, y in ((4.7, 8.6), (6, 5), (9.8, 4.5)):
        t.rond(x, y, 1.25, vide=True)


def oeil(t):
    t.arc(8, 13.2, 8.8, 218, 322, 1.4)
    t.arc(8, 2.8, 8.8, 38, 142, 1.4)
    t.rond(8, 8, 2.3)


def elan(t):
    """« Animations » : une balle et sa vitesse"""
    t.rond(11, 8, 4)
    t.ligne((1.4, 8), (5, 8), w=1.4)
    t.ligne((3, 4.6), (6.4, 4.6), w=1.4)
    t.ligne((3, 11.4), (6.4, 11.4), w=1.4)


def courroie(t):
    t.arc(4, 8, 3, 90, 270, 1.4)
    t.arc(12, 8, 3, -90, 90, 1.4)
    t.ligne((4, 5), (12, 5), w=1.4)
    t.ligne((4, 11), (12, 11), w=1.4)
    t.rond(4, 8, 1.2)
    t.rond(12, 8, 1.2)


def brosse(t):
    t.cadre(6.9, .8, 9.1, 6, 1)
    t.cadre(2.2, 5.2, 13.8, 8.8, 1)
    for x in (3.4, 6.5, 9.5, 12.6):
        t.ligne((x, 10.6), (x, 14), w=1.6)


def volets(t):
    t.cadre(1.4, 1.4, 14.6, 14.6, 1.6, 1.4)
    for y in (5, 8, 11):
        t.ligne((4.4, y + .7), (11.6, y - .7), w=1.4)


def largeur(t):
    t.ligne((1.2, 3.2), (1.2, 12.8))
    t.ligne((14.8, 3.2), (14.8, 12.8))
    t.ligne((4, 8), (12, 8))
    t.ligne((5.8, 5.6), (3.8, 8), (5.8, 10.4))
    t.ligne((10.2, 5.6), (12.2, 8), (10.2, 10.4))


def marche(t):
    t.arc(8, 8.8, 5.7, -56, 236)
    t.ligne((8, 1.6), (8, 7.6), w=1.7)


def actualiser(t):
    t.arc(8, 8.2, 5.7, -20, 285)
    t.forme((9.6, .4), (9.6, 5.6), (13.6, 3))


def retablir(t):
    actualiser(t)
    t.im = t.im.transpose(Image.Transpose.FLIP_LEFT_RIGHT)


def charger(t):
    t.ligne((8, 1.4), (8, 9.4), w=1.7)
    t.ligne((4.6, 6.4), (8, 9.8), (11.4, 6.4), w=1.7)
    t.ligne((1.8, 10.6), (1.8, 14), (14.2, 14), (14.2, 10.6))


ICONES = {
    'bulb': ampoule, 'camera': camera, 'cutter': ciseaux, 'clock': horloge, 'touch': doigt, 'speaker': haut_parleur,
    'sun': soleil, 'palette': palette, 'eye': oeil, 'animation': elan, 'belt': courroie, 'brush': brosse, 'vent': volets,
    'width': largeur, 'power': marche, 'refresh': actualiser, 'reset': retablir, 'load': charger,
}

if __name__ == '__main__':
    for nom, trace in ICONES.items():
        t = Trait()
        trace(t)
        im = Image.new('RGBA', (16, 16), (255, 255, 255, 0))
        im.putalpha(t.im.resize((16, 16), Image.Resampling.BOX))
        im.save(PNG / f'{nom}_16x16.png', optimize=True)
