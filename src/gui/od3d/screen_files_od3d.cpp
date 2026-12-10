/// @file
#include "screen_files_od3d.hpp"
#include "screen_printing_od3d.hpp"
#include "layout_od3d.hpp"
#include "perf_od3d.hpp"
#include "sleep_gui_od3d.hpp"
#include "spool_draw.hpp"
#include "thumb_store_od3d.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <common/async_job/async_job.hpp>
#include <common/marlin_vars.hpp>
#include <common/thumbnail_sizes.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <display.hpp>
#include <feature/od3d/ui_sounds_od3d.hpp>
#include <utility>
#include <display_helper.h>
#include <filename_type.hpp>
#include <FreeRTOS.h>
#include <feature/od3d/print_start_od3d.hpp>
#include <feature/od3d/mesh_memory_od3d.hpp>
#include <feature/od3d/plate_od3d.hpp>
#include <feature/od3d/heat_soak_od3d.hpp>
#include <feature/od3d/speed_mode_od3d.hpp>
#include <feature/od3d/store_od3d.hpp>
#include "screen_plate_od3d.hpp"
#include <option/has_loadcell.h>
#include <option/has_mmu2.h>
#include <option/has_toolchanger.h>
#if HAS_LOADCELL() && HAS_MMU2()
    #include <feature/od3d/spool_calib_od3d.hpp>
#endif
#if HAS_MMU2()
    #include <feature/od3d/filament_memory_od3d.hpp>
    #include <feature/od3d/spool_usage_od3d.hpp>
#endif
#include <gcode/gcode_reader_any.hpp>
#include <gui/dialogs/dialog_menu_virtual.hpp>
#include <gui/event/gui_event.hpp>
#include <gui/event/knob_event.hpp>
#include <gui.hpp>
#include <heap.h>
#include <i18n.h>
#include <img_resources.hpp>
#include <lfn.h>
#include <marlin_client.hpp>
#include <media_state.hpp>
#include <metric.h>
#include <new>
#include <option/has_touch.h>
#include <sound.hpp>
#include <str_utils.hpp>
#include <strings.h>
#include <sys/stat.h>
#include <timing.h>
#include <transfers/changed_path.hpp>
#include <transfers/monitor.hpp>

#if HAS_TOUCH()
    #include <hw/touchscreen/touchscreen.hpp>
#endif

// FatFS et dirent.h (lazyfilelist) déclarent chacun un DIR : celui de FatFS est renommé, seul le montage est lu ici (comme
// l'accueil)
#define DIR FATFS_DIR
#include <buddy/fatfs.h>
#undef DIR

// Durées des lectures de la clé, en ms (M331 od3d_files pour les activer) : dir = liste du dossier, info = métadonnées
// d'un fichier (ouverture comprise), thumb = vignette (de l'ouverture du fichier à sa dernière bande, pauses comprises),
// band = la plus longue tranche de cette carte : ouverture, métadonnées, recherche de la vignette ou bande (temps où
// l'interface ne répond pas), ready = de l'affichage de la page
// à sa dernière vignette, scroll = rangée ou page tournée (dossier relu si besoin et cartes), step = d'un cran de molette
// à l'écran repeint (attente du dessin compris, 40 ms au plus), cache = octets du cache des vignettes (0 : pas assez de
// mémoire libre), window = entrées du dossier gardées en mémoire (4 : pas assez de mémoire libre, relu à chaque rangée)
METRIC_DEF(metric_od3d_files, "od3d_files", METRIC_VALUE_CUSTOM, 0, METRIC_DISABLED);

namespace od3d {

namespace {

    using print_info::FileInfo;

    constexpr uint16_t thumb_w = thumbnail_sizes::preview_thumbnail_width;
    constexpr uint16_t thumb_h = thumbnail_sizes::preview_thumbnail_height;

    // Grille (SPEC_G.md §3.9) : 4 cartes de 228 × 110 (114 dans la maquette, sous l'en-tête de 40 px), haut de 72 px
    // pour la vignette (313 × 173 réduite au tiers)
    constexpr int16_t row_pitch = 116; ///< d'une rangée de cartes à la suivante : aussi le pas du doigt
    constexpr Rect16 tile_body(int i) {
        return Rect16(style::margin + (i % ScreenFiles::cols) * 236, style::top + (i / ScreenFiles::cols) * row_pitch, 228, 110);
    }
    constexpr uint16_t tile_thumb_h = 72;
    constexpr uint8_t grid_factor = 3;
    constexpr Rect16 grid_rect = Rect16::fromLTRB(style::margin, style::top, style::screen_w - style::margin, tile_body(3).Bottom() + 1);
    constexpr Rect16 scroll_rect = { 474, grid_rect.Top(), 4, grid_rect.Height() }; ///< à droite des anneaux des cartes
    static_assert(thumb_w / grid_factor <= tile_body(0).Width() && thumb_h / grid_factor <= tile_thumb_h);
    static_assert(style::inside(style::content, style::with_ring(tile_body(3))));
    static_assert(scroll_rect.Left() > style::with_ring(tile_body(3)).Right() && scroll_rect.Right() < style::screen_w);

    /// Vignette de la grille : 8 lignes par bande (24 de la source, ~10 ms de décodage et une lecture de 4 Ko au plus) ;
    /// l'interface répond entre deux
    constexpr uint16_t band_rows = 8;
    ScaledQoiReader::Params grid_params() { return { .factor = grid_factor, .back = style::thumb_back, .radius = 0, .outside = style::thumb_back }; } // lu au dessin : couleurs du thème

    /// Métadonnées d'un .gcode texte : une tranche s'arrête après ~8 ms (plus une recharge de 4 Ko sur la clé)
    constexpr uint32_t meta_slice_us = 8000;

    // Doigt : la grille suit dès 10 px (comme le défilement de Prusa) ; une rangée d'inertie toutes les 70 ms
    constexpr int16_t drag_min = 10;
    constexpr uint32_t fling_step_ms = 70;

    // Avant l'impression (§3.10), sous l'en-tête de 40 px (08/12 la nuit : « les deux boutons restent à plat », « la
    // vitesse et l'absorption à droite »). À gauche (x 8 à 235) : le nom (20 caractères), la vignette au cinquième
    // (62 × 34) avec la durée et « grammes · mètres » à sa droite, une ligne par emplacement, puis les alertes. À droite
    // (x 244 à 471) : Vitesse, Plateau, Absorption du plateau, Stabilisation de la buse, une ligne de 41 px chacune. En
    // bas, sur toute la largeur, comme dans la .45 : « Imprimer », « Maillage » s'il est proposé, « Associer les couleurs »
    constexpr int16_t left_x = style::margin;
    constexpr uint16_t left_w = 228; ///< colonne de gauche : celle d'« Imprimer »
    constexpr Rect16 name_rect = { left_x, style::top, left_w, layout::normal_h };
    constexpr uint8_t preview_factor = 5;
    constexpr Rect16 preview_img = { left_x, int16_t(name_rect.Bottom() + 2), thumb_w / preview_factor, thumb_h / preview_factor };
    constexpr Rect16 summary_rect = Rect16::fromLTRB(preview_img.Right() + 1 + 6, preview_img.Top(), left_x + left_w, preview_img.Bottom() + 1); ///< durée, « grammes · mètres »
    constexpr int16_t rows_y = preview_img.Bottom() + 3; ///< 1re ligne d'emplacement
    constexpr int16_t rows_pitch = 18;
    constexpr Rect16 print_body = { left_x, 228, left_w, 44 };
    constexpr Rect16 map_body = { 244, 228, 228, 44 };
    // « Maillage » proposé (F44) : « Imprimer » (icône et 8 à 9 caractères) rétréci de moitié, « Maillage » à sa droite
    constexpr Rect16 print_narrow_body = { left_x, 228, 110, 44 };
    constexpr Rect16 mesh_body = { left_x + 118, 228, 110, 44 };
    constexpr Rect16 spools_rect = Rect16::fromLTRB(left_x, rows_y, left_x + left_w, style::with_ring(print_body).Top()); ///< emplacements puis alertes
    constexpr Rect16 option_body(int k) { return { 244, int16_t(style::top + 45 * k), 228, 41 }; }
    constexpr uint8_t options_count = 4;
    static_assert(name_rect.Bottom() < preview_img.Top() && preview_img.Right() < summary_rect.Left() && summary_rect.Height() >= 2 * layout::small_h && preview_img.Bottom() < rows_y);
    static_assert(name_rect.Right() < style::with_ring(option_body(0)).Left() && spools_rect.Right() < style::with_ring(option_body(0)).Left() && summary_rect.Right() == name_rect.Right());
    static_assert(style::with_ring(option_body(0)).Bottom() < style::with_ring(option_body(1)).Top() && style::with_ring(option_body(2)).Bottom() < style::with_ring(option_body(3)).Top());
    static_assert(style::with_ring(option_body(options_count - 1)).Bottom() < style::with_ring(map_body).Top() && option_body(0).Height() >= 40);
    static_assert(style::inside(style::content, style::with_ring(option_body(0))) && style::inside(style::content, style::with_ring(map_body)));
    static_assert(style::with_ring(print_body).Right() < style::with_ring(map_body).Left() && style::inside(style::content, style::with_ring(print_body)));
    static_assert(style::with_ring(print_narrow_body).Right() < style::with_ring(mesh_body).Left() && style::with_ring(mesh_body).Right() < style::with_ring(map_body).Left(), "« Maillage » caché");
    static_assert(print_body.Height() >= 44 && map_body.Height() >= 44 && mesh_body.Height() >= 44);
    // Le pire cas tient sans être coupé (5 emplacements du MMU ; l'INDX passe à deux colonnes de 4 au-delà, IF-02), avec
    // encore une alerte de deux lignes dessous
    static_assert(rows_y + print_info::list_rows(print_info::max_tools) * rows_pitch + 2 + 2 * layout::small_h <= spools_rect.Bottom() + 1);
    /// Coins arrondis : la vignette est lissée contre le vrai fond de l'écran (plus de case autour de 12 px de chaque côté)
    ScaledQoiReader::Params preview_params() { return { .factor = preview_factor, .back = style::thumb_back, .radius = style::radius_small, .outside = style::screen, .at_x = preview_img.Left(), .at_y = preview_img.Top() }; } // lu au dessin : couleurs du thème

    constexpr const char *dot = " \xC2\xB7 "; ///< « · » : dans la police grâce au titre « Fichiers · clé USB » du .po

    /// Coupe s à n caractères affichés, « ... » compris (UTF-8)
    void ellipsize(char *s, size_t n) {
        size_t chars = 0;
        char *cut = nullptr;
        for (char *p = s; *p; ++p) {
            if ((*p & 0xC0) == 0x80) {
                continue;
            }
            if (chars == n - 3) {
                cut = p;
            }
            if (++chars > n) {
                strcpy(cut, "...");
                return;
            }
        }
    }

    /// Nom affiché d'un fichier : sans extension, coupé à n caractères
    void display_name(const char *name, bool strip_extension, std::span<char> out, size_t n) {
        strlcpy(out.data(), name, out.size());
        if (char *ext = strrchr(out.data(), '.'); strip_extension && ext && ext != out.data()) {
            *ext = '\0';
        }
        ellipsize(out.data(), std::min(n, out.size() - 1));
    }

    /// « 2 h 14 · 38 g », plus « · 12.6 m » si with_meters
    void summary(const FileInfo &info, bool with_meters, std::span<char> out) {
        size_t len = 0;
        out[0] = '\0';
        if (info.seconds) {
            print_info::format_hm(info.seconds, out.data(), out.size());
            len = strlen(out.data());
        }
        const auto append = [&](const char *fmt, float value) {
            len += snprintf(out.data() + len, out.size() - len, fmt, len ? dot : "", double(value));
            len = std::min(len, out.size() - 1);
        };
        if (info.used) {
            append("%s%.0f g", info.total_grams());
        }
        if (with_meters && info.millimeters > 0) {
            append("%s%.1f m", info.millimeters / 1000);
        }
    }

    bool can_print() {
        // Comme le serveur : un nouveau départ est accepté aussi après une impression finie ou arrêtée
        return marlin_vars().media_inserted && !marlin_client::is_printing();
    }

    /// Emplacement de l'outil t du fichier. Un G-code mono-outil n'en nomme aucun : son T0 s'imprime sur celui que
    /// « Imprimer maintenant » lui associe (filament_memory::single_tool_slot), pas forcément l'emplacement 1
    uint8_t slot_of([[maybe_unused]] const FileInfo &info, uint8_t t) {
#if HAS_MMU2()
        if (t == 0 && info.single_tool()) {
            return filament_memory::single_tool_slot(info.types[0].data());
        }
#endif
        return t;
    }

    /// « Maillage » de l'« Avant l'impression » ouvert : true repris, false palpé en entier ; nullopt s'il n'est pas proposé
    std::optional<bool> mesh_reuse;

    /// « Vitesse » de l'« Avant l'impression » ouvert (Normal à chaque ouverture), pour l'impression lancée de là
    speed_mode::Mode speed_choice = speed_mode::Mode::normal;

    void start_print(marlin_client::PreviewSkipIfAble skip) {
        if (can_print()) {
            if (mesh_reuse) {
                mesh_memory::choose_for_next_print(*mesh_reuse); // pour la demande qui suit seulement
            }
            speed_mode::choose_for_next_print(speed_choice); // idem : appliqué au départ, après les 100 % de Prusa
            // Départ normal de Prusa : chargement, vérifications, questions sur le filament, association des outils
            marlin_client::print_start(ScreenPreview::path.data(), skip);
        }
    }

    void print_now() {
        // Notre écran remplace l'aperçu Prusa ; l'association des outils ne s'affiche que si Prusa trouve un écart. Un
        // filament détecté que le MMU ne sait pas placer est déchargé sans « Décharger maintenant ? » (24/11)
        if (can_print()) {
            od3d::print_start::request_auto_unload();
        }
        start_print(marlin_client::PreviewSkipIfAble::tool_mapping);
    }

    void map_colours() {
        start_print(marlin_client::PreviewSkipIfAble::preview); // l'association des outils de Prusa, toujours
    }

} // namespace

void open_preview(const char *path, const char *name) {
    auto &buffer = ScreenPreview::path;
    const size_t len = strlcpy(buffer.data(), path, buffer.size());
    // P-05 : le nom affiché rangé après le chemin, dans le même tampon (0 octet de plus) ; vide s'il n'y tient pas en
    // entier ou s'il n'est pas connu : l'écran le cherche alors dans le dossier, comme avant
    if (len + 1 < buffer.size()) {
        char *after = buffer.data() + len + 1;
        const size_t room = buffer.size() - len - 1;
        if (!name || strlcpy(after, name, room) >= room) {
            after[0] = '\0';
        }
    }
    open_screen<ScreenPreview>();
}

namespace {

