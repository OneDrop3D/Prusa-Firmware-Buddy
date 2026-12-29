/// @file
/// OneDrop3D (lot UI-0, AUDIT_UI.md §6) : mesure de l'interface sur la machine. Chaque dessin de l'écran
/// (Screens::Draw) laisse une ligne dans un anneau en RAM : durée (compteur de cycles DWT), octets SPI, fenêtres et
/// attente du DMA (compteurs du pilote ili9488), latence depuis l'entrée (molette ou toucher) qui l'a demandé, lectures
/// et octets de l'illustration du thème, et si l'écran entier a été repeint (changement de page). Les
/// dessins sans entrée qui se suivent sur le même écran (animations) sont cumulés dans une ligne, une minute au plus.
/// M2010 ajoute l'anneau à /usb/OD3D_UI.CSV puis le vide ; utils/od3d/decode_ui_csv.py nomme les écrans avec l'ELF de
/// la CI (artefact elf-pile). L'écran est l'adresse de sa fonction de création (ScreenFactory::Screen<T>, une par
/// type) : les vtables des menus sont fusionnées par l'éditeur de liens (une vingtaine à la même adresse dans l'ELF
/// de integ-35). Un dialogue au-dessus est l'adresse de sa vtable. Partie pure (cumul des lignes) testée seule.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace od3d::perf {

/// Compteurs du pilote de l'écran, cumulés depuis le démarrage (fil de l'interface seulement)
struct Counters {
    uint32_t bytes = 0; ///< octets envoyés sur le SPI (pixels et paramètres des commandes)
    uint32_t windows = 0; ///< fenêtres ouvertes (CASET)
    uint32_t dma_cycles = 0; ///< cycles passés à attendre la fin d'un envoi DMA
    uint32_t res_cycles = 0; ///< cycles passés à chercher et lire les icônes dans /system/res/qoi.data (display_ex.cpp)
    uint32_t res_reads = 0; ///< lectures des icônes
};
extern Counters counters;

/// Compteur de cycles du processeur (DWT->CYCCNT)
uint32_t cycles();

/// Les µs de c cycles du processeur
uint32_t cycles_to_us(uint32_t c);

enum class Cause : uint8_t {
    none, ///< animation, LOOP, invalidation sans entrée
    knob,
    touch,
    usb, ///< lecture de la clé par l'onglet Imprimer (Step), pas un dessin
    heap, ///< tas libre à l'ouverture de la grille des fichiers
    bench, ///< série de dessins de la page d'essai de l'affichage (note_bench)
};

/// Demandes à la clé USB (USBH_read), cumulées depuis le démarrage, toutes tâches confondues (AUDIT_PERF_IMPRIMER.md)
struct Usb {
    uint32_t commands = 0; ///< demandes envoyées à la clé
    uint32_t sectors = 0; ///< secteurs lus (512 octets)
    uint32_t us = 0; ///< temps passé à attendre la clé [µs]
    uint32_t split = 0; ///< demandes d'un secteur dues à un tampon décalé (une seule demande aurait suffi)
};
extern Usb usb;

inline Usb operator-(const Usb &a, const Usb &b) {
    return { a.commands - b.commands, a.sectors - b.sectors, a.us - b.us, a.split - b.split };
}

/// Étapes de l'onglet Imprimer : colonne screen des lignes « u » (plus 256 × les demandes d'un secteur de split)
enum class Step : uint8_t {
    heap = 0, ///< ligne « h » : tas libre à l'ouverture de la grille
    folder = 1, ///< lecture du dossier
    card = 2, ///< plus écrite (22/12) : une carte lue par l'interface
    page = 3, ///< page complète : de son affichage à sa dernière vignette
    preview = 4, ///< « Avant l'impression » : métadonnées et nom, avant son premier dessin
    preview_image = 5, ///< plus écrite (22/12)
    stored = 6, ///< images de la page cherchées et dessinées depuis la flash externe (Thumb), une ligne par page
    store_write = 7, ///< vignette écrite en flash externe, sur la tâche de fond (n'arrête pas l'interface)
    ahead = 8, ///< images d'un fichier préparées par la tâche de fond (thumb_prep, toutes ses tranches)
    shown = 9, ///< onglet ouvert : de la création de la grille à la fin de son premier dessin (noms à l'écran)
    stall = 10, ///< en quittant la grille : la plus longue attente entre deux tours de la boucle depuis la page complète
    home_images = 11, ///< note_images : l'accueil
    preview_images = 12, ///< « Avant l'impression »
    print_images = 13, ///< écran Impression
};

