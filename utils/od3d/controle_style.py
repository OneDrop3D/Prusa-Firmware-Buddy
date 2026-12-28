#!/usr/bin/env python3
"""OneDrop3D (refonte de l'interface, plan du 10/12 §4) : ni couleur ni cote en dur dans les écrans de src/gui/od3d/.

Lit les .cpp et .hpp de src/gui/od3d/ hors du socle (SOCLE ci-dessous, là où les valeurs ont le droit d'exister), retire
les commentaires et le contenu des chaînes, puis compte les écarts de chaque fichier :
  C1 couleur      Color::from_raw( / from_rgb(, COLOR_… (sauf COLOR_NONE), littéral 0x de 6 chiffres
  C2 dessin       display::fill_rect… et autres primitives de l'écran, ili9488_…, render_text_align(, anciennes
                  primitives (draw_text(, draw_icon(, draw_frame(…) appelées sans ui::Canvas
  C3 cote         un entier >= 3 sur une ligne de géométrie : elle contient Rect16, point_i16(_t), .Left()… .Height(),
                  radius, width(Font / height(Font, char_w( / line_h(, padding_ui8(, MIC_…, draw_rounded_rect ; ou elle est
                  dans les parenthèses d'un Rect16 sur plusieurs lignes ; ou elle déclare un entier (const ou non) dont le
                  nom commence ou finit par w, h, x, y, d, dx, dy, gap, pad, margin, top, left, right, bottom, width, height,
                  radius, size, pitch, inset, offset (plan) ou col, column, row, key, dot (vrai code), corps compris pour une
                  fonction ; une ligne = un écart
  C4 police       Font::small / normal / big / large / special, width(Font…), height(Font…)
  C5 gabarit      classe dérivée de Screen ou PageScreen sans membre Header ou TabBar ; TabBar(…, TabBar::Tab::…) en dur
                  hors des racines d'onglet (ScreenHome, ScreenFiles, ScreenMMU, ScreenSettings ; ScreenPrinting, qui remplace
                  ScreenFiles pendant une impression)
  C6 page pure    dans page_*_od3d.* : #include hors liste, _(, snprintf, marlin_vars, marlin_client, config_store,
                  od3d_store, Screens::, window_t, ticks_ms, static non constexpr

Exceptions, toujours écrites dans le code et comptées dans la base (la revue voit chaque nouvelle) :
  ligne : « // style: <raison> » en fin de ligne : aucune règle ne s'applique à cette ligne ;
  bloc  : « // style-debut: <raison> » … « // style-fin » (fenêtre directe : courbe, vignette, carte du plateau) :
          C2 et C3 ne s'appliquent pas dedans, C1 et C4 toujours.
Écran migré (son screen_<nom>_od3d.cpp contient PageScreen) et page (page_*_od3d.*) : C1, C2, C3 et C4 doivent être à 0
hors exceptions déclarées, quoi que dise la base (décision du 10/12 : le §4.2 du plan ne nommait que C2). Dans un bloc
style-debut, C2 et C3 sont suspendues ; une couleur ou une police qui doit rester y prend « // style: <raison> ».

    controle_style.py verifier         # CI : échoue si un nombre de la base monte ou baisse, ou si un fichier nouveau a un écart
    controle_style.py ecrire           # réécrit utils/od3d/controle_style_base.txt (après une baisse, ou une exception voulue)
    controle_style.py lister [fichier] # les écarts, un par ligne : fichier:ligne: règle: texte
    controle_style.py autotest         # (ou --test) petits extraits fabriqués pour chaque règle

Ce que le script laisse passer exprès (faux positifs trouvés sur le vrai code, chacun a son cas dans autotest()) :
  - 0, 1, 2 ; un entier <= 12 ou 100 collé à *, / ou % (nombre d'éléments, fraction, pourcentage) ;
  - un entier plus grand que l'écran (> 480) : hachage, durée, millièmes, jamais une cote ;
  - un entier suivi de « * width( » ou « * char_w( », ou dans la parenthèse qui les précède : (24 h ? 5 : 8) * width(…) ;
  - les indices et tailles de tableau [N], les arguments de std::array<…> et std::span<…> (tailles de tampon) ;
  - les poids de layout::share / share_rows ({2, 3, 2}) et les nombres <= 12 passés directement à layout::column, row,
    cell, footer_button, note, body, text_line (nombres de colonnes, de rangées, de lignes) ;
  - un masque ou un décalage de bits (& 0xff, << 8, ^, |) : la clé d'un dessin gardé ;
  - une durée comparée ou rangée dans un nom en _ms (… _ms) < 300) ; le reste en % de spool::Look { couleur, 100 } ;
  - les static_assert : ils vérifient une géométrie, ils n'en écrivent pas ;
  - un nom en size_t (taille de tampon) ; *_ms, *_count, lines_per_column… ne sont pas des noms de géométrie ;
  - « // style::… » dans un commentaire n'est pas une exception (il faut « style: » suivi d'une raison).
Faux positifs connus qui restent (rares, dans la base) : un compte comparé dans la déclaration d'une cote
(« col_w = used > 5 ? … »), une boucle « for (…; i < 4; …) » sur une ligne qui contient un Rect16.
Ce qu'il ne voit pas (limites) : une cote dans une variable à nom quelconque (« int16_t step = 46; ») passée ensuite sans
repère ; le dernier argument rayon d'un constructeur maison (« Card(…, style::surface, 15) », « Button(…, 10) ») ; une
cote dans l'initialiseur d'une structure à nous (« Geometry { 31 } ») ; une cote passée à une fonction maison
(« draw_bar(x, 46) ») sur une ligne sans repère ; une macro qui cache display:: ; les fichiers de Prusa et le socle.
Il ne compile rien : c'est une lecture du texte, ligne par ligne, en moins d'une demi-seconde.
"""
import os
import re
import sys
import time

RACINE = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DOSSIER = 'src/gui/od3d'
BASE = 'utils/od3d/controle_style_base.txt'
COMMANDE = 'python3 utils/od3d/controle_style.py'

