#!/usr/bin/env python3
"""Thèmes personnels OneDrop3D : fabrique et relit un fichier .od3t (contrat : doc/od3d/THEME_PERSO.md).

  theme_perso.py make theme.json -o mon_theme.od3t     fabrique (le JSON donne nom, catégorie, couleurs, images, sons)
  theme_perso.py read mon_theme.od3t [--png fond.png]   relit et vérifie comme l'imprimante, résume en JSON

Outil de référence de PrintForge : mêmes règles que theme_perso_od3d.cpp (l'imprimante a le dernier mot). Les images
passent par les zones calmes de utils/od3d/themes_od3d.py (le texte de l'accueil reste lisible sur l'image).
Fabriquer demande Pillow et numpy ; relire n'en demande pas (sauf --png).
"""
import argparse
import json
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import themes_od3d as T  # noqa: E402

MAGIC, VERSION, HEADER = b"OD3T", 1, 128
MAX_FILE, NAME, CATEGORY = 400 * 1024, 32, 24
W, H, TILE_W, TILE_H = 480, 320, T.TILE_W, T.TILE_H
CUES = ("boot", "confirm", "back", "error", "alert", "print_done", "calib_done", "tap")  # ui_sounds::Cue, dans l'ordre
COLORS = ("accent", "page_top", "page_bottom", "surface", "tab_bar")
MAX_NOTES, MAX_CUE_NOTES = 64, 16
TEXTS = (T.TEXT, T.TEXT_STRONG, T.TEXT_MUTED, T.TEXT_SOFT, 0x6B6F75, 0xF2C14E, 0xE74626)  # style_od3d.hpp


class ThemeError(Exception):
    """Refus, avec le code de PrusaLink (THEME_PERSO.md § 5)"""

    def __init__(self, code, detail=""):
        super().__init__(f"{code}: {detail}" if detail else code)
        self.code = code


def color_of(text: str) -> int:
    s = text.strip().lstrip("#")
    if len(s) != 6:
        raise ThemeError("bad_colors", f"couleur « {text} » : #RRGGBB attendu")
    return int(s, 16)


def palette(colors: dict) -> dict:
    """La palette complète, comme make_theme() de l'imprimante (et derive() de themes_od3d.py)"""
    accent, top, bottom, surface, tab_bar = (colors[k] for k in COLORS)
    dark = T.contrast(0x000000, accent) >= T.contrast(0xFFFFFF, accent)
    return T.derive(T.mix(top, bottom, 128), surface, tab_bar, accent, dark)


def check_colors(colors: dict) -> dict:
    """Contrôles de lisibilité et des couleurs clés de l'imprimante ; rend la palette"""
    p = palette(colors)
    top, bottom = colors["page_top"], colors["page_bottom"]
    muted = T.TEXT_MUTED
    pairs = [("texte estompé sur page_top", muted, top), ("texte estompé sur page_bottom", muted, bottom),
             ("texte estompé sur surface", muted, p["surface"]), ("texte estompé sur tab_bar", muted, p["tab_bar"]),
             ("accent sur surface", p["accent"], p["surface"]), ("accent sur page_top", p["accent"], top),
             ("texte sur l'accent", p["on_accent"], p["accent"])]
    for what, a, b in pairs:
        if T.contrast(a, b) < 4.5:
            raise ThemeError("low_contrast", f"{what} : {T.contrast(a, b):.2f}:1, 4,5:1 au moins")
    keys = [p[k] & 0xFCFCFC for k in T.KEYS]
    others = [p[r] & 0xFCFCFC for r in T.ROLES if r not in T.KEYS] + [c & 0xFCFCFC for c in TEXTS]
    if len(set(keys)) != len(keys) or set(keys) & set(others):
        raise ThemeError("bad_colors", "fond et cartes trop proches")
    return p