/// Ce que devient l'image d'un fichier préparée d'avance (note_prep), compté depuis le démarrage : pourquoi une image manque
enum class Prep : uint8_t {
    kept, ///< gardée en flash externe
    no_image, ///< le G-code n'a pas de vignette
    no_heap, ///< pas de place au tas : nouvel essai plus tard
    refused, ///< la flash externe n'en veut pas (pleine, erreur d'écriture)
    unreadable, ///< fichier illisible, clé retirée
    stopped, ///< arrêtée en route (impression, envoi, liste changée)
    _count
};

/// Tour de la boucle de l'interface (gui_loop) : retient la plus longue attente entre deux tours (l'interface ne
/// répondait ni à la molette ni au doigt pendant ce temps)
void loop_tick();

/// La plus longue attente entre deux tours de la boucle depuis l'appel précédent [µs] ; repart de zéro
uint32_t take_longest_gap_us();

/// Relevé de l'écran tactile (Touchscreen_Base::update, T169b) : retient le plus long écart entre deux relevés, écrit
/// par dump() (un toucher court posé et levé dans un tel écart n'était pas vu)
void touch_read();

/// Contact rejeté par le filtre anti-parasites de Prusa (trop court) : le tactile est coupé 5 s ensuite (T169d)
void touch_ghost();

/// Une ligne de l'anneau : un dessin, ou plusieurs dessins sans entrée cumulés
struct Row {
    uint32_t t_ms; ///< début du premier dessin (ticks_ms)
    uint32_t screen; ///< fonction de création de l'écran, ou vtable du dialogue du dessus
    uint32_t draw_us;
    uint32_t bytes;
    uint32_t dma_wait_us;
    uint16_t windows;
    uint16_t span_ms; ///< du début du premier dessin à la fin du dernier
    uint16_t input_10us; ///< entrée → fin du dessin, en 10 µs (655 ms au plus) ; 0 sans entrée
    uint8_t draws;
    Cause cause;
    uint32_t art_bytes = 0; ///< octets de l'illustration du thème lus dans la flash externe
    uint16_t art_reads = 0; ///< lectures de l'illustration (theme_od3d.hpp, Reads)
    bool whole = false; ///< un écran entier repeint (changement de page) : la ligne à regarder pour la vitesse
    uint16_t res_reads = 0; ///< lectures des icônes (09/12 : les 0,45 s des pages sans illustration)
    uint32_t res_us = 0; ///< temps passé à chercher et lire les icônes
};

inline constexpr uint32_t merge_max_ms = 60000; ///< une ligne d'animation couvre une minute au plus

/// Ajoute next (fin à end_ms) à last si ce sont deux dessins sans entrée du même écran, dans la même minute et sous
/// 255 dessins ; sinon false, et next prend une nouvelle ligne
inline bool merge(Row &last, const Row &next, uint32_t end_ms) {
    if (last.cause != Cause::none || next.cause != Cause::none || last.screen != next.screen || last.draws == UINT8_MAX
        || end_ms - last.t_ms > merge_max_ms) {
        return false;
    }
    last.draw_us += next.draw_us;
    last.bytes += next.bytes;
    last.dma_wait_us += next.dma_wait_us;
    last.windows = uint16_t(std::min<uint32_t>(uint32_t(last.windows) + next.windows, UINT16_MAX));
    last.span_ms = uint16_t(end_ms - last.t_ms);
    last.art_bytes += next.art_bytes;
    last.art_reads = uint16_t(std::min<uint32_t>(uint32_t(last.art_reads) + next.art_reads, UINT16_MAX));
    last.whole = last.whole || next.whole;
    last.res_reads = uint16_t(std::min<uint32_t>(uint32_t(last.res_reads) + next.res_reads, UINT16_MAX));
    last.res_us += next.res_us;
    ++last.draws;
    return true;
}

/// Ajoute la tranche piece à row si c'est la même étape commencée au même moment (une carte lue en plusieurs tranches), ou une
/// autre lecture d'avance de la même minute (elles chassaient toutes les autres lignes de l'anneau) :
/// travail, octets, demandes et attente s'additionnent ; la plus longue tranche (input_10us) et la fin (span_ms) sont
/// gardées. false si row est une autre ligne
inline bool merge_step(Row &row, const Row &piece) {
    if (row.cause != Cause::usb || piece.cause != Cause::usb || (row.screen & 0xff) != (piece.screen & 0xff) || row.draws == UINT8_MAX) {
        return false;
    }
    const uint32_t span_ms = piece.t_ms + piece.span_ms - row.t_ms; // de sa première tranche à la fin de celle-ci
    if (row.t_ms != piece.t_ms && ((piece.screen & 0xff) != uint32_t(Step::ahead) || span_ms > merge_max_ms)) {
        return false;
    }
    row.screen = (row.screen & 0xff) | (((row.screen >> 8) + (piece.screen >> 8)) << 8);
    row.draw_us += piece.draw_us;
    row.bytes += piece.bytes;
    row.dma_wait_us += piece.dma_wait_us;
    row.windows = uint16_t(std::min<uint32_t>(uint32_t(row.windows) + piece.windows, UINT16_MAX));
    row.span_ms = std::max(row.span_ms, uint16_t(span_ms));
    row.input_10us = std::max(row.input_10us, piece.input_10us);
    ++row.draws;
    return true;
}

