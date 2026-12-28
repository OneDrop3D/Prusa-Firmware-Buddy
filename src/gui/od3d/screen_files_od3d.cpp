/// @file
#include "screen_files_od3d.hpp"
#include "gesture_od3d.hpp"
#include "accelerometer_guide_od3d.hpp" // accelerometer_off_nozzle
#include "file_list_od3d.hpp"
#include "screen_printing_od3d.hpp"
#include "layout_od3d.hpp"
#include "perf_od3d.hpp"
#include "sleep_gui_od3d.hpp"
#include "spinner_od3d.hpp"
#include "spool_draw.hpp"
#include "spool_sheet_od3d.hpp"
#include "text_od3d.hpp"
#include "thumb_od3d.hpp"
#include "thumb_prep_od3d.hpp"
#include "thumb_source_od3d.hpp"

#include <algorithm>
#include <buddy/usb_ahead_od3d.hpp>
#include <bit>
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
    // Vitesse et mesure du plateau par défaut à chaque fichier ouvert, pas au retour d'une question de Prusa, qui reconstruit
    // l'écran (audit du 22/12, n° 77)
    speed_choice = speed_mode::Mode::normal;
    mesh_reuse = std::nullopt;
    open_screen<ScreenPreview>();
}

namespace {

    using file_list::usb_changes;
    using file_list::usb_mount;

    /// P-08 : usb_changes() quand le dossier de la grille a été lu ; la grille le relit quand il change
    uint32_t folder_changes = 0;

    /// Création de la grille, jusqu'à la fin de son premier dessin (ligne « u » 9 : onglet ouvert, noms à l'écran) ; 0 après
    uint32_t opened_ms = 0;

    /// Titre « Fichiers 5-8/23 » (position dans la liste), gardé tant que l'en-tête le montre
    std::array<char, 40> title_text;

    constexpr int32_t list_pause_ms = 120; ///< après un geste, avant de montrer une liste qui a changé

    /// Rendu au tas quand ni la grille ni son « Avant l'impression » ne sont plus dans la pile des écrans
    void close_caches() {
        if (!Screens::Access()->IsScreenOnStack<ScreenFiles>()) {
            release_file_caches();
        }
    }

} // namespace

void release_file_caches() {
    FolderPage::release();
}

std::optional<FileInfo> cached_file_info(const char *path, FileStamp stamp) {
    FileInfo info;
    if (stamp && thumb_store::state(thumb_store::key(path, stamp.time, stamp.bytes), stamp.time, ThumbSize::grid, &info) != thumb_store::State::absent) {
        return info;
    }
    return std::nullopt;
}

bool open_gcode(AnyGcodeFormatReader &gcode, const char *path) {
    if (const usb_ahead::Scope ahead; !gcode.open(path)) { // la recherche dans le dossier, par paquets
        return false;
    }
    // PlainGcodeReader et PrusaPackGcodeReader dérivent de GcodeReaderCommon (ClosedReader seul n'en dérive pas, et il
    // n'est pas ouvert). P-02 : un .bgcode se lit en sautant de bloc en bloc jusqu'aux métadonnées et à la vignette, et
    // newlib jette son tampon à chaque saut : 64 octets suffisent (FatFS garde le secteur courant).
    // Un .gcode se lit d'un trait : 4 Ko, 8 secteurs par demande à la clé.
    static_cast<GcodeReaderCommon *>(gcode.get())->set_read_buffer(filename_is_bgcode(path) ? 64 : 4096);
    return true;
}

