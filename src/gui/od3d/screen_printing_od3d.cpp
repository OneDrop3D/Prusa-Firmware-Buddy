/// @file
#include "screen_printing_od3d.hpp"
#include "confirm_od3d.hpp"
#include "file_list_od3d.hpp"

#include "atelier_od3d.hpp"

#include "op_status_gui_od3d.hpp"
#include "print_info_od3d.hpp"
#include "spinner_od3d.hpp"
#include "status_sheet_od3d.hpp"
#include "screen_files_od3d.hpp"
#include "screen_pa_od3d.hpp"
#include "screen_stylo_od3d.hpp"
#include "sleep_gui_od3d.hpp"
#include "menu_items_od3d.hpp"
#include "text_od3d.hpp"
#include "thumb_prep_od3d.hpp"
#include "value_editor_od3d.hpp"

#include <algorithm>
#include <array>
#include <basic_screen_menu.hpp>
#include <common/gcode/gcode_info.hpp>
#include <common/gcode/gcode_info_scan.hpp>
#include <common/marlin_server_shared.h>
#include <common/marlin_vars.hpp>
#include <common/sheet.hpp> // Z_OFFSET_MIN, Z_OFFSET_MAX
#include <config_store/store_c_api.h> // get_steps_per_unit_z
#include <cstdio>
#include <cstring>
#include <ctime>
#include <display.hpp>
#include <display_helper.h>
#include <feature/chamber/chamber.hpp>
#include <feature/od3d/mesh_memory_od3d.hpp>
#include <feature/od3d/preset_priority_od3d.hpp>
#include <option/has_mmu2.h>
#if HAS_MMU2()
    #include <feature/od3d/spool_assign_od3d.hpp>
#endif
#include <feature/od3d/speed_mode_od3d.hpp>
#include <feature/od3d/stylo_od3d.hpp>
#include <feature/print_status_message/print_status_message_formatter_buddy.hpp>
#include <feature/print_status_message/print_status_message_mgr.hpp>
#include <gui/event/gui_event.hpp>
#include <gui/event/knob_event.hpp>
#include <gui.hpp>
#include <i18n.h>
#include <IDialog.hpp>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <marlin_stubs/skippable_gcode.hpp>
#include <odometer.hpp>
#include <print_utils.hpp>
#include <option/buddy_enable_connect.h>
#include <option/has_indx.h>
#include <option/has_loadcell.h>
#include <option/has_mmu2.h>
#include <option/has_tool_crash_recovery.h>
#include <option/has_tool_mapping.h>
#include <screen_menu_tune.hpp>
#include <time_tools.hpp>
#include <timing.h>
#include <type_traits>
#include <option/has_toolchanger.h>
#include <tool_index.hpp>
#include <utils/string_builder.hpp>
#include <window_msgbox.hpp>

#if BUDDY_ENABLE_CONNECT()
    #include <connect/connect.hpp>
    #include <connect/marlin_printer.hpp>
#endif

namespace od3d {

namespace {

    // style-debut: la vignette de l'impression, fenêtre directe (un pas par ligne)
    constexpr Rect16 thumb_rect = printing_well(); ///< la case : le puits de la page (T105)
    constexpr uint16_t img_w = thumb::width(ThumbSize::printing), img_h = thumb::height(ThumbSize::printing);
    static_assert(img_w == style::thumb_m_w && img_h == style::thumb_m_h);
    constexpr Rect16 img_rect = printing_image();
    static_assert(img_rect.Left() - thumb_rect.Left() >= style::radius, "les coins de la case tiennent à côté de l'image");
    constexpr uint16_t no_image = img_h + 1;
    // Un pas d'1 % fait passer au plus une ligne à la couleur : la ligne et le trait sur toute la case, ~1,2 Ko
    static_assert(img_h <= 100 && 2 * thumb_rect.Width() * 3 + 1024 < 3 * 1024);
    // style-fin

    constexpr const char *dot = " \xC2\xB7 ";

    bool waiting_for_connect_set_ready() {
#if BUDDY_ENABLE_CONNECT()
        return connect_client::is_connect_registered() && !connect_client::MarlinPrinter::is_printer_ready();
#else
        return false;
#endif
    }

    /// Libellés des modes de vitesse (speed_mode_od3d.hpp), dans l'ordre de speed_mode::Mode
    constexpr std::array<const char *, speed_mode::percents.size()> mode_labels {
        N_("Quiet\n80%, quieter fans"),
        N_("Careful\n100%, cleaner walls"),
        N_("Normal\n100%"),
        N_("Fast\n130%"),
        N_("Very fast\n160%"),
        N_("Ultra fast\n250%"),
    };

    /// Le bloc « Vitesse » : « 130 % », ou le nom du mode quand la vitesse ne le dit pas : Soigné, ou un mode rapide qui attend la
    /// 2e couche (audit du 22/12, n° 71)
    void speed_text(uint16_t percent, std::span<char> out) {
        const auto mode = speed_mode::shown(percent);
        if (!mode || (speed_mode::percent(*mode) == percent && *mode != speed_mode::Mode::careful)) {
            snprintf(out.data(), out.size(), "%u %%", unsigned(percent));
            return;
        }
        std::array<char, 64> label;
        ui::copy_tr(label, mode_labels[std::to_underlying(*mode)]);
        label[strcspn(label.data(), "\n")] = '\0';
        strlcpy(out.data(), label.data(), out.size());
    }

    /// PAGES-21 : la fin calculée pour ce reste ; recalculée seulement quand il change (à chaque M73), sinon elle avançait
    /// avec l'heure puis reculait. Remise à zéro à chaque ouverture de l'écran
    uint32_t end_for = marlin_server::TIME_TO_END_INVALID;
    time_t end_at = 0;