def check_made_colors(colors: dict) -> None:
    """Règles de l'outil en plus de celles de l'imprimante, à la fabrication seulement (audit du 20/12) : l'accent écrit
    l'onglet actif sur la barre d'onglets et se pose en bas du fond, 3:1 au moins comme dans les zones calmes (accepté,
    #0078F0 sur des onglets #3C3C3C donnait un onglet actif plus sombre que les autres). L'imprimante garde ses
    contrôles (THEME_PERSO.md § 3.3) : un thème déjà rangé reste valable. Des cartes peu détachées du fond : un
    avertissement seulement (nos thèmes veulent des cartes deux fois plus lumineuses que le haut du fond, DESIGN.md § 2.1)"""
    p = palette(colors)
    for what, b in (("accent sur tab_bar", p["tab_bar"]), ("accent sur page_bottom", colors["page_bottom"])):
        if T.contrast(p["accent"], b) < 3.0:
            raise ThemeError("low_contrast", f"{what} : {T.contrast(p['accent'], b):.2f}:1, 3:1 au moins")
    for what, ink in (("texte estompé", T.TEXT_MUTED), ("texte rouge", T.TEXT_DANGER)): # DES-7 : la carte ciblée et le relief
        for back_name, back in (("carte ciblée", T.lighter(p["surface"])), ("relief", p["secondary"])):
            if T.contrast(ink, back) < 4.5:  # avertissement : les exemples aube et circuit (à redessiner) n'y passent pas encore
                print(f"attention : {what} sur {back_name} : {T.contrast(ink, back):.2f}:1, 4,5:1 conseillé (éclaircissez moins la carte)", file=sys.stderr)
    if T.lum_raw(p["surface"]) < 2 * T.lum_raw(colors["page_top"]):
        print(f"attention : cartes peu détachées du fond ({T.contrast(p['surface'], colors['page_top']):.2f}:1 avec page_top)", file=sys.stderr)


def check_text(raw: bytes, size: int, may_be_empty: bool, what: str) -> str:
    end = raw.find(b"\0")
    if end < 0 or any(raw[end:]) or (end == 0 and not may_be_empty):
        raise ThemeError(f"bad_{what}", "texte terminé par 0 puis des 0")
    try:
        text = raw[:end].decode("utf-8")
    except UnicodeDecodeError as e:
        raise ThemeError(f"bad_{what}", "UTF-8") from e
    if any(ord(c) < 0x20 or ord(c) == 0x7F for c in text):
        raise ThemeError(f"bad_{what}", "caractère de contrôle")
    return text


def encode_text(text: str, size: int, what: str) -> bytes:
    b = text.encode("utf-8")
    if len(b) >= size:
        raise ThemeError(f"bad_{what}", f"« {text} » : {size - 1} octets UTF-8 au plus")
    check_text(b + b"\0" * (size - len(b)), size, what == "category", what)
    return b + b"\0" * (size - len(b))


# ---- Sons ----

def sounds_bytes(sounds: dict) -> bytes:
    out, total = bytearray(), 0
    for cue in CUES:
        notes = sounds.get(cue, [])
        if len(notes) > MAX_CUE_NOTES:
            raise ThemeError("bad_sounds", f"{cue} : {MAX_CUE_NOTES} notes au plus")
        out.append(len(notes))
        for hz, ms in notes:
            out += struct.pack("<HH", hz, ms)
        total += len(notes)
    if total > MAX_NOTES:
        raise ThemeError("bad_sounds", f"{MAX_NOTES} notes au plus en tout")
    parse_sounds(bytes(out))
    return bytes(out)


