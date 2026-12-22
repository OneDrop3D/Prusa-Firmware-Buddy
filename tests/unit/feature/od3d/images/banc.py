#!/usr/bin/env python3
"""Banc des images de la clé USB : compile banc_cle.cpp avec le vrai code d'un dossier de travail, puis le lance.

    python3 banc.py <dossier de travail> [--md] [fichiers=5,40,200] [tas=56,44,30]

--controle : l'essai strict (échoue si un verrou n'est pas rendu, si l'interface lit la clé…). --brut : aussi les lignes de banc_cle (octets compris). Sans --md : un tableau lisible. --md : le même en Markdown (images/MESURES.md). Seuls les fichiers changés sont recompilés
(obj-cle-<dossier>). BANC_USB_DEMANDE_US et BANC_USB_SECTEUR_US changent le modèle de la clé (hote.hpp).
Les G-codes modèles : fabriqués avec les blocs et les images des fichiers PrusaSlicer du dépôt ; BANC_MODELES=<dossier> en
donne d'autres (outils/cle-fichiers : un vrai .gcode texte de PrusaSlicer 3)."""
import concurrent.futures as cf, glob, os, re, struct, subprocess, sys

W = os.path.expanduser("~/.cache/od3d-fw-22-12")
ICI = os.path.dirname(os.path.abspath(__file__))
WT = os.path.abspath(sys.argv[1]) if os.path.isdir(sys.argv[1]) else f"{W}/{sys.argv[1]}"  # wt-I1 tout court aussi
SORTIE = f"{W}/obj-cle-{os.path.basename(WT)}" + ("" if ICI.startswith(WT + "/") else "-banc-" + os.path.basename(ICI.split("/tests/unit")[0]))  # deux bancs en même temps ne se gênent pas
OPTIONS = f"{W}/build-tests"  # options générées et mbedTLS déjà compilée (configurer.sh, tous-les-tests.sh)
FATFS, LFS = "lib/Middlewares/Third_Party/FatFs/src", "lib/Middlewares/Third_Party/littlefs"

SOURCES = f"""
src/buddy/filesystem_fatfs.cpp src/buddy/filesystem_littlefs.cpp src/buddy/filesystem_littlefs_posix.cpp src/buddy/usbh_diskio.cpp
{FATFS}/ff.c {FATFS}/ffsystem.c {FATFS}/ffunicode.c {FATFS}/diskio.c {FATFS}/ff_gen_drv.c {LFS}/lfs.c {LFS}/lfs_util.c
lib/libsysbase/dirent.c lib/libsysbase/iosupport.c lib/libsysbase/handle_manager.c
src/common/directory.cpp src/common/filename_type.cpp src/common/lfn.cpp src/common/stat_retry.cpp src/common/filepath_operation.cpp
src/transfers/transfer_file_check.cpp src/gui/file_sort.cpp src/gui/lazyfilelist.cpp src/gui/qoi_decoder.cpp
src/common/gcode/gcode_buffer.cpp src/common/gcode/gcode_reader_any.cpp src/common/gcode/gcode_reader_binary.cpp
src/common/gcode/gcode_reader_interface.cpp src/common/gcode/gcode_reader_plaintext.cpp src/common/gcode/meatpack.cpp
src/common/crc32.cpp src/common/e2ee/e2ee.cpp src/common/e2ee/key.cpp src/common/e2ee/sha256_multiuse.cpp
src/common/e2ee/movable_aes_context.cpp src/common/e2ee/decryptor.cpp src/common/e2ee/utils.cpp src/common/e2ee/hmac.cpp
src/common/crash_dump/secret.cpp lib/heatshrink/heatshrink_decoder.c
src/common/utils/color.cpp src/common/str_utils.cpp src/lang/string_view_utf8.cpp src/feature/od3d/spool_assign_math_od3d.cpp src/guiapi/src/Rect16.cpp
src/gui/od3d/print_info_od3d.cpp src/gui/od3d/thumbnail_od3d.cpp src/gui/od3d/thumb_store_od3d.cpp src/gui/od3d/theme_od3d.cpp
""".split()