    /// Heure locale de fin, « 21:48 » (ou « 09:48 PM » en 12 h, comme l'heure de l'en-tête, DESIGN-9) ; un autre jour, son
    /// nom devant (« Lun 03:14 »), au-delà de 6 jours la date (« 12-24 03:14 »), comme l'écran de Prusa (PAGES-4) ; false si
    /// l'heure ou l'estimation manque
    bool format_end_time(uint32_t time_to_end, std::span<char> out) {
        if (time_to_end == marlin_server::TIME_TO_END_INVALID || time_to_end > 60 * 60 * 24 * 365) {
            return false;
        }
        const time_t now = time_tools::get_local_time();
        if (now == time_tools::invalid_time) {
            return false;
        }
        if (time_to_end != end_for) {
            end_for = time_to_end;
            end_at = now + time_to_end;
        }
        struct tm tm, today;
        localtime_r(&end_at, &tm);
        localtime_r(&now, &today);
        size_t n = 0;
        if (tm.tm_yday != today.tm_yday || tm.tm_year != today.tm_year) {
            // Les jours de Prusa (format_print_will_end.cpp), déjà traduits
            static constexpr const char *days[] = { N_("Sun"), N_("Mon"), N_("Tue"), N_("Wed"), N_("Thr"), N_("Fri"), N_("Sat") };
            if (end_at - now < 6 * 24 * 60 * 60) {
                ui::copy_tr(out, days[tm.tm_wday]);
            } else {
                snprintf(out.data(), out.size(), "%02d-%02d", tm.tm_mon + 1, tm.tm_mday);
            }
            n = strlen(out.data());
            n += snprintf(out.data() + n, out.size() - n, " ");
            n = std::min(n, out.size() - 1);
        }
        const bool h24 = time_tools::get_time_format() == time_tools::TimeFormat::_24h;
        return time_tools::format_hour_minute(out.data() + n, out.size() - n, tm, h24);
    }

    /// Prise d'origine ou palpage en cours (« Patientez »). Live Z s'arrête : un micro-pas pendant un contact fausse la mesure
    bool homing_or_probing() {
        return marlin_vars().peek_fsm_states([](const auto &states) { return states.is_active(ClientFSM::Wait); });
    }

} // namespace

bool print_active() {
    return marlin_vars().peek_fsm_states([](const auto &states) { return states.is_active(ClientFSM::Printing); });
}

bool print_ended() {
    const marlin_server::State s = marlin_vars().print_state;
    return s == marlin_server::State::Finished || s == marlin_server::State::Aborted || s == marlin_server::State::Exit;
}

void open_print_tab() {
    Screens::Access()->CloseAll(); // avant Open(), qui serait sinon oublié
    if (print_active() && !print_ended()) {
        open_screen<ScreenPrinting>();
    } else {
        open_screen<ScreenFiles>();
    }
}

// ---- Aperçu ----

namespace {
    /// Les couleurs des bobines de cette impression ; un fichier stylo, une imprimante à têtes : l'image du trancheur
    ThumbTint spool_tint() {
        ThumbTint tint;
#if HAS_MMU2()
        const GCodeInfo &info = GCodeInfo::getInstance();
        for (const auto tool : GcodeToolIndex::all()) {
            const uint8_t t = tool.to_raw();
            if (info.is_od3d_stylo() || !info.get_extruder_info(tool).used()) {
                continue;
            }
            const Color drawn = spool_assign::drawn_colour(t, info.get_extruder_info(tool).extruder_colour);
            tint.add(drawn, Slot::read(spool_assign::current_order()[t]).look.filament.value_or(drawn));
        }
#endif
        return tint;
    }
} // namespace

// style-debut: la vignette de l'impression, fenêtre directe (un pas par ligne)
PrintThumb::PrintThumb(ScreenPrinting &screen, Rect16 rect)
    : Thumb(&screen, rect, ThumbSize::printing)
    , grey_rows(img_h)
    , drawn_rows(no_image) {
    set_tint(shown_tint = spool_tint());
    find();
}

PrintThumb::~PrintThumb() {
    thumb_prep::want({});
}

namespace {
    /// La case (fond des vignettes, coins arrondis) autour de l'image img, sans passer dessous : une image qui revient ne
    /// clignote pas
    void draw_box(Rect16 box, Rect16 img) {
        display::draw_rounded_rect(Rect16::fromLTRB(box.Left(), box.Top(), img.Left(), box.Bottom() + 1), style::screen, style::thumb_back, style::radius, MIC_TOP_LEFT | MIC_BOT_LEFT);
        display::draw_rounded_rect(Rect16::fromLTRB(img.Right() + 1, box.Top(), box.Right() + 1, box.Bottom() + 1), style::screen, style::thumb_back, style::radius, MIC_TOP_RIGHT | MIC_BOT_RIGHT);
        display::fill_rect(Rect16::fromLTRB(img.Left(), box.Top(), img.Right() + 1, img.Top()), style::thumb_back);
        display::fill_rect(Rect16::fromLTRB(img.Left(), img.Bottom() + 1, img.Right() + 1, box.Bottom() + 1), style::thumb_back);
    }