    /// Métadonnées des derniers fichiers lus, repérés par une empreinte de leur chemin (FNV-1a) ; ~1,3 Ko, pris au tas
    /// avec le cache des vignettes de la grille (open_caches), statiques avant (RAM rendue au réseau, 25/11)
    struct InfoCache {
        static constexpr size_t size = 16;
        std::array<uint32_t, size> keys {}; ///< 0 : place libre
        std::array<FileInfo, size> infos {};
        uint8_t next = 0;

        static uint32_t key(const char *path) {
            uint32_t h = 2166136261u;
            for (const char *p = path; *p; ++p) {
                h = (h ^ uint8_t(*p)) * 16777619u;
            }
            return h ? h : 1;
        }

        const FileInfo *find(const char *path) const {
            const uint32_t k = key(path);
            for (size_t i = 0; i < size; ++i) {
                if (keys[i] == k) {
                    return &infos[i];
                }
            }
            return nullptr;
        }

        void put(const char *path, const FileInfo &info) {
            keys[next] = key(path);
            infos[next] = info;
            next = (next + 1) % size;
        }
    };

    InfoCache *info_cache = nullptr;

    void keep_info(const char *path, const FileInfo &info) {
        if (info_cache) {
            info_cache->put(path, info);
        }
    }

    /// Écran bleu « Out of heap memory » du 25/11, juste après un envoi de PrusaSlicer : les caches de l'interface ne
    /// prennent le tas ni pendant un transfert réseau (TLS de Connect, PrusaLink, fichier qui s'écrit), ni s'il n'en
    /// resterait pas heap_reserve. Prusa dimensionne son réseau pour son tas d'origine (~76 Ko libres) ; le TLS de Connect
    /// (poignée de main, certificats) et un transfert en prennent une vingtaine de Ko, plus les fichiers ouverts (~1 Ko
    /// chacun, pris sans repli) : 32 Ko leur restent toujours.
    constexpr size_t heap_reserve = 32 * 1024;
    bool heap_allows(size_t bytes) {
        return !transfers::Monitor::instance.id().has_value() && xPortGetFreeHeapSize() >= bytes + heap_reserve;
    }

    /// Blocs qui vivent quelques secondes et que la tâche de fond rend (vignette à écrire en flash externe) : 16 Ko de
    /// réserve suffisent. mbedTLS prend ses tampons (1 Ko, 512 o) par calloc avec repli : un manque de tas fait échouer une
    /// connexion, pas un écran bleu ; celui du 25/11 venait d'une allocation sans repli pendant un envoi, et rien n'est
    /// pris pendant un envoi. Avec heap_reserve, la copie de la vignette demandait ~50 Ko libres : elle n'était presque
    /// jamais gardée (plan du 09/12, C2).
    constexpr size_t transient_reserve = 16 * 1024;
    bool transient_allows(size_t bytes) {
        return !transfers::Monitor::instance.id().has_value() && xPortGetFreeHeapSize() >= bytes + transient_reserve;
    }

    /// Montage de la clé : FatFS numérote ses montages (0 : pas montée). Un autre numéro : une autre clé, ou la même
    /// rebranchée (comme l'accueil)
    uint16_t usb_mount() {
        return USBHFatFS.fs_type ? USBHFatFS.id : 0;
    }

    /// Change à chaque fichier envoyé ou effacé par PrusaLink ou Connect (comme l'accueil)
    uint32_t usb_changes() {
        return transfers::ChangedPath::instance.change_chain_hash("/usb");
    }

    /// P-08 : usb_changes() quand le dossier de la grille a été lu ; la grille le relit quand il change
    uint32_t folder_changes = 0;

    /// Redessine w sans repeindre son fond s'il est encore à l'écran (comme Card::invalidate_content) ; sinon (premier
    /// dessin, dialogue refermé, réveil) tout est repeint
    void invalidate_content(window_t &w) {
        const bool background_valid = w.HasValidBackground();
        w.Invalidate();
        if (background_valid) {
            w.ValidateBackground();
        }
    }

    /// P-03 : la vignette d'un .bgcode se lit ensuite d'un trait, par 4 Ko alignés sur les secteurs de la clé (le fichier
    /// s'ouvre avec 64 octets pour sauter de bloc en bloc, open_gcode). Un .gcode garde ses 4 Ko de l'ouverture.
    void stream_image(AnyGcodeFormatReader &gcode, const char *path) {
        if (filename_is_bgcode(path)) {
            static_cast<GcodeReaderCommon *>(gcode.get())->set_stream_buffer(4096);
        }
    }

} // namespace

namespace {

    /// Lignes de métadonnées suivantes du G-code ouvert (après stream_metadata_start), ajoutées à info : true à la fin, false
    /// si more() a dit d'arrêter avant (la suite à l'appel suivant)
    template <class More>
    bool read_metadata_lines(AnyGcodeFormatReader &gcode, FileInfo &info, const More &more) {
        GcodeBuffer buffer;
        while (more()) {
            if (gcode->stream_get_line(buffer, IGcodeReader::Continuations::Discard) != IGcodeReader::Result_t::RESULT_OK) {
                return true;
            }
            const auto [name, value] = buffer.line.parse_metadata();
            if (name.begin != nullptr && value.begin != nullptr) {
                print_info::parse_metadata(info, std::string_view(&*name.begin, name.len()), std::string_view(&*value.begin, value.len()));
            }
        }
        return false;
    }

    /// Métadonnées du G-code ouvert, gardées en cache sous path ; vides (et pas gardées) si elles ne se lisent pas
    FileInfo read_metadata(AnyGcodeFormatReader &gcode, const char *path) {
        FileInfo info;
        if (!gcode->stream_metadata_start()) {
            return info; // pas gardé : la clé peut revenir
        }
        read_metadata_lines(gcode, info, [] { return true; });
        keep_info(path, info);
        return info;
    }

    /// G-code dont une vignette de la grille se dessine par bandes : ouvert d'un LOOP au suivant. Hors de l'écran, dont la
    /// place est comptée (4 192 octets) ; il n'y a qu'un écran Fichiers à la fois.
    std::optional<AnyGcodeFormatReader> band_gcode;

    /// Métadonnées du fichier en cours de lecture (carte de la page ou lecture d'avance, jamais les deux), lues par
    /// tranches : un .gcode texte en a jusqu'à ~250 Ko (P-14)
    FileInfo reading_info;

    /// Lecture d'avance (ScreenFiles::prefetch_next), hors de l'écran (sa place est comptée)
    struct Prefetch {
        enum class Stage : uint8_t { open, meta, meta_lines, find, bands };
        int8_t index = -1; ///< entrée de la fenêtre du dossier en cours de lecture, -1 sans
        Stage stage = Stage::open;
        uint32_t seen = 0; ///< bit i : entrée i de la fenêtre déjà regardée (gardée, dossier, lue ou illisible)
        int offset = -1; ///< window_offset() quand seen a été rempli : une fenêtre déplacée est regardée à nouveau
        uint32_t key = 0; ///< thumb_store::key de l'entrée index
        uint32_t start_ms = 0; ///< début de sa lecture : ses tranches font une seule ligne « u » (perf::merge_step)
    };
    Prefetch prefetch;

    /// Création de la grille, jusqu'à la fin de son premier dessin (ligne « u » 9 : onglet ouvert, noms à l'écran) ; 0 après
    uint32_t opened_ms = 0;

    /// Titre « Fichiers 5-8/23 » (position dans la liste), gardé tant que l'en-tête le montre
    std::array<char, 40> title_text;

    // Cache des vignettes de la grille : une rangée qui revient (molette, doigt, retour d'« Avant l'impression ») se
    // redessine sans relire la clé. Avant (8.0.2.26), chaque rangée relisait ses 4 vignettes, même les 2 encore à l'écran.
    // RAM : 104 × 57 en RGB565 = 11,9 Ko par vignette (47 Ko la page : impossible) ; en QOI ~2,5 Ko (mesuré sur une
    // vignette PrusaSlicer). Emprunté au tas tant que la grille ou son « Avant l'impression » est ouvert, rendu ensuite
    // (pas pendant une impression), et seulement si heap_allows() : 16 Ko (~6 vignettes, la page et une rangée), sinon
    // 8 ou 4 Ko, sinon rien (lecture comme avant). Les métadonnées (InfoCache) vivent avec lui.
    QoiCache *thumb_cache = nullptr;

    // Fenêtre du dossier : 24 entrées en mémoire au lieu des 4 de la page. Avant (8.0.2.33), chaque rangée (deux crans de
    // molette) relisait tout le dossier sur la clé : LazyDirView n'avance sa fenêtre qu'en le relisant. Un dossier de 23
    // fichiers au plus n'est plus relu après son ouverture ; un plus grand, une fois toutes les 10 rangées. ~5 Ko du tas,
    // pris avant les autres blocs (P-04), sinon la page seule, comme avant. Gardée tant que la grille est dans la pile des
    // écrans (P-05) : le retour d'« Avant l'impression » ne relit pas le dossier.
    struct DirCache {
        LazyDirView<24> view;
        uint16_t mount = 0; ///< montage de la clé lue dans view (usb_mount), 0 : pas encore lue
    };
    DirCache *dir_cache = nullptr;

    /// P-04 : emprunte au tas ce qui manque, dans l'ordre d'utilité (print_info::plan_caches) : fenêtre du dossier,
    /// métadonnées, vignettes ; rien pendant un envoi. true si la fenêtre du dossier vient d'être prise.
    bool open_caches() {
        if (transfers::Monitor::instance.id().has_value() || (dir_cache && info_cache && thumb_cache)) {
            return false;
        }
        const print_info::CachePlan plan = print_info::plan_caches(xPortGetFreeHeapSize(), heap_reserve, dir_cache ? 0 : sizeof(DirCache),
            info_cache ? 0 : sizeof(InfoCache), thumb_cache ? 0 : sizeof(QoiCache));
        bool folder = false;
        if (plan.folder) {
            if (void *block = malloc_fallible(sizeof(DirCache))) {
                dir_cache = new (block) DirCache();
                folder = true;
            }
        }
        if (plan.infos) {
            if (void *block = malloc_fallible(sizeof(InfoCache))) {
                info_cache = new (block) InfoCache();
            }
        }
        // Le tas peut être morcelé (assez de place en tout, mais pas d'un seul bloc) : une taille plus petite, au lieu de rien
        for (size_t pool = plan.thumbs; pool >= 4 * 1024 && !thumb_cache; pool /= 2) {
            if (void *block = malloc_fallible(sizeof(QoiCache) + pool)) {
                thumb_cache = new (block) QoiCache(std::span(static_cast<std::byte *>(block) + sizeof(QoiCache), pool));
            }
        }
        return folder;
    }

    void release_folder() {
        if (dir_cache) {
            dir_cache->~DirCache();
            free(dir_cache);
            dir_cache = nullptr;
        }
    }

    /// Rendu au tas quand ni la grille ni son « Avant l'impression » ne sont plus dans la pile des écrans
    void close_caches() {
        if (Screens::Access()->IsScreenOnStack<ScreenFiles>()) {
            return;
        }
        if (thumb_cache) {
            thumb_cache->~QoiCache();
            free(thumb_cache);
            thumb_cache = nullptr;
        }
        if (info_cache) {
            info_cache->~InfoCache();
            free(info_cache);
            info_cache = nullptr;
        }
        release_folder();
    }

    /// Taille de la vignette de la grille (la 313 × 173 réduite au tiers), centrée dans sa case
    constexpr uint16_t grid_img_w = thumb_w / grid_factor, grid_img_h = thumb_h / grid_factor;
    static_assert((tile_body(0).Width() - grid_img_w) / 2 <= (tile_body(0).Width() - 16) / 2 && (tile_thumb_h - grid_img_h) / 2 <= (tile_thumb_h - 16) / 2,
        "P-06 : l'icône d'une case est dans la place de son image, seule repeinte d'une rangée à l'autre");

} // namespace

namespace {

    // Grandes vignettes : accueil 187 × 103, Impression 156 × 86, Avant l'impression 62 × 34, en QOI (4,7 et 3,5 Ko
    // mesurés pour les deux premières sur une vignette PrusaSlicer sans plateau). Avant, chaque retour à l'accueil relisait
    // la sienne sur la clé d'un bloc (0,1 à 0,2 s figé, estimé), et l'écran Impression ~86 fois par impression. Gardées
    // en flash externe ; ce bloc du tas ne sert plus qu'à « Avant l'impression » (keep) : pris à la première image si
    // heap_allows(), 12 Ko, sinon 8, sinon rien ; rendu en quittant l'écran qui s'en sert (big_thumb::release).
    QoiCache *big_cache = nullptr;

    QoiCache *open_big_cache() {
        for (const size_t bytes : { 12 * 1024, 8 * 1024 }) {
            if (big_cache || !heap_allows(sizeof(QoiCache) + bytes)) {
                continue;
            }
            if (void *block = malloc_fallible(sizeof(QoiCache) + bytes)) {
                big_cache = new (block) QoiCache(std::span(static_cast<std::byte *>(block) + sizeof(QoiCache), bytes));
            }
        }
        return big_cache;
    }

    /// Une image par fichier et par taille (le gris n'est pas gardé)
    uint32_t big_key(const char *path, const ScaledQoiReader::Params &params) {
        // Les couleurs aussi : l'image gardée a le fond et les coins du thème d'alors (Réglages › Interface › Thème)
        const uint32_t key = InfoCache::key(path) ^ (uint32_t(params.factor) << 24 | uint32_t(params.num) << 16) ^ (params.back.raw ^ params.outside.raw << 1) * 0x9E3779B1u;
        return key ? key : 1;
    }

    std::optional<QoiCache::Reader> find_big(const char *path, const ScaledQoiReader::Params &params) {
        return big_cache ? big_cache->find(big_key(path, params)) : std::nullopt;
    }

    /// Dernière clé en flash externe d'une grande vignette (big_thumb::store_key) : big_key → clé ; oubliée quand la clé USB
    /// change (forget_file_infos)
    uint32_t memo_big = 0, memo_store = 0;

