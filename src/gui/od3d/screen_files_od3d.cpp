/// @file
#include "screen_files_od3d.hpp"
#include "accelerometer_guide_od3d.hpp" // accelerometer_off_nozzle
#include "screen_printing_od3d.hpp"
#include "layout_od3d.hpp"
#include "perf_od3d.hpp"
#include "sleep_gui_od3d.hpp"
#include "spool_draw.hpp"
#include "spool_sheet_od3d.hpp"
#include "text_od3d.hpp"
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
#include <feature/od3d/mesh_memory_od3d.hpp>
#include <feature/od3d/plate_od3d.hpp>
#include <feature/od3d/preset_priority_od3d.hpp>
#include <feature/od3d/print_start_math_od3d.hpp>
#include <feature/od3d/heat_soak_od3d.hpp>
#include <feature/od3d/speed_mode_od3d.hpp>
#include <feature/od3d/store_od3d.hpp>
#include "screen_plate_od3d.hpp"
#include <option/has_loadcell.h>
#include <option/has_mmu2.h>
#include <option/has_od3d_stylo.h>
#include <option/has_toolchanger.h>
#if HAS_LOADCELL() && HAS_MMU2()
    #include <feature/od3d/spool_calib_od3d.hpp>
#endif
#if HAS_MMU2()
    #include "atelier_od3d.hpp"
    #include <feature/od3d/spool_assign_od3d.hpp>
    #include <feature/od3d/spool_join_od3d.hpp>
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
#include <print_utils.hpp>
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

    // Grille (page_files_od3d.hpp) : la vignette 313 × 173 réduite au tiers (104 × 57), au milieu du puits de sa carte.
    // Sa taille est dans la clé des caches (mémoire, flash externe) : ne pas la changer
    constexpr uint8_t grid_factor = 3;
    static_assert(thumb_w / grid_factor == grid_image(0).Width() && thumb_h / grid_factor == grid_image(0).Height());
    constexpr int16_t row_pitch = grid_card(FileGridModel::cols).Top() - grid_card(0).Top(); ///< d'une rangée à la suivante : le pas du doigt

    /// Vignette de la grille : 8 lignes par bande (24 de la source, ~10 ms de décodage et une lecture de 4 Ko au plus) ;
    /// l'interface répond entre deux
    constexpr uint16_t band_rows = 8;
    ScaledQoiReader::Params grid_params() { return { .factor = grid_factor, .back = style::thumb_back, .radius = 0, .outside = style::thumb_back }; } // lu au dessin : couleurs du thème

    /// Métadonnées d'un .gcode texte : une tranche s'arrête après ~8 ms (plus une recharge de 4 Ko sur la clé)
    constexpr uint32_t meta_slice_us = 8000;

    // Doigt : la grille suit dès 10 px (comme le défilement de Prusa) ; une rangée d'inertie toutes les 70 ms
    constexpr int16_t drag_min = 10;
    constexpr uint32_t fling_step_ms = 70;

    // Avant l'impression (page_preview_od3d.hpp) : la vignette au cinquième (62 × 34), dans la clé des caches
    constexpr uint8_t preview_factor = 5;
    static_assert(thumb_w / preview_factor == preview::image_w && thumb_h / preview_factor == preview::image_h);
    /// Coins arrondis : la vignette est lissée contre le vrai fond de l'écran (comme la case que la page peint dessous)
    ScaledQoiReader::Params preview_params() { return { .factor = preview_factor, .back = style::thumb_back, .radius = style::radius_small, .outside = style::screen, .at_x = preview::image().Left(), .at_y = preview::image().Top() }; } // lu au dessin : couleurs du thème

    constexpr const char *dot = " \xC2\xB7 "; ///< « · » : dans la police grâce au titre « Fichiers · clé USB » du .po

    /// La matière du fichier n'est pas celle de la bobine posée sur l'emplacement, ou il n'y en a aucune (Prusa le
    /// vérifie aussi au départ ; audit du 22/12, n° 74). Pendant que le MMU se connecte, les emplacements semblent vides
    bool other_material(const FileInfo &info, uint8_t tool, const Slot &slot, bool mmu_connecting) {
        return info.types[tool][0] && (slot.look.filament ? strcasecmp(info.types[tool].data(), slot.material.data()) != 0 : !mmu_connecting);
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
            char grams[12];
            print_info::format_grams(info.total_grams(), grams, sizeof grams); // H13-4/H13-6 : comme l'écran de la bobine
            len += snprintf(out.data() + len, out.size() - len, "%s%s", len ? dot : "", grams);
            len = std::min(len, out.size() - 1);
        }
        if (with_meters && info.millimeters > 0) {
            append("%s%.1f m", info.millimeters / 1000);
        }
    }

    bool can_print() {
        // Comme le serveur : un nouveau départ est accepté aussi après une impression finie ou arrêtée, mais pas pendant une
        // autre opération (chargement masqué, « Patientez » réduit), où il ne faisait rien, sans le dire (PAGES-8)
        return marlin_vars().media_inserted && !marlin_client::is_printing() && marlin_vars().peek_fsm_states([](const fsm::States &states) {
            return print_start::accepted(states.get_top().has_value(), states.is_active(ClientFSM::PrintPreview), states.is_active(ClientFSM::Printing));
        });
    }

    /// Emplacement de chaque outil du fichier : celui que le départ lui donnera (spool_assign::apply, même règle)
    print_info::Slots slots_of([[maybe_unused]] const FileInfo &info) {
#if HAS_MMU2()
        if (!info.used) {
            return print_info::own_slots; // pas encore lu, ou fichier stylo
        }
        spool_assign::Tools tools;
        for (uint8_t t = 0; t < tools.size(); ++t) {
            tools[t] = info.tool(t);
        }
        return spool_assign::slots_for(tools, info.single_tool());
#else
        return print_info::own_slots;
#endif
    }

    /// Mesure du plateau (maillage) de l'« Avant l'impression » ouvert : true reprise, false refaite ; nullopt si elle n'est pas proposée
    std::optional<bool> mesh_reuse;

    /// « Vitesse » de l'« Avant l'impression » ouvert (Normal à chaque ouverture), pour l'impression lancée de là
    speed_mode::Mode speed_choice = speed_mode::Mode::normal;

    void start_print(marlin_client::PreviewSkipIfAble skip) {
        if (can_print() && accelerometer_off_nozzle()) {
            if (mesh_reuse) {
                mesh_memory::choose_for_next_print(*mesh_reuse); // pour la demande qui suit seulement
            }
            speed_mode::choose_for_next_print(speed_choice); // idem : appliqué au départ, après les 100 % de Prusa
            // Départ normal de Prusa : chargement, vérifications, questions sur le filament, association des outils
            marlin_client::print_start(ScreenPreview::path.data(), skip);
        }
    }

    void print_now() {
        // Notre écran remplace l'aperçu Prusa ; l'association des outils ne s'affiche que si Prusa trouve un écart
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
    // Vitesse et mesure du plateau par défaut à chaque fichier ouvert, pas au retour d'une question de Prusa, qui reconstruit
    // l'écran (audit du 22/12, n° 77)
    speed_choice = speed_mode::Mode::normal;
    mesh_reuse = std::nullopt;
    open_screen<ScreenPreview>();
}