/// Une tranche de l'étape step commencée à start_ms : us de travail (l'écran ne répondait pas), delta lu sur la clé.
/// Ajoutée à la ligne de son étape si elle est parmi les dernières de l'anneau, sinon une ligne « u » de plus
void note(Step step, uint32_t start_ms, uint32_t us, const Usb &delta);

/// Page complète, noms et images à l'écran : une ligne « u » par affichage, à appeler une fois par l'écran quand plus aucune
/// image n'est attendue. page : Step::page (grille), home_images, preview_images ou print_images ; shown_ms : ticks_ms() quand
/// l'écran a commencé cette page (sa création, ou la rangée tournée). La ligne part de l'entrée qui l'a demandée (molette,
/// toucher) : span_ms = du geste aux images, draw_us = du geste à shown_ms, input_ms = la plus longue attente entre deux
/// tours de la boucle depuis le geste, demandes et octets = lus sur la clé depuis le geste, toutes tâches confondues
void note_images(Step page, uint32_t shown_ms);

/// Compte ce que devient une image préparée (fil de l'interface) ; écrit par dump()
void note_prep(Prep what);

/// Ligne « h » : tas libre à l'ouverture de la grille, avant et après ses blocs ; caches : bits 1 fenêtre du dossier,
/// 2 métadonnées, 4 vignettes (thumbs_kb Ko de place)
void note_heap(uint32_t free_before, uint32_t free_after, uint8_t caches, uint8_t thumbs_kb);

/// Une série de dessins complets de la même page (page d'essai de l'affichage, screen_demo_od3d.hpp, T101)
struct Bench {
    uint32_t start_ms;
    uint8_t page; ///< 1 à 7
    uint8_t draws;
    uint32_t min_us, median_us, max_us; ///< durée d'un dessin complet
    uint32_t median_wait_us; ///< attente de la fin des envois DMA (médiane) : le reste est le calcul des bandes
    uint16_t windows; ///< fenêtres d'écran du dernier dessin
    uint16_t frame; ///< octets du Frame du dernier dessin (0 : pas de place au tas, chemins lents)
    uint32_t heap_free; ///< tas libre à la fin
};

/// Ligne « b » : screen = page, draws, draw_us = médiane, art_bytes = minimum, res_us = maximum, dma_wait_us = attente
/// médiane, windows, res_reads = octets du Frame, bytes = tas libre (dump() l'écrit dans l'en-tête)
void note_bench(const Bench &b);

/// Entrée reçue (molette ou toucher) : la latence court jusqu'à la fin du prochain dessin
void input(Cause cause);

/// Entrées reçues depuis le démarrage : une animation qui en voit une de plus se termine aussitôt
uint32_t inputs();

/// L'entrée n'a rien demandé à redessiner : pas de latence à mesurer
void drop_input();

void draw_begin();

/// Le dessin en cours repeint un écran entier (draw_whole, widgets_od3d.hpp)
void note_whole();

/// Fin du dessin de screen (voir Row::screen) : une ligne de plus, sauf si rien n'a été envoyé
void draw_end(uint32_t screen);

/// Pointeur de vtable d'un objet polymorphe (son premier mot)
inline uint32_t vtable_of(const void *object) {
    uint32_t vptr;
    memcpy(&vptr, object, sizeof(vptr));
    return vptr;
}

/// Ajoute l'anneau au CSV path (en-tête si le fichier est neuf), puis le vide ; false si l'écriture échoue. Fil de
/// Marlin (M2010), hors impression : les dessins faits pendant l'écriture ne sont pas gardés.
bool dump(const char *path);

/// Plus grand bloc que malloc peut donner sans repli : le tas libre peut être morcelé. Lit la liste des blocs libres de
/// newlib nano (nano-mallocr.c) sous son verrou, sans rien prendre
uint32_t largest_free_block();
/// Combien de blocs de size octets (en-tête compris) malloc peut encore donner
uint32_t free_pieces(uint32_t size);

} // namespace od3d::perf