    /// T114 : clé épinglée par l'écran Impression au début de sa lecture (big_thumb::start, for_print), relue en flash
    /// externe sans aucun stat tant que dure l'impression ; seen_job : l'impression pour laquelle épingle et mémoire valent
    uint32_t pin_big = 0, pin_store = 0;
    uint16_t seen_job = 0;

    /// Lit la bande en cours sans l'envoyer à l'écran
    void skip_band(ScaledQoiReader &scaler) {
        std::array<std::byte, 64> skip;
        while (!scaler.read(skip).empty()) {
        }
    }

    // Écritures en flash externe (08/12 la nuit, « optimise le menu impression qui est très lent, regarde ce que fait
    // Prusa ») : sur la tâche de fond de Prusa (AsyncJob), sous la priorité de l'interface, celle où Prusa lit déjà les
    // métadonnées d'un G-code (gcode_info_scan.cpp) et écrit ses journaux. Avant, chaque vignette lue était écrite dans le
    // fil de l'interface : ~50 ms, jusqu'à ~0,4 s pour effacer un bloc de la W25X, molette et doigt figés. La vignette est
    // copiée dans un bloc du tas qui appartient au travail, rendu par lui à la fin : rien n'est partagé avec l'interface,
    // l'écran qui l'a lancée peut se fermer sans l'attendre. Une écriture à la fois ; pendant elle, l'interface ne lit pas
    // la flash externe (elle attendrait la fin d'un effacement) : les images restent un instant des icônes.

    AsyncJob background_job;
    uint32_t background_t0 = 0; ///< première écriture de la visite : ses lignes « u » se cumulent (perf::merge_step)

    bool background_busy() {
        return background_job.is_active();
    }

    struct Background {
        uint32_t key = 0; ///< vignette dans thumb_store
        FileInfo info;
        uint32_t image_len = 0; ///< octets de l'image (flux QOI) posés juste après ce bloc, 0 sans image
        std::byte *image() { return reinterpret_cast<std::byte *>(this + 1); }
    };

    /// Octets copiés dans le bloc
    class BytesReader final : public AbstractByteReader {
    public:
        explicit BytesReader(std::span<const std::byte> bytes)
            : rest(bytes) {}
        WritableBytes read(WritableBytes buffer) override {
            const size_t n = std::min(buffer.size(), rest.size());
            memcpy(buffer.data(), rest.data(), n);
            rest = rest.subspan(n);
            return buffer.first(n);
        }

    private:
        std::span<const std::byte> rest;
    };

    void run_background(Background *b) {
        const uint32_t start_us = ticks_us();
        BytesReader image({ b->image(), b->image_len });
        thumb_store::save(b->key, b->info, b->image_len ? &image : nullptr);
        perf::note(perf::Step::store_write, background_t0, ticks_us() - start_us, {});
        b->~Background();
        free(b);
    }

    /// Garde en flash externe, sur la tâche de fond, une vignette déjà en RAM (image : son flux QOI ; nullopt : le G-code
    /// n'en a pas). false si une écriture tourne déjà, pendant un envoi, ou si le tas ne permet pas la copie : elle sera
    /// gardée plus tard, ou relue
    bool store_later(uint32_t key, const FileInfo &info, std::optional<QoiCache::Reader> image) {
        const size_t len = image ? image->size() : 0;
        // + ~1 Ko pour le fichier ouvert dans la LittleFS
        if (background_busy() || !transient_allows(sizeof(Background) + len + 1024)) {
            return false;
        }
        void *block = malloc_fallible(sizeof(Background) + len);
        if (!block) {
            return false;
        }
        Background *b = new (block) Background();
        b->key = key;
        b->info = info;
        b->image_len = image ? image->read({ b->image(), len }).size() : 0;
        background_t0 = background_t0 ? background_t0 : ticks_ms();
        background_job.issue([b](AsyncJobExecutionControl &) { run_background(b); }); // jamais abandonné : b est toujours rendu
        return true;
    }

    /// Vignette de l'accueil ou de l'écran Impression (big_thumb::start, keep = false) : enregistrée dans ce bloc pendant
    /// sa lecture, puis le bloc entier est donné à la tâche de fond, sans copie. Un seul propriétaire à la fois :
    /// l'interface (big_thumb, recording) jusqu'à hand_over(), puis la tâche de fond, qui le rend.
    struct Recording {
        uint32_t store_key; ///< dans thumb_store, jamais 0
        uint32_t cache_key; ///< de l'image dans cache
        QoiCache cache; ///< son tampon suit le bloc
    };

    void free_recording(Recording *r) {
        r->~Recording();
        free(r);
    }

    void run_recording(Recording *r) {
        const uint32_t start_us = ticks_us();
        if (auto image = r->cache.find(r->cache_key)) {
            thumb_store::save(r->store_key, {}, &*image);
        }
        perf::note(perf::Step::store_write, background_t0, ticks_us() - start_us, {});
        free_recording(r);
    }

    /// L'enregistrement fini, que l'interface ne désigne plus : à la tâche de fond s'il a gardé l'image. Rendu ici si
    /// elle est occupée (issue() abandonnerait le travail en attente, et son bloc) ou si l'image n'a pas tenu.
    void hand_over(Recording *r) {
        if (background_busy() || !r->cache.find(r->cache_key)) {
            free_recording(r);
            return;
        }
        background_t0 = background_t0 ? background_t0 : ticks_ms();
        background_job.issue([r](AsyncJobExecutionControl &) { run_recording(r); }); // jamais abandonné : r est toujours rendu
    }

} // namespace

std::optional<FileInfo> cached_file_info(const char *path) {
    if (const FileInfo *hit = info_cache ? info_cache->find(path) : nullptr) {
        return *hit;
    }
    return std::nullopt;
}

void forget_file_infos() {
    memo_store = 0;
    if (info_cache) {
        info_cache->keys = {};
    }
    if (thumb_cache) {
        thumb_cache->clear();
    }
    if (!marlin_client::is_printing()) {
        pin_store = 0; // pendant une impression, l'image de l'écran Impression reste épinglée (la clé ne peut pas la relire)
        if (big_cache) {
            big_cache->clear();
        }
    }
}

bool open_gcode(AnyGcodeFormatReader &gcode, const char *path) {
    if (!gcode.open(path)) {
        return false;
    }
    // PlainGcodeReader et PrusaPackGcodeReader dérivent de GcodeReaderCommon (ClosedReader seul n'en dérive pas, et il
    // n'est pas ouvert). P-02 : un .bgcode se lit en sautant de bloc en bloc jusqu'aux métadonnées et à la vignette, et
    // newlib jette son tampon à chaque saut : 64 octets suffisent (FatFS garde le secteur courant), l'image passe
    // ensuite à 4 Ko alignés (stream_image). Un .gcode se lit d'un trait : 4 Ko, 8 secteurs par demande à la clé.
    static_cast<GcodeReaderCommon *>(gcode.get())->set_read_buffer(filename_is_bgcode(path) ? 64 : 4096);
    return true;
}

FileInfo read_file_info(const char *path) {
    if (const auto hit = cached_file_info(path)) {
        return *hit;
    }
    if (print_uses_usb()) {
        return {}; // la clé est à l'impression
    }
    const uint32_t start_ms = ticks_ms();
    AnyGcodeFormatReader gcode;
    if (!open_gcode(gcode, path)) {
        return {};
    }
    const FileInfo info = read_metadata(gcode, path);
    metric_record_custom(&metric_od3d_files, " info=%ui", unsigned(ticks_diff(ticks_ms(), start_ms)));
    return info;
}

bool print_uses_usb() {
    // Un transfert réseau aussi (envoi par Connect ou PrusaLink) : la clé est au fichier qui s'écrit, le tas au TLS ;
    // la carte de l'accueil et la grille relisent après lui (ChangedPath)
    return marlin_client::is_printing() || transfers::Monitor::instance.id().has_value();
}

namespace big_thumb {

    namespace {
        /// Clé en flash externe (thumb_store) de la grande vignette de path à cette taille : la date du fichier se lit sur
        /// la clé (stat) ; 0 si elle ne se lit pas, ou pendant une impression (la clé est à elle) sauf avec usb_ok (le
        /// G-code va être ouvert juste après). La dernière est gardée : l'ouverture d'« Avant l'impression » la demandait
        /// 3 fois (cached, draw_cached, start), chacune une recherche dans le dossier de la clé USB (~12 à 40 ms, estimé).
        /// Épinglée ou gardée, elle sert sans stat, même pendant une impression (thumb_store::key_from).
        uint32_t store_key(const char *path, const ScaledQoiReader::Params &params, bool usb_ok = false) {
            // Une autre impression : PrusaSlicer renvoie souvent un fichier sous le même nom, sa date (donc sa clé) change
            if (const uint16_t job = marlin_vars().job_id.get(); job != seen_job) {
                seen_job = job;
                pin_store = memo_store = 0;
            }
            const uint32_t big = big_key(path, params);
            switch (thumb_store::key_from(big, pin_big, pin_store, memo_big, memo_store, usb_ok || !print_uses_usb())) {
            case thumb_store::KeyFrom::pinned:
                return pin_store;
            case thumb_store::KeyFrom::memo:
                return memo_store;
            case thumb_store::KeyFrom::none:
                return 0;
            case thumb_store::KeyFrom::usb:
                break;
            }
            struct stat st;
            if (::stat(path, &st) != 0) {
                return 0;
            }
            const uint32_t size_and_colors = (params.back.raw ^ params.outside.raw << 1) ^ (uint32_t(params.factor) << 24 | uint32_t(params.num) << 16) ^ 0x80000000u;
            memo_big = big;
            memo_store = thumb_store::key(path, uint64_t(st.st_mtime), size_and_colors);
            return memo_store;
        }

        /// Image d'« Avant l'impression » ou de l'accueil gardée en flash externe (lenteurs du 08/12 : ~1 s avant de la
        /// voir) : reader l'ouvre, false si elle n'y est pas. Pas pendant une écriture en flash externe (l'écran attendrait
        /// sa fin) : elle est alors relue sur la clé, par bandes
        bool open_stored(const char *path, const ScaledQoiReader::Params &params, std::optional<thumb_store::Entry> &reader) {
            if (const uint32_t key = background_busy() ? 0 : store_key(path, params)) {
                reader.emplace(key);
                if (reader->ok() && reader->has_image()) {
                    return true;
                }
            }
            reader.reset();
            return false;
        }

        uint32_t pending_store_key = 0; ///< celle de l'image en cours de lecture (start), gardée à la fin (step)
        uint32_t pending_cache_key = 0; ///< sa clé dans big_cache
        Recording *recording = nullptr; ///< enregistrement en cours (accueil, Impression), à l'interface jusqu'à hand_over()

        /// Bloc de l'enregistrement (12 Ko, sinon 8, pour une vignette de ~5 à 9 Ko), + ~1 Ko pour le fichier que la tâche
        /// de fond ouvre ; nullptr sans place, sans clé en flash externe (rien à y garder) ou si un autre
        /// enregistrement n'est pas rendu (jamais : un seul écran existe, et start() rend le sien avant)
        QoiCache *open_recording() {
            if (recording || !pending_store_key) {
                return nullptr;
            }
            for (const size_t bytes : { 12 * 1024, 8 * 1024 }) {
                if (!transient_allows(sizeof(Recording) + bytes + 1024)) {
                    continue;
                }
                if (void *block = malloc_fallible(sizeof(Recording) + bytes)) {
                    recording = new (block) Recording { pending_store_key, pending_cache_key, QoiCache(std::span(static_cast<std::byte *>(block) + sizeof(Recording), bytes)) };
                    return &recording->cache;
                }
            }
            return nullptr;
        }
    } // namespace

    bool cached(const char *path, const ScaledQoiReader::Params &params) {
        std::optional<thumb_store::Entry> stored;
        return find_big(path, params).has_value() || open_stored(path, params, stored);
    }

    bool draw_cached(const char *path, const ScaledQoiReader::Params &params, point_ui16_t at, std::optional<ScaledQoiReader> &scaler, uint16_t first, uint16_t rows) {
        auto in_ram = find_big(path, params);
        std::optional<thumb_store::Entry> stored;
        AbstractByteReader *image = in_ram ? static_cast<AbstractByteReader *>(&*in_ram) : nullptr;
        if (!image && open_stored(path, params, stored)) {
            image = &*stored;
        }
        if (!image) {
            return false;
        }
        if (!params.grey_rows && !first && !rows) {
            display::draw_img(at, *image); // telle qu'elle a été dessinée la première fois
            return true;
        }
        // Relue à l'échelle 1, grisée en haut ; les lignes avant first sont décodées en RAM, pas envoyées
        scaler.emplace(*image, ScaledQoiReader::Params { .factor = 1, .back = params.back, .radius = 0, .outside = params.back, .grey_rows = params.grey_rows });
        if (scaler->open()) {
            if (first && scaler->band(first)) {
                skip_band(*scaler);
            }
            if (scaler->band(rows ? rows : scaler->height())) {
                display::draw_img(point_ui16(at.x, at.y + first), *scaler);
            }
        }
        scaler.reset();
        return true;
    }

    bool start(const char *path, const ScaledQoiReader::Params &params, std::optional<ScaledQoiReader> &scaler, bool keep, bool for_print) {
        stop(scaler);
        band_gcode.emplace();
        if (open_gcode(*band_gcode, path)) {
            if (AbstractByteReader *qoi = (*band_gcode)->stream_thumbnail_start(thumb_w, thumb_h, IGcodeReader::ImgType::QOI)) {
                stream_image(*band_gcode, path);
                scaler.emplace(*qoi, params);
                if (scaler->open()) {
                    pending_cache_key = big_key(path, params);
                    pending_store_key = store_key(path, params, for_print);
                    if (for_print) {
                        pin_big = pending_cache_key;
                        pin_store = pending_store_key;
                    }
                    // L'écran Impression ne garde rien en RAM, même si « Avant l'impression » a laissé son bloc
                    QoiCache *cache = keep || (big_cache && !for_print) ? open_big_cache() : open_recording();
                    if (cache) {
                        cache->start(pending_cache_key, scaler->width(), scaler->height());
                        scaler->record = cache; // gardée en dessinant
                    }
                    // L'écran Impression ne dessine pas sa lecture : sans enregistrement, la clé serait lue pour rien
                    if (cache || !for_print) {
                        return true;
                    }
                }
            }
        }
        stop(scaler);
        return false;
    }