    // Gardés quand l'écran est recréé : la clé ne se lit plus une fois l'impression commencée
    uint16_t image_job = 0;
    uint32_t image_file = 0; ///< thumb_store::key(chemin, 0, 0)
    FileStamp image_stamp; ///< du fichier de cette impression ; vide : inconnue
} // namespace

bool PrintThumb::another_print() const {
    return marlin_vars().job_id.get() != image_job || thumb_store::key(GCodeInfo::getInstance().GetGcodeFilepath(), 0, 0) != image_file;
}

void PrintThumb::find() {
    const char *path = GCodeInfo::getInstance().GetGcodeFilepath();
    if (another_print()) {
        image_job = marlin_vars().job_id.get();
        image_file = thumb_store::key(path, 0, 0);
        image_stamp = remembered_stamp(path); // lancée d'ici : la date de la grille ou de l'accueil
        tried = false;
        if (const auto item = image_stamp ? std::nullopt : file_list::find(path)) {
            image_stamp = { item->time, item->size }; // à distance : la liste la sait, sauf si le fichier vient d'arriver
        }
    }
    if (image_stamp) {
        show(path, image_stamp);
    } else {
        hide();
    }
}

void PrintThumb::set_progress(uint8_t percent, bool pen) {
    const uint16_t rows = img_h * (100 - std::min<int>(percent, 100)) / 100;
    if (rows != grey_rows || pen != whole) {
        grey_rows = rows;
        const bool unchanged = whole && pen; // déjà entier : rien à repeindre
        whole = pen;
        if (drawn_rows != no_image && !unchanged) {
            // Les lignes passées à la couleur et le trait seulement, sans repeindre la case
            const bool background_valid = HasValidBackground();
            Invalidate();
            if (background_valid) {
                ValidateBackground();
            }
        }
    }
}

void PrintThumb::unconditionalDraw() {
    const uint16_t grey = whole ? 0 : grey_rows; // fichier stylo : le dessin entier, sans gris ni trait
    const Rect16 box = GetRect();
    const auto draw_line = [&](uint16_t rows, Color color) {
        if (rows > 0 && rows < img_h) { // dans l'image : les marges seulement, l'image est repeinte à part
            display::fill_rect(Rect16::fromLTRB(box.Left(), img_rect.Top() + rows, img_rect.Left(), img_rect.Top() + rows + 1), color);
            display::fill_rect(Rect16::fromLTRB(img_rect.Right() + 1, img_rect.Top() + rows, box.Right() + 1, img_rect.Top() + rows + 1), color);
        } else if (rows == img_h) {
            display::fill_rect(Rect16(box.Left(), img_rect.Top() + rows, box.Width(), 1), color); // sous l'image
        }
    };

    if (HasValidBackground() && drawn_rows != no_image && grey <= drawn_rows && ready()) {
        // Un pas (~1,2 Ko au lieu de ~40 Ko et d'une lecture de la clé) : les lignes passées du gris à la couleur, depuis
        // la mémoire ; l'ancien trait effacé, le nouveau
        if (grey < drawn_rows) {
            const uint16_t first = grey ? grey + 1 : 0; // la ligne grey est sous le trait
            const uint16_t end = std::min<uint16_t>(drawn_rows + 1, img_h);
            if (first < end) {
                paint(img_rect, grey, first, end - first);
            }
            draw_line(drawn_rows, style::thumb_back);
            if (grey > 0) {
                display::fill_rect(Rect16(box.Left(), img_rect.Top() + grey, box.Width(), 1), style::accent);
            }
            drawn_rows = grey;
        }
        return;
    }

    if (ready()) {
        // La case autour de l'image, l'image grisée en haut, le trait orange à la hauteur imprimée (§3.12)
        draw_box(box, img_rect);
        covered = paint(img_rect, grey);
        if (covered) {
            if (grey > 0) {
                display::fill_rect(Rect16(box.Left(), img_rect.Top() + grey, box.Width(), 1), style::accent);
            }
            drawn_rows = grey;
            return;
        }
    }
    drawn_rows = no_image; // pas d'image : le puits de la page
}

bool PrintThumb::has_image() const {
    return drawn_rows != no_image;
}

bool PrintThumb::early() const {
    // Rien d'imprimé, dans les 10 premières secondes : la chauffe du G-code de départ, ou M2020 d'un fichier stylo qui attend
    // son guide (print_duration : en secondes, malgré son commentaire). PAGES-22 : ou plus tard tant que rien n'est imprimé
    // (une alerte ouverte pendant les 10 s ne la perd plus) ; pas pour un fichier stylo, qui n'extrude jamais : son tracé lit
    // la clé
    // Pas avant l'état Printing : pendant le départ, la clé est à Marlin
    return marlin_vars().print_state == marlin_server::State::Printing && grey_rows == img_h && (marlin_vars().print_duration.get() <= 10 || (!whole && marlin_vars().max_printed_z.get() <= 0));
}

bool PrintThumb::expected() const {
    return asked_ms || (!tried && !has_image() && (marlin_vars().print_duration.get() == 0 || early())); // elle se demande une fois l'impression partie
}

bool PrintThumb::reading() const {
    return asked_ms && ticks_diff(ticks_ms(), asked_ms) < 5000; // ouverture, lecture, écriture : ~1 s
}

void PrintThumb::step() {
    if (ThumbTint tint = spool_tint(); !(tint == shown_tint)) {
        drawn_rows = no_image; // la bobine d'un outil vient de changer (« Bobines »)
        set_tint(shown_tint = tint);
    }
    if (another_print()) {
        drawn_rows = no_image; // « Réimprimer », ou le chemin du fichier n'était pas encore connu
        find();
    } else if (refresh()) {
        Invalidate();
    }
    if (!has_image() && !tried && !IsInvalid() && early()) {
        tried = true;
        const char *path = GCodeInfo::getInstance().GetGcodeFilepath();
        if (!image_stamp) {
            image_stamp = read_stamp(path);
            remember_stamp(path, image_stamp); // pour la carte de l'accueil
            find();
        }
        if (absent()) {
            asked_ms = ticks_ms() | 1;
            thumb_prep::want(std::array<thumb_prep::Want, 1> { { { path, image_stamp.time, image_stamp.bytes, ThumbSize::printing } } });
        }
    }
    if (asked_ms && (!absent() || !early())) {
        asked_ms = 0;
        thumb_prep::want({});
    }
}

// style-fin

// ---- Écran ----

namespace {
    /// Change une valeur du modèle ; vrai si elle a changé (sa place est alors à recomposer)
    template <class T>
    bool assign(T &field, const T &value) {
        if (field == value) {
            return false;
        }
        field = value;
        return true;
    }
    template <size_t N>
    bool assign_text(std::array<char, N> &field, const char *value) {
        std::array<char, N> v {};
        strlcpy(v.data(), value, N);
        return assign(field, v);
    }

    /// Le grand nombre : 1 h 23, 45 min (à la minute, comme print_info::format_hm)
    decltype(PrintingModel::hero) hero_time(uint32_t seconds, bool about) {
        decltype(PrintingModel::hero) out {};
        out[0][0] = about ? '~' : '\0';
        const unsigned minutes = seconds / 60;
        const bool hours = minutes >= 60;
        snprintf(out[1].data(), out[1].size(), "%u", hours ? minutes / 60 : minutes);
        strlcpy(out[2].data(), hours ? "h" : "min", out[2].size());
        if (hours) {
            snprintf(out[3].data(), out[3].size(), "%02u", minutes % 60);
        }
        return out;
    }