# Le socle (plan §4.1) : jetons, disposition, moteur, thèmes, dessins propres partagés. Préfixes avant « . » ou nom entier
SOCLE = ('style_od3d.hpp', 'layout_od3d.hpp', 'canvas_od3d.', 'canvas_fw_od3d.', 'ui_od3d.', 'page_screen_od3d.', 'theme_od3d.',
         'theme_perso_od3d.', 'theme_table_od3d.inc', 'spool_draw.', 'thumbnail_od3d.', 'thumb_store_od3d.', 'thumb_reduce_od3d.',
         'frost_od3d.', 'spinner_od3d.', 'perf_od3d.', 'text_od3d.hpp',
         'gesture_od3d.hpp', 'island_face_od3d.hpp', 'print_info_od3d.')
RACINES_ONGLETS = {'ScreenHome', 'ScreenFiles', 'ScreenMMU', 'ScreenSettings', 'ScreenPrinting'}  # Impression : la racine d'Imprimer pendant une impression (open_print_tab)
REGLES = ('C1', 'C2', 'C3', 'C4', 'C5', 'C6')
A_ZERO = ('C1', 'C2', 'C3', 'C4')  # écran migré ou page : à 0 hors exceptions, quelle que soit la base
EXC_LIGNE, EXC_BLOC = 'exception-ligne', 'exception-bloc'

QUOI_FAIRE = {
    'C1': "couleur en dur : prendre un jeton style:: (rôle : surface, line, text_muted, ok, warning… ; tone_color(Tone)) ; "
          "teinte voulue (bobine, noir de la veille) : « // style: <raison> » en fin de ligne",
    'C2': "dessin direct : peindre par ui::Canvas ou un composant ui:: ; fenêtre directe gardée (courbe, vignette) : "
          "l'entourer de « // style-debut: <raison> » … « // style-fin »",
    'C3': "cote en dur : la calculer par layout:: (column, row, cell, share, below, footer…) depuis style::page et les "
          "jetons (gap, pad, h_button, h_row, radius_for…) ; dans une fenêtre directe : bloc « // style-debut: <raison> »",
    'C4': "police de Prusa : style::font_body, font_title, font_value ou font_hero ; largeur : n * style::char_w(style::font_body), "
          "hauteur : style::line_h(…)",
    'C5': "gabarit : un écran déclare « Header header; » en premier et « TabBar tabs; » en dernier, avec "
          "TabBar(this, section_tab()) hors des racines ; plein écran voulu : « // style: <raison> » sur la ligne de la classe",
    'C6': "page impure : une page ne lit que son modèle (ni réglage, ni Marlin, ni fenêtre, ni _() ni snprintf, aucun "
          "static non constexpr) ; texte : ui::tr(N_(\"…\")) ; includes permis : ui_od3d, canvas_od3d, style_od3d, "
          "layout_od3d, spool_draw, text_od3d, island_face_od3d, print_info_od3d, page_*_od3d.hpp, img_resources, std",
}


def est_socle(nom):
    return any(nom == s or (s.endswith('.') and nom.startswith(s)) for s in SOCLE)


def est_page(nom):
    return re.fullmatch(r'page_\w+_od3d\.(?:cpp|hpp)', nom) is not None and not est_socle(nom)


# ---- Lecture : code sans commentaires ni chaînes, commentaires « // » de chaque ligne ----

def nettoyer(texte):
    """(code, notes) : une entrée par ligne ; code sans commentaires ni contenu des chaînes ("" et '' restent), notes =
    le texte du commentaire // de la ligne (marques d'exception). 30'000 : séparateur de chiffres, pas un caractère"""
    code, notes, ligne, note = [], [], [], ''
    i, n, dans_bloc = 0, len(texte), False
    while i < n:
        c = texte[i]
        if c == '\n':
            code.append(''.join(ligne))
            notes.append(note)
            ligne, note, i = [], '', i + 1
        elif dans_bloc:
            if texte.startswith('*/', i):
                dans_bloc, i = False, i + 2
                ligne.append(' ')
            else:
                i += 1
        elif texte.startswith('//', i):
            fin = texte.find('\n', i)
            fin = n if fin < 0 else fin
            note, i = texte[i + 2:fin], fin
        elif texte.startswith('/*', i):
            dans_bloc, i = True, i + 2
        elif c == '"' or (c == "'" and not re.search(r"(?<![\w])\d[\w']*$", ''.join(ligne[-24:]))):
            j = i + 1
            while j < n and texte[j] != c and texte[j] != '\n':
                j += 2 if texte[j] == '\\' else 1
            ligne.append(c + c)
            i = j + 1 if j < n and texte[j] == c else j
        else:
            ligne.append(c)
            i += 1
    code.append(''.join(ligne))
    notes.append(note)
    return code, notes


MARQUE = re.compile(r'^\s*(style-debut|style-fin|style)\b(?!::)\s*(:?)\s*(.*)$')


def exceptions(notes):
    """(lignes exemptées, lignes en bloc, nombre de blocs, erreurs de forme [(ligne, message)]) ; lignes comptées de 1"""
    seules, en_bloc, blocs, erreurs, debut = set(), set(), 0, [], None
    for k, note in enumerate(notes, 1):
        m = MARQUE.match(note)
        if not m:
            continue
        sorte, deux_points, raison = m.groups()
        if sorte == 'style' and not deux_points:
            continue  # « // style de Prusa… » : un commentaire, pas une marque
        if sorte == 'style-fin':
            if debut is None:
                erreurs.append((k, '« // style-fin » sans « // style-debut: <raison> » avant'))
            else:
                en_bloc.update(range(debut, k + 1))
                blocs, debut = blocs + 1, None
            continue
        if not deux_points or not raison.strip():
            erreurs.append((k, f'« // {sorte}: » sans raison : écrire pourquoi la valeur reste (« // {sorte}: courbe du PA »)'))
            continue
        if sorte == 'style':
            seules.add(k)
        elif debut is not None:
            erreurs.append((k, f'« // style-debut » dans le bloc ouvert ligne {debut} : fermer d\'abord par « // style-fin »'))
        else:
            debut = k
    if debut is not None:
        erreurs.append((debut, '« // style-debut » jamais fermé : ajouter « // style-fin » après la fenêtre directe'))
    return seules, en_bloc, blocs, erreurs


# ---- Règles ----