def parse_sounds(data: bytes) -> dict:
    p, total, out = 0, 0, {}
    for cue in CUES:
        if p >= len(data):
            raise ThemeError("bad_sounds", "trop court")
        n = data[p]
        p += 1
        total += n
        if n > MAX_CUE_NOTES or total > MAX_NOTES or len(data) - p < 4 * n:
            raise ThemeError("bad_sounds", f"{cue} : trop de notes")
        notes = [struct.unpack_from("<HH", data, p + 4 * k) for k in range(n)]
        p += 4 * n
        for hz, ms in notes:
            if (hz and not 100 <= hz <= 8000) or not 1 <= ms <= 2000:
                raise ThemeError("bad_sounds", f"{cue} : note {hz} Hz {ms} ms hors bornes")
        if sum(ms for _, ms in notes) > 4000:
            raise ThemeError("bad_sounds", f"{cue} : 4 s au plus")
        if notes:
            out[cue] = [list(x) for x in notes]
    if p != len(data):
        raise ThemeError("bad_sounds", "octets en trop")
    return out


# ---- Images ----

def decode_row(data: bytes, w: int) -> bytes:
    """Une ligne codée par plages, décodée comme theme::Unpack : coupée à w, complétée par l'indice 0"""
    out, p, literal, repeat = bytearray(), 0, 0, 0
    for c in data:
        if len(out) >= w:
            break
        if literal:
            out.append(c)
            literal -= 1
        elif repeat:
            out += bytes([c]) * min(repeat, w - len(out))
            repeat = 0
        elif c & 0x80:
            repeat = (c & 0x7F) + 1
        else:
            literal = c + 1
    return bytes(out) + bytes(w - len(out))


def check_art(data: bytes, w: int, h: int, what: str):
    """Une image .art v2 de w × h, comme check_art() de l'imprimante ; rend (palette, lignes décodées)"""
    if len(data) < 12 or data[:4] != b"OD3A":
        raise ThemeError(f"bad_{what}", "pas une image .art")
    version, bpp, aw, ah, colors = struct.unpack_from("<BBHHH", data, 4)
    table = 12 + 3 * colors
    start = table + 4 * (h + 1)
    if version != 2 or bpp != 8 or (aw, ah) != (w, h) or not 1 <= colors <= 256 or start > len(data):
        raise ThemeError(f"bad_{what}", f"en-tête : version {version}, {aw} × {ah}, {colors} couleurs")
    offsets = struct.unpack_from(f"<{h + 1}I", data, table)
    row_max = w + (w + 127) // 128
    if offsets[0] != 0 or any(b < a or b - a > row_max for a, b in zip(offsets, offsets[1:])) or start + offsets[-1] != len(data):
        raise ThemeError(f"bad_{what}", "table des lignes")
    pal = data[12:table]
    rows = [decode_row(data[start + a:start + b], w) for a, b in zip(offsets, offsets[1:])]
    return pal, rows


def check_zones(pal: bytes, rows, colors: dict):
    """Textes de l'accueil sur l'image : même calcul que l'imprimante (et check_zones de themes_od3d.py)"""
    p = palette(colors)
    worst = [0.0] * len(T.ZONES)
    lum_cache = {}
    for i, ((x0, y0, x1, y1), layer, ink, need) in enumerate(T.ZONES):
        under = {"glass": p["surface"], "focus": T.lighter(p["surface"]), "tabs": p["tab_bar"]}.get(layer)
        weight = T.TABS if layer == "tabs" else T.GLASS
        for y in range(y0, y1):
            for idx in set(rows[y][x0:x1]):
                key = (layer, idx)
                if key not in lum_cache:
                    c = (pal[3 * idx] << 16 | pal[3 * idx + 1] << 8 | pal[3 * idx + 2]) if 3 * idx + 2 < len(pal) else (pal[0] << 16 | pal[1] << 8 | pal[2])
                    lum_cache[key] = T.lum_raw(T.mix(c, under, weight) if under is not None else c)
                worst[i] = max(worst[i], lum_cache[key])
        ink_raw = p["accent"] if ink == "accent" else ink
        if (T.lum_raw(ink_raw) + 0.05) / (worst[i] + 0.05) < need:
            raise ThemeError("low_contrast_image", f"zone {x0},{y0} ({layer}) : texte sous {need}:1")


