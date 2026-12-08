#!/usr/bin/env python3
"""OneDrop3D : aperçus des thèmes pour l'utilisateur (maquettes/themes.html), sur le Mac.

Les illustrations, palettes, couleurs clés et mélanges du verre sont ceux du firmware (themes_od3d.py, même calcul que
theme_od3d.cpp) ; la mise en page reprend les rectangles de l'accueil, de l'en-tête et des onglets. Seuls les textes
sont dessinés avec une police du Mac (Menlo) au lieu de celle de l'imprimante.

    python3 utils/od3d/themes_apercu_od3d.py <dossier de sortie>
"""

from __future__ import annotations

import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).parent))
import themes_od3d as T  # noqa: E402

W, H = T.W, T.H
FONT = "/System/Library/Fonts/Menlo.ttc"
SMALL = ImageFont.truetype(FONT, 12)
NORMAL = ImageFont.truetype(FONT, 15)
BOLD = ImageFont.truetype(FONT, 15, index=1)
TEXT, STRONG, SOFT, MUTED = T.rgb(T.TEXT), T.rgb(T.TEXT_STRONG), T.rgb(T.TEXT_SOFT), T.rgb(T.TEXT_MUTED)

NAMES_FR = {"Classic": "Classique", "Legend": "Légende", "Northern Lights": "Aurore boréale", "Synthwave": "Synthwave",
            "Ocean depths": "Océan", "Starry Night": "Nuit étoilée", "Forge embers": "Forge", "Football": "Football",
            "Rugby": "Rugby"}
CATS_FR = {"classic": "Classique", "moods": "Ambiances", "teams": "Écuries F1", "drivers": "Pilotes F1",
           "france": "Équipes de France"}


def name_fr(t):
    return NAMES_FR.get(t.name, t.name)


def mix(a, b, w):
    """a + (b - a) × w / 256 sur des tableaux (theme_od3d.cpp, mix256)"""
    a = np.asarray(a, dtype=np.int32)
    b = np.asarray(b, dtype=np.int32)
    return (a + (((b - a) * w) >> 8)).astype(np.int32)