C1_APPEL = re.compile(r'\bColor::from_(?:raw|rgb)\s*\([^()]*\)?')
C1_AUTRES = re.compile(r'\bCOLOR_(?!NONE\b)[A-Z0-9_]+\b|\b0[xX][0-9a-fA-F]{6}(?![0-9a-fA-F])')
C2_DISPLAY = re.compile(r'\bdisplay::(?:fill_rect|draw_rounded_rect|draw_line|draw_rect|set_pixel|draw_img|draw_text|'
                        r'draw_char|draw_from_buffer|store_char_in_buffer)\b|\b(?:render_text_align|render_icon_align)\s*\(|'
                        r'\bili9488_\w*')
C2_ANCIENNES = re.compile(r'\b(?:draw_pixels|draw_computed|draw_text|draw_icon|draw_frame|draw_rounded_frame|draw_spool)\s*\(')
C4_MESURE = re.compile(r'\b(?:width|height)\s*\(\s*Font(?:::\w+)?\s*\)?')
C4_POLICE = re.compile(r'\bFont::(?:small|normal|big|large|special)\b')
C6_INTERDITS = re.compile(r'(?<![\w])_\(|\bsnprintf\b|\bmarlin_vars\b|\bmarlin_client\b|\bconfig_store\b|\bod3d_store\b|'
                          r'\bScreens::|\bwindow_t\b|\bticks_ms\b|\bstatic\b')
C6_INCLUDES = {'ui_od3d.hpp', 'canvas_od3d.hpp', 'style_od3d.hpp', 'layout_od3d.hpp', 'spool_draw.hpp', 'text_od3d.hpp',
               'island_face_od3d.hpp', 'print_info_od3d.hpp', 'img_resources.hpp',
               'feature/od3d/wiper_guide_od3d.hpp', 'wiper_guide_od3d.hpp'}  # pur, comme print_info
C6_C_STD = {'stdint.h', 'stddef.h', 'stdlib.h', 'string.h', 'math.h', 'limits.h', 'inttypes.h', 'assert.h'}

ANCRE = re.compile(r'\bRect16\b|\bpoint_u?i16(?:_t)?\b|(?:\.|->)(?:Left|Top|Right|Bottom|Width|Height)\s*\(\s*\)|radius|'
                   r'\b(?:width|height)\s*\(\s*Font\b|\b(?:char_w|line_h|padding_ui8)\s*\(|\bMIC_\w+|\bdraw_rounded_rect\b')
# Rect16( Rect16{ Rect16::fromLTRB( Rect16 nom = { Rect16 nom[] = { Rect16 nom{ : la parenthèse ou l'accolade qui suit
OUVRANTE = re.compile(r'(?:::\w+)?\s*(?:[A-Za-z_]\w*\s*(?:\[[^\]]*\])?\s*=?\s*)?([({])')
DECLARATION = re.compile(r'(?<![\w:])(?:(?:static|inline|unsigned|signed|const|constexpr)\s+)*(?:std::)?'
                         r'(u?int(?:8|16|32|64)?_t|int|short|long|unsigned|size_t|auto|coord_t)\s+'
                         r'([A-Za-z_]\w*)\s*(?:\[[^\]]*\]\s*)?([=({])')
NOMS_GEOMETRIE = {'w', 'h', 'x', 'y', 'd', 'dx', 'dy', 'gap', 'pad', 'margin', 'top', 'left', 'right', 'bottom', 'width',
                  'height', 'radius', 'size', 'pitch', 'inset', 'offset',
                  'col', 'column', 'row', 'key', 'dot'}  # en plus du plan : touches, colonnes et pastilles du vrai code
NOMBRE = re.compile(r"(?<![\w.'])(0[xX][0-9a-fA-F']+|0[bB][01']+|\d[\d']*)[uUlL]*(?![\w.'])")
COMPTES = re.compile(r'\blayout::(?:column|row|cell|footer_button|note|body|text_line)\s*\(')
POIDS = re.compile(r'\bshare(?:_rows)?\s*\([^{};]*\{[^{}]*\}')
GABARITS = re.compile(r'\bstd::(?:array|span)\s*<[^<>]*>|\bspool::Look\s*\{[^{}]*\}')  # tailles de tampon ; reste en %


def nom_geometrique(nom):
    parts = [re.sub(r'\d+$', '', p) for p in nom.lower().split('_') if p]
    if 'per' in parts:  # lines_per_column : un nombre par colonne, pas une cote
        return False
    return bool(parts) and (parts[0] in NOMS_GEOMETRIE or parts[-1] in NOMS_GEOMETRIE)


def valeur(litteral):
    """Valeur d'un littéral entier C++ : 0x1F, 0b101, 017 (octal), 30'000"""
    t = litteral.replace("'", '').lower()
    if t.startswith(('0x', '0b')):
        return int(t[2:], 16 if t[1] == 'x' else 2)
    return int(t, 8 if len(t) > 1 and t[0] == '0' else 10)


def fermante(texte, i):
    """Position juste après la parenthèse ou l'accolade qui ferme celle de texte[i]"""
    profondeur = 0
    for j in range(i, len(texte)):
        if texte[j] in '({[':
            profondeur += 1
        elif texte[j] in ')}]':
            profondeur -= 1
            if profondeur == 0:
                return j + 1
    return len(texte)