INCLUDES = [f"{ICI}/hote", ICI] + [f"{WT}/{d}" for d in """
. tests/stubs/global tests/unit/tests_include tests/stubs/host lib lib/libsysbase src src/common src/common/utils src/common/gcode src/gui
src/guiapi/include src/lang src/transfers include include/usb_host lib/heatshrink lib/magic_enum/include/magic_enum src/module/utils/bsod lib/SG14
lib/Middlewares/Third_Party/FatFs/src lib/Middlewares/Third_Party/littlefs lib/Middlewares/Third_Party/mbedtls/include lib/Middlewares/Third_Party/mbedtls/include/mbedtls
lib/libbgcode/src/LibBGCode lib/libbgcode/src src/freertos/include src/module/raii/include src/module/utils/buddy_utils
src/module/random/random/include src/module/random/random_sw/include src/module/utils/byte_utils/include src/module/coding/base64/include
tests/unit/mock/logging/include tests/stubs""".split()] + [f"{OPTIONS}/include", f"{OPTIONS}/lib/libbgcode"]

# CORE One (type 7) : LittleFS y a des tampons de 512 octets
DEFINES = ["-DBOARD=BOARD_XBUDDY", "-DPRINTER_TYPE=7", "-DPRINTER_VERSION=1", "-DPRINTER_SUBVERSION=0", "-DPRINTER_CODE=31", "-DUNITTESTS",
           "-DLFS_NO_DEBUG", "-DLFS_NO_WARN", "-DLFS_NO_ERROR", "-DLFS_NO_ASSERT", "-U__weak", "-D__weak=__attribute__((weak))", "-DLFS_THREADSAFE", '-DLibBGCode_VERSION="banc"', "-DREENTRANT_SYSCALLS_PROVIDED", "-Ddup=banc_dup", "-Ddup2=banc_dup2",
           f'-DMBEDTLS_CONFIG_FILE="{WT}/include/mbedtls/cipher_config_ece.h"']


def tailles_arm():
    """Tailles des blocs du tas sur la carte, lues dans son ELF (build-arm) ; celles du 22/12 sinon"""
    noms = {"DirCache": 5152, "InfoCache": 2180, "Recording": 576, "Background": 140}
    return [f"-DARM_{n.upper()}={v}" for n, v in noms.items()]


if "enum class Prep" in open(f"{WT}/src/gui/od3d/perf_od3d.hpp").read():
    DEFINES.append("-DBANC_NOTE_PREP")
NOUVEAU = os.path.exists(f"{WT}/src/gui/od3d/thumb_prep_od3d.cpp")  # banc_apres.cpp : la liste et les images préparées d'avance
if NOUVEAU:
    SOURCES += """src/buddy/usb_ahead_od3d.cpp src/gui/od3d/file_list_od3d.cpp src/gui/od3d/folder_page_od3d.cpp src/gui/od3d/thumb_prep_od3d.cpp src/gui/od3d/thumb_source_od3d.cpp
        src/gui/od3d/thumb_reduce_od3d.cpp src/transfers/monitor.cpp src/transfers/changed_path.cpp""".split()
    SOURCES = [f for f in SOURCES if not re.search("thumbnail_od3d|theme_od3d", f)]
    INCLUDES[:0] = [f"{ICI}/hote_apres", f"{WT}/src/gui/od3d"]
    store, prep = (open(f"{WT}/src/gui/od3d/{f}").read() for f in ("thumb_store_od3d.hpp", "thumb_prep_od3d.hpp"))
    # la taille du fichier dans la clé d'une image (CONTRAT.md, 15) : selon l'avancement de la branche
    DEFINES += ["-DCLE(p,t,s)=thumb_store::key(p,t,s)" if re.search(r"key\(const char \*path, uint32_t time, uint32_t", store) else "-DCLE(p,t,s)=thumb_store::key(p,t)",
                "-DWANT(f)=thumb_prep::Want{f.path.c_str(),f.time,f.size,f.taille}" if re.search(r"uint32_t (time, bytes|size);", prep) else "-DWANT(f)=thumb_prep::Want{f.path.c_str(),f.time,f.taille}"]


def compile_un(source):
    chemin = source if source.startswith("/") else f"{WT}/{source}"
    objet = f"{SORTIE}/{source.strip('/').replace('/', '__')}.o"
    if chemin.endswith("/thumb_prep_od3d.cpp"):  # son static_assert compte les octets de la carte (32 bits), pas du Mac
        copie = f"{SORTIE}/thumb_prep_od3d.cpp"
        texte = "\n".join("" if l.lstrip().startswith("static_assert(alignof(FileWork)") else l for l in open(chemin).read().split("\n"))
        if not os.path.exists(copie) or open(copie).read() != texte:
            open(copie, "w").write(texte)
        chemin = copie
    langue = ["c++", "-std=gnu++23", "-include", f"{ICI}/hote/avant.hpp"] if chemin.endswith(".cpp") else ["cc", "-std=gnu17", "-include", "stdlib.h"]
    commande = [*langue, "-O1", "-g", "-w", "-fms-extensions", *DEFINES, *tailles_arm(), *(f"-I{i}" for i in INCLUDES), "-MMD", "-MF", objet + ".d", "-c", chemin, "-o", objet]
    try:
        date = os.path.getmtime(objet)
        deps = re.sub(r"\\\n", " ", open(objet + ".d").read()).split(":", 1)[1]
        deps = [d.replace("\\ ", " ") for d in re.findall(r"(?:\\ |\S)+", deps)]
        if all(os.path.getmtime(d) < date for d in [*deps, os.path.abspath(__file__)]):
            return objet, ""
    except (OSError, IndexError):
        pass
    r = subprocess.run(["nice", *commande], capture_output=True, text=True)
    return objet, "" if r.returncode == 0 else f"{source}\n" + "\n".join(l for l in r.stderr.splitlines() if "error" in l or "note:" in l)[:3000]