FileInfo read_file_info(const char *path, FileStamp stamp) {
    if (const auto hit = cached_file_info(path, stamp)) {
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
std::array<char, 40> ScreenFiles::folder_name {};
std::array<std::array<char, 40>, 4> ScreenFiles::parent_names {};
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
    , header(this, ui::tr(N_("Files \xC2\xB7 USB drive")), true, back)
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
    if (file_list::page.busy()) {
        FolderPage::release();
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
        if (const uint8_t tag = uint8_t(*place); aim.first >= 0 && !(*place & place_in_header) && tag < tiles_count) {
            aim.tile = tag; // ciblée quand le dossier sera lu
        }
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
    return cards_of(folder.page().TotalFilesCount());
}

bool ScreenFiles::page_at(int new_first) {
    return folder.show(new_first - (in_subfolder() ? 1 : 0)); // à la racine, « .. » ne s'affiche pas
}

bool ScreenFiles::show_aim() {
    using Wait = FileGridModel::Wait;
    const FolderPage::State state = folder.state();
    if (state == FolderPage::State::ready) {
        aim.first = grid::clamp_first(cards_of(folder.total()), cols, rows, aim.first);
        if (page_at(aim.first)) {
            const bool focus = model.wait != Wait::none && ticks_diff(last_input_ms, shown_ms) < 0; // sans geste pendant l'attente
            first = std::exchange(aim.first, -1);
            const bool opened = std::exchange(model.wait, Wait::none) != Wait::none;
            fill();
            if (opened) {
                cards_changed();
            }
            if (focus && tiles[aim.tile].IsEnabled()) {
                tiles[aim.tile].SetFocus();
            }
            return true;
        }
    }
    // La racine se relit après l'envoi ; un autre dossier se lit pendant, s'il y a la place au tas
    const bool upload = transfers::Monitor::instance.id().has_value() && !file_list::page.busy();
    const Wait wait = upload ? Wait::upload : state == FolderPage::State::unreadable ? Wait::unreadable
                                                                                     : Wait::reading;
    if (model.wait != Wait::none && model.wait != wait) {
        model.wait = wait;
        mark(grid_area());
    }
    if (wait == Wait::reading && file_list::busy()) { // tas trop serré, départ d'impression : au rythme normal
        gui_reset_loop_timer(); // la tranche suivante, puis la page, sans attendre 100 ms
    }
    return false;
}

bool ScreenFiles::follow_folder() {
    if (!in_subfolder()) {
        file_list::want(); // relue même pendant une impression, doucement
    }
    const bool rested = !touching && fling == 0 && ticks_diff(ticks_ms(), last_input_ms) >= list_pause_ms;
    if (file_list::version() != list_seen && !in_subfolder() && (aim.first >= 0 || rested)) {
        load(); // un fichier envoyé ou effacé, une autre clé, ou la liste attendue
        return true;
    }
    if (aim.first < 0) {
        return false;
    }
    if (model.wait == FileGridModel::Wait::unreadable && in_subfolder() && ticks_diff(ticks_ms(), shown_ms) >= 1000) {
        load(); // nouvel essai
    } else if (model.wait == FileGridModel::Wait::none && folder.failed()) {
        aim.first = -1; // la suite du dossier ne se lit pas : la page montrée reste
    } else if (show_aim()) {
        return true;
    }
    return model.wait != FileGridModel::Wait::none; // la page montrée reçoit ses images pendant que la suite se lit
}

void ScreenFiles::load(bool reuse) {
    loaded = true;
    if (!marlin_vars().media_inserted && in_subfolder()) {
        // PAGES-10 : clé retirée sous « Avant l'impression » : la racine (« Insérez une clé USB »), pas un dossier vide
        strlcpy(dir.data(), "/usb", dir.size());
        first = 0;
        depth = 0;
    }
    folder_changes = usb_changes();
    folder.open(dir.data(), reuse);
    list_seen = file_list::version();
    if (aim.first < 0) {
        aim = { first, 0 };
        for (const FileTile &t : tiles) {
            if (&t == get_focused_child_window()) {
                aim.tile = t.index;
            }
        }
    }
    if (!show_aim()) {
        // Pas encore lu : « Retour » seul dans un sous-dossier, et ce qui se passe
        if (model.wait == FileGridModel::Wait::none) {
            model.wait = FileGridModel::Wait::reading;
        }
        first = 0;
        fill();
    }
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
    const int last = folder.page().TotalFilesCount() - 2;
    const int wanted = first - (in_subfolder() ? 1 : 0);
    const int start = folder.page().window_offset();
    for (FileTile &t : tiles) {
        const int entry = wanted + t.index;
        FileTile::Kind kind = FileTile::Kind::none;
        uint8_t index = 0;
        if (entry <= last) {
            index = entry - start;
            kind = entry < 0 ? FileTile::Kind::up
                             : (folder.page().display_name_at(index).second == FileSort::EntryType::DIR ? FileTile::Kind::folder : FileTile::Kind::file);
        }
        t.set(kind, index);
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
    aim.first = -1;
    load(); // first ramené dans le dossier relu
    aim.tile = at.tile < tiles_count ? at.tile : 0;
    FileTile &t = tiles[at.tile < tiles_count && tiles[at.tile].IsEnabled() ? at.tile : 0];
    if (t.IsEnabled()) {
        t.SetFocus();
    }
    cards_changed();
}

void ScreenFiles::cards_changed() {
    changed_ms = ticks_ms();
    gesture::screen_epoch.changed(); // un doigt posé avant ne vise pas ces cartes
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
        title_text = folder_name;
        text::ellipsize(title_text, ui::why::notice_w - text::width(position.data()));
    } else {
        ui::copy_tr(title_text, N_("Files"));
        title_text.back() = '\0';
    }
    strlcat(title_text.data(), position.data(), title_text.size());
    header.set_title(string_view_utf8::MakeRAM(title_text.data()));
}

bool ScreenFiles::path_at(uint8_t index_in_view, std::span<char> out) const {
    const int n = snprintf(out.data(), out.size(), "%s/%s", dir.data(), folder.page().canonical_name_at(index_in_view).first);
    return n > 0 && size_t(n) < out.size();
}

bool ScreenFiles::entry_path(const FileTile &t, std::span<char> out) const {
    return path_at(t.view_index, out);
}

FileStamp ScreenFiles::stamp_at(uint8_t index_in_view) const {
    return { uint32_t(folder.page().time_at(index_in_view)), folder.page().size_at(index_in_view) };
}

const char *ScreenFiles::display_name(const FileTile &t) const {
    return folder.page().display_name_at(t.view_index).first;
}

void ScreenFiles::name_cards() {
    constexpr int max = grid_text(0).Width() - 2 * style::pad;
    uint8_t same = 0; // bit i : la carte i a le nom et la couche d'une autre
    for (const FileTile &t : tiles) {
        FileGridModel::Card &card = model.cards[t.index];
        card.name = {}; // entiers : comparés plus bas
        card.layer = {};
        if (t.kind == FileTile::Kind::file || t.kind == FileTile::Kind::folder) {
            print_info::part_name(display_name(t), t.kind == FileTile::Kind::folder, false, card.name, max);
        }
        if (t.kind != FileTile::Kind::file) {
            continue;
        }
        print_info::layer_height(display_name(t), card.layer);
        if (text::width(card.name.data()) + style::gap + text::width(card.layer.data()) > max) {
            card.layer = {};
        }
        for (uint8_t i = 0; i < t.index; ++i) {
            if (tiles[i].kind == FileTile::Kind::file && model.cards[i].name == card.name && model.cards[i].layer == card.layer) {
                same |= uint8_t(1 << i | 1 << t.index);
            }
        }
    }
    for (const FileTile &t : tiles) {
        if (same >> t.index & 1) {
            print_info::part_name(display_name(t), false, true, model.cards[t.index].name, max);
            model.cards[t.index].layer[0] = '\0';
        }
    }
}

void ScreenFiles::show(const FileTile &t, const FileInfo &info) {
    FileGridModel::Card &card = model.cards[t.index];
    card.kind = t.kind;
    card.waiting = thumbs[t.index].waiting(); // pas d'icône avant son image
    card.spools = 0;
    card.info[0] = '\0';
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
            // Un envoi depuis la lecture de la page, peut-être ce fichier : sa date se relit (file_stamp)
            const bool sure = folder_changes == usb_changes() && (in_subfolder() || file_list::fresh());
            open_preview(path.data(), display_name(t), sure ? stamp_at(t.view_index) : FileStamp {}); // P-05 : le nom long connu, pas relu sur la clé
        }
        break;
    case FileTile::Kind::folder:
        if (entry_path(t, path)) {
            if (depth < parents.size()) {
                parents[depth] = { first, t.index };
                parent_names[depth] = folder_name;
            }
            ++depth;
            print_info::part_name(display_name(t), true, false, folder_name, ui::why::notice_w);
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
        folder_name = parent_names[depth];
    } else { // plus de 4 dossiers l'un dans l'autre : le nom court, sans relire la clé
        strlcpy(folder_name.data(), strrchr(dir.data(), '/') + 1, folder_name.size());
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
        const auto e = folder.entry(n_entry);
        if (!e || e->type != FileSort::EntryType::FILE || size_t(snprintf(room.data(), room.size(), "%s/%s", dir.data(), e->canonical)) >= room.size()) {
            return;
        }
        wants[n++] = { room.data(), uint32_t(e->time), e->size, ThumbSize::grid };
        used += strlen(room.data()) + 1;
    };
    const window_t *const focused = get_focused_child_window();
    for (const bool first_pass : { true, false }) {
        for (const FileTile &t : tiles) {
            if (t.kind == FileTile::Kind::file && (&t == focused) == first_pass) { // prêtes ou non : la page suivante ne les chasse pas
                want(folder.page().window_offset() + t.view_index);
            }
        }
    }
    const FileTile &last = tiles[tiles_count - 1];
    if (last.kind != FileTile::Kind::none) { // la page est pleine : il y a peut-être une suite
        for (uint8_t i = 1; i <= tiles_count; ++i) {
            want(folder.page().window_offset() + last.view_index + i);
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
        perf::take_longest_gap_us(); // Step::stall repart de la page complète
        perf::note_images(perf::Step::page, shown_ms);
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
    if (folder_changes != usb_changes() && !folder.listed()) {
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
            if (model.wait == FileGridModel::Wait::reading) { // l'imprimante travaille : l'anneau tourne, dix images par seconde
                if (const uint8_t s = spinner::step_at(ticks_ms() / 100 * 100); s != model.chrome.spin) {
                    model.chrome.spin = s;
                    mark(grid_ring(model.count));
                }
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
            if (ticks_ms() - changed_ms >= 400) { // double appui : le second visait la carte d'avant (audit du 25/12, B15)
                open(tiles[tag]);
            }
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
    /// Libellés des modes (mêmes textes que Paramètres › Vitesse), dont seule la 1re ligne s'affiche sur la case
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
            .focused_item = plate::place_in_list(plate::current()) + 1,
            .setup_f = [](int index, dialog_menu_virtual::ItemVariant &variant) {
                if (index == 0) {
                    variant.emplace<MI_RETURN>();
                } else {
                    variant.emplace<dialog_menu_virtual::MenuItem>().SetLabel(plate_name(plate::listed[size_t(index - 1)]));
                }
            },
        };
        if (const auto result = dialog_menu_virtual::execute(config); result && *result > 0 && !marlin_client::is_printing()) { // partie par le réseau sous la liste
            plate::set_current(plate::listed[size_t(*result - 1)]);
        }
    }

    /// Le mode de vitesse de cette impression, dans la même liste que pendant l'impression
    void choose_speed() {
        const dialog_menu_virtual::Config config {
            .title = _("Speed"),
            .item_count = int(speed_labels.size()),
            .focused_item = int(speed_choice),
            .setup_f = [](int index, dialog_menu_virtual::ItemVariant &variant) {
                variant.emplace<dialog_menu_virtual::MenuItem>().SetLabel(_(speed_labels[index]));
            },
        };
        if (const auto result = dialog_menu_virtual::execute(config)) {
            speed_choice = speed_mode::Mode(*result);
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
    : ui::PageScreen(true, ui::paint<PreviewModel, draw_preview>, &model, &model.chrome, style::page_area)
    , mesh_offered(mesh_memory::offered())
#if HAS_MMU2()
    , map_offered(atelier::mmu_enabled())
#else
    , map_offered(get_num_of_enabled_tools() > 1)
#endif
    , header(this, ui::tr(N_("Before printing")), true)
    , thumb(this, preview::image(), ThumbSize::grid, true)
    , zones(this, [this](uint8_t i) { return preview::target(i, mesh_offered, map_offered); }) // les options, puis « Imprimer » : la molette les parcourt dans cet ordre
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
    if (const auto item = given[0] ? std::nullopt : file_list::find(path.data(), true)) {
        given = strcpy(lfn.data(), item->display);
    }
    if (!given[0]) {
        std::array<char, filename_defs::path_buffer_size> sfn = path; // get_LFN veut un chemin modifiable
        get_LFN(lfn.data(), lfn.size(), sfn.data());
        given = lfn.data();
    }
    print_info::part_name(given, false, false, name, preview::name().Width()); // audit du 22/12, n° 81 : en entier en police normale
    print_info::layer_height(given, layer);
    model.name = ui::raw(name.data());
    model.layer = ui::raw(layer.data());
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
    remember_stamp(path.data(), stamp); // l'écran Impression et l'accueil la reprennent
    info = {};
    if (stamp) {
        thumb.show(path.data(), stamp, &info); // image et métadonnées préparées d'avance, sans lire la clé
        // Celle d'ici si elle manque, et celle de l'écran Impression : elle est prête quand il s'ouvre
        thumb_prep::want(std::array<thumb_prep::Want, 2> { { { path.data(), stamp.time, stamp.bytes, ThumbSize::grid }, { path.data(), stamp.time, stamp.bytes, ThumbSize::printing } } });
    } else { // effacé, ou la clé est à l'impression ou à un envoi
        thumb.hide();
        thumb_prep::want({});
    }
    model.waiting = thumb.waiting();
    // Préparation coupée (thumb_prep::off) : rien ne viendra, le fichier se lit ici (audit du 25/12, B9)
    const bool absent = !stamp || thumb.absent() || (thumb_prep::off() && !cached_file_info(path.data(), stamp));
    unread = absent && print_uses_usb();
    if (absent) {
        info = read_file_info(path.data(), stamp);
    }
    read_mount = usb_mount(); // après la lecture : elle monte la clé
    read_changes = usb_changes();
    // Rien de lu : un fichier sans métadonnées, ou qui ne s'ouvre pas (abîmé, effacé) ?
    unreadable = false;
    if (!unread && !info.used && !info.seconds && !info.pens && !print_uses_usb()) {
        AnyGcodeFormatReader gcode;
        unreadable = !open_gcode(gcode, path.data()) || !gcode->stream_metadata_start();
    }
    grams[0] = meters[0] = '\0';
    if (info.used) {
        print_info::format_grams(info.total_grams(), grams.data(), grams.size());
    }
    if (info.millimeters > 0) {
        snprintf(meters.data(), meters.size(), "%.1f m", double(info.millimeters / 1000));
    }
    model.grams = ui::raw(grams.data());
    model.meters = ui::raw(meters.data());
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
    ThumbTint tint;
    for (uint8_t t = 0; t < print_info::max_tools; ++t) {
        if (!info.is_used(t)) {
            continue;
        }
        const uint8_t k = model.slot_count++;
        const uint8_t s = slots[t];
        const Slot slot = Slot::read(s);
        if (tools_seen <= 1) {
            strlcpy(slot_labels[k].data(), slot.material.data(), slot_labels[k].size()); // PAGES-17 : seule bobine, comme l'accueil
        } else {
            snprintf(slot_labels[k].data(), slot_labels[k].size(), "%d %s", s + 1, slot.material.data()); // « 7 PLA », comme l'accueil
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
        const Color drawn = spool_assign::drawn_colour(t, info.colours[t]);
        tint.add(drawn, slot.look.filament.value_or(drawn));
    }
    thumb.set_tint(tint);
}

void ScreenPreview::fill_pens() {
    // Une ligne par stylo : la pastille de sa couleur, « 1 · Noir ». Pas d'alerte (ni filament, ni plateau) : alert_text
    // garde les libellés ; un stylo absent de l'en-tête garde son numéro seul
    constexpr size_t label_size = 28;
    static_assert(PreviewModel::max_slots * label_size <= std::tuple_size_v<decltype(alert_text)>);
    ui::copy_tr(grams, N_("Pens: %d"), int(info.pens));
    meters[0] = '\0';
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
        // Les couleurs seules : la matière est juste au-dessus, sur sa ligne ; avec elle, l'alerte prenait 3 lignes et ne tenait pas sous 5 bobines
        std::array<char, 16> colour, spool_text;
        atelier::family_name(colour, info.tool(wrong_colour).family);
        atelier::family_name(spool_text, spool_assign::read_spool(s).family);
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
        if (std::any_of(used.begin(), used.begin() + n, [&](plate::Material m) { return plate::tears(pid, m); })) {
            warn(_("PETG tears smooth PEI: glue stick first"), fix_plate);
        }
        const int16_t asked = bed ? bed : info.bed();
        if (const int16_t target = plate::bed_target(asked, pid, std::span(used.data(), n), plate::temps(), !bed && info.cold_sheet); target != asked) {
            warn(_("Build plate: %d° instead of %d°").formatted(plate_params, int(target), int(asked)), fix_plate); // son nom est sur l'option « Plaque »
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
    // Les alertes qui tiennent en entier sous les emplacements (une de 2 lignes avec 5 emplacements), celles de filament
    // d'abord (jamais une alerte coupée) : chacune coupée en lignes, posées l'une après l'autre dans alert_text
    std::array<uint8_t, std::size(warnings)> lines {}, heights {};
    std::array<uint16_t, std::size(warnings)> at {}; // début de chaque alerte dans alert_text
    int written = 0;
    for (size_t end = 0; written < count && end + 1 < alert_text.size(); ++written) {
        char *text = alert_text.data() + end;
        at[written] = uint16_t(end);
        warnings[written].copyToRAM(text, alert_text.size() - end);
        lines[written] = text::wrap(text, text::balanced(text, preview::alert_w(fixes[written] != fix_none)));
        heights[written] = preview::alert_h(lines[written], written >= alerts && !no_info);
        end += strlen(text) + 1;
        if (end == alert_text.size()) {
            break; // plus de place : coupée, donc pas montrée
        }
    }
    const uint8_t shown = print_info::fit_alerts(std::span(heights.data(), written), uint8_t(preview::alerts_room(model)));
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
    if (char *more = strstr(plate.data(), " (")) {
        *more = '\0'; // « Prusa (d'origine) » : le nom seul, il tient en gras
    }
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
    // Sans clé, l'écran se ferme ; clé occupée : l'alerte au-dessus le dit déjà
    const ui::Text why_not = model.can_print || unread || !marlin_vars().media_inserted ? ui::Text {}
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
        choose_speed();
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
        mark(preview::left()); // PAGES-6 : la durée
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
            mark(preview::upper());
            mark(layout::footer);
        }
        if (const window_t *w = get_focused_child_window(); has_zone(w) && !w->HasVisibleFlag()) {
            // L'alerte réglée ou l'option d'un fichier stylo est partie avec le focus
            zones[model.can_print || model.pen ? PreviewModel::tag_print : PreviewModel::tag_speed].SetFocus();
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