def lignes_geometrie(code):
    """Numéros (de 1) des lignes de géométrie : un repère sur la ligne, ou l'intérieur des parenthèses ou accolades d'un
    Rect16 / point_i16_t, ou la déclaration entière d'un entier const ou constexpr à nom de géométrie (corps compris).
    Les static_assert ne comptent pas : ils vérifient, ils n'écrivent pas de cote"""
    texte = '\n'.join(code)
    debuts = [0]
    for ligne in code:
        debuts.append(debuts[-1] + len(ligne) + 1)

    def numero(pos):  # ligne (de 1) d'une position du texte
        bas, haut = 0, len(debuts) - 1
        while bas < haut - 1:
            milieu = (bas + haut) // 2
            if debuts[milieu] <= pos:
                bas = milieu
            else:
                haut = milieu
        return bas + 1

    geo = set()
    for m in ANCRE.finditer(texte):
        geo.add(numero(m.start()))
        if m.group().startswith(('Rect16', 'point_')):
            o = OUVRANTE.match(texte, m.end())
            if o:
                geo.update(range(numero(m.start()), numero(fermante(texte, o.start(1)) - 1) + 1))
    for m in DECLARATION.finditer(texte):
        if m.group(1) == 'size_t' or not nom_geometrique(m.group(2)):
            continue
        if m.group(3) == '=':
            fin = m.end()
            while fin < len(texte) and texte[fin] not in ';)}':  # « ) » : valeur par défaut d'un paramètre
                fin = fermante(texte, fin) if texte[fin] in '({[' else fin + 1
        else:
            fin = fermante(texte, m.end() - 1)
            corps = re.match(r'\s*(?:const\s*|noexcept\s*)*\{', texte[fin:])  # une fonction : son corps aussi
            if m.group(3) == '(' and corps:
                fin = fermante(texte, fin + corps.end() - 1)
        geo.update(range(numero(m.start()), numero(fin) + 1))
    for m in re.finditer(r'\bstatic_assert\s*\(', texte):
        geo.difference_update(range(numero(m.start()), numero(fermante(texte, m.end() - 1) - 1) + 1))
    return geo


def cotes(ligne):
    """Les entiers >= 3 d'une ligne de géométrie qui ne sont ni des comptes, ni des fractions, ni des tailles de tableau"""
    masque = list(ligne)

    def taire(a, b):
        masque[a:b] = ' ' * (b - a)

    for m in GABARITS.finditer(ligne):
        taire(m.start(), m.end())
    for m in POIDS.finditer(ligne):
        taire(m.group().index('{') + m.start(), m.end())
    for m in re.finditer(r'\)\s*\*\s*(?:style::)?(?:width|char_w)\s*\(', ligne):  # (h24() ? 5 : 8) * width(…) : des caractères
        profondeur, j = 0, m.start()
        while j >= 0 and (profondeur := profondeur + (ligne[j] == ')') - (ligne[j] == '(')) > 0:
            j -= 1
        taire(max(j, 0), m.start())
    for m in COMPTES.finditer(ligne):  # arguments directs <= 12 : nombres de colonnes, rangées, lignes
        fin, profondeur = fermante(ligne, m.end() - 1), 0
        for j in range(m.end(), fin):
            profondeur += ligne[j] in '({[' and 1 or (ligne[j] in ')}]' and -1 or 0)
            n = NOMBRE.match(ligne, j)
            if profondeur == 0 and n and n.start() == j and (j == 0 or not re.match(r"[\w.']", ligne[j - 1])) \
                    and valeur(n.group(1)) <= 12:
                taire(n.start(), n.end())
    texte, trouves = ''.join(masque), []
    for m in NOMBRE.finditer(texte):
        v = valeur(m.group(1))
        avant, apres = texte[:m.start()].rstrip(), texte[m.end():].lstrip()
        if v <= 2 or v > 480:
            continue  # plus grand que l'écran : hachage, durée, nombre fixe, pas une cote
        if (v <= 12 or v == 100) and (avant[-1:] in ('*', '/', '%') or apres[:1] in ('*', '/', '%')):
            continue
        if re.match(r'\*\s*(?:style::)?(?:width|char_w)\s*\(', apres):
            continue
        if re.search(r'(?:<<|>>|(?<![&|])[&|^])$', avant) or re.match(r'(?:<<|>>|[&|^](?![&|]))', apres):
            continue  # masque ou décalage de bits (clé d'un dessin gardé), pas une cote
        if re.search(r'(?:_ms\b|_ms\(\))\s*\)?\s*(?:[<>]=?|[!=]=|=)$', avant):
            continue  # une durée
        if avant.endswith('[') and apres.startswith(']'):
            continue
        trouves.append(m.group(1))
    return trouves


def appel_ancien(ligne, m):
    """draw_text( … appelé comme une ancienne primitive : ni méthode (c.draw_text), ni ui::, ni sa déclaration"""
    avant = ligne[:m.start()]
    if re.search(r'(?:\.|->|\bui::)\s*$', avant):
        return False
    return not re.search(r'\b(?:void|Rect16|bool|auto|int)\s+(?:\w+::)*$', avant)


def classes_ecran(texte):
    """[(position, nom, a_header, a_tabbar)] des classes dérivées de Screen ou de PageScreen"""
    trouvees = []
    for m in re.finditer(r'\b(?:class|struct)\s+(\w+)\b[^;{()]*?:\s*([^;{()]*)\{', texte):
        if not re.search(r'(?<![\w])(?:\w+::)*(?:Screen|PageScreen)\b(?!::)', m.group(2)):
            continue
        corps = texte[m.end():fermante(texte, m.end() - 1)]
        trouvees.append((m.start(), m.group(1), re.search(r'\bHeader\s+\w+\s*[;{=]', corps) is not None,
                         re.search(r'\bTabBar\s+\w+\s*[;{=]', corps) is not None))
    return trouvees