    bool step(std::optional<ScaledQoiReader> &scaler, point_ui16_t at, bool draw) {
        const uint16_t row = scaler->row();
        if (scaler->band(band_rows)) {
            if (draw) {
                display::draw_img(point_ui16(at.x, at.y + row), *scaler);
            } else {
                skip_band(*scaler);
            }
        }
        if (!scaler->done() && scaler->row() != row) {
            return true;
        }
        // L'interface lâche l'enregistrement avant de le donner : stop() n'y touche plus
        if (QoiCache *record = std::exchange(scaler->record, nullptr)) {
            record->finish(); // gardée si elle est complète
            if (recording && record == &recording->cache) {
                hand_over(std::exchange(recording, nullptr)); // la prochaine fois depuis la flash externe, sans RAM gardée
            } else if (auto image = pending_store_key ? record->find(pending_cache_key) : std::nullopt) {
                store_later(pending_store_key, {}, image); // la prochaine fois sans lire la clé, même après un redémarrage
            }
            pending_store_key = 0;
        }
        stop(scaler);
        return false;
    }

    void stop(std::optional<ScaledQoiReader> &scaler) {
        QoiCache *record = scaler ? scaler->record : nullptr;
        if (record) {
            record->cancel(); // rien si elle vient d'être gardée
        }
        scaler.reset(); // avant le G-code : il lit sa vignette
        band_gcode.reset();
        if (recording && record == &recording->cache) {
            free_recording(std::exchange(recording, nullptr)); // lecture abandonnée : le bloc revient au tas
        }
    }

    bool can_record() {
        // + ~1 Ko pour le fichier que la tâche de fond ouvre ; sans place, la clé n'est pas lue pour rien
        return !background_busy() && transient_allows(sizeof(Recording) + 8 * 1024 + 1024);
    }

    void release() {
        // Plus d'exception pour l'écran Impression (T114) : sa vignette, à une autre taille que celle d'« Avant
        // l'impression », est relue en flash externe ; rien n'est gardé en RAM pendant l'impression
        if (big_cache) {
            big_cache->~QoiCache();
            free(big_cache);
            big_cache = nullptr;
        }
    }

    void draw_box(Rect16 box, Rect16 img, uint8_t corners) {
        // Bandes gauche et droite avec les coins arrondis (au moins radius_big de large), haut et bas : chaque pixel une
        // fois, pas d'aplat sous l'image (une image qui revient ne clignote pas)
        display::draw_rounded_rect(Rect16::fromLTRB(box.Left(), box.Top(), img.Left(), box.Bottom() + 1), style::screen, style::thumb_back, style::radius_big, corners & (MIC_TOP_LEFT | MIC_BOT_LEFT));
        display::draw_rounded_rect(Rect16::fromLTRB(img.Right() + 1, box.Top(), box.Right() + 1, box.Bottom() + 1), style::screen, style::thumb_back, style::radius_big, corners & (MIC_TOP_RIGHT | MIC_BOT_RIGHT));
        display::fill_rect(Rect16::fromLTRB(img.Left(), box.Top(), img.Right() + 1, img.Top()), style::thumb_back);
        display::fill_rect(Rect16::fromLTRB(img.Left(), img.Bottom() + 1, img.Right() + 1, box.Bottom() + 1), style::thumb_back);
    }

} // namespace big_thumb

// ---- Grille des fichiers ----

std::array<char, filename_defs::path_buffer_size> ScreenFiles::dir { '/', 'u', 's', 'b' };
int ScreenFiles::first = 0;
ScreenFiles *ScreenFiles::instance = nullptr;

FileTile::FileTile(ScreenFiles &screen, uint8_t index)
    : window_t(&screen, style::with_ring(tile_body(index)))
    , index(index)
    , screen(screen) {}

void FileTile::set(Kind k, uint8_t index_in_view) {
    kind = k;
    view_index = index_in_view;
    info = {};
    info_pending = false;
    if (kind == Kind::file) {
        std::array<char, filename_defs::path_buffer_size> path;
        if (screen.entry_path(*this, path)) {
            if (const auto cached = cached_file_info(path.data())) {
                info = *cached;
            } else {
                // Avec la vignette, après le dessin des noms : flash externe (stored_slice), sinon clé (meta_slice). Avant,
                // la flash externe était lue ici, dans le geste, avant que la rangée s'affiche
                info_pending = true;
            }
        }
    }
    set_enabled(kind != Kind::none);
    invalidate_content(*this); // P-06 : marge et coins restent à l'écran d'une rangée à l'autre
}

void FileTile::set_info(const FileInfo &set) {
    info = set;
    info_pending = false;
    invalidate_content(*this); // la partie basse seulement : la vignette est une autre fenêtre
}

void FileTile::unconditionalDraw() {
    // La marge et la partie basse de la carte ; le haut (vignette) est FileThumb, qui ne se redessine pas au focus.
    // Focus : la partie basse plus claire, sans anneau. Pas d'entrée (fin de liste) : le fond de l'écran.
    const Rect16 outer = GetRect();
    if (kind == Kind::none) {
        display::fill_rect(Rect16(outer.Left(), outer.Top() + style::ring + tile_thumb_h, outer.Width(), outer.Height() - style::ring - tile_thumb_h), style::screen);
        draw_margin(outer, style::screen);
        body_shown = false;
        return;
    }
    // P-06 : corps déjà peint et fond encore valide (pas de focus changé, de dialogue refermé ni de réveil, qui invalident
    // tout) : sa marge et ses deux coins du bas, de mêmes couleurs, restent ; seul l'intérieur se repeint
    const bool inner = body_shown && HasValidBackground();
    body_shown = true;
    if (!inner) {
        draw_margin(outer, style::screen);
    }

    const Rect16 body(outer.Left() + style::ring, outer.Top() + style::ring, outer.Width() - 2 * style::ring, outer.Height() - 2 * style::ring);
    const Rect16 text_area(body.Left(), body.Top() + tile_thumb_h, body.Width(), body.Height() - tile_thumb_h);
    const Color bg = IsFocused() ? style::focused(style::surface) : style::surface;

    // D'une passe, comme les lignes des menus (le nom et la ligne disparaissaient à chaque cran) : le fond seulement
    // autour du nom, de la ligne, des bobines et des deux coins arrondis du bas, qui peignent chacun leur place
    constexpr int16_t pad = 10; ///< le texte commence à 10 px : les colonnes 10 et 11 du coin (rayon 12) sont pleines
    constexpr uint8_t d = 12, step = 16, r = style::radius_big;
    const int16_t x = body.Left() + pad;
    const uint16_t w = body.Width() - 2 * pad;
    const uint8_t spools = kind == Kind::file ? std::popcount(info.used) : 0;
    const int16_t spool_x = body.Left() + body.Width() - pad - (spools * step - (step - d)); ///< bobines alignées à droite
    const Rect16 name_rect(x, body.Top() + 76, w, height(Font::small));
    const Rect16 line(x, body.Top() + 92, (spools ? spool_x - 4 : x + w) - x, height(Font::small));
    const Rect16 left_corner(text_area.Left(), text_area.Top() + text_area.Height() - r, pad, r);
    const Rect16 right_corner(text_area.Left() + text_area.Width() - pad, left_corner.Top(), pad, r);
    std::array<Rect16, 4 + print_info::max_tools> parts { name_rect, line, left_corner, right_corner };
    size_t count = 4;
    for (int16_t sx = spool_x; count < size_t(4 + spools); sx += step) {
        parts[count++] = Rect16(sx, line.Top() + 2, d, d);
    }
    style::for_each_gap(text_area, std::span<const Rect16>(parts.data(), count), [&](Rect16 gap) {
        display::fill_rect(gap, bg);
    });
    if (!inner) {
        draw_pixels(left_corner, [&](int px, int py) { return spool::mix_quarters(bg, style::screen, spool::corner_beyond_quarters(px, r - 1 - py, r)); });
        draw_pixels(right_corner, [&](int px, int py) { return spool::mix_quarters(bg, style::screen, spool::corner_beyond_quarters(pad - 1 - px, r - 1 - py, r)); });
    }

    std::array<char, 32> name;
    display_name(screen.display_name(*this), kind == Kind::file, name, w / width(Font::small));
    draw_text(name_rect, string_view_utf8::MakeRAM(name.data()), Font::small, style::text_strong, bg);

    switch (kind) {
    case Kind::file: {
        std::array<char, 32> text;
        summary(info, false, text);
        draw_text(line, string_view_utf8::MakeRAM(text.data()), Font::small, style::text_muted, bg);
        // Une bobine pleine par emplacement utilisé
        size_t i = 4;
        for (uint8_t t = 0; t < print_info::max_tools; ++t) {
            if (info.is_used(t)) {
                spool::Look look = Slot::read(slot_of(info, t)).look;
                look.fill_percent = 100;
                draw_spool({ parts[i].Left(), parts[i].Top() }, look, d, bg);
                ++i;
            }
        }
        break;
    }
    case Kind::folder:
        draw_text(line, _("Folder"), Font::small, style::text_muted, bg);
        break;
    case Kind::up:
        draw_text(line, _("Back"), Font::small, style::text_muted, bg);
        break;
    case Kind::none:
        break;
    }
}

void FileTile::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::CLICK:
    case GUI_event_t::TOUCH_CLICK:
        screen.open(*this); // consommé, comme Card
        return;
    case GUI_event_t::KNOB: {
        // Un fichier par cran ; la grille avance d'une rangée quand il sort de l'écran
        auto &ctx = *static_cast<GuiEventContext *>(param);
        if (screen.knob(*this, ctx.event.value<gui_event::KnobEvent>().diff)) {
            ctx.accept();
            return;
        }
        break;
    }
    default:
        break;
    }
    window_t::windowEvent(sender, event, param);
}

FileThumb::FileThumb(ScreenFiles &screen, const FileTile &tile, uint8_t index)
    : window_t(&screen, Rect16(tile_body(index).Left(), tile_body(index).Top(), tile_body(index).Width(), tile_thumb_h))
    , screen(screen)
    , tile(tile) {}

void FileThumb::unconditionalDraw() {
    const Rect16 box = GetRect();
    image_drawn = tile.kind != FileTile::Kind::file;
    store_checked = false; // ce qui manque se cherche de nouveau en flash externe, puis sur la clé
    screen.thumb_cleared(tile);
    if (tile.kind == FileTile::Kind::none) {
        display::fill_rect(box, style::screen);
        box_shown = false;
        return;
    }
    // P-06 : la case déjà peinte, fond encore valide (ni premier dessin, ni dialogue refermé, ni réveil : ils invalident
    // tout), ne change pas d'une rangée à l'autre : seule la place de l'image (104 × 57, l'icône est dedans) se repeint
    const bool inner = box_shown && HasValidBackground();
    box_shown = true;
    if (tile.kind == FileTile::Kind::file && screen.draw_cached(tile, box, inner)) {
        image_drawn = true;
        return;
    }
    // La case et son icône ; pour un fichier, l'image vient ensuite (ScreenFiles::load_next : flash externe, puis clé), ou
    // l'icône reste
    const Rect16 icon_rect(box.Left() + (box.Width() - 16) / 2, box.Top() + (box.Height() - 16) / 2, 16, 16);
    if (inner) {
        const Rect16 img(box.Left() + (box.Width() - grid_img_w) / 2, box.Top() + (box.Height() - grid_img_h) / 2, grid_img_w, grid_img_h);
        style::for_each_gap(img, std::span<const Rect16>(&icon_rect, 1), [](Rect16 gap) {
            display::fill_rect(gap, style::thumb_back);
        });
    } else {
        display::draw_rounded_rect(box, style::screen, style::thumb_back, style::radius_big, MIC_TOP_LEFT | MIC_TOP_RIGHT);
    }
    const img::Resource &icon = tile.kind == FileTile::Kind::file ? img::print_16x16
        : tile.kind == FileTile::Kind::folder                    ? img::folder_full_16x16
                                                                  : img::folder_up_16x16;
    draw_icon({ icon_rect.Left(), icon_rect.Top() }, icon, style::thumb_back);
}

GridScroll::GridScroll(ScreenFiles &screen, Rect16 rect)
    : window_t(&screen, rect)
    , screen(screen) {}

void GridScroll::unconditionalDraw() {
    // Comme l'indicateur des listes (menu_od3d.cpp) : piste au-dessus, curseur, piste en dessous, chaque pixel peint une
    // fois ; le curseur avance d'une rangée à la fois
    const Rect16 r = GetRect();
    const int count = screen.item_count();
    if (count <= ScreenFiles::tiles_count) {
        display::fill_rect(r, style::screen);
        return;
    }
    constexpr uint8_t radius = 2;
    const int total_rows = (count + ScreenFiles::cols - 1) / ScreenFiles::cols;
    const int16_t h = std::max<int16_t>(r.Height() * ScreenFiles::rows / total_rows, 24);
    const int16_t y = (r.Height() - h) * (screen.first_item() / ScreenFiles::cols) / (total_rows - ScreenFiles::rows);
    const int16_t below = r.Height() - y - h;
    if (y > 0) {
        display::draw_rounded_rect(Rect16(r.Left(), r.Top(), r.Width(), y), style::screen, style::line, radius, MIC_TOP_LEFT | MIC_TOP_RIGHT);
    }
    const uint8_t ends = (y == 0 ? MIC_ALT_CL_TOP_LEFT | MIC_ALT_CL_TOP_RIGHT : 0) | (below == 0 ? MIC_ALT_CL_BOT_LEFT | MIC_ALT_CL_BOT_RIGHT : 0);
    display::draw_rounded_rect(Rect16(r.Left(), r.Top() + y, r.Width(), h), style::line, style::text_muted, radius, uint8_t(MIC_ALL_CORNERS | ends), style::screen);
    if (below > 0) {
        display::draw_rounded_rect(Rect16(r.Left(), r.Top() + y + h, r.Width(), below), style::screen, style::line, radius, MIC_BOT_LEFT | MIC_BOT_RIGHT);
    }
}