    /// Le filament du fichier, tous outils [g] ; 0 : inconnu
    float file_grams() {
        float g = 0;
        for (uint8_t i = 0; i < GcodeToolIndex::count; ++i) {
            g += GCodeInfo::getInstance().get_extruder_info(GcodeToolIndex::from_raw(i)).filament_used_g.value_or(0);
        }
        return g;
    }
} // namespace

namespace {
    /// UI-09 : le bandeau (h_chrome, 26 px) se touche de la frise (pas une cible) jusqu'à l'anneau des
    /// blocs : 44 px de haut, comme le retour
    constexpr Rect16 status_touch(Rect16 body) {
        const int16_t bottom = int16_t(printing_actions().Top() - style::ring);
        return Rect16::fromLTRB(body.Left(), int16_t(bottom - style::back_touch.Height()), uint16_t(body.Left() + body.Width()), uint16_t(bottom));
    }
    static_assert(status_touch(printing_status()).Height() >= style::back_touch.Height());
    static_assert(status_touch(printing_status()).Top() >= printing_top().Top() + printing_top().Height(), "au-dessus : la frise seule");
    static_assert(status_touch(printing_status()).Top() <= printing_status().Top() && status_touch(printing_status()).Bottom() >= printing_status().Bottom());
} // namespace

ScreenPrinting::ScreenPrinting()
    : ui::PageScreen(true, ui::paint<PrintingModel, draw_printing>, &model, &model.chrome, style::page_area)
    , header(this, ui::tr(N_("Printing")), true)
    , band(this, printing_status(), PrintingModel::tag_status, status_touch(printing_status()))
    , buttons(
          this, [](uint8_t i) { return printing_button(PrintingModel::tag_speed + i); }, [](uint8_t i) { return PrintingModel::tag_speed + i; })
    , thumb(*this, thumb_rect)
    , tabs(this, TabBar::Tab::print) {
    ClrMenuTimeoutClose(); // comme screen_printing_data_t : ne se ferme pas tout seul
    EnableLongHoldScreenAction(); // PAGES-5 : pendant l'impression, l'appui long éteint l'écran (guimain.cpp) ; finie, il le ferme
    model.image = (thumb.waiting() && !thumb.absent()) || thumb.expected();
    release_file_caches(); // UI-50 : le tas de la grille revient pour toute l'impression (réseau, dessin)
    end_for = marlin_server::TIME_TO_END_INVALID; // PAGES-21 : l'heure de fin recalculée à l'ouverture
    header.keep_title(); // le bandeau d'état est dans la page
    if (!GCodeInfo::getInstance().is_loaded()) {
        gcode_info_scan::start_scan(); // comme PrintProgress::init_gcode_info()
    }
    update();
    update_status(true);
    buttons[0].SetFocus();
}

void ScreenPrinting::update_state() {
    using marlin_server::State;
    // Reprise de screen_printing_data_t::change_print_state()
    PrintState st = [] {
        switch (marlin_vars().print_state) {
        case State::Idle:
        case State::PrintPreviewInit:
        case State::PrintPreviewImage:
        case State::PrintPreviewConfirmed:
        case State::PrintPreviewQuestions:
#if HAS_TOOL_MAPPING()
        case State::PrintPreviewToolsMapping:
#endif
        case State::PrintInit:
            return PrintState::initial;
        case State::Printing:
            return PrintState::printing;
        case State::PowerPanic_AwaitingResume:
        case State::MediaErrorRecovery_BufferData:
        case State::Paused:
            return PrintState::paused;
        case State::Pausing_Begin:
        case State::Pausing_WaitIdle:
        case State::Pausing_ParkHead:
            return PrintState::pausing;
        case State::Resuming_Reheating:
            return PrintState::reheating;
        case State::Resuming_BufferData:
        case State::Resuming_Begin:
        case State::Resuming_ExecutingGCodeInterrupt:
        case State::Resuming_UnparkHead_XY:
        case State::Resuming_UnparkHead_ZE:
        case State::CrashRecovery_Begin:
        case State::CrashRecovery_Retracting:
        case State::CrashRecovery_Lifting:
        case State::CrashRecovery_ToolchangePowerPanic:
#if HAS_INDX()
        case State::PowerPanic_FinishIndxToolchange:
#endif
        case State::CrashRecovery_XY_Measure:
#if HAS_TOOL_CRASH_RECOVERY()
        case State::CrashRecovery_Tool_Pickup:
#endif
        case State::CrashRecovery_XY_HOME:
        case State::CrashRecovery_HOMEFAIL:
        case State::CrashRecovery_Axis_NOK:
        case State::CrashRecovery_Repeated_Crash:
        case State::PowerPanic_Resume:
            return PrintState::resuming;
        case State::Aborting_Begin:
        case State::Aborting_WaitIdle:
        case State::Aborting_UnloadFilament:
        case State::Aborting_ParkHead:
        case State::Aborting_Preview:
            return PrintState::aborting;
        case State::Finishing_WaitIdle:
        case State::Finishing_UnloadFilament:
        case State::Finishing_ParkHead:
            return PrintState::printing;
        case State::Aborted:
            return PrintState::stopped;
        case State::Finished:
        case State::Exit:
            return PrintState::printed;
        case State::PowerPanic_acFault:
        case State::SerialPrintInit:
            // Comme Prusa : peut arriver pendant une coupure, l'écran est alors éteint
            return PrintState::printing;
        }
        return PrintState::printing;
    }();

    switch (st) {
    case PrintState::reheating:
    case PrintState::resuming:
    case PrintState::aborting:
    case PrintState::stopped:
    case PrintState::printed:
        stop_pressed = false;
        break;
    default:
        break;
    }
    if (stop_pressed) {
        st = PrintState::aborting;
    }
    if (skippable_gcode().is_running()) {
        st = PrintState::skippable;
    }
    state = st;
    if (live_z_open && (st == PrintState::aborting || st == PrintState::stopped || st == PrintState::printed || homing_or_probing())) {
        Screens::Access()->close_dialog(); // plus rien à régler (la prochaine impression repart de 0), ou pas maintenant
    }
    if (st == PrintState::printed || st == PrintState::stopped || st == PrintState::paused) {
        Odometer_s::instance().force_to_eeprom();
    }
}

void ScreenPrinting::update_pen() {
    stylo_gui::Printing p;
    const bool pen = stylo_gui::printing(p);
    if (assign(model.pen, pen)) {
        mark(style::page_area); // la colonne, le puits et les blocs changent de forme
        buttons[PrintingModel::tag_adjust - PrintingModel::tag_speed].move(printing_button(PrintingModel::tag_adjust, pen));
        ui::Zone &live_z = buttons[PrintingModel::tag_live_z - PrintingModel::tag_speed]; // « Appui » a pris sa place
        pen ? live_z.Hide() : live_z.Show();
    }
    pen_less = p.less;
    pen_more = p.more;
    if (!pen) {
        return;
    }
    if (assign(model.pen_colour, p.colour)) {
        mark(printing_head()); // la pastille
        mark(printing_well()); // le capuchon du pictogramme
    }
    if (assign_text(model.last_line, p.pen.data())) {
        mark(printing_head());
    }
    char text[12];
    snprintf(text, sizeof(text), "%+.2f mm", double(p.pressure)); // le signe (le sens) et l'unité, comme sa feuille
    if (assign_text(model.pressure, text)) {
        mark(printing_button(PrintingModel::tag_adjust, pen));
    }
}

void ScreenPrinting::update_buttons() {
    const bool tunable = state == PrintState::printing || state == PrintState::skippable || state == PrintState::paused;
    auto &vars = marlin_vars();
    bool changed = false; // les blocs sont recomposés si l'un change

    char value[20];
    speed_text(vars.print_speed, value);
    changed |= assign_text(model.speed, value);
    changed |= assign(model.speed_on, tunable); // fichier stylo aussi (essai du 11/12), plafonnée par le mode stylo

    // Live Z : comme l'appui long de screen_printing_data_t, en début d'impression seulement (Z ≤ 1 mm)
    snprintf(value, sizeof(value), "%+.3f mm", double(vars.z_offset.get())); // « -0.125 mm » : le signe et l'unité, comme l'appui
    changed |= assign_text(model.live_z, value);
    changed |= assign(model.live_z_on, !model.pen && state == PrintState::printing && vars.logical_curr_pos[2] <= 1.0f && !homing_or_probing());

    if (model.pen) { // fichier stylo : « Appui », pendant le tracé seulement (ni pause, ni guide)
        changed |= assign(model.adjust_on, (pen_less || pen_more) && state == PrintState::printing);
    } else if (state == PrintState::printed && waiting_for_connect_set_ready()) {
        changed |= assign(model.adjust, ui::tr(N_("Mark ready")));
        model.adjust_icon = &img::set_ready_16x16;
        changed |= assign(model.adjust_on, true);
    } else {
        changed |= assign(model.adjust, ui::tr(N_("Adjust")));
        model.adjust_icon = &img::settings_16x16;
        changed |= assign(model.adjust_on, tunable);
    }

    // Pendant l'impression, on_sleep() n'éteint que l'écran : le dire (« Veille » fait craindre un arrêt)
    changed |= assign(model.sleep, ui::tr(state == PrintState::stopped || state == PrintState::printed ? N_("Sleep") : N_("Turn off the screen")));
    changed |= assign(model.resume, state == PrintState::paused);

    // L'icône change toujours avec son mot : changed la suit
    model.pause_icon = &img::pause_16x16;
    switch (state) {
    case PrintState::initial:
    case PrintState::printing:
        changed |= assign(model.pause, ui::tr(N_("Pause")));
        changed |= assign(model.pause_on, true);
        break;
    case PrintState::skippable:
        changed |= assign(model.pause, ui::tr(N_("Skip wait")));
        model.pause_icon = &img::arrow_right_10x16;
        changed |= assign(model.pause_on, true);
        break;
    case PrintState::pausing:
        changed |= assign(model.pause, ui::tr(N_("Pausing")));
        changed |= assign(model.pause_on, false);
        break;
    case PrintState::paused:
        changed |= assign(model.pause, ui::tr(N_("Resume printing")));
        model.pause_icon = &img::print_16x16;
        changed |= assign(model.pause_on, bool(vars.media_inserted));
        break;
    case PrintState::resuming:
        changed |= assign(model.pause, ui::tr(N_("Resuming")));
        model.pause_icon = &img::print_16x16;
        changed |= assign(model.pause_on, false);
        break;
    case PrintState::reheating:
        changed |= assign(model.pause, ui::tr(N_("Reheating")));
        model.pause_icon = &img::nozzle_16x16;
        changed |= assign(model.pause_on, false);
        break;
    case PrintState::stopped:
    case PrintState::printed:
        changed |= assign(model.pause, ui::tr(N_("Print again")));
        model.pause_icon = &img::print_16x16;
        changed |= assign(model.pause_on, true);
        break;
    case PrintState::aborting:
        changed |= assign(model.pause, ui::tr(N_("Pause")));
        changed |= assign(model.pause_on, false);
        break;
    }

    model.stop_icon = &img::stop_16x16;
    switch (state) {
    case PrintState::stopped:
    case PrintState::printed:
        changed |= assign(model.stop, ui::tr(N_("Home")));
        model.stop_icon = &img::home_shape_16x16;
        changed |= assign(model.stop_on, true);
        changed |= assign(model.stop_danger, false);
        break;
    case PrintState::resuming:
    case PrintState::aborting:
        changed |= assign(model.stop, ui::tr(N_("Stop print")));
        changed |= assign(model.stop_on, false);
        changed |= assign(model.stop_danger, true);
        break;
    default:
        changed |= assign(model.stop, ui::tr(N_("Stop print")));
        changed |= assign(model.stop_on, true);
        changed |= assign(model.stop_danger, true);
        break;
    }

    // Un bouton inactif n'est plus ciblable (E3) ; ce qui change est recomposé. UI-53 : sauf « Pause », grisé mais ciblable
    // pendant la mise en pause et la reprise (sinon le focus partait sur l'onglet Accueil, et le clic suivant quittait
    // l'écran) ; son clic n'agit que s'il est actif. NAV-1 : « Arrêter l'impression » de même
    const bool on[] = { model.speed_on, model.adjust_on, model.live_z_on, true, true, true };
    static_assert(std::size(on) == decltype(buttons)::size());
    for (uint8_t i = 0; i < std::size(buttons); ++i) {
        const bool layers = i + PrintingModel::tag_speed == PrintingModel::tag_live_z && !model.pen && state == PrintState::printing;
        buttons[i].enable(on[i], !layers ? ui::why::while_printing : homing_or_probing() ? ui::why::busy : ui::why::first_layers);
    }
    if (changed) {
        mark(printing_actions());
    }
}

void ScreenPrinting::update_info() {
    auto &vars = marlin_vars();
    const bool ended = state == PrintState::printed || state == PrintState::stopped;
    const uint8_t percent = state == PrintState::printed ? 100 : std::min<uint8_t>(vars.sd_percent_done, 100);
    if (assign(model.percent, percent)) {
        mark(printing_strip());
    }
    thumb.set_progress(percent, model.pen);

    // L'état : l'heure de fin, ou en pause, arrêtée, terminée
    std::array<char, 16> time; // « Lun 03:14 », « 12:59pm » (PAGES-4)
    // En mode rapide, la durée est celle du fichier, un maximum : « ~ » devant (audit du 22/12, n° 16)
    const auto after_mark = [&time, mark = size_t(vars.print_speed > 100 ? 1 : 0)] {
        time[0] = '~';
        return std::span(time).subspan(mark);
    };
    if (state != PrintState::printing && state != PrintState::skippable) {
        end_for = marlin_server::TIME_TO_END_INVALID; // le reste ne bouge pas pendant une pause : l'heure de fin, si (audit du 22/12, n° 147)
    }
    std::array<char, 24> state_text {};
    switch (state) {
    case PrintState::pausing: // la tête bouge encore : pas « En pause »
        ui::copy_tr(state_text, N_("Pausing"));
        break;
    case PrintState::paused:
        ui::copy_tr(state_text, N_("Paused"));
        break;
    case PrintState::aborting:
        ui::copy_tr(state_text, N_("Stopping"));
        break;
    case PrintState::stopped:
        ui::copy_tr(state_text, N_("Stopped"));
        break;
    case PrintState::printed:
        ui::copy_tr(state_text, N_("Finished"));
        break;
    default:
        if (format_end_time(vars.time_to_end, after_mark())) {
            ui::copy_tr(state_text, N_("Ends %s"), time.data());
        }
        break;
    }

    // En grand : le temps qui reste ; pendant l'arrêt et à la fin, la durée (ACC-5) ; sans estimation, « 47 % »
    std::array<char, 8> share {};
    snprintf(share.data(), share.size(), "%u %%", percent);
    std::array<char, 16> height {};
    decltype(model.hero) hero {};
    ui::Text head = ui::tr(N_("Remaining"));
    if (ended || state == PrintState::aborting) {
        head = ui::tr(N_("Duration"));
        hero = hero_time(vars.print_duration, false);
        if (const float g = state == PrintState::printed && !model.pen ? file_grams() : 0; g > 0) {
            print_info::format_grams(g, height.data(), height.size()); // une impression finie a pris ce que le fichier annonce
        }
    } else {
        if (const uint32_t left = vars.time_to_end; left != marlin_server::TIME_TO_END_INVALID) {
            hero = hero_time(left + 59, vars.print_speed > 100); // PAGES-5 : à la minute du dessus, comme la pastille
        } else {
            head = ui::tr(N_("Printed"));
            snprintf(hero[1].data(), hero[1].size(), "%u", percent);
            hero[2][0] = '%';
            share = {};
        }
        if (!model.pen) { // fichier stylo : le Z du fichier (100 + hauteur de la pointe) ne dit rien
            snprintf(height.data(), height.size(), "Z %.1f mm", double(vars.max_printed_z.get())); // PAGES-21 : la hauteur imprimée, pas la buse levée
        }
    }

    // À droite du bandeau, la suite : à la fin, la pièce se décolle plateau froid (45 °C : il ne brûle plus les doigts)
    std::array<char, 40> last_line = model.last_line;
    if (!model.pen) {
        last_line = {};
        if (ended) {
            ui::copy_tr(last_line, vars.temp_bed > 45 ? N_("Bed still hot: wait") : N_("Remove the print"));
        }
    }
    if (assign(model.last_line, last_line)) {
        mark(printing_status());
    }
    if (assign(model.head, head)) {
        mark(printing_head());
    }
    if (assign(model.hero, hero) | assign(model.height, height)) {
        mark(printing_hero());
    }
    if (assign(model.state, state_text) | assign(model.share, share)) {
        mark(printing_state());
    }

    // Ce qu'un préréglage prioritaire a posé à la place du fichier : « Préréglé » et les valeurs
    const int targets[] = { nozzle_shown().target, int(vars.target_bed.get()), int(buddy::chamber().effective_target_temperature().value_or(0)) };
    decltype(model.preset) preset {};
    for (uint8_t i = 0; i < preset.size(); ++i) {
        if (preset_priority::shown(preset_priority::Param(i), targets[i])) {
            snprintf(preset[i].data(), preset[i].size(), "%d\xC2\xB0", targets[i]);
        }
    }
    if (assign(model.preset, preset)) {
        mark(printing_status());
    }

    // Bobine chargée dans la buse : « 2 · PLA »
    bool has_spool = false;
    spool::Look look {};
    std::array<char, 16> label {};
    for (uint8_t i = 0; i < VirtualToolIndex::count && !model.pen; ++i) { // fichier stylo : sa pastille à la place
        // INDX : chaque tête garde son filament ; celle qui imprime est la tête en service (IF-02 : les 8)
        if (const Slot slot = Slot::read(i); slot.loaded && (HAS_MMU2() || VirtualToolIndex::currently_selected_opt() == VirtualToolIndex::from_raw(i))) {
            has_spool = true;
            look = slot.look;
            if (get_num_of_enabled_tools() <= 1) {
                strlcpy(label.data(), slot.material.data(), label.size()); // PAGES-17 : seule bobine, la matière sans numéro (accueil)
            } else {
                snprintf(label.data(), label.size(), "%u%s%s", unsigned(i + 1), dot, slot.material.data());
            }
            break;
        }
    }
    if (assign(model.has_spool, has_spool) | !(model.spool == look) | assign(model.spool_label, label)) {
        model.spool = look;
        mark(printing_head());
    }

    // Le bandeau au repos : mesure automatique du PA (F4, « Passer » à la place de « Pause »), sinon message d'état de
    // Prusa (chauffe, palpage...), sinon prochain changement (M600), sinon le nom du fichier
    std::array<char, 48> next {}; // UI-03 : le bandeau montre info par son adresse ; info_serial dit qu'il a changé
    if (model.pen && !ended && stylo_gui::band(next)) {
        // fichier stylo : l'étape du guide en cours, ou « Tracé · stylo 2 sur 3 »
    } else
#if HAS_LOADCELL() && HAS_MMU2() // INDX : pas de PA mesuré
        if (pa::is_running() && !ended) {
        const pa::Status s = pa::status();
        StringBuilder sb(next);
        sb.append_printf("PA %u%s", unsigned(s.slot + 1), dot);
        pa_progress(sb, s);
    } else
#endif
        if (const auto msg = print_status_message().current_message(); msg && !ended) {
        StringBuilder sb(next);
        PrintStatusMessageFormatterBuddy::format(sb, msg.message);
    } else if (const uint32_t change = vars.time_to_pause; change != marlin_server::TIME_TO_END_INVALID && !ended) {
        const auto out = after_mark();
        print_info::format_hm(change + 59, out.data(), out.size()); // comme « Reste » (audit du 22/12, n° 73)
        StringBuilder sb(next);
        StringViewUtf8Parameters<12> time_params;
        sb.append_string_view(_("Next change in %s").formatted(time_params, time.data()));
    } else if (const auto bump = mesh_memory::bump(); bump && !ended) {
        // S3 : à la place du nom du fichier, pour qui n'a pas vu l'alerte de 8 s de l'en-tête
        StringBuilder sb(next);
        StringViewUtf8Parameters<24> bump_params;
        sb.append_string_view(_("Bump X%d Y%d:\nclean the sheet").formatted(bump_params, int(bump->x_mm), int(bump->y_mm)));
        std::replace(next.begin(), next.end(), '\n', ' ');
    } else {
        // PAGES-1, PAGES-2 : sans l'extension du nom entier ; trop long, « ... » (le bandeau tient les 47 octets). À sa droite, la
        // place des consignes d'un préréglage ou de la suite
        const bool beside = model.last_line[0] || model.preset != decltype(model.preset) {};
        print_info::part_name(GCodeInfo::getInstance().GetGcodeFilename(), false, false, next, printing_status().Width() / (beside ? 2 : 1) - 2 * style::pad);
    }
    if (next != info) {
        info = next;
        ++info_serial;
    }
}

void ScreenPrinting::update_status(bool force) {
    // Une opération du filament (changement d'outil, M600…) ou une action échouée : le bandeau d'état ; sinon l'information
    ui::Status st = model.status;
    if (force || op_status::serial() != status_serial) {
        status_serial = op_status::serial();
        status_now(st);
        st.opens = !op_status::shows_pause(); // raison d'une pause : on est déjà devant « Reprendre »
    }
    using K = ui::Status::Kind;
    if (st.kind == K::none || st.kind == K::info) {
        st = {};
        st.kind = K::info;
        st.text = info.data();
        st.serial = info_serial;
    }
    const uint32_t now = ticks_ms();
    if (st.kind == K::busy && st.percent < 0 && ticks_diff(now, spin_ms) >= 100) {
        st.spin = spinner::step_at(now);
        spin_ms = now;
    }
    if (!(st == model.status)) {
        ui::Status spun = model.status;
        spun.spin = st.spin;
        const Rect16 r = printing_status();
        mark(spun == st ? Rect16(r.Left(), r.Top(), style::h_chrome, style::h_chrome) : r); // l'anneau seul a tourné
        model.status = st;
    }
    band.enable(st.kind == K::busy || (st.kind == K::ask && st.opens) || (st.kind == K::failed && !op_status::now().active));
}

void ScreenPrinting::update() {
    update_state();
    update_pen();
    update_buttons();
    update_info();
    update_status(false);
}

void ScreenPrinting::reprint() {
    // Le bouton prend la place de « Pause » à la seconde où l'impression finit : la question d'abord. Un tracé au stylo a son guide, qui
    // pose les siennes avant de bouger
    if ((!model.pen && !confirm(N_("Print again?\nRemove the finished print first."), style::Tone::warning, N_("Print now"), N_("Not now")))
        || (state != PrintState::printed && state != PrintState::stopped) || !accelerometer_off_nozzle()) {
        return;
    }
    // Comme screen_printing_reprint() : aperçu sauté, association des outils gardée
    marlin_client::print_start(GCodeInfo::getInstance().GetGcodeFilepath(), marlin_client::PreviewSkipIfAble::preview, marlin_client::ResetToolMapping::no);
}

namespace {

