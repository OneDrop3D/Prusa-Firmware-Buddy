#!/usr/bin/env python3
"""OneDrop3D : source unique des thèmes de l'interface G (doc/od3d/DESIGN.md).

Ce fichier décide de tout ce qui concerne un thème : son numéro enregistré, son nom, sa catégorie, sa palette et son
illustration. Le firmware n'en garde que ce qui est généré :

- ``--table src/gui/od3d/theme_table_od3d.inc`` : les identifiants et la table C++ (versionnée, le job « controles »
  de la CI vérifie avec ``--check`` qu'elle est à jour) ;
- ``--art <dossier>`` : une illustration par thème (fichiers ``.art``, installés avec les ressources de Prusa dans
  ``/system/res/od3d/themes``, flash externe). Chaque illustration est assombrie là où un texte est posé dessus,
  jusqu'au contraste demandé ; la génération échoue si une zone de texte reste sous ce contraste ;
- ``--previews <dossier>`` : aperçus PNG et page themes.html.

Droits (dépôt public, GPL) : illustrations originales dessinées ici. Aucun logo, écusson, sponsor, casque réel, numéro
déposé ni élément de Nintendo. Les noms des écuries et des pilotes ne servent que de libellé.

Format .art (petit-boutiste) : "OD3A", version 2, bits par pixel (8), largeur, hauteur, nombre de couleurs n (u16), puis
n couleurs r, g, b, puis la table des lignes (hauteur + 1 positions u32, depuis le début des lignes ; la dernière = leur
taille), puis les lignes de haut en bas, codées par plages (PackBits) : un octet c < 0x80 annonce c + 1 indices tels
quels, c >= 0x80 annonce (c & 0x7F) + 1 fois l'indice qui suit. Pas de tramage : des aplats et des dégradés propres.
Le firmware lit d'un bloc une fenêtre de lignes (theme_od3d.cpp), jamais une ligne à la fois.

``tiles.art`` : les vignettes du choix du thème, une par thème illustré, même codage (voir write_tiles).
"""

from __future__ import annotations

import argparse
import math
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path

W, H = 480, 320

# ---- Constantes partagées avec le firmware (émises dans la table C++) ----
# Verre (cartes de l'accueil) : l'illustration à (256 - GLASS) / 256 sous la couleur des cartes ; barre d'onglets idem
GLASS = 150
TABS = 160

# ---- Textes (style_od3d.hpp, couleurs constantes) ----
TEXT = 0xF2F2F2
TEXT_STRONG = 0xFFFFFF
TEXT_MUTED = 0xA9ADB3
# États et leurs fonds (feuille de style v2) ; l'alerte dépend du thème : alert()
OK, OK_FILL = 0x5FBF6A, 0x1F4436
WARNING_FILL = 0x463B1E
TEXT_DANGER, DANGER_FILL = 0xFF8A73, 0x5A2420

# ---- Zones de texte posé sur l'illustration (miroir de la géométrie du firmware : en-tête et onglets de
# widgets_od3d.cpp, accueil de screen_home_od3d.cpp). Changer la géométrie là-bas = changer ces zones ici (DESIGN.md,
# « Zones calmes »). (x0, y0, x1, y1) exclusifs, couche ("canvas", "glass", "tabs"), encre (couleur ou "accent"),
# contraste demandé. L'accent (onglet actif, bobine chargée) se contente de 3:1, comme un texte en gras.
TEXT_SOFT = 0xC9CCD0
ZONES = [
    # En-tête de l'accueil : titre ou alerte (texte doux), pastille des températures (verre), réseau et heure (estompés)
    ((8, 4, 225, 37), "canvas", TEXT_SOFT, 4.5),
    ((231, 7, 405, 34), "glass", TEXT, 4.5),
    ((408, 4, 473, 37), "canvas", TEXT_MUTED, 4.5),
    # Cartes de verre de l'accueil : libellés des bobines et « MMU > », textes de la carte du fichier, cartes du bas
    ((8, 80, 473, 103), "glass", TEXT_SOFT, 4.5),
    ((8, 80, 473, 103), "glass", "accent", 3.0),
    ((205, 112, 471, 158), "glass", TEXT_MUTED, 4.5),
    ((36, 226, 473, 273), "glass", TEXT_MUTED, 4.5),
    # Les mêmes cartes sous la molette : verre éclairci (glass_focus, retour du 08/12 la nuit)
    ((231, 7, 405, 34), "focus", TEXT, 4.5),
    ((8, 80, 473, 103), "focus", TEXT_SOFT, 4.5),
    ((8, 80, 473, 103), "focus", "accent", 3.0),
    ((36, 226, 473, 273), "focus", TEXT_MUTED, 4.5),
    # Barre d'onglets : libellés (estompés, l'accent pour l'onglet actif)
    ((0, 299, 480, 317), "tabs", TEXT_MUTED, 4.5),
    ((0, 299, 480, 317), "tabs", "accent", 3.0),
]


def files_left(y: int) -> int:
    """Bord gauche de la carte « Fichiers » (x 8 à 159, y 223 à 272, coins de 12 points) à la ligne y"""
    d = max(235 - y - 0.5, y + 0.5 - 261, 0)
    return 20 - int(math.sqrt(12 * 12 - d * d))


# Zones calmes en plus, pour nos illustrations et celles que fait l'outil des thèmes personnels (theme_perso.py, qui passe
# par calm_image) : PAS dans la table C++ que l'imprimante applique aux thèmes personnels (THEME_PERSO.md § 3.3 : un .od3t
# accepté hier l'est demain). Toute la bande des bobines, y 46 à 103 : la rangée du haut d'une INDX à 6, 7 ou 8 têtes
# (cartes basses, libellés vers y 51 à 66) et les cartes larges (une seule bobine, INDX à 3 têtes : matière vers y 56 à
# 74, état estompé dessous) ont leurs textes au-dessus de y 80 (plan directeur, P4.11).
ZONES_MORE = [
    ((8, 46, 473, 103), "glass", TEXT_MUTED, 4.5),
    ((8, 46, 473, 103), "focus", TEXT_MUTED, 4.5),
    # La durée et le poids du dernier fichier, à gauche d'« Imprimer »
    ((205, 163, 333, 210), "glass", TEXT_SOFT, 4.5),
    # Les cartes du bas jusqu'à leurs bords : ZONES s'arrête à x 36 et y 226, une bande de livrée y gardait un carré plus clair
    ((20, 223, 473, 273), "glass", TEXT_MUTED, 4.5),
    ((20, 223, 473, 273), "focus", TEXT_MUTED, 4.5),
    *[((files_left(y), y, 20, y + 1), layer, TEXT_MUTED, 4.5) for y in range(223, 273) for layer in ("glass", "focus")],
]

# La fenêtre de la scène : la case d'aperçu de l'accueil sans vignette montre l'illustration telle quelle
# (screen_home_od3d.cpp, thumb_rect). Le sujet de chaque thème s'y dessine.
WIN = (12, 112, 187, 103)


def lin(c: float) -> float:
    v = c / 255.0
    return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055)**2.4


def lum_raw(raw: int) -> float:
    """Luminance relative (WCAG) telle que l'écran l'affiche (6 bits par canal), comme theme_od3d_test.cpp"""
    r, g, b = (raw >> 16) & 0xFC, (raw >> 8) & 0xFC, raw & 0xFC
    return 0.2126 * lin(r) + 0.7152 * lin(g) + 0.0722 * lin(b)


def contrast(a: int, b: int) -> float:
    x, y = lum_raw(a), lum_raw(b)
    if x < y:
        x, y = y, x
    return (x + 0.05) / (y + 0.05)


def rgb(raw: int) -> tuple[int, int, int]:
    return (raw >> 16) & 0xFF, (raw >> 8) & 0xFF, raw & 0xFF


def raw_of(r: int, g: int, b: int) -> int:
    return (max(0, min(255, r)) << 16) | (max(0, min(255, g)) << 8) | max(0, min(255, b))


def mix(a: int, b: int, w: int) -> int:
    """Comme theme_od3d.cpp : a + (b - a) * w / 256, w sur 256"""
    w = max(0, min(256, w))
    out = 0
    for s in (16, 8, 0):
        ca, cb = (a >> s) & 0xFF, (b >> s) & 0xFF
        out |= ((ca + (((cb - ca) * w) >> 8)) & 0xFF) << s
    return out


def add(c: int, dr: int, dg: int, db: int) -> int:
    r, g, b = rgb(c)
    return raw_of(r + dr, g + dg, b + db)


def key_of(c: int) -> int:
    """Une couleur clé (fond d'illustration, verre) : un pas de 6 bits de bleu d'écart avec c, invisible, mais jamais
    égale à une autre couleur de la palette (testé dans theme_od3d_test.cpp)"""
    r, g, b = rgb(c)
    return raw_of(r, g, b + 4 if b <= 251 else b - 4)


def alert(accent: int) -> int:
    """L'alerte d'un thème, comme style::alert() : jaune ; orange si son accent est jaune ou doré (teinte de 35 à 85°)"""
    r, g, b = rgb(accent)
    return 0xFF8C1A if 12 * (min(r, g) - b) > 7 * (max(r, g) - b) else 0xF2C14E


ROLES = ("screen", "tab_bar", "surface", "secondary", "tile", "line", "thumb_back", "accent", "on_accent", "accent_focus",
         "choice", "grid", "crosshair", "veil", "canvas", "glass", "glass_focus", "warning")
KEYS = ("canvas", "glass", "glass_focus", "tab_bar", "screen")  # couleurs clés d'un thème illustré (theme_od3d.cpp)

CLASSIC = dict(screen=0x1B1C1E, tab_bar=0x141517, surface=0x26282B, secondary=0x303337, tile=0x34373C, line=0x3A3D42,
               thumb_back=0x22242A, accent=0xF8651B, on_accent=0x000000, accent_focus=0xFA8B54, choice=0x3A2618,
               grid=0x2C3036, crosshair=0x824223, veil=0x0C0C0D, canvas=0x1B1C1E, glass=0x26282B, glass_focus=0x34373C, warning=alert(0xF8651B))


def derive(screen: int, surface: int, tab_bar: int, accent: int, dark_on_accent: bool) -> dict:
    """Même écarts que la maquette G entre ses couleurs (comme derive() de la première version des thèmes)"""
    thumb_back = mix(screen, surface, 140)
    return dict(screen=screen, tab_bar=tab_bar, surface=surface, secondary=add(surface, 10, 11, 12),
                tile=add(surface, 14, 15, 17), line=add(surface, 20, 21, 23), thumb_back=thumb_back, accent=accent,
                on_accent=0x000000 if dark_on_accent else 0xFFFFFF, accent_focus=mix(accent, 0x000000 if contrast(0xFFFFFF, accent) < 1.9 else 0xFFFFFF, 64),  # DES-6 : un accent clair s'assombrit pour se distinguer  # DES-6 : un accent clair se distingue en s'assombrissant
                
                choice=mix(screen, accent, 36), grid=add(thumb_back, 10, 12, 12), crosshair=mix(thumb_back, accent, 115),
                veil=mix(0x000000, screen, 115), canvas=key_of(screen), glass=key_of(surface),
                glass_focus=key_of(lighter(surface)), warning=alert(accent))


def lighter(c: int) -> int:
    """style::lighter() : le corps d'un élément sous la molette"""
    return add(c, 14, 15, 17)


def tone(hint: int, level: float, chroma: float) -> int:
    """Gris de niveau level (0..255) à peine teinté vers hint : chroma = écart d'un canal au gris, au plus"""
    r, g, b = rgb(hint)
    m = (r + g + b) / 3
    d = (r - m, g - m, b - m)
    k = max(abs(v) for v in d) or 1
    return raw_of(*(round(level + chroma * v / k) for v in d))


def lift(accent: int, under: int, need: float = 4.6) -> int:
    """L'accent éclairci (vers le blanc) juste assez pour un contraste need sur under"""
    for w in range(0, 257, 4):
        if contrast(mix(accent, 0xFFFFFF, w), under) >= need:
            return mix(accent, 0xFFFFFF, w)
    return 0xFFFFFF


# Fonds des thèmes illustrés (retour du 08/12 au soir) : l'écran est regardé de biais, d'en haut, et les couleurs sombres
# saturées y virent au bleu délavé. Des gris à peine teintés, plus des cartes nettement plus claires que la page.
# Niveaux de gris (0..255) : haut, milieu, bas du dégradé de la page, cartes, barre d'onglets (accueil)
# 11/12 (photo de l'écran réel en Légende : cartes peu détachées, vues de biais) : la page plus sombre, les cartes au même
# niveau (une carte ciblée, cartes + 15, garde le texte estompé à 4,5:1 : pas plus claires) ; contraste cartes / haut de la
# page 1,27 → 1,44. Avant : haut 24, milieu 16, bas 7, onglets 10
PAGE = dict(top=16, mid=10, bottom=4, surface=44, tabs=8, chroma_page=7, chroma_surface=8)


GLYPH_INKS = (0xFFFFFF, 0xF2F2F2, 0xC9CCD0, 0xA9ADB3, 0x6B6F75)  # textes de style_od3d.hpp (fort, texte, doux, estompé, éteint)


