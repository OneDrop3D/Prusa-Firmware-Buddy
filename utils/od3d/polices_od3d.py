#!/usr/bin/env python3
"""OneDrop3D : fabrique les lettres de nos écrans (src/gui/od3d/font_widths_od3d.inc et font_table_od3d.inc) depuis Atkinson Hyperlegible Next.

    python3 utils/od3d/polices_od3d.py                      # réécrit les tables
    python3 utils/od3d/polices_od3d.py --verifier           # contiennent-elles chaque caractère des traductions ?
    python3 utils/od3d/polices_od3d.py --planche image.png  # les quatre rôles, agrandis 3 fois

La police (polices/AtkinsonHyperlegibleNext.ttf, licence OFL à côté) vient de github.com/google/fonts. Chaque lettre est
calée sur la grille par FreeType (hauteur d'x, ligne de base et jambages au point près), puis coupée à sa boîte : 4 bits
par point, une chasse entière par lettre, les dix chiffres de même chasse. Besoin : fonttools, Pillow, numpy, polib. Les
tables sont dans le dépôt : la compilation n'a besoin de rien.
"""
import argparse, io, re, sys
from dataclasses import dataclass
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
TTF = HERE / "polices" / "AtkinsonHyperlegibleNext.ttf"
WIDTHS = ROOT / "src/gui/od3d/font_widths_od3d.inc"  # lettres et chasses, lues par font_od3d.hpp (mesure à la compilation)
TABLE = ROOT / "src/gui/od3d/font_table_od3d.inc"  # dessins, lus par canvas_od3d.cpp seul
LANGUAGES = ["cs", "de", "es", "fr", "it", "pl"]
# Au-delà des traductions : les alphabets entiers des six langues (noms de fichiers) et quelques signes
ALPHABETS = "àâäæçéèêëîïôöœùûüÿ" "äöüß" "áéíóúüñ¿¡ªº" "àèéìíîòóùú" "áčďéěíňóřšťúůýž" "ąćęłńóśźż" "°±·«»×µ"


@dataclass(frozen=True)
class Role:
    name: str
    em: float  # corps, en points de l'écran
    weight: int
    narrow: float  # largeur des dessins (1 : celle de la police)
    ascent: int  # lignes au-dessus de la ligne de base ; une lettre plus haute (capitale accentuée) perd ses lignes doubles
    descent: int
    mark: int = 0  # lignes gardées à l'accent d'une capitale trop haute
    chars: str = ""  # vide : charset()
    names: bool = False  # les alphabets entiers aussi : le rôle des noms de fichiers


ROLES = [
    Role("body", 17, 460, 0.97, 14, 3, 2, names=True),
    Role("title", 19, 700, 0.97, 16, 4, 3, names=True),  # un nom court est écrit en gras
    Role("value", 22, 700, 0.97, 18, 4, 3),
    Role("hero", 47.5, 700, 1.0, 42, 11, chars="0123456789.%? -+,"),
]


def translations():
    import polib
    chars = set()
    for lang in LANGUAGES:
        for e in polib.pofile(str(ROOT / f"src/lang/po/{lang}/Prusa-Firmware-Buddy_{lang}.po")):
            chars |= {c for c in e.msgid + e.msgstr if c.isprintable()}
    return chars


def charset(names):
    more = set(ALPHABETS) | {c.upper() for c in ALPHABETS if len(c.upper()) == 1 and c.upper() < "\u0180"}
    return sorted({chr(c) for c in range(0x20, 0x7F)} | translations() | set("Čeština Español Français µ²") | (more if names else set()))


def instance(role):
    """La police à la graisse du rôle, ses chiffres de même chasse à la place des autres"""
    from fontTools.ttLib import TTFont
    from fontTools.varLib import instancer
    font = instancer.instantiateVariableFont(TTFont(TTF), {"wght": role.weight})
    names = "zero one two three four five six seven eight nine".split()
    for table in font["cmap"].tables:
        for digit, name in zip("0123456789", names):
            if ord(digit) in table.cmap:
                table.cmap[ord(digit)] = name + ".tf"
        if 0x3BC in table.cmap:
            table.cmap[0xB5] = table.cmap[0x3BC]  # « µ » : la police n'a que le mu grec
    glyf = font["glyf"]
    for name in font.getGlyphOrder():  # rétrécir les dessins et leurs chasses
        glyph = glyf[name]
        if glyph.isComposite():
            for part in glyph.components:
                part.x = round(part.x * role.narrow)
        elif glyph.numberOfContours > 0:
            glyph.coordinates.scale((role.narrow, 1))
            glyph.coordinates.toInt()
            glyph.recalcBounds(glyf)
        width, left = font["hmtx"][name]
        font["hmtx"][name] = (round(width * role.narrow), round(left * role.narrow))
    out = io.BytesIO()
    font.save(out)
    out.seek(0)
    return out