namespace {

    /// Métadonnées des derniers fichiers lus, repérés par une empreinte de leur chemin (FNV-1a) ; ~1,8 Ko, pris au tas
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
            info.cold_sheet |= plate::is_cold_sheet({ buffer.line.c_str(), buffer.line.len() });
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
        if (!Screens::Access()->IsScreenOnStack<ScreenFiles>()) {
            release_file_caches();
        }
    }

} // namespace

void release_file_caches() {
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

namespace {

    /// PAGES-3 : les caches n'ont que le chemin ; un autre montage (autre clé, ou la même modifiée ailleurs) les oublie. Suivi
    /// ici, pas par dir_cache->mount, qui n'existe que si la fenêtre du dossier a eu sa place au tas. De même un fichier
    /// envoyé ou effacé par le réseau, une fois la clé libre (audit du 22/12, n° 18)
    void follow_key() {
        static uint16_t seen_mount = 0;
        static uint32_t seen_changes = 0;
        const uint16_t mount = usb_mount();
        const uint32_t changes = usb_changes();
        if (mount != seen_mount || (changes != seen_changes && !print_uses_usb())) {
            seen_mount = mount;
            seen_changes = changes;
            forget_file_infos();
        }
    }

} // namespace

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

namespace {

    /// Fichier stylo : chaque stylo de son en-tête (« ; stylo_2 = Rouge ; E53935 ; … », STYLO.md §1.3), lu sur la clé ;
    /// s'arrête au dernier des pens stylos. f(Pen) : le nom pointe dans la ligne lue, à copier tout de suite
    template <class F>
    void read_pens(const char *path, uint8_t pens, F &&f) {
        AnyGcodeFormatReader gcode;
        if (print_uses_usb() || !open_gcode(gcode, path) || !gcode->stream_metadata_start()) {
            return;
        }
        GcodeBuffer buffer;
        for (uint8_t seen = 0; seen < pens && gcode->stream_get_line(buffer, IGcodeReader::Continuations::Discard) == IGcodeReader::Result_t::RESULT_OK;) {
            const auto [name, value] = buffer.line.parse_metadata();
            print_info::Pen pen;
            if (name.begin != nullptr && value.begin != nullptr
                && print_info::parse_pen(std::string_view(&*name.begin, name.len()), std::string_view(&*value.begin, value.len()), pen)) {
                f(pen);
                ++seen;
            }
        }
    }

} // namespace

bool print_uses_usb() {
    // Un transfert réseau aussi (envoi par Connect ou PrusaLink) : la clé est au fichier qui s'écrit, le tas au TLS ;
    // la carte de l'accueil et la grille relisent après lui (ChangedPath)
    return marlin_client::is_printing() || transfers::Monitor::instance.id().has_value();
}

// style-debut: grandes vignettes (accueil, Avant l'impression, Impression), fenêtres directes peintes par bandes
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
                        if (recording && cache == &recording->cache) {
                            // 20/12 : le grain des vignettes de PrusaSlicer 3 ne tenait pas (14 Ko à l'écran Impression, 19 à
                            // l'accueil), et l'écran Impression gardait son icône. Mesuré sur 4 fichiers : 11 Ko au plus à 8
                            // près, 7,4 à 16 près
                            cache->soften(cache->capacity() > 8 * 1024 ? 8 : 16, Color::mix(params.back, params.back, 0));
                        }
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
        // Bandes gauche et droite avec les coins arrondis (au moins radius de large), haut et bas : chaque pixel une
        // fois, pas d'aplat sous l'image (une image qui revient ne clignote pas)
        display::draw_rounded_rect(Rect16::fromLTRB(box.Left(), box.Top(), img.Left(), box.Bottom() + 1), style::screen, style::thumb_back, style::radius, corners & (MIC_TOP_LEFT | MIC_BOT_LEFT));
        display::draw_rounded_rect(Rect16::fromLTRB(img.Right() + 1, box.Top(), box.Right() + 1, box.Bottom() + 1), style::screen, style::thumb_back, style::radius, corners & (MIC_TOP_RIGHT | MIC_BOT_RIGHT));
        display::fill_rect(Rect16::fromLTRB(img.Left(), box.Top(), img.Right() + 1, img.Top()), style::thumb_back);
        display::fill_rect(Rect16::fromLTRB(img.Left(), img.Bottom() + 1, img.Right() + 1, box.Bottom() + 1), style::thumb_back);
    }

} // namespace big_thumb
// style-fin

// ---- Grille des fichiers ----

std::array<char, filename_defs::path_buffer_size> ScreenFiles::dir { '/', 'u', 's', 'b' };
int ScreenFiles::first = 0;
std::array<ScreenFiles::Place, 4> ScreenFiles::parents {};
uint8_t ScreenFiles::depth = 0;
std::array<char, 40> ScreenFiles::folder {};
ScreenFiles *ScreenFiles::instance = nullptr;

FileTile::FileTile(ScreenFiles &screen, uint8_t index)
    : ui::Zone(&screen, grid_text(index), index)
    , index(index)
    , screen(screen) {}

void FileTile::set(Kind k, uint8_t index_in_view) {
    kind = k;
    view_index = index_in_view;
    info_pending = false;
    FileInfo info;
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
    set_enabled(kind != Kind::none); // la grille entière est recomposée (fill)
    screen.show(*this, info);
}

void FileTile::set_info(const FileInfo &set) {
    info_pending = false;
    screen.show(*this, set);
    Invalidate(); // le bas de la carte seulement : la vignette est une autre fenêtre
}

Rect16 FileTile::get_rect_for_touch() const {
    return style::with_ring(grid_card(index));
}

void FileTile::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::KNOB) {
        // Un fichier par cran ; la grille avance d'une rangée quand il sort de l'écran
        auto &ctx = *static_cast<GuiEventContext *>(param);
        if (screen.knob(*this, ctx.event.value<gui_event::KnobEvent>().diff)) {
            ctx.accept();
            return;
        }
    }
    ui::Zone::windowEvent(sender, event, param);
}

FileThumb::FileThumb(ScreenFiles &screen, const FileTile &tile, uint8_t index)
    : ui::Direct(&screen, grid_image(index))
    , screen(screen)
    , tile(tile) {}

bool FileThumb::ready() {
    return tile.kind == FileTile::Kind::file && screen.draw_cached(tile);
}