def fit(image, w: int, h: int):
    """L'image recadrée au centre puis mise à w × h (remplit le cadre, comme un fond d'écran)"""
    from PIL import Image
    image = image.convert("RGB")
    k = max(w / image.width, h / image.height)
    image = image.resize((max(w, round(image.width * k)), max(h, round(image.height * k))), Image.LANCZOS)
    x, y = (image.width - w) // 2, (image.height - h) // 2
    return image.crop((x, y, x + w, y + h))


def art_of_image(path: Path, colors: dict, name: str):
    """Fond : l'image ajustée, zones calmes sous les textes, 256 couleurs ; (octets .art, image finale numpy)"""
    import numpy as np
    from PIL import Image
    p = palette(colors)
    theme = T.Theme("perso", name, False, "perso", p)
    base = np.asarray(fit(Image.open(path), W, H), dtype=np.float32)
    idx, pal, out = T.calm_image(theme, base, [p["accent"]])
    return T.art_bytes(idx, pal), out, theme


def tile_bytes(out, theme) -> bytes:
    import numpy as np
    from PIL import Image
    return T.art_bytes(*T.tile_of(np, Image, out, theme))


def boot_bytes(path: Path) -> bytes:
    import numpy as np
    from PIL import Image
    q = fit(Image.open(path), W, H).quantize(colors=256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    idx = np.asarray(q, dtype=np.uint8)
    n = int(idx.max()) + 1
    return T.art_bytes(idx, q.getpalette()[:3 * n])


# ---- Fichier ----

def make(spec: dict, base_dir: Path) -> bytes:
    name = spec.get("name", "")
    category = spec.get("category", "")
    colors = {k: color_of(spec["colors"][k]) for k in COLORS}
    check_colors(colors)
    check_made_colors(colors)
    sections = {}
    if spec.get("background"):
        art, out, theme = art_of_image(base_dir / spec["background"], colors, name)
        sections["art"] = art
        sections["tile"] = tile_bytes(out, theme)
    if spec.get("boot"):
        sections["boot"] = boot_bytes(base_dir / spec["boot"])
    if spec.get("sounds"):
        sections["sounds"] = sounds_bytes(spec["sounds"])
    led = spec.get("led")

    body, table, at = b"", [], HEADER
    for key in ("art", "tile", "boot", "sounds"):
        data = sections.get(key, b"")
        table.append((at, len(data)) if data else (0, 0))
        body += data
        at += len(data)
    head = bytearray(HEADER)
    head[0:4] = MAGIC
    head[4] = VERSION
    struct.pack_into("<H", head, 6, HEADER)
    struct.pack_into("<I", head, 8, HEADER + len(body))
    head[16:48] = encode_text(name, NAME, "name")
    head[48:72] = encode_text(category, CATEGORY, "category")
    for i, k in enumerate(COLORS):
        head[72 + 3 * i:75 + 3 * i] = colors[k].to_bytes(3, "big")
    if led:
        head[87] = 1
        head[88:91] = color_of(led).to_bytes(3, "big")
    for i, (a, n) in enumerate(table):
        struct.pack_into("<II", head, 96 + 8 * i, a, n)
    data = bytes(head) + body
    if len(data) > MAX_FILE:
        raise ThemeError("too_big", f"{len(data)} octets, {MAX_FILE} au plus")
    crc = zlib.crc32(data[16:])
    data = data[:12] + struct.pack("<I", crc) + data[16:]
    read(data)  # relu comme l'imprimante : un fichier fabriqué est toujours accepté
    return data


def read(data: bytes) -> dict:
    """Vérifie data comme l'imprimante ; rend son résumé"""
    if len(data) < HEADER:
        raise ThemeError("too_small")
    if len(data) > MAX_FILE:
        raise ThemeError("too_big")
    if data[:4] != MAGIC:
        raise ThemeError("bad_magic")
    if data[4] != VERSION:
        raise ThemeError("bad_version", str(data[4]))
    hsize, size, crc = struct.unpack_from("<HII", data, 6)
    if size != len(data) or hsize != HEADER:
        raise ThemeError("bad_size")
    name = check_text(data[16:48], NAME, False, "name")
    category = check_text(data[48:72], CATEGORY, True, "category")
    colors = {k: int.from_bytes(data[72 + 3 * i:75 + 3 * i], "big") for i, k in enumerate(COLORS)}
    options = data[87]
    if data[5] or options & ~1 or any(data[91:96]) or (not options & 1 and any(data[88:91])):
        raise ThemeError("bad_layout", "octets réservés")
    led = int.from_bytes(data[88:91], "big") if options & 1 else None
    sections = {}
    for i, key in enumerate(("art", "tile", "boot", "sounds")):
        a, n = struct.unpack_from("<II", data, 96 + 8 * i)
        if (n == 0 and a != 0) or (n and (a < HEADER or a > len(data) or n > len(data) - a)):
            raise ThemeError("bad_layout", key)
        for other, (oa, on) in sections.items():
            if n and on and a < oa + on and oa < a + n:
                raise ThemeError("bad_layout", f"{key} chevauche {other}")
        sections[key] = (a, n)
    if zlib.crc32(data[16:]) != crc:
        raise ThemeError("bad_crc")
    check_colors(colors)
    ident = zlib.crc32(name.encode() + bytes(1) + category.encode())
    summary = dict(name=name, category=category, id=f"{ident:08x}", size=len(data),
                   crc=f"{crc:08x}", colors={k: f"#{v:06X}" for k, v in colors.items()}, led=f"#{led:06X}" if led is not None else None,
                   sections={k: n for k, (a, n) in sections.items() if n})
    if sections["art"][1]:
        a, n = sections["art"]
        pal, rows = check_art(data[a:a + n], W, H, "art")
        check_zones(pal, rows, colors)
    if sections["tile"][1]:
        a, n = sections["tile"]
        if n > 32 * 1024:
            raise ThemeError("bad_tile", "32 Ko au plus")
        check_art(data[a:a + n], TILE_W, TILE_H, "tile")
    if sections["boot"][1]:
        a, n = sections["boot"]
        check_art(data[a:a + n], W, H, "boot")
    if sections["sounds"][1]:
        a, n = sections["sounds"]
        summary["sounds"] = parse_sounds(data[a:a + n])
    return summary


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    m = sub.add_parser("make", help="fabrique un .od3t depuis un JSON (chemins d'images relatifs au JSON)")
    m.add_argument("spec", type=Path)
    m.add_argument("-o", "--out", type=Path, required=True)
    r = sub.add_parser("read", help="relit et vérifie un .od3t, résumé en JSON")
    r.add_argument("theme", type=Path)
    r.add_argument("--png", type=Path, help="écrit aussi le fond en PNG")
    a = ap.parse_args()
    try:
        if a.cmd == "make":
            data = make(json.loads(a.spec.read_text(encoding="utf-8")), a.spec.parent)
            a.out.write_bytes(data)
            print(json.dumps(read(data), ensure_ascii=False, indent=1))
        else:
            data = a.theme.read_bytes()
            summary = read(data)
            print(json.dumps(summary, ensure_ascii=False, indent=1))
            if a.png and summary["sections"].get("art"):
                from PIL import Image
                at, n = struct.unpack_from("<II", data, 96)
                pal, rows = check_art(data[at:at + n], W, H, "art")
                im = Image.frombytes("P", (W, H), b"".join(rows))
                im.putpalette(list(pal) + [0] * (768 - len(pal)))
                im.convert("RGB").save(a.png)
    except ThemeError as e:
        raise SystemExit(f"refusé : {e}")


if __name__ == "__main__":
    main()