def analyser(nom, texte):
    """(écarts [(ligne, règle, détail)], {exception-ligne: n, exception-bloc: n}, erreurs de forme [(ligne, message)])"""
    code, notes = nettoyer(texte)
    brut = texte.split('\n')
    seules, en_bloc, blocs, erreurs = exceptions(notes)
    geo = lignes_geometrie(code)
    page = est_page(nom)
    ecarts = []
    for k, ligne in enumerate(code, 1):
        if k in seules:
            continue
        for m in C1_APPEL.finditer(ligne):
            ecarts.append((k, 'C1', m.group()))
        for m in C1_AUTRES.finditer(C1_APPEL.sub(' ', ligne)):
            ecarts.append((k, 'C1', m.group()))
        if k not in en_bloc:
            for m in C2_DISPLAY.finditer(ligne):
                ecarts.append((k, 'C2', m.group().rstrip('( ')))
            for m in C2_ANCIENNES.finditer(ligne):
                if appel_ancien(ligne, m):
                    ecarts.append((k, 'C2', m.group().rstrip('( ')))
            if k in geo and not ligne.lstrip().startswith('#'):
                trouves = cotes(ligne)
                if trouves:
                    ecarts.append((k, 'C3', ', '.join(trouves)))
        for m in C4_MESURE.finditer(ligne):
            ecarts.append((k, 'C4', re.sub(r'\s+', '', m.group())))
        for m in C4_POLICE.finditer(C4_MESURE.sub(' ', ligne)):
            ecarts.append((k, 'C4', m.group()))
        if page:
            inclus = ligne.lstrip().startswith('#') and re.match(r'\s*#\s*include\s*([<"])([^>"]*)', brut[k - 1])
            if inclus and not include_permis(inclus.group(1), inclus.group(2)):
                ecarts.append((k, 'C6', f'#include {inclus.group(2)}'))
            for m in C6_INTERDITS.finditer('' if inclus else ligne):  # un #include compte une fois
                if m.group() != 'static' or not re.search(r'\bconstexpr\b', ligne):
                    ecarts.append((k, 'C6', m.group()))
    texte_code = '\n'.join(code)
    for pos, classe, a_header, a_tabbar in classes_ecran(texte_code):
        k = texte_code.count('\n', 0, pos) + 1
        manque = [m for m, present in (('Header', a_header), ('TabBar', a_tabbar)) if not present]
        if manque and k not in seules:
            ecarts.append((k, 'C5', f'{classe} sans membre {" ni ".join(manque)}'))
    constructeurs = [(m.start(), m.group(1)) for m in re.finditer(r'\b(\w+)::\1\s*\(', texte_code)]
    constructeurs += [(p, c) for p, c, _, _ in classes_ecran(texte_code)]
    for m in re.finditer(r'(?:\(\s*this\s*,|\bTabBar\s*\([^()]*?,)\s*(TabBar::Tab::\w+)', texte_code):
        classe = max(((p, c) for p, c in constructeurs if p < m.start()), default=(0, '?'))[1]  # constructeur ou classe englobants
        k = texte_code.count('\n', 0, m.start(1)) + 1
        if classe not in RACINES_ONGLETS and k not in seules:
            ecarts.append((k, 'C5', f'{classe} : {m.group(1)} en dur (TabBar(this, section_tab()))'))
    ecarts.sort()
    return ecarts, {EXC_LIGNE: len(seules), EXC_BLOC: blocs}, erreurs


def include_permis(sorte, chemin):
    nom = chemin.rsplit('/', 1)[-1]
    if nom in C6_INCLUDES or re.fullmatch(r'page_\w+_od3d\.hpp', nom):
        return True
    return sorte == '<' and ('.' not in chemin and '/' not in chemin or chemin in C6_C_STD)


# ---- Fichiers, base, comparaison ----

def fichiers():
    """{chemin depuis la racine: texte} des .cpp et .hpp de src/gui/od3d hors du socle"""
    lus = {}
    for dossier, _, noms in os.walk(os.path.join(RACINE, DOSSIER)):
        for nom in noms:
            if nom.endswith(('.cpp', '.hpp')) and not est_socle(nom):
                chemin = os.path.join(dossier, nom)
                with open(chemin, encoding='utf-8') as f:
                    lus[os.path.relpath(chemin, RACINE).replace(os.sep, '/')] = f.read()
    return lus


def est_migre(chemin, texte):
    """Page (page_*_od3d.*) ou écran migré (screen_*_od3d.cpp qui contient PageScreen) : C1 à C4 à zéro"""
    if est_page(chemin.rsplit('/', 1)[-1]):
        return True
    return re.fullmatch(r'screen_\w+_od3d\.cpp', chemin.rsplit('/', 1)[-1]) is not None and \
        re.search(r'\bPageScreen\b', '\n'.join(nettoyer(texte)[0])) is not None


def mesurer(lus):
    """(comptes {(fichier, règle): n > 0}, écarts {fichier: [...]}, erreurs {fichier: [...]}, migrés {fichier})"""
    comptes, tous, erreurs, migres = {}, {}, {}, set()
    for chemin, texte in sorted(lus.items()):
        ecarts, exc, err = analyser(chemin.rsplit('/', 1)[-1], texte)
        tous[chemin] = ecarts
        if err:
            erreurs[chemin] = err
        if est_migre(chemin, texte):
            migres.add(chemin)
        for _, regle, _ in ecarts:
            comptes[(chemin, regle)] = comptes.get((chemin, regle), 0) + 1
        for regle, n in exc.items():
            if n:
                comptes[(chemin, regle)] = n
    return comptes, tous, erreurs, migres


def texte_base(comptes):
    lignes = ['# Contrôle de la feuille de style (utils/od3d/controle_style.py ecrire) : <fichier> <règle> <nombre>, trié.',
              '# Les nombres ne peuvent que baisser ; exception-ligne / exception-bloc : « // style: » et « // style-debut: » déclarés.']
    lignes += [f'{f} {r} {n}' for (f, r), n in sorted(comptes.items())]
    return '\n'.join(lignes) + '\n'


def lire_base(texte):
    base = {}
    for ligne in texte.splitlines():
        if ligne.strip() and not ligne.startswith('#'):
            f, r, n = ligne.split()
            base[(f, r)] = int(n)
    return base


def comparer(base, comptes, migres):
    """(hausses [(fichier, règle, base, actuel)], baisses [...]) ; C1 à C4 d'un écran migré ou d'une page valent 0
    quelle que soit la base"""
    hausses, baisses = [], []
    for cle in sorted(set(base) | set(comptes)):
        avant, apres = base.get(cle, 0), comptes.get(cle, 0)
        if cle[1] in A_ZERO and cle[0] in migres:
            avant = 0
        if apres > avant:
            hausses.append((*cle, avant, apres))
        elif apres < avant:
            baisses.append((*cle, avant, apres))
    return hausses, baisses


def lignes_ecarts(chemin, lus_ecarts, lus, regle=None):
    brut = lus[chemin].splitlines()
    for k, r, detail in lus_ecarts:
        if regle is None or r == regle:
            texte = brut[k - 1].strip() if k <= len(brut) else ''
            texte = texte if len(texte) <= 110 else texte[:107] + '...'
            yield f'{chemin}:{k}: {r}: [{detail}] {texte}'


# ---- Actions ----

