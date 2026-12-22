/// @file
#include "screen_files_od3d.hpp"
#include "accelerometer_guide_od3d.hpp" // accelerometer_off_nozzle
#include "file_list_od3d.hpp"
#include "screen_printing_od3d.hpp"
#include "layout_od3d.hpp"
#include "perf_od3d.hpp"
#include "sleep_gui_od3d.hpp"
#include "spool_draw.hpp"
#include "text_od3d.hpp"
#include "thumb_od3d.hpp"
#include "thumb_prep_od3d.hpp"
#include "thumb_source_od3d.hpp"

#include <algorithm>
#include <bit>
#include <buddy/usb_ahead_od3d.hpp>
#include <common/marlin_vars.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <display.hpp>
#include <feature/od3d/ui_sounds_od3d.hpp>
#include <utility>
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
#include <timing.h>
#include <transfers/changed_path.hpp>
#include <transfers/monitor.hpp>

#if HAS_TOUCH()
    #include <hw/touchscreen/touchscreen.hpp>
#endif

// Durées de l'onglet Imprimer, en ms (M331 od3d_files pour les activer) : dir = liste du dossier lue sur la clé, info =
// métadonnées d'un fichier lues sur la clé, ready = de l'affichage de la page à sa dernière image, scroll = rangée ou page
// tournée (dossier relu si besoin et cartes), step = d'un cran de molette à l'écran repeint (attente du dessin compris, 40 ms
// au plus), window = entrées du dossier gardées en mémoire (4 : pas assez de mémoire libre, relu à chaque rangée)
METRIC_DEF(metric_od3d_files, "od3d_files", METRIC_VALUE_CUSTOM, 0, METRIC_DISABLED);

namespace od3d {

namespace {

    using print_info::FileInfo;

    constexpr int16_t row_pitch = grid_card(FileGridModel::cols).Top() - grid_card(0).Top(); ///< d'une rangée à la suivante : le pas du doigt

    // Doigt : la grille suit dès 10 px (comme le défilement de Prusa) ; une rangée d'inertie toutes les 70 ms
    constexpr int16_t drag_min = 10;
    constexpr uint32_t fling_step_ms = 70;
    constexpr uint32_t rest_ms = 1000; ///< après un geste, avant de relire le dossier

    constexpr const char *dot = " \xC2\xB7 "; ///< « · » : dans la police grâce au titre « Fichiers · clé USB » du .po

    /// Nom affiché d'un fichier : sans extension, coupé à n caractères
    void short_name(const char *name, bool strip_extension, std::span<char> out, size_t n) {
        text::file_name(name, strip_extension, out.data(), out.size(), n);
    }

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

    /// « Maillage » de l'« Avant l'impression » ouvert : true repris, false palpé en entier ; nullopt s'il n'est pas proposé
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

void open_preview(const char *path, const char *name, FileStamp stamp) {
    remember_stamp(path, stamp);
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
    // Normal et « Maillage » par défaut à chaque fichier ouvert, pas au retour d'une question de Prusa, qui reconstruit
    // l'écran (audit du 22/12, n° 77)
    speed_choice = speed_mode::Mode::normal;
    mesh_reuse = std::nullopt;
    open_screen<ScreenPreview>();
}

namespace {

    /// Écran bleu « Out of heap memory » du 25/11, juste après un envoi de PrusaSlicer : les caches de l'interface ne
    /// prennent le tas ni pendant un transfert réseau (TLS de Connect, PrusaLink, fichier qui s'écrit), ni s'il n'en
    /// resterait pas heap_reserve. Prusa dimensionne son réseau pour son tas d'origine (~76 Ko libres) ; le TLS de Connect
    /// (poignée de main, certificats) et un transfert en prennent une vingtaine de Ko, plus les fichiers ouverts (~1 Ko
    /// chacun, pris sans repli) : 32 Ko leur restent toujours.
    constexpr size_t heap_reserve = 32 * 1024;

    using file_list::usb_changes;
    using file_list::usb_mount;

    /// P-08 : usb_changes() quand le dossier de la grille a été lu ; la grille le relit quand il change
    uint32_t folder_changes = 0;

    /// Création de la grille, jusqu'à la fin de son premier dessin (ligne « u » 9 : onglet ouvert, noms à l'écran) ; 0 après
    uint32_t opened_ms = 0;