ScreenFiles::ScreenFiles()
    : Screen(true)
    , header(this, _("Files \xC2\xB7 USB drive"), true, back)
    , thumbs { { *this, tiles[0], 0 }, { *this, tiles[1], 1 }, { *this, tiles[2], 2 }, { *this, tiles[3], 3 } } // avant les cartes : leur marge passe sur les coins de la vignette
    , tiles { { *this, 0 }, { *this, 1 }, { *this, 2 }, { *this, 3 } }
    , scroll(*this, scroll_rect)
    , tabs(this, TabBar::Tab::print) {
    instance = this;
    opened_ms = ticks_ms();
    background_t0 = 0;
    perf::take_longest_gap_us(); // la plus longue attente se mesure depuis l'ouverture (lignes « u » 3 et 10)
    const uint32_t free_before = xPortGetFreeHeapSize();
    open_caches(); // au retour d'« Avant l'impression », ils sont déjà là (P-05)
    if (dir_cache) {
        view = &dir_cache->view;
    }
    const size_t thumbs_bytes = thumb_cache ? thumb_cache->capacity() : 0;
    metric_record_custom(&metric_od3d_files, " cache=%ui,window=%ii", unsigned(thumbs_bytes), view->WindowSize());
    perf::note_heap(free_before, xPortGetFreeHeapSize(), uint8_t((dir_cache ? 1 : 0) | (info_cache ? 2 : 0) | (thumb_cache ? 4 : 0)), uint8_t(thumbs_bytes / 1024));
}

ScreenFiles::~ScreenFiles() {
    stop_load();
    // Mesure : la plus longue attente de l'interface depuis la page complète (défilements, lecture d'avance)
    perf::note(perf::Step::stall, shown_ms, perf::take_longest_gap_us(), {});
    // P-05 : la fenêtre du dossier reste pour le retour d'« Avant l'impression », sauf si elle prendrait la place de son
    // image, que l'écran Impression reprend (big_thumb) : le dossier est alors relu au retour, comme avant
    if (dir_cache && !big_cache && !heap_allows(sizeof(QoiCache) + 8 * 1024)) {
        release_folder();
    }
    close_caches();
    if (instance == this) {
        instance = nullptr;
    }
}

void ScreenFiles::InitState(screen_init_variant var) {
    if (!var.GetPosition()) {
        // Nouvelle ouverture : racine de la clé, première page. Au retour d'« Avant l'impression », la même place.
        strlcpy(dir.data(), "/usb", dir.size());
        first = 0;
    }
    load(var.GetPosition().has_value()); // P-05 : au retour, la fenêtre gardée sans relire la clé
    if (var.GetPosition()) {
        Screen::InitState(var);
    } else if (tiles[0].IsEnabled()) {
        tiles[0].SetFocus();
    }
}

bool ScreenFiles::in_subfolder() const {
    return strcmp(dir.data(), "/usb") != 0;
}

int ScreenFiles::item_count() const {
    return view->TotalFilesCount() - 1 + (in_subfolder() ? 1 : 0); // la liste compte toujours « .. »
}

void ScreenFiles::load(bool reuse) {
    loaded = true;
    // P-05 : la fenêtre gardée montre encore ce dossier si la clé est la même et que le réseau n'y a rien changé
    const bool kept = reuse && dir_cache && view == &dir_cache->view && dir_cache->mount != 0 && dir_cache->mount == usb_mount()
        && folder_changes == usb_changes();
    if (!kept) {
        const uint32_t start_ms = ticks_ms(), start_us = ticks_us();
        const perf::Usb usb_before = perf::usb;
        view->ChangeDirectory(dir.data(), FileSort::SortPolicy::BY_CRMOD_DATETIME);
        if (dir_cache && view == &dir_cache->view) {
            dir_cache->mount = usb_mount();
        }
        folder_changes = usb_changes();
        perf::note(perf::Step::folder, start_ms, ticks_us() - start_us, perf::usb - usb_before);
        metric_record_custom(&metric_od3d_files, " dir=%ui,n=%ii", unsigned(ticks_diff(ticks_ms(), start_ms)), item_count());
    }
    first = grid::clamp_first(item_count(), cols, rows, first);
    fill();
    // Dans un sous-dossier, le retour (et le balayage) remonte d'un dossier : Prusa ne doit pas fermer l'écran à sa place
    // (balayage sans preneur, délai des menus) ; à la racine, il ferme l'écran
    if (in_subfolder()) {
        ClrMenuTimeoutClose();
    } else {
        SetMenuTimeoutClose();
    }
}

void ScreenFiles::fill() {
    stop_load();
    ready_logged = false;
    shown_ms = ticks_ms();

    // Entrées numérotées -1 (« .. ») à last ; à la racine, « .. » ne s'affiche pas. La page se lit dans la fenêtre en
    // mémoire ; le dossier n'est relu que si elle en sort (grid::window_start). Près de la fin, LazyDirView garde sa
    // fenêtre pleine : on décale alors l'index dans la fenêtre.
    const int count = item_count();
    const int last = view->TotalFilesCount() - 2;
    const int wanted = first - (in_subfolder() ? 1 : 0);
    const uint32_t start_ms = ticks_ms(), start_us = ticks_us();
    const perf::Usb usb_before = perf::usb;
    const int start = view->set_window_offset(grid::window_start(view->TotalFilesCount(), view->WindowSize(), view->window_offset(), wanted, tiles_count));
    if (const perf::Usb read = perf::usb - usb_before; read.commands) {
        perf::note(perf::Step::folder, start_ms, ticks_us() - start_us, read); // la fenêtre du dossier recalée : relu
    }
    const bool was_shown = tiles[0].HasVisibleFlag();
    for (FileTile &t : tiles) {
        const int entry = wanted + t.index;
        FileTile::Kind kind = FileTile::Kind::none;
        uint8_t index = 0;
        if (entry <= last) {
            index = entry - start;
            kind = entry < 0 ? FileTile::Kind::up
                             : (view->display_name_at(index).second == FileSort::EntryType::DIR ? FileTile::Kind::folder : FileTile::Kind::file);
        }
        t.set(kind, index);
        t.set_visible(count > 0);
        thumbs[t.index].set_visible(count > 0);
        invalidate_content(thumbs[t.index]); // P-06 : la case reste, seule la place de l'image se repeint
    }
    if (was_shown != (count > 0)) {
        Invalidate(); // message « Pas de fichier » (ou sa place à repeindre)
    }
    scroll.Invalidate();
    update_title();

    // Une carte vide ne garde pas le focus : la dernière carte pleine le prend (les vides sont en fin de grille)
    if (window_t *focused = get_focused_child_window(); !focused || !focused->IsEnabled()) {
        window_t *last_full = nullptr;
        for (FileTile &t : tiles) {
            if (t.IsEnabled()) {
                last_full = &t;
            }
        }
        if (window_t *w = last_full ? last_full : GetFirstEnabledSubWin()) {
            w->SetFocus();
        }
    }
}

void ScreenFiles::scroll_to(int new_first) {
    new_first = grid::clamp_first(item_count(), cols, rows, new_first);
    if (new_first != first) {
        const uint32_t start_ms = ticks_ms();
        first = new_first;
        fill(); // la carte ciblée garde sa place
        metric_record_custom(&metric_od3d_files, " scroll=%ui", unsigned(ticks_diff(ticks_ms(), start_ms)));
    }
}

void ScreenFiles::change_dir() {
    first = 0;
    load();
    if (tiles[0].IsEnabled()) {
        tiles[0].SetFocus();
    }
}

void ScreenFiles::update_title() {
    const int count = item_count();
    if (count <= tiles_count) {
        header.set_title(_("Files \xC2\xB7 USB drive"));
        return;
    }
    // « Fichiers 5-8/23 » : où l'on est dans la liste
    _("Files").copyToRAM(title_text);
    title_text.back() = '\0';
    const size_t len = strlen(title_text.data());
    snprintf(title_text.data() + len, title_text.size() - len, " %d-%d/%d", first + 1, std::min(first + int(tiles_count), count), count);
    header.set_title(string_view_utf8::MakeRAM(title_text.data()));
}

bool ScreenFiles::path_at(uint8_t index_in_view, std::span<char> out) const {
    const int n = snprintf(out.data(), out.size(), "%s/%s", dir.data(), view->canonical_name_at(index_in_view).first);
    return n > 0 && size_t(n) < out.size();
}

bool ScreenFiles::entry_path(const FileTile &t, std::span<char> out) const {
    return path_at(t.view_index, out);
}

uint32_t ScreenFiles::store_key(uint8_t index_in_view, const char *path) const {
    return thumb_store::key(path, view->time_at(index_in_view), style::thumb_back.raw);
}

const char *ScreenFiles::display_name(const FileTile &t) const {
    return view->display_name_at(t.view_index).first;
}

void ScreenFiles::open(const FileTile &t) {
    std::array<char, filename_defs::path_buffer_size> path;
    switch (t.kind) {
    case FileTile::Kind::file:
        if (entry_path(t, path)) {
            open_preview(path.data(), display_name(t)); // P-05 : le nom long connu, pas relu sur la clé
        }
        break;
    case FileTile::Kind::folder:
        if (entry_path(t, path)) {
            dir = path;
            change_dir();
        }
        break;
    case FileTile::Kind::up:
        back();
        break;
    case FileTile::Kind::none:
        break;
    }
}

void ScreenFiles::back() {
    if (!instance || !instance->in_subfolder()) {
        Screens::Access()->close_screen();
        return;
    }
    if (char *slash = strrchr(dir.data(), '/')) {
        *slash = '\0';
    }
    instance->change_dir();
}

bool ScreenFiles::knob(const FileTile &tile, int step) {
    const auto view_after = grid::step(item_count(), cols, rows, { first, first + tile.index }, step);
    if (!view_after) {
        return false;
    }
    last_input_ms = ticks_ms();
    step_ms = step_ms ? step_ms : last_input_ms;
    fling = 0;
    scroll_to(view_after->first);
    tiles[view_after->focus - first].SetFocus();
    sound::play(SoundType::encoder_move);
    return true;
}

void ScreenFiles::thumb_cleared(const FileTile &tile) {
    if (loading == tile.index) {
        stop_load();
    }
}

bool ScreenFiles::draw_cached(const FileTile &tile, Rect16 box, bool inner) const {
    std::array<char, filename_defs::path_buffer_size> path;
    if (!thumb_cache || !entry_path(tile, path)) {
        return false;
    }
    auto image = thumb_cache->find(InfoCache::key(path.data()));
    if (!image) {
        return false;
    }
    // La case autour de l'image (si elle n'est pas déjà à l'écran), puis l'image : une rangée qui revient ne clignote pas
    const Rect16 img(box.Left() + (box.Width() - grid_img_w) / 2, box.Top() + (box.Height() - grid_img_h) / 2, grid_img_w, grid_img_h);
    static_assert(style::radius_big <= (tile_body(0).Width() - grid_img_w) / 2);
    if (!inner) {
        big_thumb::draw_box(box, img, MIC_TOP_LEFT | MIC_TOP_RIGHT);
    }
    display::draw_img(point_ui16(img.Left(), img.Top()), *image);
    return true;
}

void ScreenFiles::stored_slice(FileTile &tile) {
    // Flash externe (lenteurs du 08/12) : une page déjà vue, même avant un redémarrage, sans lire la clé. Un seul fichier
    // ouvert pour les métadonnées et l'image (avant : deux fois, une dans le geste, une dans le dessin)
    FileThumb &thumb = thumbs[tile.index];
    thumb.set_checked();
    std::array<char, filename_defs::path_buffer_size> path;
    if (!entry_path(tile, path)) {
        return;
    }
    const uint32_t start_us = ticks_us();
    thumb_store::Entry stored(store_key(tile.view_index, path.data()));
    if (!stored.ok()) {
        return; // à lire sur la clé
    }
    if (tile.needs_info()) {
        keep_info(path.data(), stored.info());
        tile.set_info(stored.info());
    }
    if (thumb.missing() && stored.has_image()) {
        const Rect16 box = thumb.GetRect();
        const point_ui16_t at = point_ui16(box.Left() + (box.Width() - grid_img_w) / 2, box.Top() + (box.Height() - grid_img_h) / 2);
        if (thumb_cache) {
            // Posée aussi en RAM : quand la rangée revient, l'image se dessine avec le nom, d'une passe
            scaler.emplace(stored, ScaledQoiReader::Params { .factor = 1, .back = style::thumb_back, .radius = 0, .outside = style::thumb_back });
            if (scaler->open()) {
                thumb_cache->start(InfoCache::key(path.data()), scaler->width(), scaler->height());
                scaler->record = thumb_cache;
                display::draw_img(at, *scaler);
                thumb_cache->finish();
            }
            scaler.reset();
        } else {
            display::draw_img(at, stored);
        }
    }
    thumb.set_drawn(); // ou le G-code n'a pas de vignette : l'icône reste, sans relire la clé
    perf::note(perf::Step::stored, shown_ms, ticks_us() - start_us, {});
}

void ScreenFiles::draw() {
    Screen::draw();
    if (opened_ms) {
        // Onglet ouvert : de la création de la grille (dossier lu compris) à la fin de son premier dessin, noms à l'écran
        perf::note(perf::Step::shown, opened_ms, uint32_t(ticks_diff(ticks_ms(), opened_ms)) * 1000, {});
        opened_ms = 0;
    }
    if (step_ms) {
        metric_record_custom(&metric_od3d_files, " step=%ui", unsigned(ticks_diff(ticks_ms(), step_ms)));
        step_ms = 0;
    }
}

void ScreenFiles::unconditionalDraw() {
    Screen::unconditionalDraw();
    if (item_count() == 0) {
        const string_view_utf8 text = marlin_vars().media_inserted ? _("No printable file") : _("Insert a USB drive");
        draw_text(Rect16(grid_rect.Left(), 130, grid_rect.Width(), height(Font::small)), text, Font::small, style::text_muted, style::screen, Align_t::Center());
    }
}

void ScreenFiles::follow_finger() {
#if HAS_TOUCH()
    const auto at = touchscreen.held_point();
    if (!at || !grid_rect.Contain(touchscreen.held_start())) {
        if (dragging) {
            end_drag(); // levé sans geste reconnu (de travers) : l'inertie quand même
        }
        touching = false;
        return;
    }
    const uint32_t now = ticks_ms();
    if (!touching) {
        // Nouveau contact sur la grille
        touching = true;
        dragging = false;
        drag_first = first;
        last_y = at->y;
        last_touch_ms = now;
        velocity = 0;
        fling = 0;
    }
    last_input_ms = now; // pas de lecture de la clé sous le doigt
    const int dy = at->y - touchscreen.held_start().y;
    if (!dragging && (dy < 0 ? -dy : dy) < drag_min) {
        gui_reset_loop_timer();
        return;
    }
    dragging = true;
    // Vitesse sur des tranches de 40 ms au moins (l'écran tactile ne donne pas une position à chaque tour)
    if (const int32_t dt = ticks_diff(now, last_touch_ms); dt >= 40) {
        velocity = int32_t(at->y - last_y) * 1000 / dt;
        last_y = at->y;
        last_touch_ms = now;
    }
    scroll_to(grid::drag(item_count(), cols, rows, drag_first, dy, row_pitch));
    gui_reset_loop_timer(); // le doigt est suivi à chaque tour de l'interface, pas toutes les 100 ms
#endif
}