def verifier():
    depart = time.monotonic()
    lus = fichiers()
    comptes, tous, erreurs, migres = mesurer(lus)
    chemin_base = os.path.join(RACINE, BASE)
    base = lire_base(open(chemin_base, encoding='utf-8').read()) if os.path.exists(chemin_base) else {}
    hausses, baisses = comparer(base, comptes, migres)
    echec = False
    for chemin, err in sorted(erreurs.items()):
        for k, message in err:
            print(f'::error file={chemin},line={k}::Marque d\'exception mal formée : {message}')
            print(f'{chemin}:{k}: marque mal formée : {message}')
        echec = True
    for chemin, regle, avant, apres in hausses:
        echec = True
        if regle in (EXC_LIGNE, EXC_BLOC):
            sorte = '« // style: »' if regle == EXC_LIGNE else 'bloc « // style-debut: »'
            print(f'::error file={chemin}::{apres - avant} exception(s) {sorte} de plus que la base ({avant} -> {apres})')
            print(f'{chemin}: {regle} {avant} -> {apres} : une exception nouvelle doit être inscrite dans la base, pour que la '
                  f'revue la voie : si elle est voulue, {COMMANDE} ecrire, puis commiter {BASE}')
            continue
        migre = regle in A_ZERO and chemin in migres
        print(f'::error file={chemin}::{regle} : {apres} écart(s) au lieu de {avant}{" (écran migré ou page : 0 hors exceptions)" if migre else ""}. '
              f'{QUOI_FAIRE[regle]}')
        print(f'\n{chemin} : {regle} {avant} -> {apres}' + (' (écran migré ou page : C1 à C4 à 0 hors exceptions déclarées)'
                                                            if migre else '') + ' ; les écarts de cette règle (le nouveau est parmi eux) :')
        for ligne in lignes_ecarts(chemin, tous.get(chemin, []), lus, regle):
            print('  ' + ligne)
        print(f'  -> {QUOI_FAIRE[regle]}')
        print(f'  Ne pas lancer « ecrire » pour faire passer une hausse : la base ne peut que baisser.')
    for chemin, regle, avant, apres in baisses:
        echec = True
        print(f'::error file={chemin}::{regle} {avant} -> {apres} : bravo, la base doit suivre : {COMMANDE} ecrire, puis commiter {BASE}')
    totaux = {r: sum(n for (f, rr), n in comptes.items() if rr == r) for r in REGLES + (EXC_LIGNE, EXC_BLOC)}
    print('Feuille de style : ' + ', '.join(f'{r} {n}' for r, n in totaux.items()) +
          f' ; {len(lus)} fichiers lus, {len(migres)} écran(s) migré(s) ou page(s), {time.monotonic() - depart:.2f} s')
    if echec:
        if baisses and not hausses and not erreurs:
            print(f'Seulement des baisses : {COMMANDE} ecrire, puis commiter {BASE}')
        sys.exit(1)
    print('Base à jour : aucun écart nouveau')


def ecrire():
    comptes, _, erreurs, migres = mesurer(fichiers())
    for chemin, err in sorted(erreurs.items()):
        for k, message in err:
            print(f'{chemin}:{k}: marque mal formée : {message}')
    if erreurs:
        sys.exit('Base non écrite : corriger d\'abord les marques d\'exception')
    with open(os.path.join(RACINE, BASE), 'w', encoding='utf-8') as f:
        f.write(texte_base(comptes))
    totaux = {r: sum(n for (_, rr), n in comptes.items() if rr == r) for r in REGLES + (EXC_LIGNE, EXC_BLOC)}
    print(f'{BASE} écrite : ' + ', '.join(f'{r} {n}' for r, n in totaux.items()))
    reste = sorted(f for f in migres if any(comptes.get((f, r)) for r in A_ZERO))
    if reste:
        print('Attention : écran(s) migré(s) ou page(s) avec C1 à C4 non nuls hors exceptions (verifier échouera) : ' + ', '.join(reste))


def lister(filtre=None):
    lus = fichiers()
    _, tous, erreurs, _ = mesurer(lus)
    for chemin in sorted(tous):
        if filtre and filtre not in chemin:
            continue
        for k, message in erreurs.get(chemin, []):
            print(f'{chemin}:{k}: marque mal formée : {message}')
        for ligne in lignes_ecarts(chemin, tous[chemin], lus):
            print(ligne)


# ---- Auto-test ----