def glyph_collisions(p: dict) -> list:
    """Bords des lettres de l'ancien dessin posées sur une couleur clé (canvas, screen) : leurs 14 niveaux de couverture
    (GlyphPalette, display_ex.cpp ; theme::note_glyphs) ne doivent tomber sur aucune autre clé, sinon le pilote les
    prendrait pour du verre ou de l'illustration (theme_od3d_test : « contrôle du liseré »). Rend [(fond, encre, niveau,
    clé)]"""
    keys = {r: p[r] & 0xFCFCFC for r in KEYS}
    out = []
    for back in ("canvas", "screen"):
        br, bg, bb = rgb(p[back])
        for ink in GLYPH_INKS + (p["accent"],):
            ir, ig, ib = rgb(ink)
            for level in range(1, 15):
                n = raw_of(br + (ir - br) * level // 15, bg + (ig - bg) * level // 15, bb + (ib - bb) * level // 15) & 0xFCFCFC
                out += [(back, ink, level, k) for k, v in keys.items() if k != back and n == v]
    return out


def calm(hint: int, accent: int, dark_on_accent: bool, tint: float = 1.0) -> tuple[dict, int, int]:
    """Palette d'un thème illustré, et le haut et le bas du dégradé de sa page (theme::under(style::screen, x, y)) ;
    tint : part de la teinte. Par construction, sans collision entre les bords des lettres et les couleurs clés
    (glyph_collisions) : les niveaux demandés, sinon les plus proches (page ± 1, ± 2… et le dégradé avec elle ; puis
    les cartes un ou deux niveaux plus bas)"""
    cp, cs = PAGE["chroma_page"] * tint, PAGE["chroma_surface"] * tint
    for card in (0, -1, -2, 1):
        surface = tone(hint, PAGE["surface"] + card, cs)
        for shift in (0, 1, -1, 2, -2, 3, -3, 4):
            p = derive(tone(hint, PAGE["mid"] + shift, cp), surface, tone(hint, PAGE["tabs"], cp / 2), lift(accent, surface), dark_on_accent)
            if not glyph_collisions(p):
                return p, tone(hint, PAGE["top"] + shift, cp), tone(hint, PAGE["bottom"] + max(shift, 0), cp / 2)
    return p, tone(hint, PAGE["top"] + shift, cp), tone(hint, PAGE["bottom"] + max(shift, 0), cp / 2)  # check_palettes le refusera


# Légende (retour du 11/12 : « à pousser plus loin » ; l'écran réel rend les verts délavés et bleutés, vu de biais) : deux
# teintes de forêt. A (forest, en place) : des verts tirés vers le jaune, qui restent verts sur l'écran ; B (emerald) : les
# verts bleutés d'avant, pour comparer dans les aperçus. (fond haut, milieu, bas, plus bas ; arbres de loin à près ; pierre)
LEGEND_HUES = dict(
    forest=dict(sky=(0x16301A, 0x122814, 0x0B1A0C, 0x040904), hills=0x1F4424, trees=(0x1D4620, 0x14341A, 0x0B2010, 0x050D06),
                stone=0x3A4A30, lit=0x9AA878, hint=0x1C2C0E),
    emerald=dict(sky=(0x0D2A1D, 0x0B2419, 0x08180F, 0x030805), hills=0x163D2C, trees=(0x16402C, 0x0E2E1F, 0x08190F, 0x040C07),
                 stone=0x2C4A38, lit=0x6F8F6A, hint=0x0B1D14),
)
LEGEND_HUE = "forest"


CATEGORIES = [
    # (identifiant C++, msgid anglais, icône img::)
    ("classic", "Classic", "display_16x16"),
    ("moods", "Moods", "wizard_16x16"),
    ("teams", "F1 teams", "speed_16x16"),
    ("drivers", "F1 drivers", "metrics_16x16"),
    ("france", "Team France", "flag_fr_16x11"),
]


@dataclass
class Theme:
    ident: str  # identifiant C++ (od3d::theme::Id)
    name: str  # libellé : msgid anglais si translated, sinon tel quel (écuries, pilotes)
    translated: bool
    category: str
    palette: dict
    art: str | None = None  # nom de la fonction de dessin (art_<nom>), None : pas d'illustration
    params: dict = field(default_factory=dict)
    page: tuple[int, int] | None = None  # haut et bas du dégradé de la page ; None : uni (style::screen)

    @property
    def band(self) -> int:
        """Première ligne (dans la scène) du bandeau des tuiles du choix du thème : là où est le sujet"""
        return BANDS.get(self.art, 0)

    @property
    def center(self) -> int:
        """Où se coupe la vignette dans une case étroite du choix du thème"""
        return CENTERS.get(self.art, 110)


# Tuiles du choix du thème : un bandeau de 140 × 24 px de la scène (1 px pour 1,34 de la scène), à partir de cette
# ligne de la scène, pour montrer le sujet (voiture, ruines, soleil, ballon…)
BANDS = dict(team=38, legend=32, aurora=8, synthwave=38, ocean=24, stars=18, forge=42, football=50, rugby=48)

# Milieu du sujet dans la vignette (0 à 219, ses 220 points) : une case plus étroite qu'elle se coupe autour de lui (l'aileron et
# la roue arrière d'une voiture, l'observatoire, un ballon) ; sans valeur ici, le milieu de la vignette
CENTERS = dict(team=58, stars=52, football=150, rugby=145)

TEAM_TINT = 1.0  # part de la teinte de l'écurie dans ses pages (comme une ambiance)


def mood(ident, name, hint, accent, art, tint=1.0, **params):
    p, top, bottom = calm(hint, accent, True, tint)
    return Theme(ident, name, True, "moods" if art not in ("football", "rugby") else "france", p, art, params, page=(top, bottom))


def team(ident, name, accent, livery, art="team", **kw):
    """Une écurie ou un pilote : ses pages prennent un peu de sa couleur (l'accent), comme les ambiances (retour du 08/12 :
    « trop simples » ; avant le 11/12, un gris carbone commun à tous) ; scene, pattern : art_team"""
    p, top, bottom = calm(accent, accent, True, tint=TEAM_TINT)
    return Theme(ident, name, False, kw.pop("category", "teams"), p, art, dict(livery=livery, **kw), page=(top, bottom))


# Ordre = numéros enregistrés (config_store « OD3D Theme ») : NE JAMAIS RENUMÉROTER, ajouter à la fin seulement.
# titles : palmarès en étoiles (titres mondiaux des pilotes, Coupes du monde de l'équipe de France de football), vérifié
# le 09/12/2026 (champions 2025 : Norris, 2026 : Antonelli). Écuries et rugby : pas de palmarès simple, rien.
# Livrées : (couleur principale, secondaire, filet, roues/jantes) ; couleurs de livrée approchées, sans logo ni sponsor.
THEMES = [
    Theme("classic", "Classic", True, "classic", dict(CLASSIC)),
    mood("legend", "Legend", LEGEND_HUES[LEGEND_HUE]["hint"], 0xE9B949, "legend"),
    team("mclaren", "McLaren", 0xFF8000, (0xFF8000, 0x1C1C1E, 0x2D9CDB, 0x111111), scene="kerb", pattern="split"),
    team("ferrari", "Ferrari", 0xFF4655, (0xD8000F, 0xF2F2F2, 0xF2F2F2, 0xD8000F), scene="grid", pattern="solid"),
    team("red_bull", "Red Bull", 0xFFC906, (0x1E2A5E, 0xDB0A40, 0xFFC906, 0x101321), scene="night", pattern="flash"),
    team("mercedes", "Mercedes", 0x27F4D2, (0x1A1A1C, 0xB8BCC2, 0x00D7B6, 0x111111), scene="pit", pattern="nose"),
    team("aston_martin", "Aston Martin", 0xCEDC00, (0x00594F, 0x0B2E29, 0xCEDC00, 0x0B1E1B), scene="kerb", pattern="split"),
    team("alpine", "Alpine", 0x0093CC, (0x0B67B8, 0x141B2E, 0xFF87BC, 0x0B1020), scene="night", pattern="flash"),
    team("williams", "Williams", 0x64C4FF, (0x0A3FD8, 0x0B1A3A, 0x64C4FF, 0x0B1430), scene="grid", pattern="split"),
    team("racing_bulls", "Racing Bulls", 0x6692FF, (0xECEEF2, 0x2449C6, 0xE0103A, 0x1A1D26), scene="pit", pattern="flash"),
    team("haas", "Haas", 0xFF5A66, (0xE9EAEC, 0x1A1A1D, 0xE6002B, 0x1A1A1D), scene="kerb", pattern="split"),
    team("audi", "Audi", 0xFF3D57, (0x9EA2A8, 0x18181B, 0xF50537, 0x18181B), scene="night", pattern="nose"),
    team("cadillac", "Cadillac", 0xE6E7EA, (0xF0F0F2, 0x111113, 0x9A9DA3, 0x111113), scene="grid", pattern="split"),
    mood("aurora", "Northern Lights", 0x0A1626, 0x3DDC97, "aurora"),
    mood("synthwave", "Synthwave", 0x1A0A26, 0xFF4FD8, "synthwave"),
    mood("ocean", "Ocean depths", 0x062033, 0x2EC4D6, "ocean"),
    mood("starry_night", "Starry Night", 0x0A0F26, 0x8FB8FF, "stars"),
    mood("forge", "Forge embers", 0x1A0B07, 0xFF8A3D, "forge"),
    # 08/12 (2e demande) : Renault, pilotes, équipes de France
    team("renault", "Renault", 0xFFD200, (0xFFD200, 0x141414, 0xF2F2F2, 0x141414), scene="pit", pattern="split"),
    team("schumacher", "Michael Schumacher", 0xFF4655, (0xCC0010, 0xF2F2F2, 0x161616, 0x161616), category="drivers", titles=7,
         flag=(0x161616, 0xD00000, 0xFFCC00), scene="grid", pattern="solid"),
    team("hamilton", "Lewis Hamilton", 0x27F4D2, (0xC9CDD2, 0x161618, 0x00D7B6, 0x161618), category="drivers", titles=7,
         flag=(0x0B2A6B, 0xF2F2F2, 0xC8102E), scene="night", pattern="split"),
    team("verstappen", "Max Verstappen", 0xFF8A1F, (0x1B2550, 0xDB0A40, 0xFFC906, 0x101321), category="drivers", titles=4,
         flag=(0xAE1C28, 0xF2F2F2, 0x21468B), glow=0xFF7A00, scene="kerb", pattern="flash"),
    team("vettel", "Sebastian Vettel", 0xFFC906, (0x22296A, 0x6A2C91, 0xFFC906, 0x101321), category="drivers", titles=4,
         flag=(0x161616, 0xD00000, 0xFFCC00), scene="night", pattern="flash"),
    team("prost", "Alain Prost", 0xFF5A66, (0xE5E5E8, 0xD3101C, 0x1A2D7A, 0x161616), category="drivers", titles=4,
         flag=(0x1E3A8A, 0xF2F2F2, 0xD3101C), scene="pit", pattern="split"),
    team("alonso", "Fernando Alonso", 0x4FB3FF, (0x2A7FD4, 0xF5C800, 0x0D1B3A, 0x101828), category="drivers", titles=2,
         flag=(0xC60B1E, 0xFFC400, 0xC60B1E), scene="kerb", pattern="split"),
    team("raikkonen", "Kimi Räikkönen", 0xE6B84A, (0x121214, 0xC9A13B, 0x5A4A22, 0x121214), category="drivers", titles=1,
         flag=(0xF2F2F2, 0x003580, 0xF2F2F2), scene="grid", pattern="nose"),
    mood("france_football", "Football", 0x071530, 0x4F8BFF, "football", titles=2),
    mood("france_rugby", "Rugby", 0x081226, 0x6FA0FF, "rugby"),
]


# =====================================================================================================================
# Table C++
# =====================================================================================================================

def cpp_color(v: int) -> str:
    return f"Color::from_raw(0x{v:06X})"


def table_text() -> str:
    lines = [
        "// Généré par utils/od3d/themes_od3d.py --table : ne pas modifier à la main (doc/od3d/DESIGN.md).",
        "// Inclus par morceaux (OD3D_THEME_IDS, _CATEGORIES, _CATEGORY_TABLE, _ZONES, _SCENE, _WEIGHTS, _TABLE).",
        "#if defined(OD3D_THEME_IDS)",
    ]
    for t in THEMES:
        lines.append(f"{t.ident},")
    lines.append("#elif defined(OD3D_THEME_CATEGORIES)")
    for ident, msgid, icon in CATEGORIES:
        lines.append(f"{ident},")
    lines.append("#elif defined(OD3D_THEME_CATEGORY_TABLE)")
    for ident, msgid, icon in CATEGORIES:
        lines.append(f'{{ theme::Category::{ident}, N_("{msgid}"), &img::{icon} }},')
    lines.append("#elif defined(OD3D_THEME_ZONES)")
    # Zones calmes, pour la vérification des images des thèmes personnels (theme_perso_od3d.cpp) : x0, y0, x1, y1
    # (exclusifs), couche (0 illustration, 1 verre, 2 onglets, 3 verre sous la molette), encre (0 : l'accent), contraste × 10
    layers = {"canvas": 0, "glass": 1, "tabs": 2, "focus": 3}
    for (x0, y0, x1, y1), layer, ink, need in ZONES:
        ink_raw = 0 if ink == "accent" else ink
        lines.append(f"{{ {x0}, {y0}, {x1}, {y1}, {layers[layer]}, 0x{ink_raw:06X}, {round(need * 10)} }},")
    lines.append("#elif defined(OD3D_THEME_SCENE)")
    lines.append(f"inline constexpr Rect16 scene = {{ {WIN[0]}, {WIN[1]}, {WIN[2]}, {WIN[3]} }};")
    lines.append("#elif defined(OD3D_THEME_WEIGHTS)")
    lines.append(f"inline constexpr uint8_t glass_weight = {GLASS};")
    lines.append(f"inline constexpr uint8_t tabs_weight = {TABS};")
    lines.append("#elif defined(OD3D_THEME_TABLE)")
    lines.append("inline constexpr std::array<Theme, size_t(Id::count)> themes { {")
    for t in THEMES:
        pal = ", ".join(f".{r} = {cpp_color(t.palette[r])}" for r in ROLES)
        name = f'N_("{t.name}")' if t.translated else f'"{t.name}"'
        art = f'"{t.ident}"' if t.art else "nullptr"
        top, bottom = t.page or (t.palette["screen"], t.palette["screen"])
        lines.append(f"    {{ {name}, {'true' if t.translated else 'false'}, Category::{t.category}, {art}, {t.center}, {{ {pal} }}, {cpp_color(top)}, {cpp_color(bottom)} }},")
    lines.append("} };")
    lines.append("#endif")
    return "\n".join(lines) + "\n"


# =====================================================================================================================
# Dessin (Pillow + numpy, chargés seulement pour --art et --previews)
# =====================================================================================================================

S = 2  # suréchantillonnage : dessiné en 960 × 640, réduit en 480 × 320


class Art:
    """Toile flottante RGB (0..1), H*S × W*S, et petits outils de dessin"""

    def __init__(self, np, Image, ImageDraw, ImageFilter):
        self.np, self.Image, self.ImageDraw, self.ImageFilter = np, Image, ImageDraw, ImageFilter
        self.a = np.zeros((H * S, W * S, 3), dtype=np.float32)
        yy, xx = np.mgrid[0:H * S, 0:W * S].astype(np.float32)
        self.x, self.y = xx / S, yy / S  # en pixels d'écran

    @staticmethod
    def c(raw):
        return [((raw >> 16) & 255) / 255, ((raw >> 8) & 255) / 255, (raw & 255) / 255]

    def vgrad(self, stops):
        """Dégradé vertical : [(y, couleur), ...] en pixels d'écran"""
        np = self.np
        ys = [s[0] for s in stops]
        for ch in range(3):
            vals = [self.c(s[1])[ch] for s in stops]
            self.a[..., ch] = np.interp(self.y, ys, vals)

    def glow(self, cx, cy, rx, ry, raw, strength=1.0, power=2.0):
        np = self.np
        d = np.sqrt(((self.x - cx) / rx)**2 + ((self.y - cy) / ry)**2)
        w = np.clip(1 - d, 0, 1)**power * strength
        col = np.array(self.c(raw), dtype=np.float32)
        self.a += w[..., None] * col

    def noise(self, seed, amount, scale=1.0):
        np = self.np
        rng = np.random.default_rng(seed)
        n = rng.random((int(H * S / scale) + 1, int(W * S / scale) + 1)).astype(np.float32)
        if scale != 1.0:
            n = np.kron(n, np.ones((int(scale), int(scale)), dtype=np.float32))[:H * S, :W * S]
        self.a *= (1 - amount / 2 + amount * n[:H * S, :W * S])[..., None]

    def layer(self):
        """Calque RGBA vide (Pillow) à la taille suréchantillonnée"""
        im = self.Image.new("RGBA", (W * S, H * S), (0, 0, 0, 0))
        return im, self.ImageDraw.Draw(im)

    def over(self, im, blur=0.0, opacity=1.0, add=False):
        np = self.np
        if blur:
            im = im.filter(self.ImageFilter.GaussianBlur(blur * S))
        arr = np.asarray(im, dtype=np.float32) / 255.0
        alpha = arr[..., 3:4] * opacity
        if add:
            self.a += arr[..., :3] * alpha
        else:
            self.a = self.a * (1 - alpha) + arr[..., :3] * alpha

    def to_image(self):
        np = self.np
        arr = np.clip(self.a, 0, 1)
        im = self.Image.fromarray((arr * 255 + 0.5).astype(np.uint8), "RGB")
        return im.resize((W, H), self.Image.LANCZOS)


def P(pts, x0, y0, k):
    """Points d'un dessin en unités (×k, décalés de x0, y0), en pixels suréchantillonnés"""
    return [((x0 + px * k) * S, (y0 + py * k) * S) for px, py in pts]


def rgba(raw, a=255):
    return ((raw >> 16) & 255, (raw >> 8) & 255, raw & 255, a)


def shade(raw, f):
    r, g, b = rgb(raw)
    return raw_of(int(r * f), int(g * f), int(b * f))


def draw_car(art: Art, x0: float, y0: float, length: float, livery, pattern: str = "split"):
    """Monoplace générique de profil, nez vers la droite, dessinée ici : aucun logo, sponsor, numéro ni casque réel.
    Coque modelée par la lumière du dessus, pontons et leur creux, halo, ailerons, roues à flasques. Unités : 100 de
    long, sol à y = 24 (x0, y0 : coin haut gauche). Livrée = (principale, secondaire, filet, jantes) ; pattern : où va la
    secondaire (split : bas de la coque ; flash : éclair en biais sur le ponton ; nose : nez et capot moteur ; solid :
    nulle part, le filet seul)."""
    np = art.np
    main, second, stripe, rims = livery
    k = length / 100.0

    def pts(points):
        return P(points, x0, y0, k)

    # Ombre au sol, large et douce
    sh, sd = art.layer()
    sd.ellipse([(x0 + 2 * k) * S, (y0 + 22.4 * k) * S, (x0 + 99 * k) * S, (y0 + 25.8 * k) * S], fill=(0, 0, 0, 220))
    art.over(sh, blur=2.6)
    # ---- La coque : couleurs pleines, puis modelée ----
    im, d = art.layer()
    d.polygon(pts([(0, 1.2), (11.5, 1.2), (11.5, 3.6), (0, 3.6)]), fill=rgba(second if pattern != "solid" else main))  # aileron arrière
    d.polygon(pts([(0.6, 3.9), (10.4, 3.9), (10.4, 5.6), (0.6, 5.6)]), fill=rgba(shade(second if pattern != "solid" else main, 0.7)))  # volet
    d.polygon(pts([(0.2, 0.8), (2.6, 0.8), (3.2, 14.2), (0.8, 14.2)]), fill=rgba(shade(main, 0.8)))  # dérive
    d.polygon(pts([(2.6, 13.4), (11.5, 13.4), (11.5, 15.8), (2.6, 15.8)]), fill=rgba(0x16171A))  # aileron bas, diffuseur
    cover = [(10, 12.4), (14, 10.4), (26, 8.4), (38, 6.4), (43, 4.8), (47.6, 4.4), (47.6, 9.6), (30, 12.2), (14, 13.8)]
    d.polygon(pts(cover), fill=rgba(second if pattern == "nose" else main))  # capot moteur
    body = [(12, 19.6), (12, 13.8), (20, 12.3), (30, 11.1), (42, 9.9), (49, 9.3), (54, 9.5), (61, 10.7), (70, 12.7), (80, 14.7),
            (89, 16.3), (95, 17.5), (96.6, 18.3), (92, 18.9), (78, 19.3), (58, 19.9), (36, 20.5), (18, 20.5)]
    d.polygon(pts(body), fill=rgba(main))
    if pattern == "split":
        d.polygon(pts([(12, 16.4), (30, 15.6), (56, 15.8), (78, 16.8), (92, 17.8), (96.4, 18.3), (92, 18.9), (78, 19.3), (58, 19.9),
                       (36, 20.5), (12, 20.5)]), fill=rgba(second))
        d.polygon(pts([(12, 15.7), (30, 14.9), (56, 15.1), (78, 16.1), (93, 17.2), (93, 17.8), (78, 16.8), (56, 15.8), (30, 15.6), (12, 16.4)]),
                  fill=rgba(stripe))
    elif pattern == "flash":
        d.polygon(pts([(24, 20.5), (38, 10.6), (47, 9.7), (34, 20.5)]), fill=rgba(second))
        d.polygon(pts([(35.4, 20.5), (48.6, 9.6), (51.4, 9.4), (38.4, 20.5)]), fill=rgba(stripe))
        d.polygon(pts([(64, 11.4), (88, 16.1), (88, 16.9), (64, 12.2)]), fill=rgba(stripe))
    elif pattern == "nose":
        d.polygon(pts([(64, 11.2), (70, 12.7), (80, 14.7), (89, 16.3), (95, 17.5), (96.6, 18.3), (92, 18.9), (78, 19.3), (64, 19.7)]), fill=rgba(second))
        d.polygon(pts([(60.4, 10.6), (64.6, 11.3), (64.6, 19.7), (60.4, 19.8)]), fill=rgba(stripe))
    else:  # solid : un filet le long du ponton
        d.polygon(pts([(18, 16.2), (48, 14.4), (74, 15.8), (90, 17.4), (90, 18.1), (74, 16.6), (48, 15.2), (18, 17.0)]), fill=rgba(stripe))
    d.polygon(pts([(23, 18.9), (56, 18.5), (58, 19.9), (36, 20.5), (21, 20.5)]), fill=(0, 0, 0, 110))  # creux sous le ponton
    d.polygon(pts([(39.4, 11.6), (43.6, 11.2), (44.2, 14.4), (40.0, 14.6)]), fill=rgba(0x0A0A0C))  # entrée d'air du ponton
    d.polygon(pts([(41.5, 4.9), (46.8, 3.7), (48.4, 4.3), (48.4, 9.2), (42.2, 9.8)]), fill=rgba(shade(main, 0.62)))  # prise d'air
    d.polygon(pts([(44.6, 5.0), (47.6, 4.4), (47.8, 6.2), (45.0, 6.6)]), fill=rgba(0x060607))
    d.polygon(pts([(11, 20.5), (88, 19.1), (88, 20.7), (11, 21.7)]), fill=rgba(0x0D0D0F))  # fond plat
    d.polygon(pts([(84, 17.9), (98, 17.3), (98.4, 18.7), (84, 19.1)]), fill=rgba(stripe))  # volet de l'aileron avant
    d.polygon(pts([(82, 19.5), (99.4, 18.9), (99.8, 21.3), (82, 21.5)]), fill=rgba(second if pattern != "solid" else shade(main, 0.75)))
    d.polygon(pts([(96.8, 14.8), (99.6, 14.8), (100, 21.5), (97.2, 21.5)]), fill=rgba(shade(main, 0.85)))  # dérive avant
    # Lumière du dessus : chaque point de la coque éclairci en haut, assombri en bas (relief), sur sa propre couche
    arr = np.asarray(im, dtype=np.float32)
    yy = (art.y - y0) / k  # en unités de la voiture
    light = np.clip(1.28 - 0.026 * yy, 0.62, 1.3)[..., None]
    arr[..., :3] = np.clip(arr[..., :3] * light, 0, 255)
    im = art.Image.fromarray(arr.astype("uint8"), "RGBA")
    art.over(im)
    # Reflet : un filet clair sur l'arête du haut de la coque et du capot
    hl, hd = art.layer()
    hd.line(pts([(14, 13.2), (30, 10.9), (42, 9.5), (49, 8.9), (54, 9.1), (61, 10.3), (70, 12.3), (80, 14.3), (89, 15.9)]), fill=(255, 255, 255, 130),
            width=max(1, int(0.55 * k * S)), joint="curve")
    hd.line(pts([(14, 10.6), (26, 8.6), (38, 6.6), (43, 5.0)]), fill=(255, 255, 255, 90), width=max(1, int(0.45 * k * S)))
    art.over(hl, blur=0.5)
    # Pilote : casque gris uni (générique), halo noir, rétroviseur
    pl, pd = art.layer()
    hc = (x0 + 52.0 * k) * S, (y0 + 7.6 * k) * S
    pd.ellipse([hc[0] - 2.4 * k * S, hc[1] - 2.4 * k * S, hc[0] + 2.4 * k * S, hc[1] + 2.0 * k * S], fill=rgba(0x55585E))
    pd.ellipse([hc[0] - 1.0 * k * S, hc[1] - 1.8 * k * S, hc[0] + 1.8 * k * S, hc[1] - 0.2 * k * S], fill=rgba(0x9A9EA6))  # reflet
    pd.line(pts([(47.8, 8.8), (50.4, 5.8), (55.4, 5.3), (60.4, 9.5)]), fill=rgba(0x0E0E10), width=max(2, int(1.3 * k * S)), joint="curve")
    pd.polygon(pts([(57.2, 7.2), (60.2, 7.0), (60.2, 8.2), (57.2, 8.4)]), fill=rgba(shade(main, 0.7)))
    # Bras de suspension
    for a, b in (((24, 14.6), (19.4, 16.4)), ((25, 16.8), (19.4, 17.2)), ((71, 13.6), (80.4, 16.8)), ((73, 17.4), (80.4, 17.6))):
        pd.line(pts([a, b]), fill=rgba(0x101012), width=max(1, int(0.6 * k * S)))
    art.over(pl)
    # Roues : pneu, flanc, flasque de la couleur des jantes, moyeu
    wh, wd = art.layer()
    for cx, r in ((19.0, 7.4), (80.6, 7.0)):
        c = ((x0 + cx * k) * S, (y0 + (24 - r) * k) * S)
        R = r * k * S
        wd.ellipse([c[0] - R, c[1] - R, c[0] + R, c[1] + R], fill=rgba(0x0A0A0B))
        wd.ellipse([c[0] - R * 0.9, c[1] - R * 0.9, c[0] + R * 0.9, c[1] + R * 0.9], outline=rgba(0x2C2D31), width=max(1, int(0.5 * k * S)))
        wd.ellipse([c[0] - R * 0.64, c[1] - R * 0.64, c[0] + R * 0.64, c[1] + R * 0.64], fill=rgba(rims))
        wd.ellipse([c[0] - R * 0.5, c[1] - R * 0.5, c[0] + R * 0.5, c[1] + R * 0.5], fill=rgba(0x1C1D20))
        wd.ellipse([c[0] - R * 0.16, c[1] - R * 0.16, c[0] + R * 0.16, c[1] + R * 0.16], fill=rgba(shade(rims, 0.8)))
        wd.arc([c[0] - R * 0.92, c[1] - R * 0.92, c[0] + R * 0.92, c[1] + R * 0.92], 200, 320, fill=rgba(0x4A4B50), width=max(1, int(0.55 * k * S)))
    art.over(wh)


def speed_lines(art: Art, box, colors, seed, count=40, opacity=0.6):
    np = art.np
    x0, y0, w, h = box
    rng = np.random.default_rng(seed)
    im, d = art.layer()
    for _ in range(count):
        y = rng.uniform(y0, y0 + h)
        x = rng.uniform(x0 - 60, x0 + w)
        ln = rng.uniform(w * 0.2, w * 0.6)
        col = colors[int(rng.integers(0, len(colors)))]
        d.line([(x * S, y * S), ((x + ln) * S, y * S)], fill=rgba(col, int(rng.uniform(60, 180))), width=max(1, int(rng.uniform(0.6, 1.6) * S)))
    art.over(im, blur=0.6, opacity=opacity)


def bokeh(art: Art, colors, seed, count=30, y0=0, y1=H, rmin=3, rmax=12, opacity=0.5, x0=0, x1=W):
    np = art.np
    rng = np.random.default_rng(seed)
    im, d = art.layer()
    for _ in range(count):
        x, y = rng.uniform(x0, x1), rng.uniform(y0, y1)
        r = rng.uniform(rmin, rmax)
        col = colors[int(rng.integers(0, len(colors)))]
        d.ellipse([(x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S], fill=rgba(col, int(rng.uniform(80, 200))))
    art.over(im, blur=max(0.4, rmin * 0.35), opacity=opacity, add=True)


def carbon(art: Art, base=0x141518, amount=0.22):
    """Fibre de carbone : sergé 2/2"""
    np = art.np
    xs, ys = art.x.astype(np.int32), art.y.astype(np.int32)
    weave = (((xs // 3) + (ys // 3)) % 2).astype(np.float32)
    diag = (((xs + ys) // 2) % 3 == 0).astype(np.float32)
    t = 0.65 * weave + 0.35 * diag
    col = np.array(art.c(base), dtype=np.float32)
    return col[None, None, :] * (1 - amount / 2 + amount * t)[..., None]


def bands(art: Art, cols, x_start, width, slope, alpha=170, blur=1.0, opacity=1.0, y0=0, y1=H):
    """Larges bandes obliques (livrée, drapeau) sur tout l'écran"""
    im, d = art.layer()
    for i, col in enumerate(cols):
        x = x_start + i * width
        d.polygon([(x * S, y0 * S), ((x + width) * S, y0 * S), ((x + width - slope * (y1 - y0)) * S, y1 * S), ((x - slope * (y1 - y0)) * S, y1 * S)], fill=rgba(col, alpha))
    art.over(im, blur=blur, opacity=opacity)


def win_frame(art: Art, gold=0xD9A93F, light=0xF5D98A):
    """Cadre orné doré dans la fenêtre de la scène : filets, volutes aux coins, losanges"""
    wx, wy, ww, wh = WIN
    im, d = art.layer()
    m = 5
    x0, y0, x1, y1 = wx + m, wy + m, wx + ww - m, wy + wh - m
    d.rectangle([x0 * S, y0 * S, x1 * S, y1 * S], outline=rgba(gold, 230), width=S)
    d.rectangle([(x0 + 3) * S, (y0 + 3) * S, (x1 - 3) * S, (y1 - 3) * S], outline=rgba(light, 140), width=1)
    for (cx, cy, a0) in ((x0, y0, 0), (x1, y0, 90), (x1, y1, 180), (x0, y1, 270)):
        for k, r in enumerate((6, 10, 14)):
            d.arc([(cx - r) * S, (cy - r) * S, (cx + r) * S, (cy + r) * S], a0, a0 + 90, fill=rgba(light if k % 2 else gold, 220), width=S)
        d.polygon([((cx - 3) * S, cy * S), (cx * S, (cy - 3) * S), ((cx + 3) * S, cy * S), (cx * S, (cy + 3) * S)], fill=rgba(light, 255))
    for x in (wx + ww // 2,):
        for y in (y0, y1):
            d.polygon([((x - 5) * S, y * S), (x * S, (y - 4) * S), ((x + 5) * S, y * S), (x * S, (y + 4) * S)], fill=rgba(gold, 255))
    art.over(im, blur=0.2)


GOLD = 0xE9B949  # palmarès : étoiles génériques, dessinées ici


def titles(art: Art, n: int, cx: float, cy: float, r: float = 6.0):
    """Palmarès (demande du 08/12 la nuit, gardée le 11/12) : n étoiles à cinq branches génériques en rangée centrée sur
    cx, dorées sur un halo — ni trophée, ni écusson, ni numéro"""
    if not n:
        return
    step = 2 * r + 3
    x0 = cx - step * (n - 1) / 2
    for i in range(n):
        art.glow(x0 + i * step, cy, r * 1.9, r * 1.9, 0xFFD27A, 0.35, 1.6)
    im, d = art.layer()
    for i in range(n):
        x = x0 + i * step
        for rr, col in ((r + 1.0, 0x5A4310), (r, GOLD)):
            star = []
            for k in range(10):
                a = math.radians(-90 + 36 * k)
                rad = rr if k % 2 == 0 else rr * 0.45
                star.append(((x + math.cos(a) * rad) * S, (cy + math.sin(a) * rad) * S))
            d.polygon(star, fill=rgba(col))
        d.polygon([((x - r * 0.15) * S, (cy - r * 0.7) * S), ((x + r * 0.15) * S, (cy - r * 0.7) * S), (x * S, (cy - 0.2) * S)], fill=rgba(0xFFF1C2))
    art.over(im, blur=0.15)


def sweep(art: Art, cols, y_left, y_right, width, gap, alpha=210, opacity=0.8, blur=0.6):
    """Bandes de livrée sur toute la largeur, en biais doux (de y_left à gauche à y_right à droite), à bords nets : à
    travers le verre des cartes, la page prend les couleurs de l'écurie"""
    im, d = art.layer()
    for i, col in enumerate(cols):
        off = i * (width + gap)
        a0, a1 = y_left + off, y_right + off
        d.polygon([(-10 * S, a0 * S), ((W + 10) * S, a1 * S), ((W + 10) * S, (a1 + width) * S), (-10 * S, (a0 + width) * S)], fill=rgba(col, alpha))
    art.over(im, blur=blur, opacity=opacity)


def track(art: Art, gy, top=0x24262B, bottom=0x101114):
    """Asphalte sous la voiture, dans la case : un dégradé vertical, la ligne blanche du bord"""
    wx, wy, ww, wh = WIN
    im, d = art.layer()
    for i in range(int(wy + wh + 4 - gy)):
        t = i / max(1, wy + wh + 4 - gy)
        d.line([((wx - 4) * S, (gy + i) * S), ((wx + ww + 4) * S, (gy + i) * S)], fill=rgba(mix(top, bottom, int(256 * t))), width=S)
    art.over(im)


def scene_kerb(art: Art, p, gy):
    """Vibreur : la tribune et ses projecteurs au loin, un vibreur aux couleurs de l'écurie au premier plan"""
    main, second, stripe, _ = p["livery"]
    wx, wy, ww, wh = WIN
    art.glow(wx + ww * 0.3, wy + 18, 46, 18, 0xDCE6FF, 0.45, 1.6)
    art.glow(wx + ww * 0.8, wy + 22, 40, 16, 0xDCE6FF, 0.35, 1.6)
    im, d = art.layer()
    stand = [(wx - 6, gy - 6), (wx - 6, wy + 40), (wx + ww * 0.5, wy + 32), (wx + ww + 6, wy + 38), (wx + ww + 6, gy - 6)]
    d.polygon([(x * S, y * S) for x, y in stand], fill=rgba(0x0D0E12))
    for i, x in enumerate(range(int(wx), int(wx + ww), 7)):
        y = wy + 43 + (i % 3) * 4 - 6 * math.sin(i / 5.0)
        d.rectangle([x * S, y * S, (x + 2) * S, (y + 1.4) * S], fill=rgba(0xF4E3B8 if i % 5 else main, 170))
    art.over(im, blur=0.2)
    track(art, gy)
    # Le vibreur : des dents de la couleur principale et blanches, en légère courbe, au bord bas de la case
    im, d = art.layer()
    for i in range(-2, 16):
        x = wx + i * 13
        y = gy + 9 + 0.006 * (x - wx - ww / 2) ** 2 * 0.25
        col = main if i % 2 else 0xEDEDED
        d.polygon([(x * S, y * S), ((x + 13) * S, (y - 0.6) * S), ((x + 11) * S, (y + 6) * S), ((x - 2) * S, (y + 6.6) * S)], fill=rgba(col, 240))
    d.line([((wx - 4) * S, (gy + 4) * S), ((wx + ww + 4) * S, (gy + 4) * S)], fill=rgba(0xE8E8E8, 200), width=S)
    art.over(im, blur=0.2)


def scene_grid(art: Art, p, gy, lights_y):
    """Grille de départ : le portique des feux (cinq paires de feux rouges, génériques), les cases blanches au sol"""
    main, second, stripe, _ = p["livery"]
    wx, wy, ww, wh = WIN
    art.glow(wx + ww * 0.5, lights_y + 6, ww * 0.7, 26, 0xFF3020, 0.28, 1.5)
    im, d = art.layer()
    d.rectangle([(wx - 6) * S, lights_y * S, (wx + ww + 6) * S, (lights_y + 3) * S], fill=rgba(0x17181C))
    for i in range(5):
        cx = wx + ww * (0.18 + 0.16 * i)
        d.rounded_rectangle([(cx - 7) * S, (lights_y + 3) * S, (cx + 7) * S, (lights_y + 16) * S], radius=2 * S, fill=rgba(0x0B0B0D))
        for j in (0, 1):
            d.ellipse([(cx - 5.5 + 6 * j) * S, (lights_y + 6.5) * S, (cx - 0.5 + 6 * j) * S, (lights_y + 11.5) * S], fill=rgba(0xFF2A1A))
    art.over(im, blur=0.2)
    for i in range(5):
        art.glow(wx + ww * (0.18 + 0.16 * i), lights_y + 9, 11, 8, 0xFF4A2A, 0.55, 1.4)
    track(art, gy, 0x2A2C31, 0x121316)
    im, d = art.layer()
    for x in (wx + 4, wx + ww * 0.62):  # deux cases de la grille, en équerre
        d.line([(x * S, (gy + 7) * S), ((x + 52) * S, (gy + 7) * S)], fill=rgba(0xEDEDED, 230), width=2 * S)
        d.line([((x + 52) * S, (gy + 7) * S), ((x + 52) * S, (gy + 2) * S)], fill=rgba(0xEDEDED, 230), width=2 * S)
    art.over(im, blur=0.2)


def scene_pit(art: Art, p, gy):
    """Les stands : le garage éclairé de la couleur de l'écurie, le muret, les lignes de la voie des stands"""
    main, second, stripe, _ = p["livery"]
    wx, wy, ww, wh = WIN
    im, d = art.layer()
    d.rectangle([(wx - 6) * S, (wy - 4) * S, (wx + ww + 6) * S, (gy - 2) * S], fill=rgba(0x1A1C21))
    for x in range(int(wx) - 6, int(wx + ww) + 6, 31):  # panneaux du mur
        d.line([(x * S, (wy - 4) * S), (x * S, (gy - 2) * S)], fill=rgba(0x2A2D33), width=S)
    gx0, gx1 = wx + ww * 0.12, wx + ww * 0.88
    d.rectangle([gx0 * S, (wy + 14) * S, gx1 * S, (gy - 2) * S], fill=rgba(shade(main, 0.32)))
    for i in range(4):  # rampes de lumière au plafond du garage
        x = gx0 + (gx1 - gx0) * (0.12 + 0.25 * i)
        d.rectangle([(x - 10) * S, (wy + 16) * S, (x + 10) * S, (wy + 18) * S], fill=rgba(0xF2F4F8))
    art.over(im, blur=0.2)
    art.glow((gx0 + gx1) / 2, wy + 30, (gx1 - gx0) * 0.55, 30, main, 0.45, 1.4)
    art.glow((gx0 + gx1) / 2, wy + 18, (gx1 - gx0) * 0.5, 8, 0xFFFFFF, 0.25, 1.6)
    track(art, gy, 0x2B2D33, 0x15161A)
    im, d = art.layer()
    d.line([((wx - 4) * S, (gy + 3) * S), ((wx + ww + 4) * S, (gy + 3) * S)], fill=rgba(0xEDEDED, 220), width=S)
    d.line([((wx - 4) * S, (gy + 11) * S), ((wx + ww + 4) * S, (gy + 11) * S)], fill=rgba(0xF2C14E, 200), width=S)
    art.over(im, blur=0.2)


def scene_night(art: Art, p, gy):
    """Course de nuit : la ville et ses lumières floues, les projecteurs, la piste mouillée qui reflète la voiture"""
    main, second, stripe, _ = p["livery"]
    wx, wy, ww, wh = WIN
    rng = art.np.random.default_rng(sum(p["livery"]) & 0xFFFF)
    im, d = art.layer()
    x = wx - 6
    while x < wx + ww + 6:  # immeubles
        w_ = rng.uniform(10, 22)
        h_ = rng.uniform(18, 46)
        d.rectangle([x * S, (gy - 10 - h_) * S, (x + w_) * S, (gy - 2) * S], fill=rgba(0x0C0E16))
        for yy in range(int(gy - 8 - h_), int(gy - 6), 5):
            for xx in range(int(x + 2), int(x + w_ - 2), 4):
                if rng.random() < 0.35:
                    d.rectangle([xx * S, yy * S, (xx + 1.4) * S, (yy + 1.6) * S], fill=rgba(0xFFD98A, 200))
        x += w_ + rng.uniform(1, 4)
    art.over(im, blur=0.15)
    bokeh(art, [main, stripe, 0xFFE3A0, 0xFFFFFF], seed=sum(p["livery"]) & 0xFFF, count=22, y0=wy + 6, y1=gy - 30, rmin=1.6, rmax=4.0,
          opacity=0.7, x0=wx, x1=wx + ww)
    art.glow(wx + 20, wy + 4, 30, 16, 0xFFFFFF, 0.5, 1.5)
    art.glow(wx + ww - 24, wy + 4, 30, 16, 0xFFFFFF, 0.45, 1.5)
    track(art, gy, 0x1C1F27, 0x0A0B10)
    # Reflets de la ville et de la livrée sur la piste mouillée : des traits verticaux flous
    im, d = art.layer()
    for i in range(18):
        xx = wx + rng.uniform(0, ww)
        col = [main, 0xFFD98A, stripe][i % 3]
        d.line([(xx * S, (gy + 2) * S), (xx * S, (gy + rng.uniform(6, 14)) * S)], fill=rgba(col, 90), width=S)
    art.over(im, blur=0.8)


SCENES = dict(kerb=scene_kerb, grid=scene_grid, pit=scene_pit, night=scene_night)


def art_team(art: Art, p):
    """Écuries et pilotes (retour du 08/12 : « trop simples ») : une scène par famille de livrée (vibreur, grille de départ,
    stands, course de nuit), la voiture grande et modelée dans la case de l'accueil, les couleurs de l'écurie en bandes
    sur toute la largeur, le drapeau et les étoiles du palmarès d'un pilote"""
    np = art.np
    main, second, stripe, rims = p["livery"]
    flag = p.get("flag")
    wx, wy, ww, wh = WIN
    art.vgrad([(0, 0x1C1E24), (110, 0x14161B), (220, 0x0C0D11), (320, 0x07080A)])
    # Bandes de la livrée (et du drapeau d'un pilote) sur toute la largeur, en biais doux : à droite, elles passent sous les
    # textes de la carte du fichier et au-dessus des cartes du bas, là où rien n'est écrit (pas de voile sur elles) ; ailleurs
    # le verre des cartes et les marges les montrent
    cols = (main, second, stripe) + (tuple(flag) if flag else ())
    sweep(art, cols, 222, 160, 9 if not flag else 6, 3, opacity=0.85)
    backdrop = art.a.copy()
    gy = wy + wh - 14  # le sol de la voiture
    scene = p.get("scene", "kerb")
    titled = bool(p.get("titles"))
    if scene == "grid":
        scene_grid(art, p, gy, wy + (24 if titled else 8))
    else:
        SCENES[scene](art, p, gy)
    art.glow(wx + ww * 0.52, gy - 14, ww * 0.55, 26, p.get("glow", main), 0.35, 1.6)
    length = 172
    draw_car(art, wx + (ww - length) / 2 + 2, gy - 24 * length / 100, length, p["livery"], p.get("pattern", "split"))
    if titled:
        titles(art, p["titles"], wx + ww / 2, wy + 12)
    # Le décor reste dans la case : hors d'elle, le fond d'avant la scène
    inside = (art.x >= wx) & (art.x < wx + ww) & (art.y >= wy) & (art.y < wy + wh)
    art.a = np.where(inside[..., None], art.a, backdrop).astype(np.float32)




def art_legend(art: Art, p):
    np = art.np
    wx, wy, ww, wh = WIN
    hue = LEGEND_HUES[p.get("hue", LEGEND_HUE)]
    sky = hue["sky"]
    art.vgrad([(0, sky[0]), (110, sky[1]), (215, sky[2]), (320, sky[3])])
    # Lune et rais de lumière au-dessus de la case ; brume dorée
    mx, my = wx + ww * 0.74, wy + 18
    art.glow(mx, my, 80, 50, 0xBFE0A0, 0.32, 1.8)
    art.glow(mx, my, 11, 11, 0xFFF3C4, 1.0, 1.0)
    im, d = art.layer()
    for ang in (-0.55, -0.3, -0.08, 0.16):
        x1 = mx + math.sin(ang) * 220
        d.polygon([((mx - 3) * S, my * S), ((mx + 3) * S, my * S), ((x1 + 16) * S, (my + 170) * S), ((x1 - 16) * S, (my + 170) * S)], fill=(236, 226, 160, 46))
    art.over(im, blur=5, add=True, opacity=0.6)
    # Collines et forêt en couches sur toute la largeur
    rng = np.random.default_rng(3)
    im, d = art.layer()
    pts = [(0, 170)] + [(x, 134 + 16 * math.sin(x / 31.0) + 9 * math.sin(x / 11.0)) for x in range(0, W + 10, 10)] + [(W, 230), (0, 230)]
    d.polygon([(x * S, y * S) for x, y in pts], fill=rgba(hue["hills"]))
    art.over(im, blur=0.6)
    for base_y, col, hmin, hmax, step in ((200, hue["trees"][0], 22, 44, 12), (214, hue["trees"][1], 30, 58, 15), (240, hue["trees"][2], 40, 80, 18),
                                          (300, hue["trees"][3], 50, 100, 24)):
        im, d = art.layer()
        x = -10
        while x < W + 30:
            h = rng.uniform(hmin, hmax)
            wdt = h * 0.4
            d.polygon([(x * S, (base_y - h) * S), ((x + wdt) * S, base_y * S), ((x - wdt) * S, base_y * S)], fill=rgba(col))
            x += step * rng.uniform(0.7, 1.25)
        d.rectangle([0, base_y * S, W * S, H * S], fill=rgba(col))
        art.over(im, blur=0.25)
    bokeh(art, [0xF4D27A, 0xE9B949, 0xFFF1B8], seed=11, count=70, y0=40, y1=300, rmin=0.8, rmax=2.0, opacity=1.0)
    backdrop = art.a.copy()
    # ---- La case : un portail de pierre éclairé d'or de l'intérieur, au bout d'un sentier, entre deux arbres anciens ----
    gx, base = wx + ww * 0.5, wy + wh - 16
    art.glow(gx, base - 34, 60, 40, 0xF2C35A, 0.5, 1.4)  # la lumière qui sort du portail
    im, d = art.layer()
    stone, lit = rgba(hue["stone"]), rgba(hue["lit"])
    # Arche : deux piliers, l'arc, le linteau et sa frise
    for side in (-1, 1):
        px = gx + side * 26
        d.rectangle([(px - 6) * S, (base - 50) * S, (px + 6) * S, base * S], fill=stone)
        d.line([((px + 5 * side) * S, (base - 48) * S), ((px + 5 * side) * S, base * S)], fill=lit, width=S)
        d.rectangle([(px - 8) * S, (base - 4) * S, (px + 8) * S, base * S], fill=stone)  # socle
    d.arc([(gx - 32) * S, (base - 82) * S, (gx + 32) * S, (base - 18) * S], 180, 360, fill=stone, width=9 * S)
    d.arc([(gx - 32) * S, (base - 82) * S, (gx + 32) * S, (base - 18) * S], 215, 325, fill=lit, width=S)
    d.rectangle([(gx - 42) * S, (base - 58) * S, (gx + 42) * S, (base - 51) * S], fill=stone)
    # L'intérieur de l'arche : un voile d'or
    d.pieslice([(gx - 23) * S, (base - 73) * S, (gx + 23) * S, (base - 27) * S], 180, 360, fill=(242, 205, 110, 150))
    d.rectangle([(gx - 20) * S, (base - 50) * S, (gx + 20) * S, base * S], fill=(242, 205, 110, 120))
    # Sentier de dalles vers le portail
    for i, (yy, w_) in enumerate(((base + 3, 30), (base + 8, 40), (base + 13, 52))):
        d.ellipse([(gx - w_ / 2 + (i % 2) * 4) * S, (yy - 2) * S, (gx + w_ / 2 + (i % 2) * 4) * S, (yy + 2.4) * S], fill=rgba(hue["lit"], 200))
    art.over(im, blur=0.25)
    art.glow(gx, base - 20, 24, 30, 0xFFE7A0, 0.45, 1.6)
    # Runes inventées sur la frise, dorées et lumineuses
    im, d = art.layer()
    for i, cx in enumerate(range(int(gx - 38), int(gx + 38), 8)):
        g = [(cx * S, (base - 52) * S), ((cx + 3) * S, (base - 57) * S), ((cx + 6) * S, (base - 52) * S)] if i % 2 else [(cx * S, (base - 57) * S), ((cx + 3) * S, (base - 52) * S), ((cx + 6) * S, (base - 57) * S)]
        d.line(g, fill=rgba(0xFFE08A, 235), width=S)
    art.over(im, blur=0.2)
    art.glow(gx, base - 55, 44, 7, 0xF2C35A, 0.4, 1.5)
    # Deux arbres anciens qui encadrent le portail : troncs, branches, couronnes en plusieurs masses, bord éclairé côté lune
    im, d = art.layer()
    dark, rim = rgba(hue["trees"][3]), rgba(hue["lit"], 150)
    for side in (-1, 1):
        tx = gx + side * 70
        d.polygon([((tx - 6) * S, base * S), ((tx + 6) * S, base * S), ((tx + 2.5) * S, (base - 58) * S), ((tx - 2.5) * S, (base - 58) * S)], fill=dark)
        d.line([(tx * S, (base - 40) * S), ((tx - side * 18) * S, (base - 58) * S)], fill=dark, width=3 * S)
        d.line([(tx * S, (base - 50) * S), ((tx + side * 10) * S, (base - 66) * S)], fill=dark, width=2 * S)
        for dx, dy, r in ((0, -68, 15), (-13, -60, 12), (13, -61, 12), (-side * 22, -56, 9), (4, -78, 10)):
            cx, cy = tx + dx, base + dy
            d.ellipse([(cx - r) * S, (cy - r) * S, (cx + r) * S, (cy + r) * S], fill=dark)
            d.arc([(cx - r) * S, (cy - r) * S, (cx + r) * S, (cy + r) * S], 250, 340, fill=rim, width=S)
    art.over(im, blur=0.3)
    # Brume au pied du portail, lucioles dorées plus serrées dans la case, cadre doré ; la scène reste dans la case
    art.glow(gx, base + 6, ww * 0.6, 8, 0xD8E8C0, 0.18, 1.4)
    bokeh(art, [0xF4D27A, 0xFFF1B8], seed=12, count=34, y0=wy + 26, y1=wy + wh - 6, rmin=0.8, rmax=1.9, opacity=1.0, x0=wx + 6, x1=wx + ww - 6)
    win_frame(art, gold=0xE6B547, light=0xFFE3A0)
    inside = (art.x >= wx) & (art.x < wx + ww) & (art.y >= wy) & (art.y < wy + wh)
    art.a = np.where(inside[..., None], art.a, backdrop).astype(np.float32)


def art_aurora(art: Art, p):
    np = art.np
    wx, wy, ww, wh = WIN
    art.vgrad([(0, 0x040A1C), (150, 0x081A2C), (230, 0x07121C), (320, 0x03060B)])
    bokeh(art, [0xFFFFFF, 0xCFE8FF], seed=21, count=140, y0=0, y1=200, rmin=0.3, rmax=0.9, opacity=1.0)
    # Rideaux d'aurore : ondulent sur toute la largeur, plus vifs au-dessus de la fenêtre
    # À droite de la fenêtre (x 180 à 220), ils baissent à 10 % : les zones calmes y couvrent presque tout (bobines,
    # textes de la carte du fichier, en-tête) ; vifs, le voile s'y voyait en rectangles et une colonne vive restait au
    # bord de l'écran (audit du 20/12)
    fade = 1 - 0.9 * np.clip((art.x - 180) / 40.0, 0, 1)
    for col, amp, ph, y0, k in ((0x3DDC97, 14, 0.0, 128, 0.9), (0x8C5CFF, 10, 1.7, 112, 0.6), (0x2AD4B0, 10, 3.1, 146, 0.7)):
        # Au-dessus de la fenêtre à gauche, puis les rideaux montent vers la droite : rien de vif sous les textes de la
        # carte du fichier (zone calme)
        cy = y0 - 0.32 * np.clip(art.x - 150, 0, None) + amp * np.sin(art.x / 40.0 + ph) + 7 * np.sin(art.x / 15.0 + ph * 2)
        dy = art.y - cy
        w = np.where(dy < 0, np.exp(-(dy / 9) ** 2), np.exp(-(dy / 55) ** 2)) * (0.5 + 0.5 * np.sin(art.x / 6.0 + ph) ** 2) * fade
        art.a += w[..., None] * np.array(art.c(col), dtype=np.float32) * k
    # Montagnes enneigées et lac
    im, d = art.layer()
    pts = [(0, 230)] + [(x, 186 + 18 * abs(math.sin(x / 47.0)) + 8 * math.sin(x / 13.0)) for x in range(0, W + 8, 8)] + [(W, 230)]
    d.polygon([(x * S, y * S) for x, y in pts], fill=rgba(0x10283A))
    d.rectangle([0, 205 * S, W * S, H * S], fill=rgba(0x06121C))
    art.over(im, blur=0.4)
    im, d = art.layer()
    for i in range(14):
        y = 207 + i * 4
        d.line([(wx * S, y * S), ((wx + ww) * S, y * S)], fill=rgba(0x7FF5C8, 60 - 3 * i), width=S)
    art.over(im, blur=0.8, add=True)
    art.glow(wx + ww / 2, 212, ww * 0.6, 8, 0x3DDC97, 0.25, 1.5)


def art_synthwave(art: Art, p):
    np = art.np
    wx, wy, ww, wh = WIN
    horizon = wy + 66
    art.vgrad([(0, 0x0A0220), (horizon - 60, 0x2A0A44), (horizon, 0x6A1658), (horizon + 1, 0x14061E), (320, 0x06020E)])
    bokeh(art, [0xFFFFFF, 0xFFC8F0], seed=31, count=70, y0=0, y1=horizon - 30, rmin=0.3, rmax=0.9, opacity=0.9)
    # Soleil rayé, posé sur l'horizon de la fenêtre
    cx, cy, r = wx + ww * 0.5, horizon - 4, 34
    d2 = (art.x - cx) ** 2 + (art.y - cy) ** 2
    t = np.clip((art.y - (cy - r)) / (2 * r), 0, 1)
    sun = np.stack([1.0 + 0 * t, 0.86 - 0.62 * t, 0.30 + 0.38 * t], axis=-1).astype(np.float32)
    gaps = (art.y > cy - r * 0.35) & ((((art.y - (cy - r * 0.35)) / 4.0).astype(np.int32)) % 2 == 1)
    m = ((d2 < r * r) & (art.y < horizon) & ~gaps)[..., None]
    art.a = np.where(m, sun, art.a).astype(np.float32)
    art.glow(cx, cy, 90, 50, 0xFF4FD8, 0.35, 1.6)
    # Montagnes en fil de fer de part et d'autre du soleil
    im, d = art.layer()
    pts = [(0, horizon)]
    for x in range(0, W + 12, 12):
        far = abs(x - cx) / 120
        pts.append((x, horizon - (6 + 18 * abs(math.sin(x / 23.0))) * min(1.0, far)))
    pts.append((W, horizon))
    d.polygon([(x * S, y * S) for x, y in pts], fill=rgba(0x1A0630))
    d.line([(x * S, y * S) for x, y in pts], fill=rgba(0xFF6FE0, 230), width=S)
    art.over(im)
    # Grille en perspective sous l'horizon
    im, d = art.layer()
    for i in range(-20, 21):  # tous les 40 px au bas de l'écran (26 avant : des lignes trop serrées, lourdes à coder)
        d.line([(cx * S, horizon * S), ((cx + i * 40) * S, 330 * S)], fill=rgba(0xD04CFF, 170), width=S)
    yy, step = horizon + 1.0, 2.0
    while yy < 330:
        d.line([(0, yy * S), (W * S, yy * S)], fill=rgba(0xD04CFF, 170), width=S)
        step *= 1.28
        yy += step
    art.over(im, blur=0.25, add=True)


def art_ocean(art: Art, p):
    np = art.np
    wx, wy, ww, wh = WIN
    art.vgrad([(0, 0x0D5878), (60, 0x0A4864), (170, 0x062A42), (320, 0x020A14)])
    # Rayons de lumière : quatre larges aplats à bords nets (fondus, ils faisaient de chaque ligne un dégradé : 80 Ko)
    im, d = art.layer()
    for x in (40, 150, 300, 420):
        d.polygon([((x - 8) * S, 0), ((x + 8) * S, 0), ((x + 60) * S, 320 * S), ((x - 30) * S, 320 * S)], fill=(170, 235, 255, 30))
    art.over(im, blur=0.6, add=True, opacity=0.8)
    wave = 16 + 4 * np.sin(art.x / 17.0) + 2 * np.sin(art.x / 6.0)
    art.a += (np.exp(-((art.y - wave) / 2.5) ** 2))[..., None] * np.array([0.5, 0.85, 1.0], dtype=np.float32) * 0.4
    rng = np.random.default_rng(5)
    # Banc de poissons qui tourne dans la fenêtre
    im, d = art.layer()
    for i in range(46):
        a = rng.uniform(0, 2 * math.pi)
        rr = rng.uniform(12, 38)
        x, y = wx + ww * 0.55 + math.cos(a) * rr * 1.6, wy + 46 + math.sin(a) * rr * 0.7
        sgn = 1 if math.sin(a) > 0 else -1
        d.polygon([(x * S, y * S), ((x + 7 * sgn) * S, (y - 2.4) * S), ((x + 7 * sgn) * S, (y + 2.4) * S)], fill=rgba(0xB6F0FA, 210))
        d.polygon([((x + 7 * sgn) * S, y * S), ((x + 10 * sgn) * S, (y - 2.4) * S), ((x + 10 * sgn) * S, (y + 2.4) * S)], fill=rgba(0x8FD8EA, 180))
    art.over(im, blur=0.3)
    # Algues et rochers
    im, d = art.layer()
    for x in range(0, W, 16):
        h = rng.uniform(30, 90)
        pts = [((x + 5 * math.sin(k * 0.9 + x)) * S, (320 - h * k / 10) * S) for k in range(11)]
        d.line(pts, fill=rgba(0x12563F, 230), width=int(rng.uniform(2, 4) * S), joint="curve")
    d.ellipse([(wx - 30) * S, (wy + wh - 16) * S, (wx + 90) * S, (wy + wh + 40) * S], fill=rgba(0x07202E))
    d.ellipse([(wx + 110) * S, (wy + wh - 10) * S, (wx + ww + 40) * S, (wy + wh + 40) * S], fill=rgba(0x061A26))
    art.over(im, blur=0.4)
    bokeh(art, [0xCFF8FF], seed=41, count=60, y0=30, y1=300, rmin=0.6, rmax=1.6, opacity=0.8)


def art_stars(art: Art, p):
    np = art.np
    wx, wy, ww, wh = WIN
    art.vgrad([(0, 0x050920), (200, 0x0F1640), (320, 0x05071A)])
    # Voie lactée en diagonale, qui traverse la fenêtre
    u = art.x * 0.6 + art.y * 0.8 - (wx + ww * 0.5) * 0.6 - (wy + wh * 0.45) * 0.8
    band = np.exp(-(u / 26.0) ** 2)
    rng = np.random.default_rng(51)
    dust = rng.random(art.x.shape).astype(np.float32)
    art.a += (band * (0.3 + 0.7 * dust ** 3))[..., None] * np.array([0.75, 0.72, 0.95], dtype=np.float32) * 0.6
    art.a += band[..., None] * np.array([0.25, 0.18, 0.35], dtype=np.float32) * 0.35
    bokeh(art, [0xFFFFFF, 0xCFD8FF, 0xFFE6C8], seed=52, count=260, y0=0, y1=250, rmin=0.25, rmax=0.8, opacity=1.0)
    bokeh(art, [0xFFFFFF], seed=53, count=18, y0=0, y1=230, rmin=1.0, rmax=1.8, opacity=0.9)
    im, d = art.layer()
    d.line([((wx + 120) * S, (wy + 12) * S), ((wx + 170) * S, (wy + 2) * S)], fill=(255, 255, 255, 200), width=S)
    art.over(im, blur=0.6, add=True)
    # Colline, arbre et petit observatoire dans la fenêtre
    im, d = art.layer()
    pts = [(0, wy + wh - 14)] + [(x, wy + wh - 18 + 8 * math.sin(x / 40.0) + 3 * math.sin(x / 9.0)) for x in range(0, W + 8, 8)] + [(W, H), (0, H)]
    d.polygon([(x * S, y * S) for x, y in pts], fill=rgba(0x04050C))
    # Observatoire et arbre plus grands (retour du 08/12 au soir : sujets trop petits)
    ox, base = wx + 44, wy + wh - 14
    d.pieslice([(ox - 20) * S, (base - 42) * S, (ox + 20) * S, (base - 2) * S], 180, 360, fill=rgba(0x04050C))
    d.rectangle([(ox - 20) * S, (base - 22) * S, (ox + 20) * S, base * S], fill=rgba(0x04050C))
    d.line([((ox - 3) * S, (base - 30) * S), ((ox + 18) * S, (base - 48) * S)], fill=rgba(0x04050C), width=5 * S)
    tx = wx + ww - 42
    d.rectangle([(tx - 3) * S, (base - 40) * S, (tx + 3) * S, base * S], fill=rgba(0x04050C))
    d.ellipse([(tx - 24) * S, (base - 82) * S, (tx + 24) * S, (base - 34) * S], fill=rgba(0x04050C))
    art.over(im)
    art.glow(ox - 6, base - 10, 8, 4, 0xFFD27A, 0.8, 1.2)


def art_forge(art: Art, p):
    np = art.np
    wx, wy, ww, wh = WIN
    art.vgrad([(0, 0x0A0504), (150, 0x1A0905), (320, 0x120604)])
    cx, cy = wx + ww * 0.48, wy + wh - 18
    art.glow(cx, cy, 160, 90, 0xFF5A14, 0.6, 1.4)
    art.glow(cx, cy, 70, 34, 0xFFC46A, 0.45, 1.6)
    im, d = art.layer()
    s = 0.62
    anv = [(-90, -30), (90, -30), (90, -24), (72, -18), (66, -4), (76, 6), (-70, 6), (-60, -4), (-66, -18), (-110, -26), (-116, -30)]
    d.polygon([((cx + x * s) * S, (cy + y * s) * S) for x, y in anv], fill=rgba(0x0B0605))
    d.rectangle([(cx - 50 * s) * S, (cy + 6 * s) * S, (cx + 54 * s) * S, (cy + 14 * s) * S], fill=rgba(0x0B0605))
    d.line([((cx + 70 * s) * S, (cy - 92 * s) * S), ((cx + 34 * s) * S, (cy - 46 * s) * S)], fill=rgba(0x0B0605), width=5 * S)
    d.polygon([((cx + 60 * s) * S, (cy - 104 * s) * S), ((cx + 88 * s) * S, (cy - 82 * s) * S), ((cx + 80 * s) * S, (cy - 74 * s) * S), ((cx + 52 * s) * S, (cy - 96 * s) * S)], fill=rgba(0x0B0605))
    art.over(im)
    im, d = art.layer()
    d.line([((cx - 90 * s) * S, (cy - 30 * s) * S), ((cx + 90 * s) * S, (cy - 30 * s) * S)], fill=rgba(0xFFB25A, 230), width=S)
    d.ellipse([(cx - 14) * S, (cy - 26 * s - 5) * S, (cx + 14) * S, (cy - 26 * s + 1) * S], fill=rgba(0xFFE2A0, 230))
    art.over(im, blur=0.7, add=True)
    rng = np.random.default_rng(61)
    im, d = art.layer()
    for _ in range(220):
        x = cx + rng.normal(0, 60)
        y = cy - 20 - abs(rng.normal(0, 90))
        r = rng.uniform(0.5, 1.4)
        col = [0xFFE08A, 0xFF9A3D, 0xFF6A1A][int(rng.integers(0, 3))]
        d.ellipse([(x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S], fill=rgba(col, int(rng.uniform(150, 255))))
        d.line([(x * S, y * S), ((x + rng.uniform(-2, 2)) * S, (y + rng.uniform(3, 8)) * S)], fill=rgba(col, 90), width=S)
    art.over(im, blur=0.35, add=True)


def tricolor(art: Art, opacity=0.6):
    # Jusqu'au trait de l'en-tête : plus bas, il s'arrêtait net au milieu des cases des bobines
    bands(art, (0x1D3FB0, 0xF2F2F2, 0xD3101C), 150, 90, 0.55, alpha=220, blur=1.2, opacity=opacity, y0=0, y1=40)


def art_football(art: Art, p):
    np = art.np
    wx, wy, ww, wh = WIN
    horizon = wy + 30
    art.vgrad([(0, 0x060E26), (horizon, 0x0B1A40), (horizon + 1, 0x0B3A1E), (320, 0x072212)])
    tricolor(art)
    for x in (30, 150, 330, 450):
        art.glow(x, 6, 40, 18, 0xE8F0FF, 0.6, 1.6)
    bokeh(art, [0xFFFFFF, 0xDCE6FF], seed=71, count=80, y0=horizon - 26, y1=horizon - 4, rmin=0.4, rmax=1.0, opacity=0.8)
    # Pelouse rayée en perspective
    depth = np.clip(art.y - horizon, 0, None)
    stripe = (np.floor(np.sqrt(depth + 1) * 2.2) % 2).astype(np.float32)
    grass = np.stack([0.05 + 0.03 * stripe, 0.33 + 0.09 * stripe, 0.13 + 0.04 * stripe], axis=-1).astype(np.float32)
    grass *= (0.55 + 0.45 * np.clip(depth / 140, 0, 1))[..., None]
    art.a = np.where((art.y > horizon)[..., None], grass, art.a).astype(np.float32)
    # Lignes, but au fond, ballon générique au premier plan dans la fenêtre
    im, d = art.layer()
    white = (240, 240, 240, 200)
    d.line([(0, (horizon + 22) * S), (W * S, (horizon + 22) * S)], fill=white, width=S)
    d.ellipse([(wx + 40) * S, (horizon + 14) * S, (wx + 150) * S, (horizon + 30) * S], outline=white, width=S)
    gx = wx + ww * 0.5
    d.rectangle([(gx - 30) * S, (horizon - 14) * S, (gx + 30) * S, horizon * S], outline=rgba(0xF0F0F0, 230), width=S)
    for i in range(1, 6):
        d.line([((gx - 30 + i * 10) * S, (horizon - 14) * S), ((gx - 30 + i * 10) * S, horizon * S)], fill=rgba(0xC8C8C8, 90), width=1)
    art.over(im, blur=0.3)
    im, d = art.layer()
    cx, cy, r = wx + ww * 0.68, wy + wh - 30, 25
    d.ellipse([(cx - r) * S, (cy + r - 3) * S, (cx + r + 8) * S, (cy + r + 4) * S], fill=(0, 0, 0, 150))
    d.ellipse([(cx - r) * S, (cy - r) * S, (cx + r) * S, (cy + r) * S], fill=rgba(0xF4F4F4))
    for ang in range(0, 360, 72):
        a = math.radians(ang - 90)
        px, py = cx + math.cos(a) * r * 0.66, cy + math.sin(a) * r * 0.66
        d.polygon([((px + math.cos(math.radians(k)) * r * 0.22) * S, (py + math.sin(math.radians(k)) * r * 0.22) * S) for k in range(0, 360, 60)], fill=rgba(0x1D3FB0))
    d.polygon([((cx + math.cos(math.radians(k + 30)) * r * 0.26) * S, (cy + math.sin(math.radians(k + 30)) * r * 0.26) * S) for k in range(0, 360, 60)], fill=rgba(0xD3101C))
    art.over(im, blur=0.25)
    art.glow(cx - 5, cy - 6, 9, 9, 0xFFFFFF, 0.25, 1.5)
    speed_lines(art, (wx, cy - 8, ww * 0.55, 16), [0xFFFFFF], seed=72, count=10, opacity=0.5)
    titles(art, p.get("titles", 0), gx, horizon - 22)  # 1998 et 2018 : deux étoiles au-dessus du but


def art_rugby(art: Art, p):
    np = art.np
    wx, wy, ww, wh = WIN
    horizon = wy + 40
    art.vgrad([(0, 0x081230), (horizon, 0x12224E), (horizon + 1, 0x0B2E18), (320, 0x06180D)])
    tricolor(art)
    for x in (40, 440):
        art.glow(x, 8, 50, 22, 0xE8F0FF, 0.55, 1.6)
    art.a = np.where((art.y > horizon)[..., None], art.a * (0.6 + 0.4 * np.clip((art.y - horizon) / 120, 0, 1))[..., None], art.a).astype(np.float32)
    # Poteaux en H dans la fenêtre, ballon ovale, mêlée en ombres
    im, d = art.layer()
    white = rgba(0xEDEDED, 240)
    px = wx + ww - 52
    for x in (px, px + 32):
        d.rectangle([x * S, (wy + 4) * S, (x + 3) * S, (horizon + 18) * S], fill=white)
    d.rectangle([px * S, (horizon - 8) * S, (px + 35) * S, (horizon - 5) * S], fill=white)
    d.rectangle([(px - 2) * S, (horizon + 8) * S, (px + 5) * S, (horizon + 18) * S], fill=rgba(0x1D3FB0))
    d.rectangle([(px + 30) * S, (horizon + 8) * S, (px + 37) * S, (horizon + 18) * S], fill=rgba(0xD3101C))
    art.over(im, blur=0.25)
    im, d = art.layer()
    for i in range(6):
        x = wx + 12 + i * 15
        y = wy + wh - 22 - (5 if i in (2, 3) else 0)
        d.ellipse([x * S, (y - 12) * S, (x + 18) * S, (y + 4) * S], fill=rgba(0x0A1230))
        d.ellipse([(x + 3) * S, (y - 17) * S, (x + 10) * S, (y - 10) * S], fill=rgba(0x0A1230))
    d.rectangle([(wx + 8) * S, (wy + wh - 22) * S, (wx + 110) * S, (wy + wh - 6) * S], fill=rgba(0x0A1230))
    art.over(im, blur=0.5)
    im, d = art.layer()
    cx, cy, a, b = wx + ww * 0.62, wy + wh - 26, 30, 16
    d.ellipse([(cx - a) * S, (cy + b - 4) * S, (cx + a + 8) * S, (cy + b + 4) * S], fill=(0, 0, 0, 140))
    d.ellipse([(cx - a) * S, (cy - b) * S, (cx + a) * S, (cy + b) * S], fill=rgba(0xF0EDE6))
    d.line([((cx - 12) * S, cy * S), ((cx + 12) * S, cy * S)], fill=rgba(0x1D3FB0), width=S)
    for k in range(-9, 10, 6):
        d.line([((cx + k) * S, (cy - 3) * S), ((cx + k) * S, (cy + 3) * S)], fill=rgba(0x1D3FB0), width=S)
    d.arc([(cx - a) * S, (cy - b) * S, (cx + a) * S, (cy + b) * S], 150, 210, fill=rgba(0xD3101C), width=3 * S)
    d.arc([(cx - a) * S, (cy - b) * S, (cx + a) * S, (cy + b) * S], 330, 30, fill=rgba(0xD3101C), width=3 * S)
    art.over(im, blur=0.25)
    speed_lines(art, (wx, cy - 6, ww * 0.6, 12), [0xFFFFFF], seed=81, count=8, opacity=0.5)


DRAW = dict(team=art_team, legend=art_legend, aurora=art_aurora, synthwave=art_synthwave, ocean=art_ocean, stars=art_stars,
            forge=art_forge, football=art_football, rugby=art_rugby)


def layer_color(np, art_rgb, t: Theme, layer: str):
    """Ce que l'écran montre sur une couche : l'illustration, ou le verre (illustration sous la couleur des cartes)"""
    if layer == "canvas":
        return art_rgb
    under = {"glass": t.palette["surface"], "focus": lighter(t.palette["surface"])}.get(layer, t.palette["tab_bar"])
    w = TABS if layer == "tabs" else GLASS
    u = np.array(rgb(under), dtype=np.float32)
    return art_rgb + (u - art_rgb) * (w / 256.0)


def lum_array(np, a):
    """Luminance (WCAG) d'un tableau RGB 0..255, à 6 bits par canal comme l'écran"""
    v = (np.floor(a) // 4 * 4) / 255.0
    lv = np.where(v <= 0.04045, v / 12.92, ((v + 0.055) / 1.055)**2.4)
    return 0.2126 * lv[..., 0] + 0.7152 * lv[..., 1] + 0.0722 * lv[..., 2]


def render(t: Theme):
    """Illustration finale 480 × 320 (indices 8 bits + palette de 256 couleurs au plus) et son image RGB, zones calmes
    vérifiées"""
    import numpy as np
    from PIL import Image, ImageDraw, ImageFilter
    art = Art(np, Image, ImageDraw, ImageFilter)
    DRAW[t.art](art, t.params)
    base = np.asarray(art.to_image(), dtype=np.float32)
    return calm_image(t, base, SPOTS.get(t.art, []) + spots_of(t))


def calm_image(t: Theme, base, spots):
    """Image RGB 480 × 320 (tableau numpy) d'un thème : zones calmes sous les textes de l'accueil, 256 couleurs sans
    tramage (les couleurs spots d'abord) ; (indices, palette, image finale). Sert aussi aux thèmes personnels
    (theme_perso.py)."""
    import numpy as np
    from PIL import Image, ImageFilter

    def veil(image, margin):
        """De combien assombrir chaque point (1 : pas du tout) pour que les textes posés dessus gardent leur contraste"""
        factor = np.ones((H, W), dtype=np.float32)
        for (x0, y0, x1, y1), layer, ink, need in ZONES + ZONES_MORE:
            ink = t.palette["accent"] if ink == "accent" else ink
            target = (lum_raw(ink) + 0.05) / (need * margin) - 0.05
            patch = layer_color(np, image[y0:y1, x0:x1], t, layer)
            lum = lum_array(np, patch)
            # luminance ~ facteur^2.2 (le verre mélange l'illustration à la couleur des cartes : approximation, la
            # vérification finale tranche)
            f = np.where(lum > target, np.clip((target / np.maximum(lum, 1e-6))**(1 / 2.2), 0.04, 1.0), 1.0)
            factor[y0:y1, x0:x1] = np.minimum(factor[y0:y1, x0:x1], f)
        return factor

    # Zones calmes : sous les textes, l'illustration est assombrie juste assez pour le contraste demandé, pixel par pixel,
    # puis le voile est étalé et fondu (pas de rectangle à bord net). Marge croissante tant qu'un pixel échoue.
    bad = []
    for attempt in range(16):
        margin = 1.0 + 0.06 * (1 + attempt)
        img = Image.fromarray((np.clip(veil(base, margin), 0, 1) * 255).astype(np.uint8), "L")
        img = img.filter(ImageFilter.MinFilter(9)).filter(ImageFilter.GaussianBlur(7))
        soft = np.asarray(img, dtype=np.float32) / 255.0
        scrimmed = base * soft[..., None]
        # Au bord d'une zone, le voile fondu est trop léger : chaque point s'assombrit de ce qui manque, dans sa teinte (2 % de
        # plus, pour l'arrondi aux 256 couleurs). Trois passages : veil() est une approximation
        for _ in range(3):
            scrimmed = scrimmed * veil(scrimmed, 1.02)[..., None]
        im = Image.fromarray(np.clip(scrimmed + 0.5, 0, 255).astype(np.uint8), "RGB")
        # 256 couleurs sans tramage (retour du 08/12 au soir : 16 couleurs tramées donnaient des images bruitées) : celles
        # réservées au thème (or, livrée : rares mais essentielles), puis une coupe médiane de l'image
        pal = build_palette(Image, im, spots)
        n = len(pal) // 3
        pal_img = Image.new("P", (1, 1))
        pal_img.putpalette(pal + pal[:3] * (256 - n))  # complétée par la 1re couleur : aucun indice hors des n
        q = im.quantize(palette=pal_img, dither=Image.Dither.NONE)
        idx = np.asarray(q, dtype=np.uint8).copy()
        idx[idx >= n] = 0
        pal_arr = np.array(pal, dtype=np.float32).reshape(-1, 3)
        # Une couleur de la palette peut rester trop claire dans une zone calme : ce point prend la couleur la plus proche
        # parmi celles qui gardent le contraste
        scr = np.asarray(im, dtype=np.float32)
        for (x0, y0, x1, y1), layer, ink, need in ZONES + ZONES_MORE:
            ink = t.palette["accent"] if ink == "accent" else ink
            target = (lum_raw(ink) + 0.05) / need - 0.05
            ok = lum_array(np, layer_color(np, pal_arr, t, layer)) <= target
            if not ok.any():
                continue
            zi = idx[y0:y1, x0:x1]
            bad_px = ~ok[zi]
            if bad_px.any():
                cand = np.nonzero(ok)[0]
                want = scr[y0:y1, x0:x1][bad_px]
                dist = ((want[:, None, :] - pal_arr[cand][None, :, :])**2).sum(axis=-1)
                zi[bad_px] = cand[dist.argmin(axis=1)]
        out = pal_arr[idx]
        bad = check_zones(np, out, t)
        if not bad:
            return idx, pal, out
    raise SystemExit(f"{t.ident} : zone de texte sous le contraste demandé ({bad})")


COLORS = 256  # couleurs par illustration

# Couleurs réservées dans la palette de chaque illustration (le reste vient d'une coupe médiane)
SPOTS = dict(
    legend=[0xD9A93F, 0xF5D98A, 0xFFF3C4, 0x6F8F6A],
    aurora=[0x3DDC97, 0x8C5CFF, 0xE8FFF4],
    synthwave=[0xFFD86B, 0xFF6FE0, 0xD04CFF, 0xFF8A5C],
    ocean=[0xB6F0FA, 0x5FC3DF],
    stars=[0xFFFFFF, 0x9C8FD8, 0xFFD27A],
    forge=[0xFFE08A, 0xFF9A3D, 0xFF5A14],
    football=[0x1D3FB0, 0xF2F2F2, 0xD3101C, 0x9A9A9A],
    rugby=[0x1D3FB0, 0xF2F2F2, 0xD3101C, 0x9A9A9A],
)


def spots_of(t: Theme):
    """Livrée d'une écurie ou d'un pilote, et les couleurs de son drapeau"""
    out = []
    if "livery" in t.params:
        main, second, stripe, _ = t.params["livery"]
        out += [main, second, stripe, 0xE6E6E6]
    if "flag" in t.params:
        out += [c for c in t.params["flag"] if c not in out]
    if t.params.get("titles"):
        out = out[:6] + [GOLD]
    return out[:7]


def build_palette(Image, im, spots, colors=COLORS):
    """Liste r, g, b : les couleurs réservées, puis la coupe médiane de l'image (au plus colors en tout)"""
    spots = list(dict.fromkeys(spots))[:16]
    free = colors - len(spots)
    seed = im.quantize(colors=free, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE).getpalette()[:3 * free]
    seed = seed[:len(seed) // 3 * 3]
    return [v for c in spots for v in rgb(c)] + list(seed)


def check_zones(np, out, t: Theme):
    """Liste des zones (contrat et zones en plus) où un pixel donne un contraste trop faible au texte (vide : tout va
    bien)"""
    bad = []
    for (x0, y0, x1, y1), layer, ink, need in ZONES + ZONES_MORE:
        ink = t.palette["accent"] if ink == "accent" else ink
        patch = layer_color(np, out[y0:y1, x0:x1], t, layer)
        lum = lum_array(np, patch)
        worst = (lum_raw(ink) + 0.05) / (lum.max() + 0.05)
        if worst < need:
            bad.append(f"{layer} {x0},{y0} : {worst:.2f}")
    return bad


def packbits(row: bytes) -> bytes:
    """Une ligne d'indices codée par plages (format .art, et theme_od3d.cpp qui la décode)"""
    out, lit, i, n = bytearray(), bytearray(), 0, len(row)

    def flush():
        while lit:
            out.append(min(len(lit), 128) - 1)
            out.extend(lit[:128])
            del lit[:128]

    while i < n:
        j = i
        while j < n and row[j] == row[i] and j - i < 128:
            j += 1
        # À partir de 3 points seulement : une plage de 2 coûte autant en clair, et couper une suite en clair pour elle
        # ferait dépasser à une ligne bruitée le pire cas admis par le lecteur (w + ceil(w / 128) octets)
        if j - i >= 3:
            flush()
            out += bytes((0x80 | (j - i - 1), row[i]))
            i = j
        else:
            lit.append(row[i])
            i += 1
    flush()
    return bytes(out)


def unpack(data: bytes, width: int) -> bytes:
    """Inverse de packbits (contrôle de l'écriture)"""
    out, p = bytearray(), 0
    while p < len(data):
        c = data[p]
        p += 1
        if c & 0x80:
            out += bytes([data[p]]) * ((c & 0x7F) + 1)
            p += 1
        else:
            out += data[p:p + c + 1]
            p += c + 1
    assert len(out) == width
    return bytes(out)


def art_bytes(idx, pal) -> bytes:
    """Fichier .art version 2 (voir l'en-tête de ce fichier) d'une image d'indices h × w et de sa palette"""
    h, w = idx.shape
    rows = [packbits(bytes(r)) for r in idx.astype("uint8")]
    assert all(unpack(r, w) == bytes(i) for r, i in zip(rows, idx.astype("uint8")))
    offsets, at = [], 0
    for r in rows:
        offsets.append(at)
        at += len(r)
    offsets.append(at)
    return (b"OD3A" + struct.pack("<BBHHH", 2, 8, w, h, len(pal) // 3) + bytes(pal) + struct.pack(f"<{h + 1}I", *offsets)
            + b"".join(rows))


def write_art(path: Path, idx, pal):
    path.write_bytes(art_bytes(idx, pal))


TILE_W, TILE_H = 220, 94  # vignettes du choix du thème (theme_od3d.hpp, tile_w et tile_h)


def tile_of(np, Image, out, t: Theme):
    """Vignette du choix du thème : la scène (case d'aperçu de l'accueil) à la largeur de la vignette, centrée sur le
    sujet, en 256 couleurs au plus sans tramage ; (indices, palette)"""
    wx, wy, ww, wh = WIN
    scene = Image.fromarray(out[wy:wy + wh, wx:wx + ww].astype("uint8"), "RGB")
    k = TILE_W / ww
    scaled = scene.resize((TILE_W, round(wh * k)), Image.LANCZOS)
    top = int(max(0, min(scaled.height - TILE_H, (t.band + 12) * k - TILE_H / 2)))
    q = scaled.crop((0, top, TILE_W, top + TILE_H)).quantize(colors=COLORS, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    pal = q.getpalette()[:3 * COLORS]
    idx = np.asarray(q, dtype=np.uint8)
    n = int(idx.max()) + 1
    return idx, pal[:3 * n]


def tiles_bytes(tiles) -> bytes:
    """tiles.art : en-tête "OD3V", version 1, nombre de thèmes, largeur, hauteur ; positions ; une vignette .art par
    thème illustré (vide pour Classique), dans l'ordre de THEMES"""
    blocks = [art_bytes(*x) if x else b"" for x in tiles]
    head = b"OD3V" + struct.pack("<BBHH", 1, len(tiles), TILE_W, TILE_H)
    at, offsets = len(head) + 4 * (len(tiles) + 1), []
    for b in blocks:
        offsets.append(at)
        at += len(b)
    offsets.append(at)
    return head + struct.pack(f"<{len(offsets)}I", *offsets) + b"".join(blocks)


# =====================================================================================================================
# Contrôles de la palette (aussi dans theme_od3d_test.cpp)
# =====================================================================================================================

def contrast_pairs(t: Theme):
    """Chaque texte de la v2 sur chaque fond où il se pose (PLAN_2026-12-10_interface.md §7.13, étape 1), avec le
    contraste demandé : [(texte, encre, fond, couleur du fond, seuil)]. Aussi dans theme_od3d_test.cpp."""
    p = t.palette
    top, bottom = t.page or (p["screen"], p["screen"])
    grounds = dict(surface=p["surface"], secondary=p["secondary"], choice=p["choice"], page_top=top, page_bottom=bottom,
                   tab_bar=p["tab_bar"], surface_focus=lighter(p["surface"]))
    out = []
    for ink_name, ink in (("text", TEXT), ("text_soft", TEXT_SOFT), ("text_muted", TEXT_MUTED)):
        out += [(ink_name, ink, g, c, 4.5) for g, c in grounds.items()]
    out += [("accent", p["accent"], g, grounds[g], 4.5) for g in ("surface", "choice", "page_top")]
    out += [("on_accent", p["on_accent"], "accent", p["accent"], 4.5), ("on_accent", p["on_accent"], "accent_focus", p["accent_focus"], 4.5)]
    for ink_name, ink, fill_name, fill in (("warning", p["warning"], "warning_fill", WARNING_FILL), ("text_danger", TEXT_DANGER, "danger_fill", DANGER_FILL),
                                           ("ok", OK, "ok_fill", OK_FILL)):
        out += [(ink_name, ink, "surface", p["surface"], 4.5), (ink_name, ink, fill_name, fill, 4.5), ("text_strong", TEXT_STRONG, fill_name, fill, 4.5)]
    return out


def weakest(t: Theme):
    """Le couple le moins contrasté d'un thème, parmi ceux qui dépendent de sa palette (un état sur son fond est le même
    partout : 4,59:1 au moins) : (rapport / seuil, texte, fond, rapport)"""
    return min((contrast(ink, back) / need, ink_name, back_name, contrast(ink, back)) for ink_name, ink, back_name, back, need in contrast_pairs(t)
               if not back_name.endswith("_fill"))


def report() -> str:
    """--rapport : le plus petit rapport de chaque thème (et le couple qui le donne)"""
    lines = [f"{'thème':<16} {'plus petit':>10}  couple"]
    for t in THEMES:
        _, ink, back, ratio = weakest(t)
        lines.append(f"{t.ident:<16} {ratio:>8.2f}:1  {ink} sur {back}")
    return "\n".join(lines)


def check_palettes():
    errors = []
    for t in THEMES:
        p = t.palette
        for ink_name, ink, back_name, back, need in contrast_pairs(t):
            if contrast(ink, back) < need:
                errors.append(f"{t.ident} : {ink_name} sur {back_name} {contrast(ink, back):.2f}:1 (au moins {need})")
        if t.page:
            top, bottom = t.page
            # Les cartes se détachent du haut du dégradé (le plus clair)
            if lum_raw(p["surface"]) < 2 * lum_raw(top):
                errors.append(f"{t.ident} : cartes trop proches du fond ({lum_raw(p['surface']):.4f} / {lum_raw(top):.4f})")
        if t.art and glyph_collisions(p):
            errors.append(f"{t.ident} : un bord de lettre tombe sur une couleur clé {glyph_collisions(p)[:2]}")
        if t.art:
            # screen est une clé elle aussi (le dégradé de la page)
            keys = {p[r] & 0xFCFCFC for r in KEYS}
            others = {p[r] & 0xFCFCFC for r in ROLES if r not in KEYS}
            others |= {c & 0xFCFCFC for c in (TEXT, TEXT_STRONG, TEXT_MUTED, TEXT_SOFT)}
            if len(keys) != len(KEYS) or keys & others:
                errors.append(f"{t.ident} : couleurs clés pas uniques")
    return errors


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--table", type=Path, help="écrit la table C++")
    ap.add_argument("--check", type=Path, help="vérifie que la table C++ est à jour")
    ap.add_argument("--art", type=Path, help="écrit les illustrations .art dans ce dossier")
    ap.add_argument("--list", action="store_true", help="noms des thèmes illustrés (pour CMake)")
    ap.add_argument("--previews", type=Path, help="aperçus PNG (illustrations brutes, quantifiées)")
    ap.add_argument("--rapport", action="store_true", help="le plus petit contraste de chaque thème")
    a = ap.parse_args()
    if a.rapport:
        print(report())
    errors = check_palettes()
    if errors:
        raise SystemExit("\n".join(errors))
    if a.list:
        print(";".join(t.ident for t in THEMES if t.art))
    if a.table:
        a.table.write_text(table_text(), encoding="utf-8")
    if a.check:
        if a.check.read_text(encoding="utf-8") != table_text():
            raise SystemExit(f"{a.check} n'est pas à jour : utils/od3d/themes_od3d.py --table {a.check}")
    if a.art or a.previews:
        import numpy as np
        from PIL import Image
        tiles = []
        for t in THEMES:
            if not t.art:
                tiles.append(None)
                continue
            idx, pal, out = render(t)
            tiles.append(tile_of(np, Image, out, t))
            if a.art:
                a.art.mkdir(parents=True, exist_ok=True)
                write_art(a.art / f"{t.ident}.art", idx, pal)
            if a.previews:
                a.previews.mkdir(parents=True, exist_ok=True)
                Image.fromarray(out.astype("uint8"), "RGB").save(a.previews / f"art_{t.ident}.png")
            print(t.ident, file=sys.stderr)
        if a.art:
            (a.art / "tiles.art").write_bytes(tiles_bytes(tiles))


if __name__ == "__main__":
    main()