    /// Titre « Fichiers 5-8/23 » (position dans la liste), gardé tant que l'en-tête le montre
    std::array<char, 40> title_text;

    // Fenêtre du dossier, pour ce que la liste gardée (file_list) n'a pas : au-delà de ses entrées, ou un sous-dossier. Lue par
    // tranches (22/12 : 50 à 94 ms pour 200 fichiers, estimé) : la page montrée a ses propres entrées (ScreenFiles::page_view) et
    // reste jusqu'à la fin. Gardée tant que la grille est dans la pile des écrans (P-05). Sans place au tas, la page seule : le
    // dossier est relu à chaque rangée.
    file_list::Window::Ptr window;
    uint16_t window_mount = 0; ///< montage de la clé lue dans window
    bool window_busy = false; ///< lecture en cours
    uint32_t window_start_ms = 0;
    std::optional<usb_ahead::Scope> window_ahead; ///< le temps de cette lecture

    constexpr auto by_date = FileSort::SortPolicy::BY_CRMOD_DATETIME;
    constexpr uint32_t folder_slice_us = 5000; ///< et la demande à la clé en cours : ~10 ms

    constexpr int32_t list_pause_ms = 120; ///< après un geste, avant de montrer une liste qui a changé

    void release_window() {
        window_ahead.reset();
        window_busy = false;
        window.reset();
    }

    /// 24 entrées (~5 Ko : une lecture toutes les 10 rangées), sinon 8
    void take_window() {
        release_window();
        window = file_list::Window::take(24, heap_reserve, 8, 24 * 1024);
    }

    void start_window() {
        window_start_ms = ticks_ms();
        window_ahead.emplace();
        window_busy = true;
    }

    /// Une tranche de la lecture en cours
    LazyDirViewBase::Step read_window() {
        const uint32_t start_us = ticks_us();
        LazyDirViewBase::Step step;
        do {
            step = window->step();
        } while (step == LazyDirViewBase::Step::more && ticks_us() - start_us < folder_slice_us);
        if (step != LazyDirViewBase::Step::more) {
            window_ahead.reset();
            window_busy = false;
            perf::note(perf::Step::folder, window_start_ms, uint32_t(ticks_diff(ticks_ms(), window_start_ms)) * 1000, {});
        }
        return step;
    }