def page_rows(t):
    """Fond des pages : le dégradé de theme_od3d.cpp (une couleur par ligne), ou le fond uni (Classique)"""
    top, bottom = t.page or (t.palette["screen"], t.palette["screen"])
    rows = np.array([T.rgb(T.mix(top, bottom, y * 256 // (H - 1))) for y in range(H)], dtype=np.uint8)
    return np.repeat(rows[:, None, :], W, axis=1)


class Screen:
    def __init__(self, t, art):
        self.t, self.p = t, t.palette
        self.art = art  # H × W × 3 entiers, ou None
        self.img = Image.fromarray(page_rows(t), "RGB")
        self.d = ImageDraw.Draw(self.img)

    def layer(self, kind):
        """Pixels d'une couche clé : illustration, verre, onglets (comme theme::under)"""
        if self.art is None:
            return None
        if kind == "canvas":
            return self.art
        under = self.p["surface"] if kind == "glass" else self.p["tab_bar"]
        return mix(self.art, np.array(T.rgb(under)), T.GLASS if kind == "glass" else T.TABS)

    def fill(self, box, kind_or_color, radius=0):
        """Rectangle (arrondi) d'une couleur ou d'une couche, coins lissés contre ce qu'il y a dessous"""
        x0, y0, x1, y1 = box
        mask = Image.new("L", (W * 4, H * 4), 0)
        ImageDraw.Draw(mask).rounded_rectangle([x0 * 4, y0 * 4, x1 * 4 - 1, y1 * 4 - 1], radius=radius * 4, fill=255)
        mask = mask.resize((W, H), Image.LANCZOS)
        if isinstance(kind_or_color, str):
            src = self.layer(kind_or_color)
            if src is None:
                src = np.full((H, W, 3), T.rgb(self.p["screen" if kind_or_color == "canvas" else "surface" if kind_or_color == "glass" else "tab_bar"]))
            src_img = Image.fromarray(src.astype(np.uint8), "RGB")
        else:
            src_img = Image.new("RGB", (W, H), T.rgb(kind_or_color))
        self.img.paste(src_img, (0, 0), mask)

    def text(self, xy, s, color, font=SMALL, anchor="la"):
        self.d.text(xy, s, fill=color, font=font, anchor=anchor)

    def header(self, title, back=False, illustrated=False):
        if illustrated:
            self.fill((0, 0, W, 40), "canvas")  # ailleurs : le haut du dégradé de la page, déjà là
        x = 8
        if back:
            self.fill((8, 7, 34, 33), self.p["tile"], 8)
            self.text((17, 20), "‹", STRONG, BOLD, "lm")
            x = 46
        self.text((x, 20), title, STRONG, BOLD, "lm")
        pill = "glass" if illustrated else self.p["surface"]
        self.fill((231, 7, 404, 33), pill, 8)
        self.text((240, 20), "▼ 22°  ≡ 20°  ▯ 20°", TEXT, SMALL, "lm")
        self.text((472, 20), "18:43", MUTED, SMALL, "rm")
        self.d.line([(0, 40), (W, 40)], fill=T.rgb(self.p["line"]))

    def tabs(self, active, home=False):
        # De verre sur l'accueil illustré ; ailleurs le bas du dégradé de la page ; Classique : sa couleur
        if home and self.art is not None:
            self.fill((0, 276, W, H), "tabs")
        elif not self.t.page:
            self.fill((0, 276, W, H), self.p["tab_bar"])
        self.d.line([(0, 275), (W, 275)], fill=T.rgb(self.p["line"]))
        for i, lab in enumerate(("Accueil", "Imprimer", "Atelier", "Réglages")):
            cx = 60 + i * 120
            on = i == active
            col = T.rgb(self.p["accent"]) if on else MUTED
            self.d.ellipse([cx - 7, 284, cx + 7, 298], outline=col, width=2)
            self.text((cx, 308), lab, col, SMALL, "mm")
            if on:
                self.fill((cx - 22, 276, cx + 22, 279), self.p["accent"], 1)


def home(t, art):
    s = Screen(t, art)
    p = s.p
    ill = art is not None
    s.fill((0, 0, W, H), "canvas" if ill else p["screen"])
    s.header("Accueil", illustrated=ill)
    card = "glass" if ill else p["surface"]
    spools = [(0xE8E8E8, "1 PLA"), (0xF06A20, "2 PETG"), (0xF2F2F2, "3 PLA"), (0x2F6FD0, "4 TPU"), (0x3A3A3A, "5 —")]
    for i, (col, lab) in enumerate(spools):
        x = 8 + i * 79
        s.fill((x, 46, x + 74, 102), card, 12)
        cx = x + 37
        if i == 1:
            s.d.ellipse([cx - 21, 50, cx + 21, 92], outline=T.rgb(p["accent"]), width=2)
        s.d.ellipse([cx - 18, 53, cx + 18, 89], fill=T.rgb(col))
        s.d.ellipse([cx - 5, 66, cx + 5, 76], fill=(20, 20, 20))
        s.text((cx, 95), lab, T.rgb(p["accent"]) if i == 1 else SOFT, SMALL, "mm")
    s.fill((403, 46, 472, 102), card, 12)
    s.text((437, 86), "MMU >", STRONG, SMALL, "mm")
    s.fill((8, 108, 472, 218), card, 12)
    if ill:
        s.fill((12, 112, 199, 215), "canvas", 8)
    else:
        s.fill((12, 112, 199, 215), p["thumb_back"], 8)
    s.text((211, 122), "Dernier fichier", MUTED, SMALL, "lm")
    s.text((211, 142), "porte-cles_4couleurs", STRONG, BOLD, "lm")
    s.fill((342, 178, 464, 212), p["accent"], 17)
    s.text((403, 195), "▶ Imprimer", T.rgb(p["on_accent"]), SMALL, "mm")
    for (x0, x1, title, sub) in ((8, 136, "Fichiers", "USB"), (144, 336, "Températures", "22° 20° 20°"), (344, 472, "Contrôle", "Axes")):
        s.fill((x0, 224, x1, 272), card, 12)
        s.fill((x0 + 7, 237, x0 + 29, 259), p["tile"], 8)
        s.text((x0 + 36, 238), title, STRONG, BOLD, "lm")
        s.text((x0 + 36, 258), sub, MUTED, SMALL, "lm")
    s.tabs(0, home=True)
    return s.img


def settings_list(t, art):
    s = Screen(t, art)
    p = s.p
    s.header("Interface", back=True)
    rows = [("Thème", name_fr(t)), ("Pied de page", ">"), ("Mode sonore", "Silencieux"), ("Tri des fichiers", "Temps"), ("Écran de progression", "200 s")]
    for i, (a, b) in enumerate(rows):
        y = 46 + i * 45
        s.fill((8, y, 464, y + 41), p["accent_focus"] if False else (p["choice"] if i == 0 else p["surface"]), 12)
        s.fill((16, y + 8, 42, y + 34), p["tile"], 8)
        s.text((52, y + 21), a, STRONG, NORMAL, "lm")
        s.text((452, y + 21), b, T.rgb(p["accent"]) if i == 0 else MUTED, SMALL, "rm")
    s.tabs(3)
    return s.img


def dialog(t, art):
    img = home(t, art)
    p = t.palette
    veil = Image.new("RGB", (W, H), T.rgb(p["veil"]))
    img = Image.blend(img, veil, 0.62)
    s = Screen(t, art)
    s.img, s.d = img, ImageDraw.Draw(img)
    s.fill((60, 70, 420, 250), p["surface"], 12)
    s.text((80, 92), "Changer de thème", STRONG, BOLD, "lm")
    s.text((80, 122), "Le thème s'applique tout de suite", SOFT, SMALL, "lm")
    s.text((80, 140), "et reste après un redémarrage.", SOFT, SMALL, "lm")
    s.fill((80, 196, 230, 234), p["accent"], 19)
    s.text((155, 215), "Garder", T.rgb(p["on_accent"]), SMALL, "mm")
    s.fill((250, 196, 400, 234), p["secondary"], 19)
    s.text((325, 215), "Annuler", STRONG, SMALL, "mm")
    return img


SETTINGS = [("Calibrage", "À jour"), ("Impression", "Fonctions"), ("Filament", "Préréglages"), ("MMU", "Activé"),
            ("Matériel", "Tête, buse"), ("Chambre", "Air, lumière"), ("Écran", ""), ("Son", "Silencieux"), ("Réseau", "Ethernet"),
            ("Langue", "Français"), ("Système", "Diagnostic"), ("Info", "9.1.0")]


def settings_blocks(t, art):
    """Réglages en blocs (screen_settings_od3d.cpp) : 3 × 4 cartes, tuile d'icône, titre, valeur"""
    s = Screen(t, art)
    p = s.p
    s.header("Réglages", back=True)
    for i, (title, sub) in enumerate(SETTINGS):
        x0, y0 = 8 + (i % 3) * 157, 46 + (i // 3) * 57
        s.fill((x0, y0, x0 + 150, y0 + 51), p["surface"], 12)
        s.fill((x0 + 7, y0 + 14, x0 + 29, y0 + 36), p["tile"], 8)
        s.text((x0 + 36, y0 + 17), title, STRONG, BOLD, "lm")
        s.text((x0 + 36, y0 + 36), sub or name_fr(t), MUTED, SMALL, "lm")
    s.tabs(3)
    return s.img


# Grille des tuiles (screen_themes_od3d.cpp, cell et grid_for)
AREA_W, AREA_TOP, AREA_BOTTOM, GAP = 464, 46, 272, 8


def grid_for(n):
    return (1, 2) if n <= 2 else (2, 2) if n <= 4 else (3, 2) if n <= 6 else (3, 3) if n <= 9 else (3, 4)


def cell(i, n, grid):
    cols, rows = grid
    w = (AREA_W - (cols - 1) * GAP) // cols
    h = (AREA_BOTTOM + 1 - AREA_TOP - (rows - 1) * GAP) // rows
    x, y = 8 + (i % cols) * (w + GAP), AREA_TOP + (i // cols) * (h + GAP)
    if i + 1 == n and i % cols == 0:
        w = AREA_W
    return x, y, x + w, y + h


def preview(s, box, th, tiles):
    """Vignette (tiles.art) recadrée au milieu, ou les couleurs du thème sans illustration"""
    x0, y0, x1, y1 = box
    w, h = x1 - x0, y1 - y0
    tile = tiles.get(th.ident)
    if tile is not None:
        dx, dy = max(0, (T.TILE_W - w) // 2), max(0, (T.TILE_H - h) // 2)
        s.img.paste(Image.fromarray(tile[dy:dy + h, dx:dx + w], "RGB"), (x0, y0))
    else:
        q = th.palette
        s.img.paste(Image.new("RGB", (w, h), T.rgb(q["screen"])), (x0, y0))
        s.img.paste(Image.new("RGB", (w - 12, h - 14), T.rgb(q["surface"])), (x0 + 6, y0 + 7))
        s.img.paste(Image.new("RGB", (w // 2 - 6, 5), T.rgb(q["accent"])), (x0 + 6, y1 - 12))


def check(s, box):
    x1, y0 = box[2], box[1]
    k = max(0, min(4, (box[3] - box[1] - 22) // 2))
    s.fill((x1 - 22 - k, y0 + k, x1 - k, y0 + k + 22), s.p["accent"], 8)
    s.text((x1 - 11 - k, y0 + k + 11), "✓", T.rgb(s.p["on_accent"]), BOLD, "mm")


def categories(t, tiles):
    s = Screen(t, None)
    p = s.p
    s.header("Thème", back=True)
    n = len(T.CATEGORIES)
    for i, (ident, msgid, icon) in enumerate(T.CATEGORIES):
        x0, y0, x1, y1 = cell(i, n, (2, 3))
        s.fill((x0, y0, x1, y1), p["surface"], 12)
        members = [th for th in T.THEMES if th.category == ident]
        cur = t.category == ident
        shown = t if cur else members[0]
        if x1 - x0 > 2 * T.TILE_W:  # seule sur sa rangée : aperçu à gauche, texte à droite
            preview(s, (x0 + 4, y0 + 4, x0 + 4 + T.TILE_W, y1 - 4), shown, tiles)
            lx, ty = x0 + 4 + T.TILE_W + 10, y0 + (y1 - y0 - 35) // 2
        else:
            ph = (y1 - y0) - 4 - 3 - 19 - 16 - 2
            preview(s, (x0 + 4, y0 + 4, x1 - 4, y0 + 4 + ph), shown, tiles)
            lx, ty = x0 + 6, y0 + 4 + ph + 3
        s.fill((lx, ty + 2, lx + 16, ty + 18), p["tile"], 4)
        s.text((lx + 22, ty + 10), CATS_FR[ident], STRONG, BOLD, "lm")
        sub = name_fr(t) if cur else ("1 thème" if len(members) == 1 else f"{len(members)} thèmes")
        s.text((lx + 22, ty + 27), sub, T.rgb(p["accent"]) if cur else MUTED, SMALL, "lm")
    s.tabs(3)
    return s.img


def theme_tiles(t, tiles, cat):
    """Les thèmes d'une catégorie, t étant le thème actuel"""
    s = Screen(t, None)
    p = s.p
    s.header(CATS_FR[cat], back=True)
    members = [th for th in T.THEMES if th.category == cat]
    n = len(members)
    for i, th in enumerate(members):
        x0, y0, x1, y1 = cell(i, n, grid_for(n))
        now = th.ident == t.ident
        s.fill((x0, y0, x1, y1), p["accent"] if now else p["surface"], 12)
        if now:
            s.fill((x0 + 2, y0 + 2, x1 - 2, y1 - 2), p["surface"], 10)
        name = name_fr(th)
        col = T.rgb(p["accent"]) if now else STRONG
        acc = T.rgb(th.palette["accent"])
        if x1 - x0 > 2 * T.TILE_W:
            ih = min(T.TILE_H, y1 - y0 - 8)
            box = (x0 + 4, y0 + max(4, (y1 - y0 - T.TILE_H) // 2), x0 + 4 + T.TILE_W, 0)
            box = (box[0], box[1], box[2], box[1] + ih)
            preview(s, box, th, tiles)
            if now:
                check(s, box)
            tx, ty = box[2] + 14, y0 + (y1 - y0 - 29) // 2
            s.text((tx, ty + 9), name, col, BOLD, "lm")
            s.fill((tx, ty + 25, tx + 64, ty + 29), th.palette["accent"], 2)
            continue
        box = (x0 + 4, y0 + 4, x1 - 4, y1 - 4 - 3 - 2 - 16 - 2 + 0)
        preview(s, box, th, tiles)
        if now:
            check(s, box)
        s.img.paste(Image.new("RGB", (box[2] - box[0], 3), acc), (box[0], box[3]))
        if len(name) * 9 > box[2] - box[0]:
            first, rest = name.split(" ", 1)
            name = first[0] + ". " + rest
        s.text(((x0 + x1) // 2, box[3] + 3 + 2 + 8), name, col, SMALL, "mm")
    s.tabs(3)
    return s.img


def main():
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    arts, tiles = {}, {}
    for t in T.THEMES:
        if t.art:
            idx, pal, rendered = T.render(t)
            arts[t.ident] = rendered.astype(np.int32)
            tidx, tpal = T.tile_of(np, Image, rendered, t)
            tiles[t.ident] = np.array(tpal, dtype=np.uint8).reshape(-1, 3)[tidx]
    cards = []
    for t in T.THEMES:
        a = arts.get(t.ident)
        for kind, fn in (("accueil", home), ("liste", settings_list), ("reglages", settings_blocks), ("dialogue", dialog)):
            fn(t, a).save(out / f"{t.ident}_{kind}.png")
        if a is not None:
            Image.fromarray(a.astype(np.uint8), "RGB").save(out / f"{t.ident}_illustration.png")
        theme_tiles(t, tiles, t.category).save(out / f"{t.ident}_choix.png")
        cards.append(t)
    categories(T.THEMES[3], tiles).save(out / "choix_categories.png")
    for cat, *_ in T.CATEGORIES:
        first = next(th for th in T.THEMES if th.category == cat)
        theme_tiles(first, tiles, cat).save(out / f"choix_{cat}.png")
    # Page HTML
    sec = []
    for cat, msgid, _ in T.CATEGORIES:
        sec.append(f'<h2>{CATS_FR[cat]}</h2><img class="choix" src="themes/choix_{cat}.png" alt="Choix : {CATS_FR[cat]}">')
        for t in [th for th in T.THEMES if th.category == cat]:
            imgs = "".join(f'<figure><img src="themes/{t.ident}_{k}.png" alt="{name_fr(t)} : {k}"><figcaption>{k}</figcaption></figure>'
                           for k in ("accueil", "liste", "reglages", "choix", "dialogue") + (("illustration",) if t.ident in arts else ()))
            sec.append(f'<section><h3>{name_fr(t)}</h3><div class="rang">{imgs}</div></section>')
    html = f"""<!DOCTYPE html>
<html lang="fr"><head><meta charset="utf-8"><title>Thèmes de l'interface — OneDrop3D</title>
<style>
body {{ background:#111214; color:#eceef1; font:16px/1.5 -apple-system, "Helvetica Neue", sans-serif; margin:0 auto; max-width:1500px; padding:24px; }}
h1 {{ font-size:28px; margin:0 0 4px; }} h2 {{ margin:40px 0 8px; border-top:1px solid #33363b; padding-top:20px; }}
h3 {{ margin:18px 0 6px; font-size:18px; }} p {{ color:#b8bcc2; max-width:900px; }}
.rang {{ display:flex; gap:14px; flex-wrap:wrap; }} figure {{ margin:0; }} figcaption {{ color:#9da2a9; font-size:13px; }}
img {{ width:480px; height:320px; image-rendering:pixelated; border-radius:6px; display:block; }}
img.choix {{ margin-bottom:6px; }}
</style></head><body>
<h1>Thèmes de l'interface</h1>
<p>Réglages › Écran › Thème : d'abord les catégories (2 colonnes), puis les thèmes en tuiles qui remplissent la page,
avec la vignette de leur scène et un trait de leur accent ; le thème actuel a un contour et une coche de l'accent.
Chaque thème : l'accueil (fond illustré, cartes de verre, case d'aperçu qui montre la scène quand le fichier n'a pas de
vignette), une liste et les Réglages en blocs (fond des pages : un dégradé vertical léger, cartes nettement plus claires),
sa page de choix, un dialogue, et l'illustration entière telle qu'elle est enregistrée dans l'imprimante (256 couleurs,
sans tramage). Illustrations, couleurs, dégradés et mélanges : ceux du firmware ; seuls les textes sont dessinés ici avec
une police du Mac. Les zones sous les textes sont assombries jusqu'au contraste de 4,5:1 (vérifié à la compilation).</p>
<h2>Catégories</h2><img class="choix" src="themes/choix_categories.png" alt="Catégories">
{''.join(sec)}
</body></html>
"""
    (out.parent / "themes.html").write_text(html, encoding="utf-8")


if __name__ == "__main__":
    main()