void ScreenFiles::end_drag() {
    dragging = false;
    touching = false;
    fling = int8_t(grid::fling_rows(velocity));
    fling_ms = ticks_ms();
    last_input_ms = fling_ms;
}

void ScreenFiles::stop_load() {
    if (thumb_cache) {
        thumb_cache->cancel(); // vignette pas finie : pas gardée
    }
    scaler.reset(); // avant le G-code : il lit sa vignette
    band_gcode.reset();
    loading = -1;
    prefetch.index = -1;
}

// P-07 : la lecture d'une carte en tranches, une par LOOP : ouverture, métadonnées, recherche de la vignette, puis ses
// bandes. Avant, les trois premières étaient d'un seul tenant (jusqu'à ~0,25 s sans réponse de la molette, estimé).

void ScreenFiles::open_slice(FileTile &tile) {
    std::array<char, filename_defs::path_buffer_size> path;
    load_start_ms = ticks_ms();
    longest_band_ms = 0;
    band_gcode.emplace();
    if (!entry_path(tile, path) || !open_gcode(*band_gcode, path.data())) {
        tile.set_info({});
        thumbs[tile.index].set_drawn(); // l'icône reste
        stop_load();
        return;
    }
    loading = tile.index;
    stage = tile.needs_info() ? Stage::meta : Stage::find;
}

namespace {

    /// Une tranche des métadonnées de band_gcode dans reading_info, ~8 ms au plus (start : la première) : true quand elles
    /// sont toutes lues, ok faux si elles ne se lisent pas. Avant, d'un bloc : ~0,3 à 1 s figé pour un .gcode texte (P-14)
    bool metadata_slice(bool start, bool &ok) {
        ok = true;
        if (start) {
            reading_info = {};
            if (!(*band_gcode)->stream_metadata_start()) {
                ok = false;
                return true;
            }
        }
        const uint32_t from = ticks_us();
        return read_metadata_lines(*band_gcode, reading_info, [from] { return ticks_us() - from < meta_slice_us; });
    }

} // namespace

void ScreenFiles::meta_slice() {
    // Les métadonnées d'un .bgcode sont avant ses vignettes : le même fichier ouvert
    FileTile &tile = tiles[loading];
    bool ok = true;
    if (!metadata_slice(stage == Stage::meta, ok)) {
        stage = Stage::meta_lines; // la suite au LOOP suivant : la molette et le doigt sont servis entre deux
        return;
    }
    std::array<char, filename_defs::path_buffer_size> path;
    if (ok && entry_path(tile, path)) {
        keep_info(path.data(), reading_info); // pas gardées si elles ne se lisent pas : la clé peut revenir
    }
    tile.set_info(ok ? reading_info : FileInfo {});
    metric_record_custom(&metric_od3d_files, " info=%ui", unsigned(ticks_diff(ticks_ms(), load_start_ms)));
    stage = Stage::find;
    if (!thumbs[loading].missing()) {
        stop_load(); // image déjà là (cache) : la carte est complète
    }
}

void ScreenFiles::find_slice() {
    FileThumb &thumb = thumbs[loading];
    std::array<char, filename_defs::path_buffer_size> path;
    if (entry_path(tiles[loading], path)) {
        if (AbstractByteReader *qoi = (*band_gcode)->stream_thumbnail_start(thumb_w, thumb_h, IGcodeReader::ImgType::QOI)) {
            stream_image(*band_gcode, path.data());
            scaler.emplace(*qoi, grid_params());
            if (scaler->open()) {
                stage = Stage::bands; // les bandes aux LOOP suivants
                if (thumb_cache) {
                    thumb_cache->start(InfoCache::key(path.data()), scaler->width(), scaler->height());
                    scaler->record = thumb_cache; // gardée en dessinant
                }
                return;
            }
        }
    }
    thumb.set_drawn(); // pas de vignette : l'icône reste (gardé en flash externe au repos, par la lecture d'avance)
    stop_load();
}

bool ScreenFiles::idle_upkeep() {
    // P-08 : un fichier envoyé ou effacé par le réseau : le dossier est relu (une lecture) ; images et métadonnées
    // gardées sont oubliées, un fichier remplacé garderait sinon son ancienne vignette
    if (folder_changes != usb_changes()) {
        forget_file_infos();
        load();
        return true;
    }
    // P-04 : ce qui manque encore (grille ouverte pendant un envoi, tas revenu depuis) ; la page passe dans la fenêtre du
    // dossier, relu une fois
    if (open_caches() && view == &page_view) {
        view = &dir_cache->view;
        load();
        return true;
    }
    return false;
}

void ScreenFiles::load_next() {
    const uint32_t now = ticks_ms();
    // P-08 : la clé est à une impression ou à un envoi (le tas au TLS), ou l'écran dort : rien d'ouvert, ni fichier ni
    // tampon ; la carte en cours reprendra du début. Pendant une impression, les vignettes déjà gardées seulement.
    if (print_uses_usb() || sleep::screen_off()) {
        stop_load();
        return;
    }
    // Cartes de la page qui attendent (une case pas encore dessinée attend son dessin) : flash externe pas encore
    // regardée, puis clé
    uint8_t to_check = 0, to_read = 0;
    int focus = -1;
    const window_t *focused = get_focused_child_window();
    for (const FileTile &t : tiles) {
        const FileThumb &thumb = thumbs[t.index];
        focus = &t == focused ? t.index : focus;
        if ((thumb.missing() || t.needs_info()) && !thumb.IsInvalid() && !t.IsInvalid()) {
            (thumb.checked() ? to_read : to_check) |= uint8_t(1 << t.index);
        }
    }
    if ((to_check || to_read) && prefetch.index >= 0) {
        stop_load(); // la page d'abord ; la lecture d'avance reprendra ce fichier du début
    }
    if (!to_check && !to_read && loading < 0 && !ready_logged && std::ranges::none_of(thumbs, &FileThumb::missing)) {
        ready_logged = true;
        metric_record_custom(&metric_od3d_files, " ready=%ui", unsigned(ticks_diff(now, shown_ms)));
        perf::note(perf::Step::page, shown_ms, perf::take_longest_gap_us(), {}); // la plus longue attente pendant ce temps
    }
    switch (grid::next_work({
        .finger = touching || dragging || fling != 0,
        .idle_ms = uint32_t(std::max<int32_t>(ticks_diff(now, last_input_ms), 0)),
        .background = background_busy(),
        .to_check = loading < 0 && to_check, // une carte en cours de lecture sur la clé se finit d'abord (scaler)
        .to_read = loading >= 0 || to_read,
    })) {
    case grid::Work::none:
        return;
    case grid::Work::stored:
        stored_slice(tiles[grid::next_card(to_check, focus)]);
        gui_reset_loop_timer(); // la carte suivante après le dessin et les entrées, sans attendre 100 ms
        return;
    case grid::Work::usb:
        if (loading < 0 && idle_upkeep()) {
            return;
        }
        usb_slice(to_read, focus);
        return;
    case grid::Work::ahead:
        if (!idle_upkeep()) {
            prefetch_next(); // page complète, au repos : les rangées voisines, d'avance
        }
        return;
    }
}

void ScreenFiles::usb_slice(uint8_t to_read, int focus) {
    const uint32_t now = ticks_ms();
    const uint32_t start_us = ticks_us();
    const perf::Usb usb_before = perf::usb;
    if (loading < 0) {
        if (const int next = grid::next_card(to_read, focus); next >= 0) {
            open_slice(tiles[next]);
        }
    } else if (stage == Stage::meta || stage == Stage::meta_lines) {
        meta_slice();
    } else if (stage == Stage::find) {
        find_slice();
    } else if (FileThumb &thumb = thumbs[loading]; !thumb.IsInvalid()) {
        // Une bande de la vignette, dessinée à sa place dans la case
        const Rect16 box = thumb.GetRect();
        const uint16_t row = scaler->row();
        if (scaler->band(band_rows)) {
            display::draw_img(point_ui16(box.Left() + (box.Width() - scaler->width()) / 2, box.Top() + (box.Height() - scaler->height()) / 2 + row), *scaler);
        }
        if (scaler->done() || scaler->row() == row) { // fini, ou la source s'arrête avant
            if (thumb_cache) {
                thumb_cache->finish(); // gardée en RAM si elle est complète ; en flash externe au repos (prefetch_next)
            }
            thumb.set_drawn();
            longest_band_ms = std::max<uint32_t>(longest_band_ms, ticks_diff(ticks_ms(), now));
            metric_record_custom(&metric_od3d_files, " thumb=%ui,band=%ui", unsigned(ticks_diff(ticks_ms(), load_start_ms)), unsigned(longest_band_ms));
            stop_load();
        }
    } else {
        gui_reset_loop_timer(); // la case à dessiner d'abord
        return;
    }
    longest_band_ms = std::max<uint32_t>(longest_band_ms, ticks_diff(ticks_ms(), now));
    perf::note(perf::Step::card, load_start_ms, ticks_us() - start_us, perf::usb - usb_before);
    gui_reset_loop_timer(); // la tranche suivante après le dessin et les entrées, sans attendre 100 ms
}

bool ScreenFiles::prefetch_next() {
    // La fenêtre du dossier (24 entrées) et le cache en RAM, où l'image est posée avant d'être copiée pour la tâche de
    // fond ; rien pendant un envoi. Jamais pendant une écriture en flash externe (grid::next_work) : exists() l'attendrait
    if (!thumb_cache || !dir_cache || view != &dir_cache->view || transfers::Monitor::instance.id().has_value()) {
        return false;
    }
    std::array<char, filename_defs::path_buffer_size> path;
    if (prefetch.index < 0) {
        // Une entrée regardée par LOOP (un stat de la flash externe, ~1 ms) : la molette reste servie
        if (prefetch.offset != view->window_offset()) {
            prefetch.seen = 0;
            prefetch.offset = view->window_offset();
        }
        const int n = std::min(view->VisibleFilesCount(), 32);
        int i = 0;
        while (i < n && (prefetch.seen & (uint32_t(1) << i))) {
            ++i;
        }
        if (i == n) {
            return false; // toute la fenêtre est gardée
        }
        prefetch.seen |= uint32_t(1) << i;
        if (view->display_name_at(i).second != FileSort::EntryType::FILE || !path_at(i, path)) {
            gui_reset_loop_timer();
            return true;
        }
        const uint32_t key = store_key(i, path.data());
        if (!thumb_store::exists(key)) {
            // Déjà lue (la page, à l'ouverture ou en défilant) : copiée pour la tâche de fond, sans relire la clé
            const auto info = cached_file_info(path.data());
            if (auto image = info ? thumb_cache->find(InfoCache::key(path.data())) : std::nullopt) {
                store_later(key, *info, image);
            } else {
                prefetch = { .index = int8_t(i), .stage = Prefetch::Stage::open, .seen = prefetch.seen, .offset = prefetch.offset, .key = key, .start_ms = ticks_ms() };
            }
        }
        gui_reset_loop_timer();
        return true;
    }
    if (!path_at(prefetch.index, path)) {
        stop_load();
        return true;
    }
    const uint32_t start_us = ticks_us();
    const perf::Usb usb_before = perf::usb;
    switch (prefetch.stage) {
    case Prefetch::Stage::open:
        band_gcode.emplace();
        if (open_gcode(*band_gcode, path.data())) {
            prefetch.stage = Prefetch::Stage::meta;
        } else {
            stop_load();
        }
        break;
    case Prefetch::Stage::meta:
    case Prefetch::Stage::meta_lines: {
        bool ok = true;
        if (!metadata_slice(prefetch.stage == Prefetch::Stage::meta, ok)) {
            prefetch.stage = Prefetch::Stage::meta_lines; // la suite au LOOP suivant
        } else if (ok) {
            keep_info(path.data(), reading_info); // la rangée qui viendra les montre sans relire la clé
            prefetch.stage = Prefetch::Stage::find;
        } else {
            stop_load(); // illisible : la page le relira quand elle le montrera
        }
        break;
    }
    case Prefetch::Stage::find:
        if (AbstractByteReader *qoi = (*band_gcode)->stream_thumbnail_start(thumb_w, thumb_h, IGcodeReader::ImgType::QOI)) {
            stream_image(*band_gcode, path.data());
            scaler.emplace(*qoi, grid_params());
            if (scaler->open()) {
                thumb_cache->start(InfoCache::key(path.data()), scaler->width(), scaler->height());
                scaler->record = thumb_cache;
                prefetch.stage = Prefetch::Stage::bands;
                break;
            }
        }
        store_later(prefetch.key, reading_info, std::nullopt); // pas de vignette : l'icône, sans relire la clé
        stop_load();
        break;
    case Prefetch::Stage::bands: {
        const uint16_t row = scaler->row();
        if (scaler->band(band_rows)) {
            skip_band(*scaler); // décodée sans être dessinée
        }
        if (scaler->done() || scaler->row() == row) {
            thumb_cache->finish(); // gardée si elle est complète
            if (auto image = thumb_cache->find(InfoCache::key(path.data()))) {
                store_later(prefetch.key, reading_info, image); // écrite par la tâche de fond
            }
            stop_load();
        }
        break;
    }
    }
    perf::note(perf::Step::ahead, prefetch.start_ms, ticks_us() - start_us, perf::usb - usb_before);
    gui_reset_loop_timer();
    return true;
}