    /// Un mode : sa vitesse tout de suite, et les ventilateurs bridés pour Silencieux seulement
    template <speed_mode::Mode M>
    class MI_SPEED_MODE final : public IWindowMenuItem {
    public:
        // Soigné ralentit la paroi visible d'une impression : rien dans un tracé au stylo (audit du 22/12, n° 125)
        MI_SPEED_MODE()
            : IWindowMenuItem(_(mode_labels[std::to_underlying(M)]), nullptr, is_enabled_t::yes, M == speed_mode::Mode::careful && stylo::fichier() ? is_hidden_t::yes : is_hidden_t::no) {}

        void click(IWindowMenu &) override {
            speed_mode::careful_request = (M == speed_mode::Mode::careful); // T234 : même vitesse que Normal
            marlin_client::set_print_speed(speed_mode::percent(M));
            Screens::Access()->close_screen();
        }
    };

    /// « Vitesse » : les modes, puis le réglage à la main de Prusa (MI_SPEED, 10 à 300 % ; le nôtre s'arrêtait à 200)
    class ScreenSpeedModes final : public BasicScreenMenu<MI_SPEED_MODE<speed_mode::Mode::quiet>, MI_SPEED_MODE<speed_mode::Mode::careful>, MI_SPEED_MODE<speed_mode::Mode::normal>,
                                       MI_SPEED_MODE<speed_mode::Mode::fast>, MI_SPEED_MODE<speed_mode::Mode::faster>, MI_SPEED_MODE<speed_mode::Mode::fastest>, MI_SPEED> {
    public:
        ScreenSpeedModes()
            : BasicScreenMenu(_("Speed")) {
            // PAGES-16 : ouverte sur le mode en cours, marqué (comme le choix du plateau) ; les modes suivent le « Retour » caché
            // MOU-7 : un mode choisi avant l'impression, pas encore appliqué, est le mode marqué
            if (const auto now = speed_mode::shown(marlin_vars().print_speed)) {
                const int place = std::to_underlying(*now) - (stylo::fichier() && *now > speed_mode::Mode::careful ? 1 : 0); // Soigné caché
                menu.selected = place;
                menu.menu.move_focus_to_index(place);
            }
        }
    };

} // namespace

MI_SPEED_MODES::MI_SPEED_MODES()
    : MenuLink(N_("Speed\nModes, or set by hand"), &img::speed_16x16) {}

void MI_SPEED_MODES::click(IWindowMenu &) {
    open_screen<ScreenSpeedModes>();
}

void ScreenPrinting::on_speed() {
    open_screen<ScreenSpeedModes>(); // retour du 26/11 : des modes, et plus de 200 % à la main
}

void ScreenPrinting::on_live_z() {
    // Les limites et le pas de l'écran de Prusa (WindowLiveAdjustZ) : ±2 mm, un pas du moteur Z (0,0025 mm) par appui ou par cran
    const NumericInputConfig config {
        .min_value = Z_OFFSET_MIN,
        .max_value = Z_OFFSET_MAX,
        .step = 1.0f / get_steps_per_unit_z(),
        .max_decimal_places = 3,
        .unit = Unit::millimeter,
    };
    constexpr float bar_reach_mm = 0.1f;
    live_z_open = true;
    ValueEditor::exec(
        _("Live Z: - closer to the bed, + farther"), marlin_vars().z_offset, config, [](float z) {
            // La différence en micro-pas, puis le décalage de la sonde. Prusa n'écrit celui-ci qu'à la fermeture : une prise d'origine ou
            // un palpage entre les deux perdait le réglage. Rien ne bouge hors d'une impression
            if (marlin_client::is_printing()) {
                marlin_client::do_babysteps_Z(z - marlin_vars().z_offset);
                marlin_client::set_z_offset(z);
            }
        },
        nullptr, {}, bar_reach_mm);
    live_z_open = false;
}

void ScreenPrinting::on_tune() {
    switch (state) {
    case PrintState::printing:
    case PrintState::skippable:
    case PrintState::paused:
        open_screen<ScreenMenuTune>(); // « Paramètres » : le menu Tune complet de Prusa
        break;
    case PrintState::printed:
#if BUDDY_ENABLE_CONNECT()
        if (waiting_for_connect_set_ready()) {
            connect_client::MarlinPrinter::set_printer_ready(true);
        }
#endif
        break;
    default:
        break;
    }
    update();
}

void ScreenPrinting::on_pause() {
    // Reprise de screen_printing_data_t::pauseAction()
    switch (state) {
    case PrintState::printing:
        marlin_client::print_pause();
        break;
    case PrintState::skippable:
        skippable_gcode().request_skip();
        break;
    case PrintState::paused:
        if (stylo::reprise_attend_porte()) { // STYLO-6 : Marlin refuserait la reprise sans rien dire
            warn_box(N_("Open the door again.\nThe pen screw would hit it."));
            break;
        }
        marlin_client::print_resume();
        break;
    case PrintState::stopped:
    case PrintState::printed:
        reprint();
        break;
    default:
        break;
    }
    update();
}

void ScreenPrinting::on_sleep() {
    // Comme l'appui long de la molette pendant l'impression ; après elle, « Mettre en veille maintenant »
    if (!sleep::dim_now(false) && !sleep::sleep_now()) {
        show_notice(_("Printer busy.\nTry again."), true);
    }
}

void ScreenPrinting::on_stop() {
    // Reprise de screen_printing_data_t::stopAction(), avec sa confirmation
    switch (state) {
    case PrintState::stopped:
    case PrintState::printed:
        marlin_client::print_exit();
        // Sans attendre Marlin : il ne ferme l'impression qu'entre deux G-codes, et « Accueil » semblait mort (retour du 27/12)
        Screens::Access()->CloseAll();
        return;
    case PrintState::resuming:
        return;
    default:
        if (confirm(N_("Stop the print?\nIt cannot be resumed."), style::Tone::danger, N_("Stop the print"), N_("Keep printing"))) {
            stop_pressed = true;
            waiting_for_abort = true;
            marlin_client::print_abort();
            update();
        }
        return;
    }
}

void ScreenPrinting::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::CHILD_CLICK) {
        switch (reinterpret_cast<uintptr_t>(param)) {
        case PrintingModel::tag_status:
            status_touched(); // la feuille de l'opération, de la question ou de l'échec
            break;
        case PrintingModel::tag_speed:
            on_speed();
            break;
        case PrintingModel::tag_adjust:
            model.pen ? stylo_gui::open_pressure() : on_tune(); // fichier stylo : « Appui » et sa feuille
            break;
        case PrintingModel::tag_live_z:
            on_live_z();
            break;
        case PrintingModel::tag_pause:
            if (model.pause_on) {
                on_pause();
            } else {
                show_notice(_(state == PrintState::paused ? ui::why::insert_usb : ui::why::busy), true);
            }
            break;
        case PrintingModel::tag_sleep:
            on_sleep();
            break;
        case PrintingModel::tag_stop:
            if (model.stop_on) {
                on_stop();
            } else {
                show_notice(_(ui::why::busy), true);
            }
            break;
        default:
            break;
        }
        return;
    }
    if (event == GUI_event_t::LOOP && !GetFirstDialog() && !sleep::screen_off()) {
        thumb.step();
    }
    if (const bool image = thumb.has_image() || thumb.expected(); event == GUI_event_t::LOOP && model.image != image) {
        model.image = image; // l'image arrive : le puits sans son icône ; elle ne viendra pas : l'icône
        if (!thumb.has_image()) {
            mark(printing_well());
        }
    }
    if (event == GUI_event_t::LOOP) {
        // Arrêt demandé pendant le palpage : renvoyé quand il se termine (screen_printing_data_t)
        if (stop_pressed && waiting_for_abort && marlin_vars().gcode_command.get() != marlin_server::Cmd::G29
            && (state == PrintState::aborting || state == PrintState::paused)) {
            marlin_client::print_abort();
            waiting_for_abort = false;
        } else {
            update();
            // Clé retirée après la fin : l'impression se ferme (retour à l'accueil)
            if (!marlin_vars().media_inserted && (state == PrintState::printed || state == PrintState::stopped)) {
                marlin_client::print_exit();
            }
        }
    } else if (event == GUI_event_t::MEDIA) {
        update_buttons(); // « Reprendre » demande la clé
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

} // namespace od3d