    /// Remplit view avec les entrées de la liste gardée à partir de start
    void from_list(LazyDirViewBase &view, int start) {
        view.restore("/usb", by_date, file_list::total() + 1, start);
        for (int i = 0; i < view.WindowSize(); ++i) {
            if (const auto item = file_list::at(start + i)) {
                view.put(i, file_list::entry(*item));
            }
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
    release_window();
}

std::optional<FileInfo> cached_file_info(const char *path) {
    const FileStamp stamp = file_stamp(path);
    FileInfo info;
    if (stamp && thumb_store::state(thumb_store::key(path, stamp.time, stamp.bytes), stamp.time, ThumbSize::grid, &info) != thumb_store::State::absent) {
        return info;
    }
    return std::nullopt;
}

bool open_gcode(AnyGcodeFormatReader &gcode, const char *path) {
    if (!gcode.open(path)) {
        return false;
    }
    // PlainGcodeReader et PrusaPackGcodeReader dérivent de GcodeReaderCommon (ClosedReader seul n'en dérive pas, et il
    // n'est pas ouvert). P-02 : un .bgcode se lit en sautant de bloc en bloc jusqu'aux métadonnées et à la vignette, et
    // newlib jette son tampon à chaque saut : 64 octets suffisent (FatFS garde le secteur courant).
    // Un .gcode se lit d'un trait : 4 Ko, 8 secteurs par demande à la clé.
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
    FileInfo info;
    if (gcode->stream_metadata_start()) {
        read_info_lines(gcode, info);
    }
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

// ---- Grille des fichiers ----

std::array<char, filename_defs::path_buffer_size> ScreenFiles::dir { '/', 'u', 's', 'b' };
int ScreenFiles::first = 0;
std::array<ScreenFiles::Place, 4> ScreenFiles::parents {};
uint8_t ScreenFiles::depth = 0;
ScreenFiles *ScreenFiles::instance = nullptr;

FileTile::FileTile(ScreenFiles &screen, uint8_t index)
    : ui::Zone(&screen, grid_text(index), index)
    , index(index)
    , screen(screen) {}

void FileTile::set(Kind k, uint8_t index_in_view) {
    kind = k;
    view_index = index_in_view;
    set_enabled(kind != Kind::none); // la grille entière est recomposée (fill)
    screen.show_file(*this);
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

ScreenFiles::ScreenFiles()
    : ui::PageScreen(true, ui::paint<FileGridModel, draw_file_grid>, &model, &model.chrome, style::page_area)
    , header(this, _("Files \xC2\xB7 USB drive"), true, back)
    , thumbs { { this, grid_image(0), ThumbSize::grid }, { this, grid_image(1), ThumbSize::grid }, { this, grid_image(2), ThumbSize::grid }, { this, grid_image(3), ThumbSize::grid } }
    , tiles { { *this, 0 }, { *this, 1 }, { *this, 2 }, { *this, 3 } }
    , tabs(this, TabBar::Tab::print) {
    static_assert(tiles_count == 4 && FileGridModel::max_spools >= print_info::max_tools);
    instance = this;
    opened_ms = ticks_ms();
    perf::take_longest_gap_us(); // la plus longue attente se mesure depuis l'ouverture (lignes « u » 3 et 10)
    const uint32_t free = xPortGetFreeHeapSize();
    metric_record_custom(&metric_od3d_files, " window=%ii", file_list::kept());
    perf::note_heap(free, free, file_list::kept() ? 1 : 0, 0);
}

ScreenFiles::~ScreenFiles() {
    thumb_prep::want({});
    // Mesure : la plus longue attente de l'interface depuis la page complète (défilements, lecture d'avance)
    perf::note(perf::Step::stall, shown_ms, perf::take_longest_gap_us(), {});
    if (window_busy) {
        release_window();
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

int ScreenFiles::cards_of(int entries) const {
    return entries - 1 + (in_subfolder() ? 1 : 0); // la liste compte toujours « .. »
}

int ScreenFiles::item_count() const {
    return cards_of(page_view.TotalFilesCount());
}

bool ScreenFiles::listed() const {
    return !in_subfolder() && file_list::state() == file_list::State::ready;
}

int ScreenFiles::entries() const {
    return listed() ? file_list::total() + 1 : window ? window->TotalFilesCount()
                                                      : page_view.TotalFilesCount();
}

std::optional<FileSort::EntryRef> ScreenFiles::entry(int n) const {
    if (n < 0 || n > entries() - 2) {
        return std::nullopt;
    }
    if (const int i = n - page_view.window_offset(); i >= 0 && i < page_view.VisibleFilesCount()) {
        return page_view.entry_at(i);
    }
    if (listed() && n < file_list::kept()) {
        return file_list::entry(*file_list::at(n));
    }
    if (window && !window_busy && n >= window->window_offset() && n < window->window_offset() + window->VisibleFilesCount()) {
        return window->entry_at(n - window->window_offset());
    }
    return std::nullopt;
}

ScreenFiles::Folder ScreenFiles::open_folder() {
    using Step = LazyDirViewBase::Step;
    if (!marlin_vars().media_inserted) {
        page_view.restore(dir.data(), by_date, 1, -1);
        return Folder::ready;
    }
    if (!in_subfolder()) {
        // Déjà lue le plus souvent ; d'avant un envoi : montrée, et relue aux LOOP suivants
        list_wanted = file_list::read_for(file_list::first_draw_ms);
        if (file_list::state() == file_list::State::ready) {
            return Folder::ready;
        }
        if (list_wanted) {
            return Folder::reading;
        }
        if (file_list::state() == file_list::State::error) {
            return Folder::unreadable;
        }
    } else {
        if (window) {
            return Folder::ready; // P-05 : au retour d'« Avant l'impression »
        }
        take_window();
        if (window) {
            start_window();
            window->begin(dir.data(), by_date);
            window_mount = usb_mount(); // après l'ouverture : elle monte la clé
            Step step;
            do {
                step = read_window();
            } while (step == Step::more && ticks_diff(ticks_ms(), window_start_ms) < file_list::first_draw_ms);
            if (step == Step::error) {
                release_window();
            }
            return step == Step::more ? Folder::reading : step == Step::done ? Folder::ready
                                                                             : Folder::unreadable;
        }
    }
    // Tas serré, ou envoi en cours : la page seule, lue d'un bloc
    const usb_ahead::Scope ahead;
    page_view.begin(dir.data(), by_date);
    Step step;
    while ((step = page_view.step()) == Step::more) {
    }
    return step == Step::done ? Folder::ready : Folder::unreadable;
}

bool ScreenFiles::page_at(int new_first) {
    // Entrées numérotées -1 (« .. ») à total - 2 ; à la racine, « .. » ne s'affiche pas. Près de la fin, la page garde sa fenêtre
    // pleine, comme LazyDirView : on décale alors l'index dans la page.
    const bool list = listed();
    const int total = entries();
    const int wanted = new_first - (in_subfolder() ? 1 : 0);
    const int start = std::min(wanted, std::max(total - int(tiles_count) - 1, -1));
    if (list && std::min(start + int(tiles_count), total - 1) <= file_list::kept()) {
        from_list(page_view, start);
        return true;
    }
    if (list && !window) {
        take_window();
        if (window) {
            window_mount = usb_mount();
            if (const int skip = file_list::kept() - window->WindowSize(); skip >= 0) {
                from_list(*window, skip);
            } else {
                start_window();
                window->begin(dir.data(), by_date);
            }
        } else if (page_view.TotalFilesCount() != total) {
            from_list(page_view, file_list::kept() - tiles_count);
        }
    }
    if (window_busy) {
        return false;
    }
    if (!window) {
        const usb_ahead::Scope ahead;
        page_view.set_window_offset(grid::window_start(total, tiles_count, page_view.window_offset(), wanted, tiles_count));
        return true;
    }
    const int from = window->window_offset();
    if (const int target = grid::window_start(total, window->WindowSize(), from, wanted, tiles_count); target != from) {
        start_window();
        window->begin_move(target - from);
        return false;
    }
    page_view.restore(dir.data(), by_date, total, start);
    for (int i = 0; i < page_view.VisibleFilesCount(); ++i) {
        page_view.put(i, window->entry_at(start - from + i));
    }
    return true;
}

void ScreenFiles::show_aim() {
    const bool waited = model.reading;
    const int new_first = grid::clamp_first(cards_of(entries()), cols, rows, aim.first >= 0 ? aim.first : first);
    aim.first = new_first;
    if (!page_at(new_first)) {
        return; // la suite du dossier se lit
    }
    const bool touched = ticks_diff(last_input_ms, shown_ms) >= 0; // pendant l'attente
    first = new_first;
    aim.first = -1;
    model.reading = false;
    fill();
    if (waited && !touched && tiles[aim.tile].IsEnabled()) {
        tiles[aim.tile].SetFocus();
    }
}

bool ScreenFiles::follow_folder() {
    using Step = LazyDirViewBase::Step;
    if (window_busy) {
        switch (read_window()) {
        case Step::more:
            break;
        case Step::done:
            if (model.reading || aim.first >= 0) {
                show_aim();
            }
            break;
        case Step::error:
            release_window();
            aim.first = -1; // la page montrée reste
            if (model.reading) {
                model.reading = false;
                model.unreadable = true;
                fill();
            }
            break;
        }
        gui_reset_loop_timer();
        return true;
    }
    if (!in_subfolder()) {
        const bool more = file_list::step(list_wanted || model.unreadable);
        if (more && list_wanted) {
            gui_reset_loop_timer();
        }
        list_wanted = list_wanted && more;
        const bool waiting = model.reading || model.unreadable;
        const bool rested = !touching && fling == 0 && ticks_diff(ticks_ms(), last_input_ms) >= list_pause_ms;
        if ((file_list::version() != list_seen && (waiting || rested)) || (model.reading && !more && file_list::state() != file_list::State::error)) {
            load(); // un fichier envoyé ou effacé, une autre clé, ou la liste attendue
            return true;
        }
    }
    if (model.unreadable && ticks_diff(ticks_ms(), shown_ms) >= 1000 && (in_subfolder() || file_list::state() != file_list::State::error)) {
        load();
        return true;
    }
    return false;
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
    if (!reuse || window_busy || window_mount != usb_mount() || folder_changes != usb_changes()) {
        release_window();
    }
    folder_changes = usb_changes();
    const Folder folder = open_folder();
    list_seen = file_list::version();
    model.reading = folder == Folder::reading;
    model.unreadable = folder == Folder::unreadable;
    aim = { first, 0 };
    if (folder == Folder::ready) {
        aim.first = grid::clamp_first(cards_of(entries()), cols, rows, first);
        if (page_at(aim.first)) {
            first = aim.first;
            aim.first = -1;
        } else {
            model.reading = true;
        }
    }
    if (model.reading || model.unreadable) {
        page_view.restore(dir.data(), by_date, 1, -1); // « Retour » seul, et ce qui se passe
        first = 0;
    }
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
    images_wanted = ready_logged = false;
    shown_ms = ticks_ms();

    const int count = item_count();
    const int last = page_view.TotalFilesCount() - 2;
    const int wanted = first - (in_subfolder() ? 1 : 0);
    const int start = page_view.window_offset();
    for (FileTile &t : tiles) {
        const int entry = wanted + t.index;
        FileTile::Kind kind = FileTile::Kind::none;
        uint8_t index = 0;
        if (entry <= last) {
            index = entry - start;
            kind = entry < 0 ? FileTile::Kind::up
                             : (page_view.display_name_at(index).second == FileSort::EntryType::DIR ? FileTile::Kind::folder : FileTile::Kind::file);
        }
        t.set(kind, index);
    }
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
    if (new_first == aimed()) {
        return;
    }
    if (new_first != first && !page_at(new_first)) {
        aim.first = new_first; // la page reste, le temps de lire la suite du dossier (follow_folder)
        gui_reset_loop_timer();
        return;
    }
    aim.first = -1;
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
    aim.tile = at.tile < tiles_count ? at.tile : 0;
    FileTile &t = tiles[at.tile < tiles_count && tiles[at.tile].IsEnabled() ? at.tile : 0];
    if (t.IsEnabled()) {
        t.SetFocus();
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
    const int up = in_subfolder() ? 1 : 0; // PAGES-9 : la carte « Retour » n'est pas comptée
    snprintf(title_text.data() + len, title_text.size() - len, " %d-%d/%d", std::max(first + 1 - up, 1), std::min(first + int(tiles_count), count) - up, count - up);
    header.set_title(string_view_utf8::MakeRAM(title_text.data()));
}

bool ScreenFiles::path_at(uint8_t index_in_view, std::span<char> out) const {
    const int n = snprintf(out.data(), out.size(), "%s/%s", dir.data(), page_view.canonical_name_at(index_in_view).first);
    return n > 0 && size_t(n) < out.size();
}

bool ScreenFiles::entry_path(const FileTile &t, std::span<char> out) const {
    return path_at(t.view_index, out);
}

FileStamp ScreenFiles::stamp_at(uint8_t index_in_view) const {
    return { uint32_t(page_view.time_at(index_in_view)), page_view.size_at(index_in_view) };
}

const char *ScreenFiles::display_name(const FileTile &t) const {
    return page_view.display_name_at(t.view_index).first;
}

void ScreenFiles::show(const FileTile &t, const FileInfo &info) {
    FileGridModel::Card &card = model.cards[t.index];
    card.kind = t.kind;
    card.spools = 0;
    card.info[0] = '\0';
    if (t.kind == FileTile::Kind::none) {
        return;
    }
    short_name(display_name(t), t.kind == FileTile::Kind::file, card.name, (grid_text(0).Width() - 2 * style::pad) / style::char_w(style::font_body));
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
            open_preview(path.data(), display_name(t), stamp_at(t.view_index)); // P-05 : le nom long connu, pas relu sur la clé
        }
        break;
    case FileTile::Kind::folder:
        if (entry_path(t, path)) {
            if (depth < parents.size()) {
                parents[depth] = { first, t.index };
            }
            ++depth;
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
    instance->change_dir(at);
}

bool ScreenFiles::knob(const FileTile &tile, int step) {
    const auto view_after = grid::step(item_count(), cols, rows, { aimed(), aimed() + tile.index }, step);
    if (!view_after) {
        return false;
    }
    last_input_ms = ticks_ms();
    step_ms = step_ms ? step_ms : last_input_ms;
    fling = 0;
    scroll_to(view_after->first);
    tiles[view_after->focus - view_after->first].SetFocus();
    images_wanted = false; // la carte ciblée d'abord
    sound::play(SoundType::encoder_move);
    return true;
}

void ScreenFiles::show_file(const FileTile &t) {
    // L'image et la durée viennent avec la page, de la mémoire externe : une ouverture par carte (~3 ms), sans lire la clé
    std::array<char, filename_defs::path_buffer_size> path;
    FileInfo info;
    if (t.kind == FileTile::Kind::file && entry_path(t, path)) {
        thumbs[t.index].show(path.data(), stamp_at(t.view_index), &info);
    } else {
        thumbs[t.index].hide();
    }
    show(t, info);
}

void ScreenFiles::want_images() {
    // La carte ciblée, le reste de la page, puis la page suivante : les rangées qui viennent ont déjà leurs images
    std::array<thumb_prep::Want, 2 * tiles_count> wants;
    std::array<char, 512> paths; // noms courts : ~30 octets chacun à la racine
    size_t n = 0, used = 0;
    const auto want = [&](int n_entry) {
        const std::span<char> room = std::span(paths).subspan(used);
        const auto e = entry(n_entry);
        if (!e || e->type != FileSort::EntryType::FILE || size_t(snprintf(room.data(), room.size(), "%s/%s", dir.data(), e->canonical)) >= room.size()) {
            return;
        }
        wants[n++] = { room.data(), uint32_t(e->time), e->size, ThumbSize::grid };
        used += strlen(room.data()) + 1;
    };
    const window_t *const focused = get_focused_child_window();
    for (const bool first_pass : { true, false }) {
        for (const FileTile &t : tiles) {
            if (thumbs[t.index].absent() && (&t == focused) == first_pass) {
                want(page_view.window_offset() + t.view_index);
            }
        }
    }
    const FileTile &last = tiles[tiles_count - 1];
    if (last.kind != FileTile::Kind::none) { // la page est pleine : il y a peut-être une suite
        for (uint8_t i = 1; i <= tiles_count; ++i) {
            want(page_view.window_offset() + last.view_index + i);
        }
    }
    thumb_prep::want(std::span(wants).first(n));
}

void ScreenFiles::refresh_images() {
    if (!images_wanted) {
        images_wanted = true;
        want_images();
    }
    for (const FileTile &t : tiles) {
        FileInfo info;
        if (thumbs[t.index].refresh(&info)) {
            show(t, info);
            mark(grid_card(t.index)); // la carte d'un coup : image, durée, bobines
        }
    }
    if (!ready_logged && std::ranges::none_of(thumbs, &Thumb::absent)) {
        ready_logged = true;
        metric_record_custom(&metric_od3d_files, " ready=%ui", unsigned(ticks_diff(ticks_ms(), shown_ms)));
        perf::note(perf::Step::page, shown_ms, perf::take_longest_gap_us(), {}); // la plus longue attente pendant ce temps
    }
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
        drag_first = aimed();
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

bool ScreenFiles::idle_upkeep() {
    // Ni sous le doigt, ni pendant une impression ou un envoi (la clé est à eux), ni écran éteint
    if (touching || fling != 0 || ticks_diff(ticks_ms(), last_input_ms) < int32_t(rest_ms) || print_uses_usb() || sleep::screen_off()) {
        return false;
    }
    // P-08 : un fichier envoyé ou effacé par le réseau : le dossier est relu ; la racine l'est par file_list (follow_folder)
    if (folder_changes != usb_changes() && !listed()) {
        load();
        return true;
    }
    return false;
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
                const int before = aimed();
                scroll_to(before + step * cols);
                fling = aimed() == before ? 0 : int8_t(fling - step);
                fling_ms = last_input_ms = ticks_ms();
            }
            if (fling != 0) {
                gui_reset_loop_timer();
            }
            if (!follow_folder() && !idle_upkeep()) { // pas sous un dialogue : lire la clé le ralentirait
                refresh_images();
            }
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
            scroll_to(aimed() + (event == GUI_event_t::TOUCH_SWIPE_UP ? 1 : -1) * tiles_count);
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
    , thumb(this, preview::image(), ThumbSize::grid, true)
    , zones { ui::Zone(this, preview::target(I, mesh_offered, map_offered), I)... } // les options, puis « Imprimer » : la molette les parcourt dans cet ordre
    , tabs(this, TabBar::Tab::print) { // style: « Avant l'impression » allume Imprimer, même ouvert depuis l'accueil
    // Par défaut le réglage (désactivé : nouveau) ; le choix déjà fait pour ce fichier reste (open_preview l'oublie)
    mesh_reuse = mesh_offered ? std::optional(mesh_reuse.value_or(mesh_memory::max_age_hours() != 0)) : std::nullopt;
    model.map_offered = map_offered;
    const uint32_t start_ms = ticks_ms(), start_us = ticks_us();
    const perf::Usb usb_before = perf::usb;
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
    short_name(given, true, name, preview::name().Width() / style::char_w(style::font_body)); // audit du 22/12, n° 81 : en entier en police normale
    model.name = ui::raw(name.data());
    load_info();
    perf::note(perf::Step::preview, start_ms, ticks_us() - start_us, perf::usb - usb_before);
    update_buttons();
    zones[model.can_print || model.pen ? PreviewModel::tag_print : PreviewModel::tag_speed].SetFocus();
}

ScreenPreview::~ScreenPreview() {
    thumb_prep::want({});
    close_caches(); // ouvert depuis la grille : la fenêtre du dossier reste pour son retour, sinon elle est rendue
}

void ScreenPreview::load_info() {
    const FileStamp stamp = file_stamp(path.data());
    info = {};
    thumb.show(path.data(), stamp, &info); // image et métadonnées préparées d'avance, sans lire la clé
    model.waiting = thumb.waiting();
    unread = thumb.absent() && print_uses_usb();
    if (thumb.absent()) {
        info = read_file_info(path.data());
    }
    // Celle d'ici si elle manque, et celle de l'écran Impression : elle est prête quand il s'ouvre
    thumb_prep::want(std::array<thumb_prep::Want, 2> { { { path.data(), stamp.time, stamp.bytes, ThumbSize::grid }, { path.data(), stamp.time, stamp.bytes, ThumbSize::printing } } });
    read_mount = usb_mount(); // après la lecture : elle monte la clé
    read_changes = usb_changes();
    // Rien de lu : un fichier sans métadonnées, ou qui ne s'ouvre pas (abîmé, effacé) ?
    unreadable = false;
    if (!unread && !info.used && !info.seconds && !info.pens && !print_uses_usb()) {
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
    constexpr size_t label_size = 32;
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
    model.alert_lines = 0;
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
    int count = 0;
    // Une page sans durée ni bobines dit pourquoi (audit du 22/12, n° 76)
    const char *no_info = nullptr;
    if (unread && transfers::Monitor::instance.id()) {
        no_info = N_("USB drive busy: upload in progress");
    } else if (unread) {
        no_info = N_("USB drive busy: print in progress");
    } else if (unreadable) {
        no_info = N_("This file cannot be read");
    }
    if (no_info) {
        warnings[count++] = _(no_info);
    }
    if (shortage >= 0) {
        const int needed = int(std::lround(info.grams[shortage])), remaining = int(left[slots[shortage]]);
        warnings[count++] = single ? _("%d g needed, about %d g left").formatted(shortage_params, needed, remaining)
                                   : _("Slot %d: %d g needed, about %d g left").formatted(shortage_params, slots[shortage] + 1, needed, remaining);
    }
    if (mismatch >= 0) {
        // La matière de la bobine posée sur l'emplacement, pas ce qui est dans la buse (« chargé » se lisait ainsi, 25/11)
        const int number = slots[mismatch] + 1;
        const char *const asked = info.types[mismatch].data();
        const char *const spool = mismatch_slot.material.data();
        if (!mismatch_slot.look.filament) {
            warnings[count++] = single ? _("%s in the file, no spool").formatted(mismatch_params, asked)
                                       : (HAS_TOOLCHANGER() ? _("Head %d: %s in the file, no spool") : _("Slot %d: %s in the file, no spool")).formatted(mismatch_params, number, asked);
        } else {
            warnings[count++] = single ? _("%s in the file, %s spool").formatted(mismatch_params, asked, spool)
                                       : (HAS_TOOLCHANGER() ? _("Head %d: %s in the file, %s spool") : _("Slot %d: %s in the file, %s spool")).formatted(mismatch_params, number, asked, spool); // INDX : têtes (IF-05)
        }
    }
#if HAS_MMU2()
    else if (wrong_colour >= 0) {
        std::array<char, 16> colour;
        std::array<char, 24> spool_text;
        atelier::family_name(colour, info.tool(wrong_colour).family);
        atelier::spool_name(spool_text, FilamentType::for_tool(VirtualToolIndex::from_raw(slots[wrong_colour])));
        warnings[count++] = single ? _("%s requested, %s spool").formatted(mismatch_params, colour.data(), spool_text.data())
                                   : _("Slot %d: %s requested, %s spool").formatted(mismatch_params, slots[wrong_colour] + 1, colour.data(), spool_text.data());
    }
#endif
#if HAS_LOADCELL() && HAS_MMU2()
    if (too_cold >= 0) {
        const int nozzle = int(preset.nozzle[too_cold]), minimum = int(calib::record(slots[too_cold]).min_temperature);
        warnings[count++] = single ? _("%d° requested, measured minimum %d°").formatted(cold_params, nozzle, minimum)
                                   : _("Slot %d: %d° requested, measured minimum %d°").formatted(cold_params, slots[too_cold] + 1, nozzle, minimum);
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
            warnings[count++] = _("%s: bed %d° instead of %d°").formatted(plate_params, plate_text.data(), int(target), int(asked)); // PAGES-12 : 2 lignes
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
        warnings[count++] = string_view_utf8::MakeRAM(preset_text.data());
    }
    // Les alertes qui tiennent en entier sous les emplacements (2 sous 5 emplacements), celles de filament d'abord (jamais
    // une alerte coupée) : chacune coupée en lignes de la largeur de la colonne, posées l'une après l'autre dans alert_text
    const Rect16 area = preview::alerts(model.slot_rows);
    const size_t cols = area.Width() / style::char_w(style::font_body);
    std::array<uint8_t, std::size(warnings)> lines {};
    std::array<uint16_t, std::size(warnings)> at {}; // début de chaque alerte dans alert_text
    int written = 0;
    for (size_t end = 0; written < count && end + 1 < alert_text.size(); ++written) {
        at[written] = uint16_t(end);
        warnings[written].copyToRAM(alert_text.data() + end, alert_text.size() - end);
        lines[written] = text::wrap(alert_text.data() + end, cols, UINT8_MAX, '\0');
        for (uint8_t l = 0; l < lines[written]; ++l) {
            end += strlen(alert_text.data() + end) + 1;
        }
    }
    const uint8_t shown = print_info::fit_alerts(std::span(lines.data(), written), uint8_t(area.Height() / style::line_h(style::font_body)));
    if ((shown & ((1u << alerts) - 1)) && !std::exchange(alert_sounded, true)) {
        ui_sounds::play(ui_sounds::Cue::alert); // PAGES-12 : une alerte à l'écran, pas une qui ne tient pas
    }
    model.alert_lines = 0;
    model.alert_starts = 0;
    for (int i = 0; i < written; ++i) {
        if (!(shown & (1 << i))) {
            continue;
        }
        model.alert_starts |= uint8_t(1 << model.alert_lines);
        const char *line = alert_text.data() + at[i];
        for (uint8_t l = 0; l < lines[i] && model.alert_lines < PreviewModel::max_alert_lines; ++l) {
            model.alerts[model.alert_lines++] = ui::raw(line);
            line += strlen(line) + 1;
        }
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
    // PAGES-1 : le MMU se connecte encore, Prusa n'a rien à associer et lancerait l'impression
    model.can_map = model.can_print && get_num_of_enabled_tools() > 1;
    zones[PreviewModel::tag_map].enable(model.can_map, model.can_print ? ui::why::mmu : usb);
    // PAGES-6 : le plateau posé change le lit de l'impression en cours, comme dans Réglages › Plateau (pas can_print() : sans
    // clé, il reste réglable)
    model.can_plate = !printing;
    zones[PreviewModel::tag_plate].enable(model.can_plate, printing);
}

void ScreenPreview::plate_changed() {
    // Un autre plateau oublie le maillage gardé (plate::set_current) : « Maillage » s'en va, « Imprimer » reprend sa place
    if (mesh_reuse && !mesh_memory::offered()) {
        mesh_reuse = std::nullopt;
        zones[PreviewModel::tag_mesh].Hide();
        zones[PreviewModel::tag_print].move(preview::print(false, map_offered));
    }
    fill_alerts(); // l'alerte du lit dépend du plateau
    fill_options();
    mark(preview::upper()); // la ligne « Plateau », les alertes
    mark(layout::footer); // « Maillage » parti
}

void ScreenPreview::click(uint8_t tag) {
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
            remember_stamp(path.data(), read_stamp(path.data())); // la liste peut dater d'avant l'envoi
            load_info();
            if (model.pen) {
                zones[PreviewModel::tag_print].SetFocus(); // l'option qui l'avait est cachée
            }
            mark(preview::upper());
            mark(layout::footer);
        }
        if (thumb.refresh()) {
            model.waiting = thumb.waiting();
            mark(preview::image());
        }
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