void FileThumb::unconditionalDraw() {
    // L'image si elle est en RAM (à son tour dans le flux de la page, qui a sauté sa case), sinon elle vient ensuite
    // (ScreenFiles::load_next : flash externe, puis clé) sur le puits et l'icône de la page, ou l'icône reste
    image_drawn = tile.kind != FileTile::Kind::file;
    store_checked = false; // ce qui manque se cherche de nouveau en flash externe, puis sur la clé
    screen.thumb_cleared(tile);
    covered = tile.kind == FileTile::Kind::file && screen.draw_cached(tile, GetRect());
    image_drawn = image_drawn || covered;
}

ScreenFiles::ScreenFiles()
    : ui::PageScreen(true, ui::paint<FileGridModel, draw_file_grid>, &model, &model.chrome, style::page_area)
    , header(this, _("Files \xC2\xB7 USB drive"), true, back)
    , thumbs { { *this, tiles[0], 0 }, { *this, tiles[1], 1 }, { *this, tiles[2], 2 }, { *this, tiles[3], 3 } }
    , tiles { { *this, 0 }, { *this, 1 }, { *this, 2 }, { *this, 3 } }
    , tabs(this, TabBar::Tab::print) {
    static_assert(tiles_count == 4 && FileGridModel::max_spools >= print_info::max_tools);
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
    const auto place = var.GetPosition();
    if (!place) {
        // Nouvelle ouverture : racine de la clé, première page. Au retour d'« Avant l'impression » ou d'une feuille, la même
        // place, même si la molette était sur un onglet (NAV-7 : place_none)
        strlcpy(dir.data(), "/usb", dir.size());
        first = 0;
        depth = 0;
    }
    load(place.has_value()); // P-05 : au retour, la fenêtre gardée sans relire la clé
    if (place && *place != place_none) {
        ui::PageScreen::InitState(var);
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
    if (!marlin_vars().media_inserted && in_subfolder()) {
        // PAGES-10 : clé retirée sous « Avant l'impression » : la racine (« Insérez une clé USB »), pas un dossier vide
        strlcpy(dir.data(), "/usb", dir.size());
        first = 0;
        depth = 0;
    }
    // P-05 : la fenêtre gardée montre encore ce dossier si la clé est la même et que le réseau n'y a rien changé
    const bool kept = reuse && dir_cache && view == &dir_cache->view && dir_cache->mount != 0 && dir_cache->mount == usb_mount()
        && folder_changes == usb_changes();
    if (!kept) {
        if (folder_changes && folder_changes != usb_changes()) {
            // UI-50 : un fichier renvoyé sous le même nom pendant qu'on était ailleurs : ni sa durée ni sa vignette d'avant
            forget_file_infos();
        }
        const uint32_t start_ms = ticks_ms(), start_us = ticks_us();
        const perf::Usb usb_before = perf::usb;
        view->ChangeDirectory(dir.data(), FileSort::SortPolicy::BY_CRMOD_DATETIME);
        if (dir_cache && view == &dir_cache->view) {
            dir_cache->mount = usb_mount();
        }
        folder_changes = usb_changes();
        follow_key(); // après la lecture : elle monte la clé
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
        thumbs[t.index].Invalidate(); // repeinte après le flux : sa lecture (load_next) attend ce dessin
    }
    name_cards();
    model.count = count;
    model.first = first;
    model.usb = marlin_vars().media_inserted;
    model.subfolder = in_subfolder();
    mark(grid_area()); // la grille entière et son curseur, d'un seul flux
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

void ScreenFiles::change_dir(Place at) {
    first = at.first;
    load(); // first ramené dans le dossier relu
    FileTile &t = tiles[at.tile < tiles_count && tiles[at.tile].IsEnabled() ? at.tile : 0];
    if (t.IsEnabled()) {
        t.SetFocus();
    }
}

void ScreenFiles::update_title() {
    const int count = item_count();
    if (count <= tiles_count && !in_subfolder()) {
        header.set_title(_("Files \xC2\xB7 USB drive"));
        return;
    }
    // « Fichiers 5-8/23 », dans un dossier « Pièces 5-8/23 » : où l'on est, et où dans la liste
    std::array<char, 16> position {};
    const int up = in_subfolder() ? 1 : 0; // PAGES-9 : la carte « Retour » n'est pas comptée
    if (count > tiles_count) {
        snprintf(position.data(), position.size(), " %d-%d/%d", std::max(first + 1 - up, 1), std::min(first + int(tiles_count), count) - up, count - up);
    }
    if (in_subfolder()) {
        title_text = folder;
        text::ellipsize(title_text.data(), ui::why::notice_columns - strlen(position.data()));
    } else {
        _("Files").copyToRAM(title_text);
        title_text.back() = '\0';
    }
    strlcat(title_text.data(), position.data(), title_text.size());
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

void ScreenFiles::name_cards() {
    constexpr size_t columns = (grid_text(0).Width() - 2 * style::pad) / style::char_w(style::font_body);
    uint8_t same = 0; // bit i : la carte i a le nom et la couche d'une autre
    for (const FileTile &t : tiles) {
        FileGridModel::Card &card = model.cards[t.index];
        card.name = {}; // entiers : comparés plus bas
        card.layer = {};
        if (t.kind == FileTile::Kind::file || t.kind == FileTile::Kind::folder) {
            print_info::part_name(display_name(t), t.kind == FileTile::Kind::folder, false, card.name, columns);
        }
        if (t.kind != FileTile::Kind::file) {
            continue;
        }
        print_info::layer_height(display_name(t), card.layer);
        const auto chars = [](const auto &s) { return ui::glyphs({ s.data(), strlen(s.data()) }); };
        if (chars(card.name) + 1 + chars(card.layer) > columns) {
            card.layer[0] = '\0';
        }
        for (uint8_t i = 0; i < t.index; ++i) {
            if (tiles[i].kind == FileTile::Kind::file && model.cards[i].name == card.name && model.cards[i].layer == card.layer) {
                same |= uint8_t(1 << i | 1 << t.index);
            }
        }
    }
    for (const FileTile &t : tiles) {
        if (same >> t.index & 1) {
            print_info::part_name(display_name(t), false, true, model.cards[t.index].name, columns);
            model.cards[t.index].layer[0] = '\0';
        }
    }
}

void ScreenFiles::show(const FileTile &t, const FileInfo &info) {
    FileGridModel::Card &card = model.cards[t.index];
    card.kind = t.kind;
    card.spools = 0;
    card.info[0] = '\0';
    if (t.kind == FileTile::Kind::none) {
        return;
    }
    if (t.kind != FileTile::Kind::file) {
        return; // « Dossier », « Retour » : traduits par la page
    }
    summary(info, false, card.info);
    // Une bobine pleine par emplacement utilisé
    const print_info::Slots slots = slots_of(info);
    for (uint8_t tool = 0; tool < print_info::max_tools; ++tool) {
        if (const uint8_t slot = slots[tool]; info.is_used(tool) && slot < FileGridModel::max_spools) {
            const spool::Look look = Slot::read(slot).look;
            card.spools |= uint8_t(1 << slot);
            model.colors[slot] = look.filament.value_or(style::thumb_back);
            model.no_spool = uint8_t(look.filament ? model.no_spool & ~(1 << slot) : model.no_spool | 1 << slot);
        }
    }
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
            if (depth < parents.size()) {
                parents[depth] = { first, t.index };
            }
            ++depth;
            print_info::part_name(display_name(t), true, false, folder, ui::why::notice_columns);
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
    Place at {}; // NAV-8 : sur le dossier quitté, pas en haut de la liste
    if (depth && --depth < parents.size()) {
        at = parents[depth];
    }
    if (instance->in_subfolder()) { // le dossier au-dessus en est un aussi : son nom long
        std::array<char, filename_defs::filename_buffer_size> name;
        get_LFN(name.data(), name.size(), dir.data());
        print_info::part_name(name.data(), true, false, folder, ui::why::notice_columns);
    }
    instance->change_dir(at);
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

bool ScreenFiles::draw_cached(const FileTile &tile, Rect16 box) const {
    std::array<char, filename_defs::path_buffer_size> path;
    if (!thumb_cache || !entry_path(tile, path)) {
        return false;
    }
    auto image = thumb_cache->find(InfoCache::key(path.data()));
    if (!image || box.IsEmpty()) {
        return image.has_value();
    }
    // style-debut: vignette de la grille, fenêtre directe peinte après le flux (sa taille est dans la clé des caches)
    display::draw_img(point_ui16(box.Left(), box.Top()), *image);
    // style-fin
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
        // style-debut: vignette de la grille depuis la flash externe, fenêtre directe
        const point_ui16_t at = point_ui16(thumb.GetRect().Left(), thumb.GetRect().Top());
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
        // style-fin
    }
    thumb.set_drawn(); // ou le G-code n'a pas de vignette : l'icône reste, sans relire la clé
    perf::note(perf::Step::stored, shown_ms, ticks_us() - start_us, {});
}

void ScreenFiles::draw() {
    ui::PageScreen::draw();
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

void ScreenFiles::follow_finger() {
#if HAS_TOUCH()
    const auto at = touchscreen.held_point();
    if (!at || !grid_area().Contain(touchscreen.held_start())) {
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
            // style-debut: une bande de la vignette de la grille, fenêtre directe
            display::draw_img(point_ui16(box.Left() + (box.Width() - scaler->width()) / 2, box.Top() + (box.Height() - scaler->height()) / 2 + row), *scaler);
            // style-fin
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
        if (!thumb_store::Entry(key).ok()) { // absente, abîmée, ou d'un ancien format : à refaire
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
            depth = 0;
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
    case GUI_event_t::HELD_RELEASED:
        // Appui long : comme la flèche et le balayage, le dossier parent (R2 : il fermait toute la grille)
        if (!GetFirstDialog()) {
            back();
            return;
        }
        break;
    case GUI_event_t::CHILD_CLICK:
        // Une carte touchée ou cliquée : son fichier ou son dossier
        if (const size_t tag = reinterpret_cast<uintptr_t>(param); tag < tiles_count) {
            open(tiles[tag]);
            return;
        }
        break;
    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

// ---- Avant l'impression ----

std::array<char, filename_defs::path_buffer_size> ScreenPreview::path {};

PreviewThumb::PreviewThumb(window_t *parent, Rect16 rect, const char *path)
    : window_t(parent, rect)
    , path(path) {}

PreviewThumb::~PreviewThumb() {
    big_thumb::stop(scaler);
    big_thumb::release();
}

void PreviewThumb::unconditionalDraw() {
    // Après le flux de la page, qui a peint la case et son icône : l'image gardée (retour à l'aperçu), d'une passe ; sinon
    // elle est lue ensuite (load_step)
    big_thumb::stop(scaler); // une lecture commencée reprend du début
    loading = false;
    const Rect16 box = GetRect();
    image_drawn = big_thumb::draw_cached(path, preview_params(), point_ui16(box.Left(), box.Top()), scaler);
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

namespace {
    /// Libellés des modes (mêmes textes que Paramètres › Vitesse), dont seule la 1re ligne s'affiche ici
    constexpr std::array<const char *, speed_mode::percents.size()> speed_labels {
        N_("Quiet\n80%, quieter fans"),
        N_("Careful\n100%, cleaner walls"),
        N_("Normal\n100%"),
        N_("Fast\n130%"),
        N_("Very fast\n160%"),
        N_("Ultra fast\n250%"),
    };

    /// 1re ligne d'un texte (mode de vitesse)
    void first_line(const string_view_utf8 &text, std::span<char> out) {
        text.copyToRAM(out);
        if (char *nl = strchr(out.data(), '\n')) {
            *nl = '\0';
        }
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
        if (const auto result = dialog_menu_virtual::execute(config); result && *result > 0 && !marlin_client::is_printing()) { // partie par le réseau sous la liste
            plate::set_current(plate::id_of(uint8_t(*result - 1)));
        }
    }

    /// Ce que les préréglages prioritaires changeront à coup sûr (preset_priority : le choix du départ) ; 0 : le fichier
    struct PresetValues {
        std::array<int16_t, print_info::max_tools> nozzle {}; ///< buse de chaque outil, celle du fichier comprise
        int16_t nozzle_min = 0, nozzle_max = 0;
        int16_t bed = 0; ///< si toutes les matières employées s'accordent
        int16_t chamber = 0;
    };

    PresetValues preset_values(const FileInfo &info, const print_info::Slots &slots) {
        namespace pp = preset_priority;
        pp::Demands nozzles { .param = pp::nozzle }, beds { .param = pp::bed };
        pp::ChamberDemands chambers;
        for (uint8_t t = 0; t < print_info::max_tools; ++t) {
            if (info.is_used(t)) {
                const VirtualToolIndex spool = VirtualToolIndex::from_raw(slots[t]);
                nozzles.add(spool, info.types[t].data(), info.temps[t]);
                beds.add(spool, info.types[t].data(), info.temps[t]);
                chambers.add(spool, info.types[t].data());
            }
        }
        PresetValues v { .chamber = chambers.target() };
        bool first = true;
        for (uint8_t t = 0; t < print_info::max_tools; ++t) {
            v.nozzle[t] = info.temps[t].nozzle;
            if (!info.is_used(t)) {
                continue;
            }
            if (const auto nozzle = pp::sure_target(info.temps[t].nozzle, nozzles.used())) {
                v.nozzle[t] = *nozzle;
                v.nozzle_min = v.nozzle_max ? std::min(v.nozzle_min, *nozzle) : *nozzle;
                v.nozzle_max = std::max(v.nozzle_max, *nozzle);
            }
            const int16_t bed = pp::sure_target(info.temps[t].bed, beds.used()).value_or(0);
            v.bed = first || v.bed == bed ? bed : 0;
            first = false;
        }
        return v;
    }

    /// Absorption du plateau ou stabilisation de la buse (Réglages › Impression, heat_soak) : true, l'attente a lieu
    bool soak_on(heat_soak::Off bit) {
        return !(od3d_store().od3d_heat_soak_off.get() & bit);
    }

    void toggle_soak(heat_soak::Off bit) {
        heat_soak::set_off(heat_soak::with(heat_soak::off(), bit, soak_on(bit))); // IMP-303
    }
} // namespace

ScreenPreview::ScreenPreview()
    : ScreenPreview(std::make_index_sequence<PreviewModel::tags>()) {}

template <size_t... I>
ScreenPreview::ScreenPreview(std::index_sequence<I...>)
    : ui::PageScreen(true, ui::paint<PreviewModel, draw_preview>, &model, &model.chrome, style::page_area)
    , mesh_offered(mesh_memory::offered())
#if HAS_MMU2()
    , map_offered(atelier::mmu_enabled())
#else
    , map_offered(get_num_of_enabled_tools() > 1)
#endif
    , header(this, _("Before printing"), true)
    , thumb(this, preview::image(), path.data())
    , zones { ui::Zone(this, preview::target(I, mesh_offered, map_offered), I)... } // les options, puis « Imprimer » : la molette les parcourt dans cet ordre
    , tabs(this, TabBar::Tab::print) { // style: « Avant l'impression » allume Imprimer, même ouvert depuis l'accueil
    // Par défaut le réglage (désactivé : nouveau) ; le choix déjà fait pour ce fichier reste (open_preview l'oublie)
    mesh_reuse = mesh_offered ? std::optional(mesh_reuse.value_or(mesh_memory::max_age_hours() != 0)) : std::nullopt;
    model.map_offered = map_offered;
    const uint32_t start_ms = ticks_ms(), start_us = ticks_us();
    const perf::Usb usb_before = perf::usb;
    follow_key(); // la clé a pu changer sous un écran de Prusa ouvert par-dessus
    usb_removed = !marlin_vars().media_inserted; // retirée sous lui : l'écran se ferme (audit du 22/12, n° 18)
    // P-05 : le nom affiché, rangé après le chemin par la grille (open_preview) ; sinon (accueil) cherché dans le dossier
    const size_t len = strlen(path.data());
    const char *given = len + 1 < path.size() ? path.data() + len + 1 : "";
    std::array<char, filename_defs::filename_buffer_size> lfn;
    if (!given[0]) {
        std::array<char, filename_defs::path_buffer_size> sfn = path; // get_LFN veut un chemin modifiable
        get_LFN(lfn.data(), lfn.size(), sfn.data());
        given = lfn.data();
    }
    print_info::part_name(given, false, false, name, preview::name().Width() / style::char_w(style::font_body)); // audit du 22/12, n° 81 : en entier en police normale
    print_info::layer_height(given, layer);
    model.name = ui::raw(name.data());
    model.layer = ui::raw(layer.data());
    load_info();
    perf::note(perf::Step::preview, start_ms, ticks_us() - start_us, perf::usb - usb_before);
    update_buttons();
    zones[model.can_print || model.pen ? PreviewModel::tag_print : PreviewModel::tag_speed].SetFocus();
}

ScreenPreview::~ScreenPreview() {
    close_caches(); // ouvert depuis la grille : les caches restent pour son retour, sinon ils sont rendus
}

void ScreenPreview::load_info() {
    unread = print_uses_usb() && !cached_file_info(path.data());
    info = read_file_info(path.data()); // en général déjà lu par la grille (cache)
    read_mount = usb_mount(); // après la lecture : elle monte la clé
    read_changes = usb_changes();
    // Rien de lu : un fichier sans métadonnées, ou qui ne s'ouvre pas (abîmé, effacé) ? Seul un fichier lu est en cache
    unreadable = false;
    if (!unread && !info.used && !info.seconds && !info.pens && !cached_file_info(path.data())) {
        AnyGcodeFormatReader gcode;
        unreadable = !open_gcode(gcode, path.data()) || !gcode->stream_metadata_start();
    }
    amounts[0] = '\0';
    int n = 0;
    if (info.used) {
        char grams[12];
        print_info::format_grams(info.total_grams(), grams, sizeof grams);
        n = snprintf(amounts.data(), amounts.size(), "%s", grams);
    }
    if (info.millimeters > 0 && n >= 0 && size_t(n) < amounts.size()) {
        snprintf(amounts.data() + n, amounts.size() - n, "%s%.1f m", n ? dot : "", double(info.millimeters / 1000));
    }
    model.amounts = ui::raw(amounts.data());
    model.pen = HAS_OD3D_STYLO() && info.pens > 0; // ailleurs, M2020 refuse le fichier au départ : un G-code comme un autre
    // Fichier stylo : ni vitesse, ni plateau, ni absorption, ni maillage, ni association des couleurs. Les deux sens : le
    // fichier relu a pu changer (audit du 22/12, n° 18)
    for (const uint8_t tag : { PreviewModel::tag_speed, PreviewModel::tag_plate, PreviewModel::tag_bed, PreviewModel::tag_nozzle, PreviewModel::tag_mesh, PreviewModel::tag_map }) {
        zones[tag].set_visible(!model.pen && (tag != PreviewModel::tag_mesh || mesh_reuse.has_value()) && (tag != PreviewModel::tag_map || map_offered));
    }
    zones[PreviewModel::tag_print].move(model.pen ? preview::draw : preview::print(mesh_reuse.has_value(), map_offered)); // stylo : « Tracer » sur tout le pied
    if (model.pen) {
        fill_pens();
    } else {
        fill_slots();
        fill_alerts();
    }
    fill_options();
}

void ScreenPreview::fill_slots() {
    // Une ligne par emplacement utilisé : bobine, « n · matière chargée », grammes du fichier (en jaune s'ils dépassent
    // le reste de la bobine, F13). Rien sur le PA avant l'impression (demande du 08/12 : « je veux pas que le PA soit
    // présenté au début de chaque impression »). INDX, plus de 5 têtes (IF-02) : deux colonnes de 4 lignes
    const uint8_t used = uint8_t(std::popcount(info.used));
    slots = slots_of(info);
    tools_seen = get_num_of_enabled_tools();
    const bool connecting = map_offered && tools_seen <= 1;
#if HAS_MMU2()
    left = left_with_joins(slots, info.used); // les relais comptent : le contrôle de Prusa, au départ, les additionne aussi
#endif
    model.slot_count = 0;
    model.slot_rows = print_info::list_rows(used);
    for (uint8_t t = 0; t < print_info::max_tools; ++t) {
        if (!info.is_used(t)) {
            continue;
        }
        const uint8_t k = model.slot_count++;
        const uint8_t s = slots[t];
        const Slot slot = Slot::read(s);
        if (tools_seen <= 1) {
            strlcpy(slot_labels[k].data(), slot.material.data(), slot_labels[k].size()); // PAGES-17 : seule bobine, comme l'accueil
        } else if (used > model.slot_rows) {
            snprintf(slot_labels[k].data(), slot_labels[k].size(), "%d %s", s + 1, slot.material.data()); // deux colonnes : « 7 PLA »
        } else {
            snprintf(slot_labels[k].data(), slot_labels[k].size(), "%d%s%s", s + 1, dot, slot.material.data());
        }
        print_info::format_grams(info.grams[t], slot_grams[k].data(), slot_grams[k].size());
        if (char *space = strchr(slot_grams[k].data(), ' '); space && used > model.slot_rows) {
            memmove(space, space + 1, strlen(space)); // deux colonnes : « 120g », la matière garde la place de l'espace
        }
        // PAGES-11 : une autre matière que celle du fichier (son alerte ne tient pas toujours)
#if HAS_MMU2() // F13 : poids des bobines du MMU ; ou une autre couleur que celle du fichier
        const bool low = other_material(info, t, slot, connecting) || (slot.look.filament && short_of(t))
            || spool_assign::wrong_colour(info.tool(t), spool_assign::read_spool(s));
#else
        const bool low = other_material(info, t, slot, connecting);
#endif
        model.slots[k] = { .look = slot.look, .file = info.colours[t], .label = ui::raw(slot_labels[k].data()), .grams = ui::raw(slot_grams[k].data()), .low = low };
    }
}

void ScreenPreview::fill_pens() {
    // Une ligne par stylo : la pastille de sa couleur, « 1 · Noir ». Pas d'alerte (ni filament, ni plateau) : alert_text
    // garde les libellés ; un stylo absent de l'en-tête garde son numéro seul
    constexpr size_t label_size = 28;
    static_assert(PreviewModel::max_slots * label_size <= std::tuple_size_v<decltype(alert_text)>);
    StringViewUtf8Parameters<8> params;
    _("Pens: %d").formatted(params, int(info.pens)).copyToRAM(amounts.data(), amounts.size());
    model.slot_count = std::min<uint8_t>(info.pens, PreviewModel::max_slots);
    model.slot_rows = print_info::list_rows(model.slot_count);
    for (uint8_t k = 0; k < model.slot_count; ++k) {
        snprintf(alert_text.data() + k * label_size, label_size, "%d", k + 1);
        model.slots[k] = { .label = ui::raw(alert_text.data() + k * label_size) };
    }
    read_pens(path.data(), model.slot_count, [&](const print_info::Pen &pen) {
        if (pen.index >= model.slot_count) {
            return;
        }
        char *label = alert_text.data() + pen.index * label_size;
        const int prefix = snprintf(label, label_size, "%d%s", pen.index + 1, dot);
        size_t n = std::min(pen.name.size(), label_size - 1 - size_t(prefix));
        while (n > 0 && n < pen.name.size() && (uint8_t(pen.name[n]) & 0xC0) == 0x80) {
            --n; // coupé entre deux caractères
        }
        memcpy(label + prefix, pen.name.data(), n);
        label[prefix + n] = '\0';
        if (pen.has_colour) {
            model.slots[pen.index].look.filament = Color::from_raw(pen.rgb); // style: couleur du stylo, lue dans le fichier
        }
    });
    model.alert_count = 0;
    for (uint8_t i = 0; i < PreviewModel::max_alerts; ++i) {
        zones[PreviewModel::tag_alert + i].Hide();
    }
}

bool ScreenPreview::short_of([[maybe_unused]] uint8_t tool) const {
#if HAS_MMU2()
    const int32_t g = left[slots[tool]];
    return g >= 0 && spool_usage::not_enough(info.grams[tool], float(g));
#else
    return false;
#endif
}

void ScreenPreview::fill_alerts() {
    int mismatch = -1, shortage = -1, too_cold = -1;
#if HAS_MMU2()
    int wrong_colour = -1; ///< la bonne matière, pas la couleur du fichier : l'impression part quand même
#endif
    Slot mismatch_slot;
    const bool single = get_num_of_enabled_tools() <= 1; // une seule bobine : pas de numéro (audit du 22/12, n° 78)
    const bool connecting = map_offered && single;
    const PresetValues preset = preset_values(info, slots);
    for (uint8_t t = 0; t < print_info::max_tools; ++t) {
        if (!info.is_used(t)) {
            continue;
        }
        // Indices des alertes : l'outil du fichier ; slots donne son emplacement (bobine, mesures, numéro affiché)
        const uint8_t s = slots[t];
        const Slot slot = Slot::read(s);
#if HAS_MMU2() // F13 : poids des bobines du MMU
        if (shortage < 0 && slot.look.filament && short_of(t)) {
            shortage = t;
        }
        if (wrong_colour < 0 && spool_assign::wrong_colour(info.tool(t), spool_assign::read_spool(s))) {
            wrong_colour = t;
        }
#endif
        if (mismatch < 0 && other_material(info, t, slot, connecting)) {
            mismatch = t;
            mismatch_slot = slot;
        }
#if HAS_LOADCELL() && HAS_MMU2()
        // F6 : le fichier imprime cette bobine sous la température minimale mesurée (même buse, même matière)
        if (too_cold < 0 && slot.look.filament && calib::below_min_temperature(preset.nozzle[t], calib::record(s))) {
            too_cold = t;
        }
#endif
    }

    // Alertes (§3.10) : la bobine n'a pas assez de filament pour le fichier (F13 ; la fin d'une bobine n'arrête pas
    // l'impression, le capteur la met en pause) ; la matière chargée n'est pas celle du fichier (Prusa la vérifie aussi
    // au départ), ou seulement sa couleur ; le fichier l'imprime sous sa température minimale mesurée (F6). Chacune sur ses lignes, en entier.
    StringViewUtf8Parameters<24> shortage_params, cold_params;
    StringViewUtf8Parameters<48> mismatch_params;
    StringViewUtf8Parameters<32> plate_params;
    string_view_utf8 warnings[5];
    std::array<int8_t, std::size(warnings)> fixes; // ce qu'ouvre un toucher
    fixes.fill(fix_none);
    int count = 0;
    const auto warn = [&](const string_view_utf8 &text, int fix) {
        fixes[count] = int8_t(fix);
        warnings[count++] = text;
    };
    // Une page sans durée ni bobines dit pourquoi (audit du 22/12, n° 76)
    const char *no_info = nullptr;
    if (unread && transfers::Monitor::instance.id()) {
        no_info = N_("USB drive busy: upload in progress");
    } else if (unread) {
        no_info = N_("USB drive busy: print in progress");
    } else if (unreadable) {
        no_info = N_("Unreadable file: copy it to the USB drive again");
    }
    if (no_info) {
        warn(_(no_info), fix_none);
    }
    if (shortage >= 0) { // les grammes prévus sont sur sa ligne, juste au-dessus
        const int s = slots[shortage], remaining = int(left[s]);
        warn(single ? _("Spool too short, about %d g left").formatted(shortage_params, remaining)
                    : _("Spool %d too short, about %d g left").formatted(shortage_params, s + 1, remaining),
            s);
    }
    if (mismatch >= 0) {
        // La matière de la bobine posée sur l'emplacement, pas ce qui est dans la buse (« chargé » se lisait ainsi, 25/11)
        const int s = slots[mismatch];
        const char *const asked = info.types[mismatch].data();
        const char *const spool = mismatch_slot.material.data();
        if (!mismatch_slot.look.filament) {
            warn(single ? _("No spool, %s needed").formatted(mismatch_params, asked)
                        : (HAS_TOOLCHANGER() ? _("Head %d empty, %s needed") : _("Slot %d empty, %s needed")).formatted(mismatch_params, s + 1, asked), // INDX : têtes (IF-05)
                s);
        } else {
            warn(single ? _("%s spool instead of %s").formatted(mismatch_params, spool, asked)
                        : _("Spool %d: %s instead of %s").formatted(mismatch_params, s + 1, spool, asked),
                s);
        }
    }
#if HAS_MMU2()
    else if (wrong_colour >= 0) {
        const int s = slots[wrong_colour];
        std::array<char, 16> colour;
        std::array<char, 24> spool_text;
        atelier::family_name(colour, info.tool(wrong_colour).family);
        atelier::spool_name(spool_text, FilamentType::for_tool(VirtualToolIndex::from_raw(s)));
        warn(single ? _("%s spool instead of %s").formatted(mismatch_params, spool_text.data(), colour.data())
                    : _("Spool %d: %s instead of %s").formatted(mismatch_params, s + 1, spool_text.data(), colour.data()),
            s);
    }
#endif
#if HAS_LOADCELL() && HAS_MMU2()
    if (too_cold >= 0) {
        const int s = slots[too_cold], nozzle = int(preset.nozzle[too_cold]), minimum = int(calib::record(s).min_temperature);
        warn(single ? _("%d° is too cold, minimum %d°").formatted(cold_params, nozzle, minimum)
                    : _("Spool %d: %d° is too cold, minimum %d°").formatted(cold_params, s + 1, nozzle, minimum),
            s);
    }
#endif
    // OneDrop3D (08/12) : le lit qu'un plateau froid impose, autre que celui du fichier (en dernier). Le plateau posé
    // lui-même est sur la ligne « Plateau » (08/12 la nuit) : plus d'alerte pour lui seul
    int16_t bed = preset.bed; ///< celle du préréglage, si le plateau ne la baisse pas
    if (const plate::Id pid = plate::current(); pid != plate::Id::prusa && !no_info) {
        std::array<plate::Material, print_info::max_tools> used {};
        size_t n = 0;
        for (uint8_t t = 0; t < print_info::max_tools; ++t) {
            if (info.is_used(t)) {
                used[n++] = plate::material_of(info.types[t].data());
            }
        }
        const int16_t asked = bed ? bed : info.bed();
        if (const int16_t target = plate::bed_target(asked, pid, std::span(used.data(), n), plate::temps(), !bed && info.cold_sheet); target != asked) {
            std::array<char, 24> plate_text;
            plate_name(pid).copyToRAM(plate_text.data(), plate_text.size());
            warn(_("%s: %d° instead of %d°").formatted(plate_params, plate_text.data(), int(target), int(asked)), fix_plate); // PAGES-12 : 2 lignes
            bed = 0;
        }
    }
    const int alerts = no_info ? 0 : count; // les vraies alertes (avec son) ; « illisible » et le préréglage n'en sont pas
    // Pas une alerte (pas de son) : ce que les préréglages prioritaires remplacent dans le fichier,
    // « Préréglage : Buse 215°, Plateau 55°, Chambre 30° »
    std::array<char, 88> preset_text {};
    StringBuilder sb(preset_text);
    const auto add = [&](const char *name, int lo, int hi) {
        if (hi > 0) {
            const bool first = !preset_text[0];
            if (first) {
                sb.append_string_view(_("Filament preset:"));
            }
            sb.append_string(first ? " " : ", ");
            sb.append_string_view(_(name));
            sb.append_printf(lo < hi ? " %d-%d\xC2\xB0" : " %d\xC2\xB0", lo, hi);
        }
    };
    add(N_("Nozzle"), preset.nozzle_min, preset.nozzle_max);
    add(N_("Bed"), bed, bed);
    add(N_("Chamber"), preset.chamber, preset.chamber);
    if (preset_text[0]) {
        warn(string_view_utf8::MakeRAM(preset_text.data()), fix_none);
    }
    // Les alertes qui tiennent en entier sous les emplacements (une de 2 lignes sous 5 emplacements), celles de filament
    // d'abord (jamais une alerte coupée) : chacune coupée en lignes, posées l'une après l'autre dans alert_text
    std::array<uint8_t, std::size(warnings)> lines {}, heights {};
    std::array<uint16_t, std::size(warnings)> at {}; // début de chaque alerte dans alert_text
    int written = 0;
    for (size_t end = 0; written < count && end + 1 < alert_text.size(); ++written) {
        char *text = alert_text.data() + end;
        at[written] = uint16_t(end);
        warnings[written].copyToRAM(text, alert_text.size() - end);
        lines[written] = text::wrap(text, preview::alert_columns(fixes[written] != fix_none));
        heights[written] = preview::alert_h(lines[written]);
        end += strlen(text) + 1;
        if (end == alert_text.size()) {
            break; // plus de place : coupée, donc pas montrée
        }
    }
    const uint8_t shown = print_info::fit_alerts(std::span(heights.data(), written), uint8_t(preview::alerts(model.slot_rows).Height()));
    if ((shown & ((1u << alerts) - 1)) && !std::exchange(alert_sounded, true)) {
        ui_sounds::play(ui_sounds::Cue::alert); // PAGES-12 : une alerte à l'écran, pas une qui ne tient pas
    }
    model.alert_count = 0;
    for (int i = 0; i < written && model.alert_count < PreviewModel::max_alerts; ++i) {
        if (shown & (1 << i)) {
            alert_fix[model.alert_count] = fixes[i];
            model.alerts[model.alert_count++] = { .text = ui::raw(alert_text.data() + at[i]), .lines = lines[i], .opens = fixes[i] != fix_none, .info = i >= alerts && !no_info };
        }
    }
    for (uint8_t i = 0; i < PreviewModel::max_alerts; ++i) {
        const bool opens = i < model.alert_count && model.alerts[i].opens;
        if (opens) {
            zones[PreviewModel::tag_alert + i].move(preview::alert(model, i));
        }
        zones[PreviewModel::tag_alert + i].set_visible(opens);
    }
}

void ScreenPreview::fix_alert(uint8_t i) {
    if (const int8_t fix = alert_fix[i]; fix >= 0) {
        open_sheet(uint8_t(fix), ui::paint<PreviewModel, draw_preview>, &model);
        fill_slots(); // la matière, la couleur ou le reste ont pu changer
        fill_alerts();
        mark(preview::upper());
    } else if (!model.can_plate) {
        ui::say_print_lock();
    } else if (fix == fix_plate) {
        click(PreviewModel::tag_plate);
    }
}

void ScreenPreview::fill_options() {
    duration[0] = '\0';
    if (info.seconds) {
        // PAGES-6 : la durée suit la vitesse choisie, comme le temps restant de l'écran Impression ; « ~ » en mode rapide (n° 16)
        const uint16_t percent = speed_mode::percent(speed_choice);
        duration[0] = '~';
        const size_t mark = percent > 100;
        print_info::format_hm(speed_mode::shown_seconds(info.seconds, percent), duration.data() + mark, duration.size() - mark);
    }
    model.duration = ui::raw(duration.data());
    first_line(_(speed_labels[std::to_underlying(speed_choice)]), speed);
    snprintf(speed_percent.data(), speed_percent.size(), "%u %%", unsigned(speed_mode::percent(speed_choice)));
    model.speed = ui::raw(speed.data());
    model.speed_percent = ui::raw(speed_percent.data());
    plate_name(plate::current()).copyToRAM(plate.data(), plate.size());
    model.plate = ui::raw(plate.data());
    model.bed_soak = soak_on(heat_soak::bed_off);
    model.nozzle_soak = soak_on(heat_soak::nozzle_off);
    model.mesh_offered = mesh_reuse.has_value();
    model.mesh_reuse = mesh_reuse.value_or(false);
}

void ScreenPreview::update_buttons() {
    // Le MMU a répondu (ou s'est tu) depuis que les bobines sont montrées : les emplacements du départ changent (audit du
    // 22/12, n° 75)
    if (!model.pen && get_num_of_enabled_tools() != tools_seen) {
        fill_slots();
        fill_alerts();
        mark(preview::upper());
    }
    const bool printing = marlin_client::is_printing(); // NAV-14 : éteint par l'impression, un toucher le dit
    model.can_print = can_print();
    const char *const usb = printing ? ui::why::printing : !marlin_vars().media_inserted ? ui::why::insert_usb
                                                                                         : ui::why::busy;
    zones[PreviewModel::tag_print].enable(model.can_print, usb); // inactif : grisé, la molette passe à côté
    const ui::Text why_not = model.can_print || !marlin_vars().media_inserted ? ui::Text {} // sans clé, l'écran se ferme
                                                                              : ui::tr(printing ? N_("Print in progress") : N_("Printer busy"));
    if (!(why_not == model.why_not)) {
        model.why_not = why_not;
        mark(zones[PreviewModel::tag_print].GetRect());
    }
    // PAGES-1 : le MMU se connecte encore, Prusa n'a rien à associer et lancerait l'impression
    model.can_map = model.can_print && get_num_of_enabled_tools() > 1;
    zones[PreviewModel::tag_map].enable(model.can_map, model.can_print ? ui::why::mmu : usb);
    // PAGES-6 : le plateau posé change le lit de l'impression en cours, comme dans Réglages › Plateau (pas can_print() : sans
    // clé, il reste réglable)
    model.can_plate = !printing;
    zones[PreviewModel::tag_plate].enable(model.can_plate, printing);
}

void ScreenPreview::plate_changed() {
    // Un autre plateau oublie le maillage gardé (plate::set_current) : « Déjà mesuré » s'en va, « Imprimer » reprend sa place
    if (mesh_reuse && !mesh_memory::offered()) {
        mesh_reuse = std::nullopt;
        zones[PreviewModel::tag_mesh].Hide();
        zones[PreviewModel::tag_print].move(preview::print(false, map_offered));
        zones[PreviewModel::tag_map].move(preview::map(false));
    }
    fill_alerts(); // l'alerte du lit dépend du plateau
    fill_options();
    mark(preview::upper()); // la ligne « Plateau », les alertes
    mark(layout::footer); // « Déjà mesuré » parti
}

void ScreenPreview::click(uint8_t tag) {
    if (tag < PreviewModel::tag_speed) {
        fix_alert(tag);
        return;
    }
    switch (tag) {
    case PreviewModel::tag_speed:
        speed_choice = speed_mode::next(speed_choice);
        break;
    case PreviewModel::tag_plate: {
        const plate::Id before = plate::current();
        choose_plate();
        if (plate::current() != before) {
            plate_changed();
        }
        return;
    }
    case PreviewModel::tag_bed:
        toggle_soak(heat_soak::bed_off);
        break;
    case PreviewModel::tag_nozzle:
        toggle_soak(heat_soak::nozzle_off);
        break;
    case PreviewModel::tag_print:
        if (model.pen) {
            if (can_print() && accelerometer_off_nozzle()) { // le départ de Prusa, sans déchargement, maillage ni vitesse choisis : le mode stylo s'en charge
                marlin_client::print_start(path.data(), marlin_client::PreviewSkipIfAble::tool_mapping);
            }
        } else {
            print_now();
        }
        return;
    case PreviewModel::tag_mesh:
        mesh_reuse = !mesh_reuse.value_or(true);
        break;
    case PreviewModel::tag_map:
        map_colours();
        return;
    default:
        return;
    }
    fill_options();
    mark(preview::target(tag, model.mesh_offered, map_offered));
    if (tag == PreviewModel::tag_speed) {
        mark(preview::summary()); // PAGES-6 : la durée
    }
}

void ScreenPreview::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::MEDIA && MediaState_t(int(param)) == MediaState_t::removed) {
        usb_removed = true;
    }
    if (usb_removed && !GetFirstDialog()) { // sous le choix du plateau : quand il se ferme
        // PAGES-2 : la clé remise peut avoir un autre contenu sous le même nom ; comme l'aperçu de Prusa
        Screens::Access()->close_screen();
        return;
    }
    if (event == GUI_event_t::LOOP || event == GUI_event_t::MEDIA) {
        update_buttons();
    }
    if (event == GUI_event_t::LOOP && !GetFirstDialog()) {
        // Clé changée : un fichier renvoyé sous le même nom ou effacé par le réseau, ou la clé remise (audit du 22/12, n° 18)
        if (!print_uses_usb() && !sleep::screen_off() && (unread || usb_mount() != read_mount || usb_changes() != read_changes)) {
            // PAGES-7 : ouvert pendant un envoi ou une impression, la clé est libre maintenant. Une seule fois (load_info) : un
            // fichier illisible reste vide. Sur place : la vitesse et le maillage choisis restent
            follow_key();
            load_info();
            mark(preview::upper());
            mark(layout::footer);
        }
        if (const window_t *w = get_focused_child_window(); has_zone(w) && !w->HasVisibleFlag()) {
            // L'alerte réglée ou l'option d'un fichier stylo est partie avec le focus
            zones[model.can_print || model.pen ? PreviewModel::tag_print : PreviewModel::tag_speed].SetFocus();
        }
        thumb.load_step(); // après le premier dessin de l'écran ; rien d'ouvert pendant la veille
    }
    if (event == GUI_event_t::CHILD_CLICK) {
        if (const size_t tag = reinterpret_cast<uintptr_t>(param); tag < PreviewModel::tags) {
            click(uint8_t(tag));
            return;
        }
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

} // namespace od3d