def autotest():
    def regles(texte, nom='screen_essai_od3d.cpp'):
        ecarts, exc, err = analyser(nom, texte)
        return [r for _, r, _ in ecarts], exc, err

    def c3(ligne):
        return regles(ligne)[0].count('C3')

    # Lecture : commentaires, chaînes, séparateurs de chiffres, lignes gardées
    code, notes = nettoyer('a = "x // y"; // style: z\nb = \'"\'; /* 0xFFFFFF\n */ c = 30\'000; d = \'q\';\n')
    assert code == ['a = ""; ', "b = ''; ", "  c = 30'000; d = '';", ''], code
    assert notes[0] == ' style: z' and notes[1] == '', notes

    # C1 couleur : refusé, accepté, exception
    assert regles('Color c = Color::from_rgb(0x6E, 0x2A, 0x22);')[0] == ['C1']
    assert regles('const Color c = Color::from_raw(0x6E2A22);')[0] == ['C1']  # un écart, pas deux
    assert regles('display_fill(COLOR_BLACK); x = 0xA0B0C0;')[0] == ['C1', 'C1']
    assert regles('const Color &c = style::surface; uint32_t key = 0x1234; auto n = COLOR_NONE;')[0] == []
    assert regles('uint32_t crc = 0x04C11DB7;')[0] == []  # 8 chiffres : pas une couleur
    assert regles('x(COLOR_BLACK); // style: écran éteint')[0] == []
    assert regles('// style-debut: courbe\nf(COLOR_RED);\n// style-fin\n')[0] == ['C1']  # un bloc ne couvre pas C1

    # C2 dessin direct
    assert regles('display::fill_rect(r, c);\nrender_text_align(r, t, f, b, c, a);\nili9488_draw_bands(r, f, x);')[0] == ['C2'] * 3
    assert regles('draw_text(r, t, Font::small, a, b);')[0] == ['C2', 'C4']
    assert regles('od3d::draw_frame(r, a, b, c, 8, 0);\nreturn draw_spool(at, l, d, b);')[0] == ['C2', 'C2']
    assert regles('c.draw_text(r, t);\nui::draw_icon(c, at);\nvoid draw_text(Rect16 rect, Color fg);\nRect16 Button::draw_frame(Rect16 b);\n'
                  'display::buffer_pixel_size();')[0] == []
    assert regles('display::fill_rect(r, c); // style: noir de la veille')[0] == []
    r, exc, err = regles('void Curve::draw() { // style-debut: courbe du PA\n  display::draw_line(a, b, c);\n'
                         '  Rect16 r(4, 5, 60, 70);\n} // style-fin\nCOLOR_RED;\n')
    assert r == ['C1'] and exc == {EXC_LIGNE: 0, EXC_BLOC: 1} and not err, (r, exc, err)

    # C3 cote : refusé
    assert c3('constexpr Rect16 b = { 8, 222, 214, 50 };') == 1
    assert c3('return Rect16(style::margin + i * 157, style::top, 149, 122);') == 1
    assert c3('constexpr int16_t tile_x = 12;') == 1 and c3('constexpr uint8_t h_bar = 6;') == 1
    assert c3('static constexpr int16_t x0 = 30, y = 4;') == 1 and c3('const int16_t w = r.Width() - 12;') == 1
    assert c3('const int left = 10;') == 1 and c3('round(r, radius + 3);') == 1 and c3('Rect16 r { -40, 3, 4, 5 };') == 1
    assert c3('x = r.Left() + 6;') == 1 and c3('layout::inset(r, 4) + Rect16();') == 1  # inset n'est pas un compte
    assert c3('layout::column(layout::inset(Rect16(), 5), 3, i);') == 1  # 5 est une cote, 3 un compte
    assert c3('constexpr Rect16 keys[] = {\n  { 8, 46, 100, 40 },\n  { 8, 96, 100, 40 },\n};') == 2  # tableau sur 4 lignes
    assert c3('constexpr int16_t col_x(int i) {\n  return 8 + i * 157;\n}') == 1  # corps d'une fonction de géométrie
    assert c3('draw(Rect16(\n  r.Left(), 46,\n  4 * width(Font::small), 9));') == 2  # Rect16 sur 3 lignes
    # C3 : accepté (faux positifs du vrai code, plan §7.3)
    assert c3('Rect16 r(0, 1, 2, 2); x = r.Width() / 2 + r.Height() * 3 % 4;') == 0  # 0 1 2 ; fractions
    assert c3('Rect16::Width_t(14 * width(Font::special)); Rect16(x, y, 20 * style::char_w(f), h);') == 0  # caractères
    assert c3('std::array<Rect16, 64> rects; std::span<const Rect16, 3> s; Rect16 tab[16]; r = rects[5].Left();') == 0
    assert c3('layout::share(Rect16(), {2, 3, 2}, i); layout::cell(style::page, 3, 4, i); layout::note(3).Top();') == 0
    assert c3('w = r.Width() * percent / 100; y = r.Top() + ms / 1000;') == 0  # pourcentage, millièmes
    assert c3('uint32_t h = 2166136261u; Rect16 r(x, y, w, 4096);') == 0  # plus grand que l'écran : pas une cote
    assert c3('key = 1 | uint64_t(r.Top() & 0xff) << 8 | x << 48; ok = r.Top() > 3 && y;') == 1  # bits ; « 3 && » compte
    assert c3('return ticks_diff(ticks_ms(), origin_ms) < 300 ? r : Rect16();') == 0  # une durée
    assert c3('return (h24() ? 5 : 8) * width(Font::small); auto look = spool::Look { color, 100 }; f(r.Left());') == 0
    assert c3('void f(int16_t pad = 12) {\n  g(r.Top(), 4);\n  call(30);\n}') == 2  # le défaut et 4 ; pas « call(30) »
    assert c3('constexpr int16_t key = 52; constexpr int16_t col(int i) { return 12 + 56 * i; }') == 1
    assert c3('constexpr uint8_t lines_per_column = 5;') == 0 and c3('Rect16 r(x, 0b10, 02, 0b11);') == 1 and valeur("0x1F") == 31 and valeur("010") == 8
    assert c3('int16_t y = 108;') == 1 and c3('for (int16_t x = 40; x < r.Right(); x += 8) {}') == 1
    assert c3('constexpr uint32_t blink_ms = 500; constexpr uint8_t slot_count = 5; constexpr size_t name_size = 64;') == 0
    assert c3('constexpr int16_t hours = 24; const int width_chars = 3;') == 1  # « hours » n'est pas « h », « width_chars » l'est
    assert c3('static_assert(body(0).Bottom() + 6 == foot.Top()\n  && foot.Height() == 40);') == 0  # vérifie, n'écrit pas
    assert c3('Rect16 r(x, 46, 4.5f, 1e3); float k = 0.75f * r.Width();') == 1  # 46 seul : 4.5f, 1e3, 0.75f sont des réels
    assert c3('marlin_client::gcode("G1 X100 F3000"); w = r.Width();') == 0  # G-code : dans une chaîne
    assert c3('#define TILE 26 // Rect16') == 0 and c3('constexpr uint32_t wait_ms = 3\'000;') == 0
    assert c3('Rect16 r(8, 46, 100, 40); // style: aperçu plein écran') == 0
    assert c3('// style-debut: carte du plateau\nRect16 r(8, 46, 100, 40);\n// style-fin') == 0

    # C4 police
    assert regles('f(Font::small); g(Font::big);')[0] == ['C4', 'C4']
    assert regles('h = height(Font::normal);')[0] == ['C4']  # un écart, pas deux
    assert regles('f(style::font_body); w = 3 * style::char_w(style::font_title); h = style::line_h(style::font_hero);')[0] == []
    assert regles('f(Font::large); // style: chiffres du minuteur')[0] == []

    # C5 gabarit
    ecran = 'class ScreenA final : public Screen {\n  Header header;\n  TabBar tabs;\n};\nScreenA::ScreenA()\n  : tabs(this, {}) {}\n'
    assert regles(ecran.replace('{}', 'section_tab()'))[0] == []
    assert regles(ecran.replace('{}', 'TabBar::Tab::workshop'))[0] == ['C5']
    assert regles(ecran.replace('ScreenA', 'ScreenHome').replace('{}', 'TabBar::Tab::home'))[0] == []
    assert regles('class ScreenB : public ui::PageScreen {\n  Header header;\n};\nclass L : public BasicScreenMenu<A> {};\n'
                  'class P : public screen_t {};\nclass S : public ScreenMenu {};')[0] == ['C5']
    assert regles('class ScreenC final : public od3d::Screen { // style: carte plein écran pendant l\'impression\n  Header header;\n};')[0] == []

    # C6 page pure (seulement dans page_*_od3d.*, jamais dans le socle)
    page = 'page_essai_od3d.cpp'
    assert regles('#include "page_essai_od3d.hpp"\n#include "ui_od3d.hpp"\n#include <array>\n#include <img_resources.hpp>\n'
                  'static constexpr int k = 0;\nvoid draw(ui::Canvas &c, const M &m) { c.text(r, ui::tr(N_("Bed")), style::font_body, f); }',
                  page)[0] == []
    assert regles('#include <common/marlin_vars.hpp>\n#include "i18n.h"\nstatic int n;\nauto t = _("Bed");\nsnprintf(b, 8, "%d", v);\n'
                  'config_store().x; od3d_store().y; Screens::Access(); window_t *w; ticks_ms(); marlin_client::gcode("");',
                  page)[0] == ['C6'] * 11
    assert regles('#include <common/marlin_vars.hpp> // style: lecture seule, en attente du socle', page)[0] == []
    assert regles('#include <common/marlin_vars.hpp>\nstatic int n;', 'screen_essai_od3d.cpp')[0] == []
    assert est_socle('page_screen_od3d.cpp') and not est_page('page_screen_od3d.cpp') and est_page('page_home_od3d.hpp')
    assert est_socle('theme_table_od3d.inc') and est_socle('canvas_od3d.cpp') and not est_socle('widgets_od3d.cpp')

    # Marques d'exception
    _, exc, err = regles('a; // style: noir\nb; // style:\n// style-fin\n// style-debut: x\n// style-debut: y\n// style::screen est lu au dessin\n// style de Prusa\n')
    assert exc == {EXC_LIGNE: 1, EXC_BLOC: 0} and [k for k, _ in err] == [2, 3, 5, 4], (exc, err)

    # Base triée et stable ; comparaison ; écran migré
    comptes = {('b.cpp', 'C3'): 4, ('a.cpp', 'exception-bloc'): 1, ('a.cpp', 'C2'): 2}
    assert texte_base(comptes) == texte_base(dict(reversed(list(comptes.items()))))
    assert lire_base(texte_base(comptes)) == comptes and texte_base(comptes).splitlines()[2] == 'a.cpp C2 2'
    assert comparer(comptes, comptes, set()) == ([], [])
    assert comparer(comptes, {**comptes, ('b.cpp', 'C3'): 5}, set()) == ([('b.cpp', 'C3', 4, 5)], [])
    assert comparer(comptes, {**comptes, ('b.cpp', 'C3'): 3}, set()) == ([], [('b.cpp', 'C3', 4, 3)])
    assert comparer(comptes, {**comptes, ('c.cpp', 'C1'): 1}, set()) == ([('c.cpp', 'C1', 0, 1)], [])  # fichier nouveau
    assert comparer(comptes, comptes, {'a.cpp'}) == ([('a.cpp', 'C2', 0, 2)], [])  # migré : C2 à 0 quelle que soit la base
    assert est_migre('src/gui/od3d/screen_x_od3d.cpp', 'class X : public ui::PageScreen {};') and est_migre('a/page_x_od3d.hpp', '')
    assert not est_migre('src/gui/od3d/screen_x_od3d.cpp', '// PageScreen plus tard') and not est_migre('a/page_screen_od3d.cpp', 'PageScreen')

    # Écran migré ou page : C1 à C4 à zéro hors exceptions, même si la base les contient
    def hausses_a_zero(corps, nom='screen_essai_od3d.cpp'):
        texte = ('class ScreenEssai : public ui::PageScreen {};\n' if nom.startswith('screen_') else '') + corps
        comptes = {}
        for _, r, _ in analyser(nom, texte)[0]:
            comptes[(nom, r)] = comptes.get((nom, r), 0) + 1
        return [r for _, r, _, _ in comparer(comptes, comptes, {nom} if est_migre(nom, texte) else set())[0]]  # base = l'état

    assert hausses_a_zero('f(COLOR_RED);') == ['C1'] and hausses_a_zero('f(COLOR_RED); // style: teinte de bobine') == []
    assert hausses_a_zero('display::fill_rect(r, c);') == ['C2']
    assert hausses_a_zero('// style-debut: courbe du PA\ndisplay::fill_rect(r, c);\n// style-fin') == []
    assert hausses_a_zero('Rect16 r(8, 46, 100, 40);') == ['C3']
    assert hausses_a_zero('// style-debut: carte du plateau\nRect16 r(8, 46, 100, 40);\n// style-fin') == []
    assert hausses_a_zero('f(Font::small);') == ['C4'] and hausses_a_zero('f(Font::small); // style: chiffres du minuteur') == []
    assert hausses_a_zero('// style-debut: courbe\nf(Font::small, COLOR_RED);\n// style-fin') == ['C1', 'C4']  # le bloc ne couvre ni C1 ni C4
    assert hausses_a_zero('Rect16 r(8, 46, 100, 40);', 'page_essai_od3d.cpp') == ['C3']
    assert hausses_a_zero('f(COLOR_RED); // style: aperçu du thème', 'page_essai_od3d.hpp') == []
    assert hausses_a_zero('Rect16 r(8, 46, 100, 40); f(Font::small, COLOR_RED); display::fill_rect(r, c);', 'widgets_od3d.cpp') == []  # non migré : la base
    assert hausses_a_zero('class ScreenB : public ui::PageScreen {};') == []  # C5 : la base suffit (pas de zéro imposé)
    print('controle_style : auto-test OK')


def main():
    action = sys.argv[1] if len(sys.argv) > 1 else ''
    if action in ('autotest', '--test'):
        return autotest()
    if action == 'verifier':
        return verifier()
    if action == 'ecrire':
        return ecrire()
    if action == 'lister':
        return lister(sys.argv[2] if len(sys.argv) > 2 else None)
    sys.exit(__doc__)


if __name__ == '__main__':
    main()