def drop_rows(rows, count):
    """Retire count lignes : à chaque fois celle qui ressemble le plus à sa voisine (un jambage droit, pas un détail)"""
    import numpy as np
    for _ in range(count):
        gap = np.abs(np.diff(rows, axis=0)).sum(1)
        rows = np.delete(rows, len(gap) - 1 - int(np.argmin(gap[::-1])), axis=0)
    return rows


def squeeze(rows, count, mark):
    """Une capitale accentuée trop haute de count lignes : l'accent d'abord (mark lignes gardées), puis le vide qui le sépare
    de sa lettre (une ligne gardée), enfin la lettre"""
    import numpy as np
    while count and rows[0].sum() <= 4:  # à peine teintée
        rows, count = rows[1:], count - 1
    empty = np.nonzero(rows[1:7].sum(1) <= 4)[0] + 1
    if not len(empty):
        return drop_rows(rows, count)
    accent, letter = rows[:empty[0]], rows[empty[-1] + 1:]
    cut = min(count, max(0, len(accent) - mark))
    accent, count = drop_rows(accent, cut), count - cut
    cut = min(count, len(empty) - 1)
    return np.vstack([accent, rows[empty[cut:]], drop_rows(letter, count - cut)])


def off_centre(box, left, advance):
    """1 : ce chiffre est posé un point trop à droite dans sa case (le « 5 » : 2 points de vide à gauche, 0 à droite) ; 0 sinon.
    Jugé sur ses colonnes visibles et sur son centre de gravité, ensemble"""
    import numpy as np
    x = np.nonzero(box.max(0) >= 8)[0]
    seen = left + (x[0] + x[-1] + 1 - advance) / 2
    weight = left + (box.sum(0) * (np.arange(box.shape[1]) + 0.5)).sum() / box.sum() - advance / 2
    return int(left > 0 and abs(seen) + abs(weight) - abs(seen - 1) - abs(weight - 1) > 0.25)


def draw(role):
    """{caractère : (chasse, gauche, haut, dessin 0 à 15)} ; haut : ligne depuis le haut de la ligne de texte"""
    import numpy as np
    from PIL import Image, ImageDraw, ImageFont
    font = ImageFont.truetype(instance(role), role.em, layout_engine=ImageFont.Layout.BASIC)
    size, base, x0 = int(role.em * 2.5), int(role.em * 1.5), int(role.em / 2)
    out = {}
    for c in (sorted(role.chars) if role.chars else charset(role.names)):
        image = Image.new("L", (size, size), 0)
        ImageDraw.Draw(image).text((x0, base), c, font=font, fill=255, anchor="ls")
        px = (np.asarray(image).astype(int) * 15 + 127) // 255
        advance = max(1, round(font.getlength(c)))
        ys, xs = np.nonzero(px)
        if not len(ys):
            out[c] = (advance, 0, 0, np.zeros((0, 0), int))
            continue
        top, bottom, left, right = ys.min(), ys.max() + 1, xs.min(), xs.max() + 1
        box = px[top:bottom, left:right]
        above, below = base - top, bottom - base  # lignes au-dessus et au-dessous de la ligne de base
        if below > role.descent:
            cut = below - role.descent
            split = max(0, above - 2)
            box = np.vstack([box[:split], drop_rows(box[split:], cut)])
            below = role.descent
        if above > role.ascent:
            box = squeeze(box, above - role.ascent, role.mark)
            above = role.ascent
        left = max(0, int(left - x0))  # rien hors de la chasse (« j ») : un texte tient tout entier dans sa largeur mesurée
        if c.isdigit():
            left -= off_centre(box, left, advance)
        out[c] = (max(advance, left + box.shape[1]), left, role.ascent - above, box)
    return out


def largeur(texte, role="body"):
    """Largeur en points de texte (une ligne), lue dans la table du firmware : comme text::width (text_od3d.hpp)"""
    if role not in _widths:
        lists = [re.search(rf"{role}_{n}\[\] = \{{(.*?)\}}", WIDTHS.read_text(), re.S)[1] for n in ("chars", "advance")]
        _widths[role] = dict(zip(*([int(n) for n in re.findall(r"\d+", t)] for t in lists)))
    w = _widths[role]
    return sum(w.get(ord(c), w[ord("?")]) for c in texte)