void ScreenFiles::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        if (!loaded) {
            load(); // si InitState n'a pas été appelé
        }
        if (!GetFirstDialog()) {
            follow_finger();
            if (fling != 0 && ticks_diff(ticks_ms(), fling_ms) >= int32_t(fling_step_ms)) {
                // Inertie : une rangée de plus, jusqu'au bout de la liste
                const int step = fling > 0 ? 1 : -1;
                const int before = first;
                scroll_to(first + step * cols);
                fling = first == before ? 0 : int8_t(fling - step);
                fling_ms = last_input_ms = ticks_ms();
            }
            if (fling != 0) {
                gui_reset_loop_timer();
            }
            load_next(); // pas sous un dialogue : chaque lecture de la clé le ralentirait
        }
        break;
    case GUI_event_t::KNOB:
    case GUI_event_t::CLICK:
        last_input_ms = ticks_ms();
        fling = 0;
        break;
    case GUI_event_t::TOUCH_CLICK:
        last_input_ms = ticks_ms();
        if (dragging) {
            end_drag(); // le doigt est revenu près de son départ : la grille a bougé, ce n'est pas un toucher
            return;
        }
        fling = 0;
        break;
    case GUI_event_t::MEDIA:
        if (const auto state = MediaState_t(int(param)); state == MediaState_t::inserted || state == MediaState_t::removed) {
            forget_file_infos();
            strlcpy(dir.data(), "/usb", dir.size());
            change_dir();
        }
        break;
    case GUI_event_t::TOUCH_SWIPE_UP:
    case GUI_event_t::TOUCH_SWIPE_DOWN:
        last_input_ms = ticks_ms();
        if (dragging) {
            end_drag(); // la grille a suivi le doigt : le lancer continue de quelques rangées
        } else {
            // Balayage trop rapide pour être suivi : une page
            fling = 0;
            scroll_to(first + (event == GUI_event_t::TOUCH_SWIPE_UP ? 1 : -1) * tiles_count);
        }
        return;
    default:
        break;
    }
    Screen::windowEvent(sender, event, param);
}

// ---- Avant l'impression ----

std::array<char, filename_defs::path_buffer_size> ScreenPreview::path {};

ScreenPreview::Button::Button(window_t *parent, Rect16 body, Action action, bool primary)
    : Card(parent, style::with_ring(body), action, primary ? style::accent : style::secondary, style::screen, style::radius_big)
    , primary(primary) {}

void ScreenPreview::Button::set_active(bool set) {
    if (set != active) {
        active = set;
        body_color = active && primary ? style::accent : style::secondary;
        Invalidate();
    }
}

void ScreenPreview::Button::draw_content(Rect16 body) {
    const string_view_utf8 label = primary ? _("Print now") : _("Map colours");
    const Color fg = !active ? style::text_faint : (primary ? style::on_accent : style::text);
    const uint16_t text_w = label.computeNumUtf8Chars() * width(Font::small);
    const int16_t y = body.Top() + (body.Height() - height(Font::small)) / 2;
    if (!primary) {
        draw_text(Rect16(body.Left(), y, body.Width(), height(Font::small)), label, Font::small, fg, fill(), Align_t::Center());
        return;
    }
    const int16_t x = body.Left() + (body.Width() - 16 - 6 - text_w) / 2;
    const ropfn rop = active ? ropfn { .swap_bw = has_swapped_bw::yes } : ropfn { .shadow = is_shadowed::yes };
    draw_icon({ x, y }, img::print_16x16, fill(), rop);
    draw_text(Rect16(x + 16 + 6, y, text_w, height(Font::small)), label, Font::small, fg, fill());
}

PreviewThumb::PreviewThumb(window_t *parent, Rect16 rect, const char *path)
    : window_t(parent, rect)
    , path(path) {}

PreviewThumb::~PreviewThumb() {
    big_thumb::stop(scaler);
    big_thumb::release();
}

void PreviewThumb::unconditionalDraw() {
    const Rect16 box = GetRect();
    big_thumb::stop(scaler); // une lecture commencée reprend du début
    loading = false;
    // Gardée (retour à l'aperçu) : l'image et ses coins, d'une passe
    image_drawn = big_thumb::draw_cached(path, preview_params(), point_ui16(box.Left(), box.Top()), scaler);
    if (image_drawn) {
        return;
    }
    display::draw_rounded_rect(box, style::screen, style::thumb_back, style::radius_small, MIC_ALL_CORNERS);
    draw_icon({ int16_t(box.Left() + (box.Width() - 16) / 2), int16_t(box.Top() + (box.Height() - 16) / 2) }, img::print_16x16, style::thumb_back);
}

void PreviewThumb::load_step() {
    if (image_drawn) {
        return;
    }
    if (print_uses_usb() || sleep::screen_off()) {
        // P-08 : la clé est à une impression ou à un envoi, ou l'écran dort : rien d'ouvert (fichier, tampon de 4 Ko) ;
        // la case et son icône restent, la lecture reprendra du début
        if (loading) {
            big_thumb::stop(scaler);
            loading = false;
        }
        return;
    }
    if (!IsInvalid()) {
        // Par bandes de 8 lignes, comme la grille : l'écran répond pendant la lecture (avant : figé d'un bloc)
        const uint32_t start_us = ticks_us();
        const perf::Usb usb_before = perf::usb;
        if (!loading) {
            load_start_ms = ticks_ms();
        }
        loading = loading ? big_thumb::step(scaler, point_ui16(GetRect().Left(), GetRect().Top())) : big_thumb::start(path, preview_params(), scaler);
        image_drawn = !loading; // fini, ou pas de vignette (l'icône reste)
        perf::note(perf::Step::preview_image, load_start_ms, ticks_us() - start_us, perf::usb - usb_before);
    }
    if (!image_drawn) {
        gui_reset_loop_timer(); // la case à dessiner d'abord, ou la bande suivante : sans attendre 100 ms
    }
}

ScreenPreview::MeshChoice::MeshChoice(window_t *parent, Rect16 body, bool shown)
    : Card(parent, style::with_ring(body), [] { mesh_reuse = !mesh_reuse.value_or(true); }, style::secondary, style::screen, style::radius_big) {
    set_visible(shown);
    set_enabled(shown);
}

void ScreenPreview::MeshChoice::draw_content(Rect16 body) {
    // « Maillage », puis l'interrupteur et « repris » ou « nouveau » à places fixes : un changement repeint tout le texte.
    // Le titre s'arrête avant les coins arrondis du haut (le fond d'un texte de toute la largeur les repeignait en carré)
    const Color bg = fill();
    const bool reuse = mesh_reuse.value_or(false);
    draw_text(layout::clear_of_corners(body, radius, Rect16(body.Left(), body.Top() + 4, body.Width(), height(Font::small))), _("Bed mesh"), Font::small, style::text_muted, bg, Align_t::Center());
    const int16_t x = body.Left() + 4, y = body.Top() + 22;
    draw_icon({ x, y }, reuse ? img::switch_on_36x18 : img::switch_off_36x18, bg);
    draw_text(Rect16(x + 39, y + 1, body.Left() + body.Width() - 4 - (x + 39), height(Font::small)), reuse ? _("Reused") : _("Probed"), Font::small, style::text_strong, bg);
}

void ScreenPreview::MeshChoice::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    Card::windowEvent(sender, event, param);
    if (event == GUI_event_t::CLICK || event == GUI_event_t::TOUCH_CLICK) {
        invalidate_content();
    }
}

namespace {
    // Contenu d'une option (corps de 228 × 41) : libellé en haut, valeur dessous, à places fixes. Rien ne touche les coins
    // arrondis : les cartes « Vitesse » et « Absorption » de la bêta peignaient le fond de leurs textes sur toute leur
    // largeur, par-dessus l'arrondi des coins (« les rectangles sont bugués », 08/12 la nuit)
    constexpr Rect16 option_label(Rect16 b) { return { int16_t(b.Left() + 6), int16_t(b.Top() + 4), uint16_t(b.Width() - 12), layout::small_h }; }
    constexpr Rect16 option_value(Rect16 b) { return { int16_t(b.Left() + 8), int16_t(b.Top() + 21), uint16_t(b.Width() - 16), layout::small_h }; }
    constexpr Rect16 option_switch(Rect16 b) { return { int16_t(b.Left() + 8), int16_t(b.Top() + 20), 36, 18 }; } ///< img::switch_on_36x18
    constexpr Rect16 option_arrow(Rect16 b) { return { int16_t(option_value(b).Right() - 9), option_value(b).Top(), 10, 16 }; } ///< img::arrow_right_10x16
    static_assert(layout::inside_body(option_body(0), style::radius, option_label(option_body(0))) && layout::inside_body(option_body(0), style::radius, option_value(option_body(0))));
    static_assert(layout::inside_body(option_body(0), style::radius, option_switch(option_body(0))) && layout::inside_body(option_body(0), style::radius, option_arrow(option_body(0))));
    static_assert(!layout::overlap(option_label(option_body(0)), option_value(option_body(0))) && !layout::overlap(option_label(option_body(0)), option_switch(option_body(0))));
    static_assert(option_label(option_body(0)).Width() >= 24 * 9, "« Stabilisation de la buse » en entier");
    // « Maillage » : l'interrupteur et « Nouveau » (7 caractères) dans la partie pleine du corps
    static_assert(layout::inside_body(mesh_body, style::radius_big, Rect16(mesh_body.Left() + 4, mesh_body.Top() + 22, 36, 18)));
    static_assert(layout::inside_body(mesh_body, style::radius_big, Rect16(mesh_body.Left() + 43, mesh_body.Top() + 23, mesh_body.Width() - 47, layout::small_h)));

    /// Libellés des modes (mêmes textes que Ajuster › Vitesse), dont seule la 1re ligne s'affiche ici
    constexpr std::array<const char *, speed_mode::percents.size()> speed_labels {
        N_("Quiet\n80%, quieter fans"),
        N_("Normal\n100%"),
        N_("Fast\n130%"),
        N_("Very fast\n160%"),
        N_("Ultra fast\n250%"),
    };

    /// Libellés des options : les titres des mêmes réglages dans les Réglages (1re ligne), sans texte nouveau
    constexpr std::array<const char *, 4> option_labels {
        N_("Speed"),
        N_("Build plate"),
        N_("Bed heat soak\nOff: faster, uneven 1st layer"),
        N_("Nozzle settle wait\nOff: no 5 s pause at each heat-up"),
    };

    /// 1re ligne d'un texte (titre et aide des Réglages, mode de vitesse)
    void first_line(const string_view_utf8 &text, std::span<char> out) {
        text.copyToRAM(out);
        if (char *nl = strchr(out.data(), '\n')) {
            *nl = '\0';
        }
    }

    void next_speed() {
        speed_choice = speed_mode::next(speed_choice);
    }

    /// Le plateau posé, dans la même liste que Réglages › Plateau. Pas de défilement au toucher : changer de plateau oublie
    /// le maillage gardé (plate::set_current)
    void choose_plate() {
        const dialog_menu_virtual::Config config {
            .title = _("Build plate"),
            .item_count = int(plate::Id::count) + 1, // + Retour
            .focused_item = int(plate::current()) + 1,
            .setup_f = [](int index, dialog_menu_virtual::ItemVariant &variant) {
                if (index == 0) {
                    variant.emplace<MI_RETURN>();
                } else {
                    variant.emplace<dialog_menu_virtual::MenuItem>().SetLabel(plate_name(plate::id_of(uint8_t(index - 1))));
                }
            },
        };
        if (const auto result = dialog_menu_virtual::execute(config); result && *result > 0) {
            plate::set_current(plate::id_of(uint8_t(*result - 1)));
        }
    }

    /// Absorption du plateau ou stabilisation de la buse (Réglages › Impression, heat_soak) : true, l'attente a lieu
    bool soak_on(heat_soak::Off bit) {
        return !(od3d_store().od3d_heat_soak_off.get() & bit);
    }

    void toggle_soak(heat_soak::Off bit) {
        od3d_store().od3d_heat_soak_off.set(heat_soak::with(od3d_store().od3d_heat_soak_off.get(), bit, soak_on(bit)));
    }
} // namespace

Card::Action ScreenPreview::Option::action_of(Kind kind) {
    switch (kind) {
    case Kind::speed:
        return next_speed;
    case Kind::plate:
        return choose_plate;
    case Kind::bed_soak:
        return [] { toggle_soak(heat_soak::bed_off); };
    case Kind::nozzle_soak:
        return [] { toggle_soak(heat_soak::nozzle_off); };
    }
    return nullptr;
}

ScreenPreview::Option::Option(ScreenPreview &screen, Rect16 body, Kind kind)
    : Card(&screen, style::with_ring(body), action_of(kind))
    , screen(screen)
    , kind(kind) {}

void ScreenPreview::Option::draw_content(Rect16 body) {
    const Color bg = fill();
    std::array<char, 48> text;
    first_line(_(option_labels[std::to_underlying(kind)]), text);
    draw_text(option_label(body), string_view_utf8::MakeRAM(text.data()), Font::small, style::text_muted, bg);
    const Rect16 value = option_value(body);
    switch (kind) {
    case Kind::speed: {
        std::array<char, 24> mode;
        first_line(_(speed_labels[std::to_underlying(speed_choice)]), mode);
        snprintf(text.data(), text.size(), "%u %%%s%s", unsigned(speed_mode::percent(speed_choice)), dot, mode.data());
        draw_icon({ value.Left(), value.Top() }, img::speed_16x16, bg);
        draw_text(Rect16(value.Left() + 20, value.Top(), value.Width() - 20, value.Height()), string_view_utf8::MakeRAM(text.data()), Font::small, style::text_strong, bg);
        return;
    }
    case Kind::plate: {
        // La flèche : un toucher ouvre la liste des plateaux
        const Rect16 arrow = option_arrow(body);
        draw_text(Rect16::fromLTRB(value.Left(), value.Top(), arrow.Left() - 4, value.Bottom() + 1), plate_name(plate::current()), Font::small, style::text_strong, bg);
        draw_icon({ arrow.Left(), arrow.Top() }, img::arrow_right_10x16, bg);
        return;
    }
    case Kind::bed_soak:
    case Kind::nozzle_soak: {
        const bool on = soak_on(kind == Kind::bed_soak ? heat_soak::bed_off : heat_soak::nozzle_off);
        const Rect16 sw = option_switch(body);
        draw_icon({ sw.Left(), sw.Top() }, on ? img::switch_on_36x18 : img::switch_off_36x18, bg);
        draw_text(Rect16::fromLTRB(sw.Right() + 5, value.Top(), value.Right() + 1, value.Bottom() + 1), on ? _("Yes") : _("No"), Font::small, style::text_strong, bg);
        return;
    }
    }
}

void ScreenPreview::Option::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event != GUI_event_t::CLICK && event != GUI_event_t::TOUCH_CLICK) {
        Card::windowEvent(sender, event, param);
        return;
    }
    const plate::Id before = plate::current();
    Card::windowEvent(sender, event, param);
    if (plate::current() != before) {
        screen.plate_changed();
    } else {
        invalidate_content();
    }
}