def compile_tout():
    os.makedirs(SORTIE, exist_ok=True)
    toutes = [*SOURCES, f"{ICI}/hote.cpp", f"{ICI}/{'banc_apres' if NOUVEAU else 'banc_cle'}.cpp", *(os.path.relpath(p, WT) for p in glob.glob(f"{WT}/lib/libbgcode/src/LibBGCode/core/*.cpp")
              + glob.glob(f"{WT}/src/module/coding/base64/src/*.cpp") + glob.glob(f"{WT}/src/module/random/random_sw/*.cpp"))]
    with cf.ThreadPoolExecutor(6) as ex:
        faits = list(ex.map(compile_un, toutes))
    if erreurs := [e for _, e in faits if e]:
        sys.exit("\n\n".join(erreurs))
    exe = f"{SORTIE}/banc"
    r = subprocess.run(["c++", "-Wl,-dead_strip", "-o", exe, *(o for o, _ in faits), f"{OPTIONS}/lib/Middlewares/Third_Party/libmbedTLS.a"], capture_output=True, text=True)
    if r.returncode:
        sys.exit(r.stderr[:6000])
    return exe


def modeles():
    """Des .bgcode comme PrusaSlicer les écrit (mêmes blocs, même ordre), d'images légères et lourdes, prises dans les
    fichiers du dépôt. Le G-code lui-même (jamais lu ici) est du remplissage."""
    import base64
    dossier = f"{SORTIE}/modeles"
    os.makedirs(dossier, exist_ok=True)
    for vieux in glob.glob(dossier + "/*"):
        os.remove(vieux)
    lecteur = f"{WT}/tests/unit/common/gcode/reader"
    b = open(f"{lecteur}/test_encrypted_gcode_encrypted_before_identity.bgcode", "rb").read()  # vraies images de PrusaSlicer : 35, 59 et 62 Ko
    blocs, p = [], 10
    while struct.unpack("<H", b[p:p + 2])[0] in (0, 2, 3, 4, 5):
        genre, compression, taille = struct.unpack("<HHI", b[p:p + 8])
        tete = 8
        if compression:
            taille, tete = struct.unpack("<I", b[p + 8:p + 12])[0], 12
        fin = p + tete + (6 if genre == 5 else 2) + taille + 4
        blocs.append((genre, b[p:fin]))
        p = fin
    stylo = open(f"{lecteur}/od3d_stylo_vignettes.gcode").read()  # image simple : 6,5 Ko
    simple = base64.b64decode("".join(l[2:] for l in re.search(r"; thumbnail_QOI begin 313x173 \d+\n(.*?); thumbnail_QOI end", stylo, re.S)[1].splitlines()))

    def vers(nom, image, corps):
        with open(f"{dossier}/{nom}.bgcode", "wb") as f:
            f.write(b[:10])
            for genre, bloc in blocs:
                if image and genre == 5 and struct.unpack("<HHH", bloc[8:14]) == (2, 313, 173):
                    bloc = struct.pack("<HHIHHH", 5, 0, len(image), 2, 313, 173) + image + b"\0\0\0\0"
                f.write(bloc)
            f.write(struct.pack("<HHIH", 1, 0, corps, 0) + b"G1 X1\n" * (corps // 6 + 1))
    vers("a-lourde", None, 600_000)
    vers("b-legere", simple, 900_000)
    vers("c-lourde", None, 1_500_000)
    vers("d-legere", simple, 300_000)
    return dossier


def table_par_n(table, n):
    """Les gestes faits avec n fichiers, dans l'ordre (5 fichiers : un geste de moins)"""
    return [g for g in table if n in table[g]]


def controle(exe, dossier, tailles, tas):
    """Essai strict : un verrou pas rendu, une lecture de la clé par l'interface, un écran bleu ou une page jamais complète le
    font échouer. Aussi l'onglet ouvert dès le branchement, un départ et un fichier reçu à 60 moments de la préparation."""
    modes = {"calme": [], "onglet aussitôt": ["BANC_IMPATIENT"], "départ": ["BANC_ARRET"], "fichier reçu": ["BANC_ARRET", "BANC_ENVOI"], "96 gardés": ["BANC_PLEIN"]}
    cas = [(m, n, e, t) for m in modes for t in tas for e in "01" for n in tailles]

    def lance(c):
        env = dict(os.environ, BANC_STRICT="1", **{v: "1" for v in modes[c[0]]})
        r = subprocess.run([exe, dossier, c[1], c[2], c[3]], capture_output=True, text=True, env=env)
        lignes = [l.split("|") for l in r.stdout.splitlines() if "|" in l]
        # sous 24 Ko libres, rien n'est préparé avant qu'un écran le demande : c'est voulu (réserve de 16 Ko)
        manque = [l[0] for l in lignes if l[2] == "0" and (int(c[3]) >= 24 or "prêt" not in l[0])]
        fige = max([int(l[3]) for l in lignes] + [int(x) for x in re.findall(r"figée (\d+)", r.stdout)] + [0])
        return "" if r.returncode == 0 and not manque else (r.stdout.splitlines() or ["?"])[-1] if r.returncode else f"images jamais là : {manque}", fige
    with cf.ThreadPoolExecutor(4) as ex:
        faits = list(ex.map(lance, cas))
    for m in modes:
        les = [(c, f) for c, f in zip(cas, faits) if c[0] == m]
        rates = [f"    {c[1]} fichiers, {'usée' if c[2] == '1' else 'neuve'}, {c[3]} Ko : {f[0]}" for c, f in les if f[0]]
        print(f"{m:16} {len(les) - len(rates)}/{len(les)} bons, interface figée {max(f[1] for _, f in les)} ms au pire")
        print("\n".join(rates)) if rates else None
    sys.exit(any(f[0] for f in faits))


def main():
    choix = dict(a.split("=") for a in sys.argv[2:] if "=" in a)
    tailles, tas = choix.get("fichiers", "5,40,200").split(","), choix.get("tas", "56,44,30").split(",")
    exe, dossier = compile_tout(), os.environ.get("BANC_MODELES") or modeles()
    if "--controle" in sys.argv:
        controle(exe, dossier, tailles, tas)
    cas = [(e, t, n) for e in "01" for t in tas for n in tailles]
    with cf.ThreadPoolExecutor(4) as ex:
        sorties = list(ex.map(lambda c: subprocess.run([exe, dossier, c[2], c[0], c[1]], capture_output=True, text=True), cas))
    gestes = {}
    for (e, t, n), r in zip(cas, sorties):
        if r.returncode:
            sys.exit(f"{n} fichiers, effacée {e}, {t} Ko : {r.stdout[-400:]} {r.stderr[-400:]} ({r.returncode})")
        for ligne in r.stdout.splitlines():
            if "--brut" in sys.argv:
                print(f"{n}|{e}|{t}|{ligne}")
            g, *v = ligne.split("|")
            gestes.setdefault((e, t), {}).setdefault(g, {})[n] = [int(x) for x in v]
    md = "--md" in sys.argv
    for (e, t), table in gestes.items():
        titre = f"{'Clé où 300 fichiers ont été effacés' if e == '1' else 'Clé neuve'}, {t} Ko de tas libres"
        print(f"\n{'### ' if md else ''}{titre}\n")
        if md:
            print("| Geste | " + " | ".join(f"{n} fichiers" for n in tailles) + " |\n|---|" + "---|" * len(tailles))
        for g in table_par_n(table, tailles[-1]):
            par_n = table[g]
            cases = []
            for n in tailles:
                if n not in par_n:
                    cases.append("-")
                    continue
                noms, images, fige, dem, sec, seules, lue, ecrite, effaces, gardees, ecriture = par_n[n]
                if g.startswith("repos"):
                    cases.append(f"{images / 1000:.0f} s · {dem} dem. · {gardees} gardées ({effaces} blocs effacés, écriture {ecriture} ms au plus)")
                else:
                    cases.append(f"{noms} / **{images}** ms · figé {fige} · {dem} dem. ({seules} seules), {sec} sect.")
            print(f"| {g} | " + " | ".join(cases) + " |" if md else f"{g:42} " + " | ".join(f"{c.replace('**', ''):66}" for c in cases))


main()