_widths = {}


def pack(box):
    """4 bits par point, ligne après ligne, sans compléter les lignes"""
    flat = [int(v) for row in box for v in row]
    flat += [0] * (len(flat) % 2)
    return bytes(a << 4 | b for a, b in zip(flat[::2], flat[1::2]))


def array(kind, name, values, per_line=24, fmt="{}"):
    body = "".join("    " + ", ".join(fmt.format(v) for v in values[i:i + per_line]) + ",\n" for i in range(0, len(values), per_line))
    return f"inline constexpr {kind} {name}[] = {{\n{body}}};\n"


def tables():
    note = ("// Fait par utils/od3d/polices_od3d.py depuis Atkinson Hyperlegible Next (licence OFL : utils/od3d/polices/OFL.txt).\n"
            "// Ne pas modifier à la main. clang-format off\n")
    widths, text, total = [note], [note], 0
    for role in ROLES:
        glyphs = draw(role)
        chars, bits, seen, boxes = sorted(glyphs), bytearray(), {}, []
        for c in chars:
            advance, left, top, box = glyphs[c]
            data = pack(box)
            at = seen.setdefault(data, len(bits))
            if at == len(bits):
                bits += data
            h, w = box.shape
            assert left < 256 and top < 64 and w < 256 and h < 256 and at < 65536, (role.name, c)
            boxes.append(f"{{ {at}, {left}, {top}, {w}, {h} }}")
        ascii_run = role.chars == ""
        assert not ascii_run or [ord(c) for c in chars[:95]] == list(range(32, 127))
        n = role.name
        widths.append(array("uint16_t", f"{n}_chars", [ord(c) for c in chars]))
        widths.append(array("uint8_t", f"{n}_advance", [glyphs[c][0] for c in chars]))
        text.append(array("Box", f"{n}_box", boxes, 8))
        text.append(array("uint8_t", f"{n}_bits", list(bits), 32))
        size = len(chars) * (2 + 1 + 6) + len(bits)
        total += size
        print(f"{n} : {len(chars)} lettres, {len(bits)} octets de dessins, {size} octets en tout", file=sys.stderr)
    print(f"total : {total} octets", file=sys.stderr)
    return "\n".join(widths), "\n".join(text)


def planche(path):
    from PIL import Image
    import numpy as np
    lines = [("body", "Paramètres · Vérifier le fichier avant l'impression"), ("body", "Température de la buse 24° 215° 60 % 19:43 ~640 g · 2 h 14"),
             ("body", "État Éjecter À Öffnen Übung Äußere Čas Žádný Šířka Ñ Ů"), ("body", "Łódź żółć ąęńś Einstellungen Größe ¿Está? 0.2mm_PLA_COREONE"),
             ("title", "Réglages Impression Températures Éteindre"), ("title", "Größe Öffnen Ä Ü Łódź Žádný MMU Šířka"), ("value", "100 % +0.020 1 h 23 Fin 14:32 Déjà mesuré"), ("value", "Réussie ~119 g 60 °C CryoGrip ŽÁDNÝ"), ("hero", "0123456789"), ("hero", "+47.5% -0")]
    sheet = np.full((sum(r.ascent + r.descent + 6 for t, _ in lines for r in ROLES if r.name == t), 480, 3), (0x26, 0x28, 0x2B), float)
    y = 3
    glyphs = {r.name: draw(r) for r in ROLES}
    for t, s in lines:
        role = next(r for r in ROLES if r.name == t)
        x = 8
        for c in s:
            advance, left, top, box = glyphs[t][c]
            h, w = box.shape
            if h and x + left + w <= 480:
                part = sheet[y + top:y + top + h, x + left:x + left + w]
                part += (np.array((0xF2, 0xF2, 0xF2)) - part) * (box[:, :, None] / 15)
            x += advance
        y += role.ascent + role.descent + 6
    image = Image.fromarray(sheet.astype("uint8"))
    image.resize((image.width * 3, image.height * 3), 0).save(path)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--verifier", action="store_true")
    p.add_argument("--planche")
    a = p.parse_args()
    if a.verifier:
        largeur("")
        missing = sorted(c for c in translations() if ord(c) not in _widths["body"])
        print("polices : toutes les lettres des traductions" if not missing else f"polices : il manque {''.join(missing)}, relancer polices_od3d.py")
        return bool(missing)
    if a.planche:
        planche(a.planche)
        return 0
    widths, drawings = tables()
    WIDTHS.write_text(widths)
    TABLE.write_text(drawings)
    return 0


if __name__ == "__main__":
    sys.exit(main())