ScreenPreview::ScreenPreview()
    : Screen(true)
    , mesh_offered(mesh_memory::offered())
    , header(this, _("Before printing"), true)
    , thumb(this, preview_img, path.data())
    , speed_row(*this, option_body(0), Option::Kind::speed)
    , plate_row(*this, option_body(1), Option::Kind::plate)
    , bed_row(*this, option_body(2), Option::Kind::bed_soak)
    , nozzle_row(*this, option_body(3), Option::Kind::nozzle_soak)
    , print(this, mesh_offered ? print_narrow_body : print_body, print_now, true)
    , mesh(this, mesh_body, mesh_offered)
    , map(this, map_body, map_colours, false)
    , tabs(this, TabBar::Tab::print)
    , name_panel(*this, name_rect, InfoPanel::Part::name)
    , summary(*this, summary_rect, InfoPanel::Part::summary)
    , list(*this, spools_rect, InfoPanel::Part::list) {
    speed_choice = speed_mode::Mode::normal; // pour cette impression seulement : Normal à chaque ouverture
    // Par défaut le réglage (désactivé : nouveau) ; pour cette impression seulement
    mesh_reuse = mesh_offered ? std::optional(mesh_memory::max_age_hours() != 0) : std::nullopt;
    const uint32_t start_ms = ticks_ms(), start_us = ticks_us();
    const perf::Usb usb_before = perf::usb;
    info = read_file_info(path.data()); // en général déjà lu par la grille (cache)
    // P-05 : le nom affiché, rangé après le chemin par la grille (open_preview) ; sinon (accueil) cherché dans le dossier
    const size_t len = strlen(path.data());
    const char *given = len + 1 < path.size() ? path.data() + len + 1 : "";
    std::array<char, filename_defs::filename_buffer_size> lfn;
    if (!given[0]) {
        std::array<char, filename_defs::path_buffer_size> sfn = path; // get_LFN veut un chemin modifiable
        get_LFN(lfn.data(), lfn.size(), sfn.data());
        given = lfn.data();
    }
    display_name(given, true, name, name_rect.Width() / width(Font::normal));
    perf::note(perf::Step::preview, start_ms, ticks_us() - start_us, perf::usb - usb_before);
    update_buttons();
    print.SetFocus();
}

ScreenPreview::~ScreenPreview() {
    close_caches(); // ouvert depuis la grille : les caches restent pour son retour, sinon ils sont rendus
}

void ScreenPreview::update_buttons() {
    const bool active = can_print();
    print.set_active(active);
    map.set_active(active);
}

void ScreenPreview::plate_changed() {
    // Un autre plateau oublie le maillage gardé (plate::set_current) : « Maillage » s'en va, « Imprimer » reprend sa place
    if (mesh.IsVisible() && !mesh_memory::offered()) {
        mesh_reuse = std::nullopt;
        mesh.set_visible(false);
        mesh.set_enabled(false);
        print.SetRect(style::with_ring(print_body));
    }
    Invalidate(); // la ligne « Plateau », l'alerte du lit, les boutons
}

ScreenPreview::InfoPanel::InfoPanel(ScreenPreview &screen, Rect16 rect, Part part)
    : window_t(&screen, rect)
    , screen(screen)
    , part(part) {}

void ScreenPreview::InfoPanel::unconditionalDraw() {
    switch (part) {
    case Part::name:
        draw_text(GetRect(), string_view_utf8::MakeRAM(screen.name.data()), Font::normal, style::text_strong, style::screen);
        break;
    case Part::summary:
        screen.draw_summary(GetRect());
        break;
    case Part::list:
        screen.draw_list(GetRect());
        break;
    }
}

void ScreenPreview::draw_summary(Rect16 area) {
    // Durée, puis « grammes · mètres », à droite de la vignette et centrés sur elle. P-09 : les morceaux relevés d'abord,
    // le fond peint une fois entre eux, puis chacun avec son fond
    const int16_t top = area.Top() + (area.Height() - 2 * height(Font::small)) / 2;
    const Rect16 parts[] = {
        Rect16(area.Left(), top, area.Width(), height(Font::small)),
        Rect16(area.Left(), top + height(Font::small), area.Width(), height(Font::small)),
    };
    style::for_each_gap(area, parts, [](Rect16 gap) {
        display::fill_rect(gap, style::screen);
    });
    std::array<char, 24> text {};
    if (info.seconds) {
        print_info::format_hm(info.seconds, text.data(), text.size());
    }
    draw_text(parts[0], string_view_utf8::MakeRAM(text.data()), Font::small, style::text_muted, style::screen);
    int len = 0;
    text[0] = '\0';
    if (info.used) {
        len = snprintf(text.data(), text.size(), "%.0f g", double(info.total_grams()));
    }
    if (info.millimeters > 0 && len >= 0 && size_t(len) < text.size()) {
        snprintf(text.data() + len, text.size() - len, "%s%.1f m", len ? dot : "", double(info.millimeters / 1000));
    }
    draw_text(parts[1], string_view_utf8::MakeRAM(text.data()), Font::small, style::text_muted, style::screen);
}

void ScreenPreview::draw_list(Rect16 area) {
    // Une ligne par emplacement utilisé : bobine, « n · matière chargée », grammes du fichier (en jaune s'ils dépassent
    // le reste de la bobine, F13). Rien sur le PA avant l'impression (demande du 08/12 : « je veux pas que le PA soit
    // présenté au début de chaque impression »). Puis les alertes, sous la dernière ligne. P-09 : les morceaux relevés
    // d'abord, le fond peint une fois entre eux, puis chacun avec son fond
    // INDX, plus de 5 têtes (IF-02) : deux colonnes de 4 lignes (bobine, « n · matière », grammes)
    const uint16_t w = area.Width();
    std::array<Rect16, 1 + 3 * print_info::max_tools> parts;
    const uint8_t used = uint8_t(std::popcount(info.used));
    const uint16_t col_w = used > 5 ? w / 2 : w;
    size_t n = 0;
    for (uint8_t t = 0, k = 0; t < print_info::max_tools; ++t) {
        if (info.is_used(t)) {
            const print_info::RowPlace at = print_info::row_place(k++, used);
            const int16_t x = area.Left() + at.col * col_w, y = area.Top() + rows_pitch * at.row;
            parts[n++] = Rect16(x, y, 16, 16);
            if (used > 5) {
                // 114 px : « 7 PETG » (6 caractères de 9 px), puis « 123g » à droite, 4 px avant la colonne suivante
                parts[n++] = Rect16(x + 20, y, 54, height(Font::small));
                parts[n++] = Rect16(x + 74, y, col_w - 78, height(Font::small));
            } else {
                // « 5 · PLA-CF » et 16 caractères, puis « 1234 g » à droite
                parts[n++] = Rect16(x + 22, y, 144, height(Font::small));
                parts[n++] = Rect16(x + 168, y, w - 168, height(Font::small));
            }
        }
    }
    const Rect16 alerts = Rect16::fromLTRB(area.Left(), area.Top() + print_info::list_rows(used) * rows_pitch + 2, area.Right() + 1, area.Bottom() + 1);
    parts[n++] = alerts;
    style::for_each_gap(area, std::span<const Rect16>(parts.data(), n), [](Rect16 gap) {
        display::fill_rect(gap, style::screen);
    });

    std::array<char, 40> text;
    size_t i = 0;
    for (uint8_t t = 0; t < print_info::max_tools; ++t) {
        if (!info.is_used(t)) {
            continue;
        }
        const uint8_t s = slot_of(info, t);
        const Slot slot = Slot::read(s);
        draw_spool({ parts[i].Left(), parts[i].Top() }, slot.look, 16, style::screen);
        if (used > 5) {
            snprintf(text.data(), text.size(), "%d %s", s + 1, slot.material.data()); // deux colonnes : « 7 PLA »
        } else {
            snprintf(text.data(), text.size(), "%d%s%s", s + 1, dot, slot.material.data());
        }
        draw_text(parts[i + 1], string_view_utf8::MakeRAM(text.data()), Font::small, style::text_strong, style::screen);
#if HAS_MMU2() // F13 : poids des bobines du MMU
        const auto usage = spool_usage::report(s);
        const bool too_little = usage && slot.look.filament && spool_usage::not_enough(info.grams[t], usage->remaining_g);
#else
        constexpr bool too_little = false;
#endif
        snprintf(text.data(), text.size(), used > 5 ? "%.0fg" : "%.0f g", double(info.grams[t]));
        draw_text(parts[i + 2], string_view_utf8::MakeRAM(text.data()), Font::small, too_little ? style::warning : style::text_muted, style::screen, Align_t::RightCenter());
        i += 3;
    }
    draw_alerts(alerts);
}

void ScreenPreview::draw_alerts(Rect16 area) {
    int mismatch = -1, shortage = -1, too_cold = -1;
    float shortage_left = 0;
    Slot mismatch_slot;
    for (uint8_t t = 0; t < print_info::max_tools; ++t) {
        if (!info.is_used(t)) {
            continue;
        }
        // Indices des alertes : l'outil du fichier ; slot_of donne son emplacement (bobine, mesures, numéro affiché)
        const uint8_t s = slot_of(info, t);
        const Slot slot = Slot::read(s);
#if HAS_MMU2() // F13 : poids des bobines du MMU
        if (const auto usage = spool_usage::report(s); shortage < 0 && usage && slot.look.filament && spool_usage::not_enough(info.grams[t], usage->remaining_g)) {
            shortage = t;
            shortage_left = usage->remaining_g;
        }
#endif
        if (mismatch < 0 && info.types[t][0] && slot.look.filament && strcasecmp(info.types[t].data(), slot.material.data()) != 0) {
            mismatch = t;
            mismatch_slot = slot;
        }
#if HAS_LOADCELL() && HAS_MMU2()
        // F6 : le fichier imprime cette bobine sous la température minimale mesurée (même buse, même matière)
        if (too_cold < 0 && slot.look.filament && calib::below_min_temperature(info.nozzle[t], calib::record(s))) {
            too_cold = t;
        }
#endif
    }

    // Alertes (§3.10) : la bobine n'a pas assez de filament pour le fichier (F13 ; la fin d'une bobine n'arrête pas
    // l'impression, le capteur la met en pause) ; la matière chargée n'est pas celle du fichier (Prusa la vérifie aussi
    // au départ) ; le fichier l'imprime sous sa température minimale mesurée (F6). Chacune sur ses lignes, en entier.
    StringViewUtf8Parameters<24> shortage_params, mismatch_params, cold_params;
    StringViewUtf8Parameters<32> plate_params;
    string_view_utf8 warnings[4];
    int count = 0;
    if (shortage >= 0) {
        warnings[count++] = _("Slot %d: %d g needed, about %d g left").formatted(shortage_params, slot_of(info, shortage) + 1, int(std::lround(info.grams[shortage])), int(shortage_left));
    }
    if (mismatch >= 0) {
        // La matière de la bobine posée sur l'emplacement, pas ce qui est dans la buse (« chargé » se lisait ainsi, 25/11)
        warnings[count++] = (HAS_TOOLCHANGER() ? _("Head %d: %s in the file, %s spool") : _("Slot %d: %s in the file, %s spool")) // INDX : têtes (IF-05)
                                .formatted(mismatch_params, slot_of(info, mismatch) + 1, info.types[mismatch].data(), mismatch_slot.material.data());
    }
#if HAS_LOADCELL() && HAS_MMU2()
    if (too_cold >= 0) {
        warnings[count++] = _("Slot %d: %d° requested, measured minimum %d°").formatted(cold_params, slot_of(info, too_cold) + 1, int(info.nozzle[too_cold]), int(calib::record(slot_of(info, too_cold)).min_temperature));
    }
#endif
    // OneDrop3D (08/12) : le lit qu'un plateau froid impose, autre que celui du fichier (en dernier). Le plateau posé
    // lui-même est sur la ligne « Plateau » (08/12 la nuit) : plus d'alerte pour lui seul
    if (const plate::Id pid = plate::current(); pid != plate::Id::prusa) {
        std::array<plate::Material, print_info::max_tools> used {};
        size_t n = 0;
        for (uint8_t t = 0; t < print_info::max_tools; ++t) {
            if (info.is_used(t)) {
                used[n++] = plate::material_of(info.types[t].data());
            }
        }
        const int16_t bed = info.bed();
        if (const int16_t target = plate::bed_target(bed, pid, std::span(used.data(), n), plate::temps()); target != bed) {
            std::array<char, 24> name;
            plate_name(pid).copyToRAM(name.data(), name.size());
            warnings[count++] = _("Plate: %s, bed %d° instead of %d°").formatted(plate_params, name.data(), int(target), int(bed));
        }
    }
    if (count > 0 && !std::exchange(alert_sounded, true)) {
        ui_sounds::play(ui_sounds::Cue::alert);
    }
    // Le bandeau entier d'une passe, sous la liste : les alertes qui tiennent en entier dans ses lignes (2 sous 5
    // emplacements), celles de filament d'abord (jamais une alerte coupée), un petit écart entre elles, puis le fond
    const uint16_t line_h = height(Font::small);
    std::array<uint8_t, 4> lines {}; // une par alerte de warnings
    for (int i = 0; i < count; ++i) {
        lines[i] = RectTextLayout::compute_line_count(warnings[i], area.Width() / width(Font::small));
    }
    const uint8_t shown = print_info::fit_alerts(std::span(lines.data(), count), area.Height() / line_h);
    int used_lines = 0;
    for (int i = 0; i < count; ++i) {
        used_lines += (shown & (1 << i)) ? lines[i] : 0;
    }
    const int shown_count = std::popcount(shown);
    const int gap = shown_count > 1 ? std::min(4, (area.Height() - used_lines * line_h) / (shown_count - 1)) : 0;
    int16_t y = area.Top();
    for (int i = 0, left = shown_count; i < count; ++i) {
        if (shown & (1 << i)) {
            // La dernière va jusqu'en bas du bandeau : son fond le finit
            const int16_t bottom = --left ? y + lines[i] * line_h + gap : area.Bottom() + 1;
            render_text_align(Rect16::fromLTRB(area.Left(), y, area.Right() + 1, bottom), warnings[i], Font::small, style::screen, style::warning, {},
                text_flags(Align_t::LeftTop(), is_multiline::yes, check_overflow::no));
            y = bottom;
        }
    }
    if (shown_count == 0) {
        display::fill_rect(area, style::screen);
    }
}

void ScreenPreview::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP || event == GUI_event_t::MEDIA) {
        update_buttons();
    }
    if (event == GUI_event_t::LOOP && !GetFirstDialog()) {
        thumb.load_step(); // après le premier dessin de l'écran ; rien d'ouvert pendant la veille
    }
    Screen::windowEvent(sender, event, param);
}

} // namespace od3d
