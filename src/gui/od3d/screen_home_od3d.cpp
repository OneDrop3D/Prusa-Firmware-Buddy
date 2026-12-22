/// @file
#include "screen_home_od3d.hpp"
#include "accelerometer_guide_od3d.hpp" // accelerometer_off_nozzle
#include "theme_od3d.hpp"
#include "atelier_od3d.hpp"
#include "layout_od3d.hpp"
#include "print_info_od3d.hpp"
#include "screen_files_od3d.hpp"
#include "screen_mmu_od3d.hpp"
#include "screen_printing_od3d.hpp"
#include "sleep_gui_od3d.hpp"
#include "spool_sheet_od3d.hpp"
#include "text_od3d.hpp"

#include <buddy/filename_defs.hpp>
#include <common/gcode/gcode_info.hpp>
#include <common/marlin_server_shared.h>
#include <common/marlin_vars.hpp>
#include <common/thumbnail_sizes.hpp>
#include <cmath>
#include <cstring>
#include <ctime>
#include <DialogHandler.hpp>
#include <feature/chamber/chamber.hpp>
#include <feature/od3d/crash_od3d.hpp>
#include <feature/prusa/MMU2/mmu2_state.h>
#include <gui.hpp>
#include <gui_media_events.hpp>
#include <i18n.h>
#include <lang/format_print_will_end.hpp>
#include <lfn.h>
#include <marlin_client.hpp>
#include <option/has_human_interactions.h>
#include <option/has_power_panic.h>
#include <option/has_selftest.h>
#include <raii/auto_restore.hpp>
#include <screen_home.hpp>
#include <screen_menu_control.hpp>
#include <tasks.hpp>
#include <time_tools.hpp>
#include <timing.h>
#include <transfers/changed_path.hpp>
#include <usb_host.h>
#include <utils/string_builder.hpp>
#include <utility>

#if HAS_POWER_PANIC()
    #include <power_panic.hpp>
#endif

// FatFS et dirent.h (lazyfilelist) déclarent chacun un DIR : celui de FatFS est renommé, seul le montage est lu ici
#define DIR FATFS_DIR
#include <buddy/fatfs.h>
#undef DIR

namespace od3d {

namespace {

    // 313 × 173 de l'aperçu Prusa aux 3/5 : 187 × 103
    constexpr uint8_t thumb_num = 3, thumb_den = 5;
    static_assert(home_thumb.Width() == thumbnail_sizes::preview_thumbnail_width * thumb_num / thumb_den
        && home_thumb.Height() == thumbnail_sizes::preview_thumbnail_height * thumb_num / thumb_den && home_thumb.Width() <= ScaledQoiReader::max_width);
    // Les illustrations des thèmes sont composées pour cette case (utils/od3d/themes_od3d.py, WIN) : la déplacer = refaire
    // les illustrations et leurs zones calmes (doc/od3d/DESIGN.md)
    static_assert(home_thumb == theme::scene, "case d'aperçu = fenêtre de la scène des thèmes");
    ScaledQoiReader::Params thumb_params() { return { .factor = thumb_den, .back = style::thumb_back, .radius = style::radius_small, .outside = style::glass, .num = thumb_num, .at_x = home_thumb.Left(), .at_y = home_thumb.Top() }; } // lu au dessin : couleurs du thème
    point_ui16_t thumb_at() { return point_ui16(home_thumb.Left(), home_thumb.Top()); }

    // ---- Géométrie vérifiée à la compilation ----

    /// Zones calmes des illustrations (utils/od3d/themes_od3d.py, ZONES) : x0, y0, x1, y1 exclusifs
    struct CalmZone {
        int16_t x0, y0, x1, y1;
        uint8_t layer;
        uint32_t ink;
        uint8_t need10;
    };
    constexpr CalmZone calm_zones[] = {
#define OD3D_THEME_ZONES
#include "theme_table_od3d.inc"
#undef OD3D_THEME_ZONES
    };
    /// Un texte de l'accueil posé sur l'illustration reste dans une zone calme : sous lui, l'illustration est assombrie
    constexpr bool calm(Rect16 r) {
        for (const CalmZone &z : calm_zones) {
            if (r.Left() >= z.x0 && r.Top() >= z.y0 && r.Right() < z.x1 && r.Bottom() < z.y1) {
                return true;
            }
        }
        return false;
    }
    /// Lignes de texte d'une tuile (ui::tile : tuile d'icône à pad_s, titre et sous-titre centrés à gap_s d'elle)
    constexpr Rect16 tile_text(Rect16 body) {
        const int16_t x = body.Left() + style::pad_s + style::icon_tile + style::gap_s;
        const int16_t h = style::line_h(style::font_title) + style::line_h(style::font_body);
        return Rect16(x, body.Top() + (body.Height() - h) / 2, body.Left() + body.Width() - style::ring - x, h);
    }
    // MMU3 (les textes des cartes basses et larges de l'INDX et de la bobine seule sortent de la zone des bobines, comme
    // avant la refonte : leurs illustrations n'y sont pas assombries)
    static_assert(calm(layout::spool_parts(home_spool(0, 5, true), style::radius_for(home_spool(0, 5, true).Height()), false).label)
        && calm(layout::spool_parts(home_spool(4, 5, true), style::radius_for(home_spool(4, 5, true).Height()), false).label));
    static_assert(calm(layout::bottom(home_mmu, style::gap_s + style::line_h(style::font_body))));
    static_assert(calm(home_text) && calm(home_long_name), "textes de la carte du fichier");
    static_assert(calm(tile_text(home_bottom(0))) && calm(tile_text(home_bottom(1))) && calm(tile_text(home_bottom(2))), "cartes du bas");

    // Disposition : les corps dans la page, leurs anneaux sans se toucher
    static_assert(home_mmu.Right() == style::page.Right() && home_spool(4, 5, true) == layout::column(home_spool_band, 6, 4, style::gap_s), "5 bobines et « MMU > » : 6 colonnes égales");
    static_assert(style::with_ring(home_spool_band).Bottom() < home_file.Top() && home_file.Bottom() < style::with_ring(home_bottom(0)).Top());
    static_assert(style::inside(home_file, style::with_ring(home_print)) && home_text.Bottom() < style::with_ring(home_print).Top() && home_info.Right() <= home_file.Right());
    static_assert(style::inside(style::content, style::with_ring(home_bottom(0))) && style::inside(style::content, style::with_ring(home_bottom(2))));
    static_assert(layout::small_h == style::line_h(style::font_body) && layout::normal_h == style::line_h(style::font_title)); // polices : canvas_fw_od3d.cpp

    /// Cartes de bobine (1 à 8 outils, avec ou sans la case du MMU) : dans la page, sans se chevaucher ni toucher la case
    /// du MMU et la carte du fichier, leur contenu hors des coins arrondis (retour du 22/11 : carte coupée en bas)
    constexpr bool spool_cards_fit(uint8_t tools, bool mmu) {
        for (uint8_t i = 0; i < tools; ++i) {
            const Rect16 body = home_spool(i, tools, mmu);
            const Rect16 card = style::with_ring(body);
            if (!style::inside(style::content, card) || (mmu && layout::overlap(card, style::with_ring(home_mmu))) || layout::overlap(card, home_file)
                || !layout::spool_parts_fit(body, style::radius_for(body.Height()), tools == 1)) {
                return false;
            }
            for (uint8_t j = 0; j < i; ++j) {
                if (layout::overlap(card, style::with_ring(home_spool(j, tools, mmu)))) {
                    return false;
                }
            }
        }
        return true;
    }
    static_assert(spool_cards_fit(1, true) && spool_cards_fit(5, true));
    static_assert(spool_cards_fit(1, false) && spool_cards_fit(2, false) && spool_cards_fit(3, false) && spool_cards_fit(4, false) && spool_cards_fit(5, false)
        && spool_cards_fit(6, false) && spool_cards_fit(7, false) && spool_cards_fit(8, false));

    // ---- Le dernier fichier, gardé d'une ouverture de l'accueil à l'autre (l'écran est recréé à chaque retour) ----

    HomeModel::File file_state = HomeModel::File::no_usb;
    std::array<char, filename_defs::path_buffer_size> file_path {};
    std::array<char, 64> file_name {}; ///< nom affiché, sans extension, sur deux lignes s'il est long
    constexpr size_t name_columns = home_name.Width() / style::char_w(style::font_body);
    decltype(HomeModel::facts) file_facts {}; ///< sa durée et son poids
    bool facts_read = false;
    bool print_file = false; ///< file_path est le fichier de l'impression, pas le dernier de la clé

    /// @param latest chemin du dernier fichier, nullptr s'il n'y en a pas ; @return il a changé
    bool set_file(bool usb, const char *latest) {
        const HomeModel::File s = !usb ? HomeModel::File::no_usb : (latest ? HomeModel::File::file : HomeModel::File::no_file);
        if (s == file_state && (!latest || strcmp(latest, file_path.data()) == 0)) {
            return false;
        }
        file_state = s;
        file_path[0] = file_name[0] = '\0';
        if (latest) {
            strlcpy(file_path.data(), latest, file_path.size());
            std::array<char, filename_defs::filename_buffer_size> lfn;
            get_LFN(lfn.data(), lfn.size(), file_path.data());
            // Le même nom court que dans la grille ; une place de moins pour la coupure de split_name()
            print_info::part_name(lfn.data(), false, false, std::span(file_name).first(file_name.size() - 1), 2 * name_columns);
            split_name(file_name, name_columns);
        }
        file_facts = {};
        facts_read = false;
        return true;
    }

    /// La carte montre l'impression en cours : son fichier à la place du dernier de la clé, qui sera recherché après elle
    /// (print_file). Nom et chemin déjà connus de Prusa : la clé, prise par l'impression, n'est pas lue.
    /// @return le fichier a changé
    bool set_print_file() {
        const char *path = GCodeInfo::getInstance().GetGcodeFilepath();
        print_info::part_name(GCodeInfo::getInstance().GetGcodeFilename(), false, false, file_name, name_columns);
        file_state = HomeModel::File::file;
        print_file = true;
        if (strcmp(path, file_path.data()) == 0) {
            return false;
        }
        strlcpy(file_path.data(), path, file_path.size());
        return true;
    }

    /// Durée et poids du dernier fichier : déjà lus par la grille, ou lus une fois sur la clé (read)
    bool find_facts(bool read) {
        auto info = cached_file_info(file_path.data());
        if (!info && read && !print_uses_usb()) {
            info = read_file_info(file_path.data());
        }
        if (!info) {
            return false;
        }
        facts_read = true;
        if (info->seconds) {
            print_info::format_hm(info->seconds, file_facts[0].data(), file_facts[0].size());
        }
        if (const float grams = info->total_grams(); grams > 0) {
            print_info::format_grams(grams, file_facts[1].data(), file_facts[1].size());
        }
        return true;
    }

    /// Fin de l'impression, « 14:32 », un autre jour « Lun 03:14 » ; recalculée seulement quand le reste change (à chaque
    /// M73), sinon elle avancerait avec l'heure
    bool end_time(uint32_t left, std::span<char> out) {
        static uint32_t end_for = marlin_server::TIME_TO_END_INVALID;
        static time_t end_at = 0;
        const time_t now = time_tools::get_local_time();
        if (left == marlin_server::TIME_TO_END_INVALID || now == time_tools::invalid_time) {
            return false;
        }
        if (left != end_for || end_at < now) {
            end_for = left;
            end_at = now + left;
        }
        struct tm end, today;
        localtime_r(&end_at, &end);
        localtime_r(&now, &today);
        const bool h24 = time_tools::get_time_format() == time_tools::TimeFormat::_24h;
        if (end.tm_yday != today.tm_yday) {
            FormatMsgPrintWillEnd::DayOfWeek(out.data(), out.size(), &end, h24);
        } else {
            strftime(out.data(), out.size(), h24 ? "%H:%M" : "%I:%M %p", &end);
        }
        return true;
    }

    /// Montage de la clé : FatFS numérote ses montages (0 : pas encore montée). Un autre numéro : une autre clé, ou la même
    /// rebranchée.
    uint16_t usb_mount() {
        return USBHFatFS.fs_type ? USBHFatFS.id : 0;
    }

    /// Change à chaque fichier envoyé ou effacé par PrusaLink ou Connect
    uint32_t usb_changes() {
        return transfers::ChangedPath::instance.change_chain_hash("/usb");
    }

    /// Un écran du firmware avec MMU (le même firmware suit le matériel : MMU activé ou non)
    constexpr bool with_mmu = HAS_MMU2();

} // namespace

// ---- Vignette ----

HomeThumb::HomeThumb(ui::PageScreen *screen)
    : ui::Direct(screen, home_thumb) {}

HomeThumb::~HomeThumb() {
    big_thumb::stop(scaler); // rend aussi un enregistrement pas fini
    big_thumb::release(); // l'accueil relit sa vignette en flash externe au retour plutôt que de garder le tas
}

void HomeThumb::reset() {
    missing = false;
    Invalidate(); // relue quand la page aura repeint sa case
}

bool HomeThumb::ready() {
    return file_state == HomeModel::File::file && !missing && big_thumb::cached(file_path.data(), thumb_params());
}

void HomeThumb::unconditionalDraw() {
    big_thumb::stop(scaler); // une lecture commencée reprend du début
    loading = false;
    // Gardée (retour à l'accueil) : sur la case, sans lire la clé ; sinon lue aux LOOP suivants, par bandes
    covered = file_state == HomeModel::File::file && !missing && big_thumb::draw_cached(file_path.data(), thumb_params(), thumb_at(), scaler);
    drawn = file_state != HomeModel::File::file || missing || covered;
}

bool HomeThumb::load_step() {
    bool none = false;
    if (drawn || !IsVisible()) {
        return none;
    }
    if (!IsInvalid()) {
        // Par bandes de 8 lignes, comme la grille : l'accueil répond pendant la lecture. Pendant une impression, la clé est
        // à elle : la case vide une fois, sans retenir « pas d'image » ni presser la boucle ; lue quand la clé se libère
        // (PAGES-13 : elle ne revenait qu'en quittant l'accueil)
        if (print_uses_usb()) {
            big_thumb::stop(scaler);
            loading = false;
            return !std::exchange(usb_busy, true);
        }
        usb_busy = false;
        const bool was_loading = loading;
        // Sans la garder en RAM : enregistrée le temps de la lecture, puis écrite en flash externe par la tâche de fond
        loading = loading ? big_thumb::step(scaler, thumb_at()) : big_thumb::start(file_path.data(), thumb_params(), scaler, false);
        drawn = !loading;
        none = missing = drawn && !was_loading;
    }
    if (!drawn) {
        gui_reset_loop_timer(); // la case à peindre d'abord, ou la bande suivante : sans attendre 100 ms
    }
    return none;
}

// ---- Écran ----

bool ScreenHome::usb_was_already_inserted = false;
bool ScreenHome::need_check_wifi_credentials = true;
uint16_t ScreenHome::scanned_mount = 0;
uint32_t ScreenHome::scanned_changes = 0;

ScreenHome::ScreenHome()
    : ScreenHome(std::make_index_sequence<VirtualToolIndex::count>(), atelier::visible_tools()) {}

template <size_t... I>
ScreenHome::ScreenHome(std::index_sequence<I...>, uint8_t tools)
    : ui::PageScreen(false, ui::paint<HomeModel, draw_home>, &model, &model.chrome, style::page_area, ui::Ground::illustration)
    , header(this, _("Home"), false)
    , spools { ui::Zone(this, home_spool(I, tools, with_mmu), HomeModel::tag_spool0 + I)... }
#if HAS_MMU2()
    , mmu(this, home_mmu, HomeModel::tag_mmu)
#endif
    , print(this, home_print, HomeModel::tag_print, home_file)
    , files(this, home_bottom(0), HomeModel::tag_files)
    , temps(this, home_bottom(1), HomeModel::tag_temps)
    , control(this, home_bottom(2), HomeModel::tag_control)
    , thumb(this)
    , tabs(this, TabBar::Tab::home)
    , usb_inserted(marlin_vars().media_inserted) {
    static_assert(VirtualToolIndex::count <= HomeModel::max_spools);
    // Comme l'accueil Prusa : appui long = « Déplacer Z », pas de fermeture par délai ni par une impression série
    EnableLongHoldScreenAction();
    ClrMenuTimeoutClose();
    ClrOnSerialClose();
    screen_home_data_t::SetEverBeenOpened(); // le tactile attend l'ouverture de l'accueil (touchscreen_gt911.cpp)

    model.spool_count = tools;
    model.mmu = with_mmu;
    // L'étagère de l'onglet Atelier ; « MMU > » seulement avec un MMU activé (sans lui, l'icône seule). INDX : l'onglet
    model.mmu_label = with_mmu && atelier::mmu_enabled();
    model.scene = theme::active();
    model.name = ui::raw(file_name.data());
    for (size_t i = tools; i < std::size(spools); ++i) {
        spools[i].Hide(); // outil absent (MMU désactivé, têtes de l'INDX non montées)
    }

    if (usb_inserted) {
        usb_was_already_inserted = true;
    }
    // Le dernier fichier connu tout de suite ; la clé n'est relue (au LOOP, l'écran affiché) que si elle a changé
    model.file = file_state;
    model.facts = file_facts;
    follow_print();
    update_print();
    if (!usb_inserted || file_state == HomeModel::File::no_usb) {
        refresh_file();
    }
    show_usb();
    update_spools(true);
    update_temps();
    update_control();

    // Sans élément ciblé, le cadre ignore les touchers : il en faut toujours un
    (model.printing ? static_cast<window_t &>(print) : spools[0]).SetFocus(); // pendant une impression, un clic l'ouvre
    if (!get_focused_child_window()) {
        temps.SetFocus();
    }
}

ScreenHome::~ScreenHome() {
    GuiMediaEventsHandler::ConsumeOneClickPrinting();
}

bool ScreenHome::file_stale() const {
    if (!usb_inserted) {
        return file_state != HomeModel::File::no_usb; // retirée pendant une impression : oubliée après elle
    }
    return print_file || file_state == HomeModel::File::no_usb || usb_mount() != scanned_mount || usb_changes() != scanned_changes;
}

void ScreenHome::refresh_file() {
    show_usb();
    // La clé est à l'impression : relue après (file_stale). Retirée un moment pendant une impression, son dernier fichier reste
    // sur la carte (audit du 22/12, n° 146)
    if (model.printing || (usb_inserted ? print_uses_usb() : marlin_client::is_printing())) {
        return;
    }
    // Peut-être une autre clé, ou un fichier renvoyé sous le même nom (PrusaSlicer) : ni ses métadonnées ni sa vignette d'avant
    const bool changed = usb_inserted && (usb_mount() != scanned_mount || usb_changes() != scanned_changes);
    if (changed) {
        forget_file_infos();
    }
    std::array<char, filename_defs::path_buffer_size> latest;
    const bool found = usb_inserted && screen_home_data_t::find_latest_gcode(latest.data(), latest.size());
    if (std::exchange(print_file, false)) {
        file_path[0] = '\0'; // même si c'est le même fichier : son nom se recoupe sur deux lignes
    }
    scanned_mount = usb_mount(); // après la lecture : elle monte la clé
    scanned_changes = usb_changes();
    if (set_file(usb_inserted, found ? latest.data() : nullptr) || changed) {
        model.file = file_state;
        model.facts = file_facts;
        model.no_thumb = false;
        thumb.reset();
        mark(home_file); // la carte entière, case comprise : la vignette s'y repeint ensuite
    }
    update_print();
}

void ScreenHome::update_print() {
    print.enable(model.printing || file_state != HomeModel::File::no_usb, ui::why::insert_usb); // inactif sans clé, montré quand même (sa cible passe le focus à la voisine)
}

void ScreenHome::show_usb() {
    const ui::Text sub = ui::tr(usb_inserted ? N_("USB drive") : N_("No USB drive"));
    if (!(sub == model.files_sub)) {
        model.files_sub = sub;
        mark(home_bottom(0));
    }
}

void ScreenHome::update_spools(bool all) {
    const auto state = MMU2::xState(marlin_vars().mmu2_state.get());
    const bool mmu_ready = state != MMU2::xState::Connecting && state != MMU2::xState::Bootloader;
    for (uint8_t i = 0; i < model.spool_count; ++i) {
        const Slot s = Slot::read(i);
        const bool enabled = s.enabled && mmu_ready;
        HomeModel::Spool &shown = model.spools[i];
        if (!all && s == slots[i] && enabled == shown.enabled) {
            continue;
        }
        slots[i] = s;
        shown.look = s.look;
        shown.loaded = s.loaded;
        shown.low = s.low;
        shown.enabled = enabled;
        if (model.spool_count == 1) {
            strlcpy(shown.label.data(), s.material.data(), shown.label.size()); // seule bobine : la matière sans numéro
        } else {
            // Vide : le mot s'il tient sur la carte étroite (la large l'écrit dessous), sinon « -- »
            std::array<char, 12> empty {};
            if (model.mmu && s.enabled && !s.look.filament) {
                _("Empty").copyToRAM(empty);
            }
            snprintf(shown.label.data(), shown.label.size(), "%d %s", i + 1, empty[0] && ui::glyphs(empty) <= 6 ? empty.data() : s.material.data());
        }
        std::array<char, 16> buf;
        Color color;
        if (s.loaded && model.spool_count == 1) {
            // Seule bobine : la carte a la place du reste (ou de la couleur) après « Chargé », comme l'étagère
            Slot unloaded = s;
            unloaded.loaded = false;
            StringBuilder sb(shown.state);
            sb.append_string_view(_("Loaded")).append_string(" \xC2\xB7 ").append_string_view(atelier::slot_state(unloaded, i, buf, color));
            color = s.low ? style::warning : style::accent;
        } else {
            atelier::slot_state(s, i, buf, color).copyToRAM(shown.state.data(), shown.state.size());
        }
        shown.tone = color == style::accent ? style::Tone::accent : (color == style::warning ? style::Tone::warning : style::Tone::neutral);
        spools[i].enable(enabled, mmu_ready ? ui::why::other : ui::why::mmu); // un élément inactif ne garde pas le focus (comme le bouton Filament de l'accueil Prusa)
        mark(home_spool(i, model.spool_count, model.mmu));
    }
#if HAS_MMU2()
    model.mmu_enabled = mmu_ready;
    mmu.enable(mmu_ready, ui::why::mmu); // sa cible marque sa place quand il change
#endif
}

void ScreenHome::update_temps() {
    const Temps t = Temps::read();
    struct Heater {
        const char *name;
        int current, target;
    };
    const Heater heaters[] = {
        { N_("Nozzle"), t.nozzle, nozzle_shown().target },
        { N_("Bed"), t.bed, int(marlin_vars().target_bed.get()) },
        { N_("Chamber"), t.chamber, int(std::lround(static_cast<float>(buddy::chamber().effective_target_temperature().value_or(0)))) },
    };
    // Ce qui chauffe et en est le plus loin ; la régulation à 2 °C près n'est pas une chauffe
    const Heater *heating = nullptr;
    bool on = false, hot = false;
    for (const Heater &h : heaters) {
        on |= h.target > 0;
        hot |= h.current > 45 && h.current - h.target > 5 && &h != &heaters[2]; // 45 °C : le seuil de l'écran Températures
        if (h.current >= 0 && h.target - h.current > 2 && (!heating || h.target - h.current > heating->target - heating->current)) {
            heating = &h;
        }
    }
    decltype(model.temps_sub) text {};
    StringBuilder sb(text);
    if (heating) {
        sb.append_string_view(_(heating->name));
        sb.append_printf(" %d/%d\xC2\xB0", heating->current, heating->target);
    } else {
        sb.append_string_view(hot ? _("Still hot") : on ? _("At temperature")
                                                        : _("Heating off"));
    }
    if (text != model.temps_sub) {
        model.temps_sub = text;
        mark(home_bottom(1));
    }
}

void ScreenHome::update_control() {
    // Le menu Contrôle de Prusa (origine, moteurs coupés, palpage, autotests…) n'a pas de garde : Prusa n'y mène pas
    // pendant une impression, nos onglets si
    const bool on = !marlin_client::is_printing();
    if (on != model.control_enabled) {
        model.control_enabled = on;
        control.enable(on, !on); // marque sa place ; éteinte, elle passe le focus
    }
    follow_print();
}

void ScreenHome::follow_print() {
    if (const bool printing = print_active(); printing != model.printing) {
        model.printing = printing;
        if (!printing) {
            file_facts = model.facts = {}; // le fichier imprimé reste sur la carte jusqu'à la recherche du dernier (file_stale)
            facts_read = false;
        } else if (set_print_file()) {
            model.no_thumb = false;
            thumb.reset();
        }
        model.file = file_state;
        update_print();
        mark(style::with_ring(home_file));
    }
    if (!model.printing) {
        return;
    }
    using State = marlin_server::State;
    auto &vars = marlin_vars();
    const State state = vars.print_state.get();
    const bool ended = print_ended() || marlin_server::is_abort_state(state);
    const bool paused = state == State::Paused || marlin_server::is_pausing_state(state);
    const uint8_t percent = state == State::Finished ? 100 : std::min<uint8_t>(vars.sd_percent_done, 100);
    // En mode rapide, la durée est celle du fichier, un maximum : « ~ » devant, comme l'écran Impression
    std::array<char, 16> time { '~' };
    const auto after_mark = std::span(time).subspan(vars.print_speed > 100 ? 1 : 0);
    StringViewUtf8Parameters<16> params;

    std::array<char, 24> left_text {}, state_text {};
    if (ended) {
        print_info::format_hm(vars.print_duration, time.data(), time.size());
        _("Took %s").formatted(params, time.data()).copyToRAM(left_text);
    } else if (const uint32_t left = vars.time_to_end; left != marlin_server::TIME_TO_END_INVALID) {
        print_info::format_hm(left + 59, after_mark.data(), after_mark.size()); // à la minute du dessus, comme la pastille
        _("%s left").formatted(params, time.data()).copyToRAM(left_text);
    }
    if (ended || paused) {
        (paused ? _("paused") : marlin_server::is_abort_state(state) ? _("stopped")
                                                                     : _("finished"))
            .copyToRAM(state_text);
    } else {
        time[0] = '~';
        if (end_time(vars.time_to_end, after_mark)) {
            _("ends %s").formatted(params, time.data()).copyToRAM(state_text);
        }
    }
    // Pas la place des deux (fin un autre jour) : la fin, le reste est dans la pastille de l'en-tête
    decltype(model.print_line) line {};
    StringBuilder sb(line);
    const bool both = left_text[0] && state_text[0];
    if (!both || ui::glyphs(left_text) + ui::glyphs(state_text) + 3 <= name_columns) {
        sb.append_string(left_text.data());
        sb.append_string(both ? " \xC2\xB7 " : "");
    }
    sb.append_string(state_text.data());
    if (line != model.print_line) {
        model.print_line = line;
        mark(home_text);
    }
    if (percent != model.percent || !model.print_percent[0]) {
        model.percent = percent;
        snprintf(model.print_percent.data(), model.print_percent.size(), "%u %%", percent);
        mark(home_facts);
    }
}

void ScreenHome::update_facts() {
    // Après la vignette, qui a la clé en premier : elle est gardée ou absente. Une fois par seconde : la chercher lit la
    // flash externe
    if (facts_read || model.printing || file_state != HomeModel::File::file || ticks_diff(ticks_ms(), facts_ms) < 1000) {
        return;
    }
    facts_ms = ticks_ms();
    if (find_facts(model.no_thumb || big_thumb::cached(file_path.data(), thumb_params()))) {
        model.facts = file_facts;
        mark(home_facts);
    }
}

#if HAS_NFC()
void ScreenHome::update_nfc_state() {
    // Comme l'accueil Prusa : le préchauffage s'ouvre par-dessus l'accueil sans le remplacer
    if (GetLastDialog()) {
        nfc_enable.reset();
    } else if (!nfc_enable) {
        nfc_enable.emplace();
    }
}
#endif

void ScreenHome::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    // Reprise de screen_home_data_t::windowEvent
    if (event == GUI_event_t::MEDIA) { // gardé aussi pendant la récursion
        media_event = MediaState_t(int(param));
    }

    // Une cible touchée ou cliquée (avant la garde : la fiche d'une bobine tourne sa propre boucle, l'accueil suit dessous)
    if (event == GUI_event_t::CHILD_CLICK) {
        const uintptr_t tag = reinterpret_cast<uintptr_t>(param);
        if (tag < model.spool_count) {
            open_sheet(uint8_t(tag)); // la fiche de la bobine (onglet Atelier)
            return;
        }
        switch (tag) {
#if HAS_MMU2()
        case HomeModel::tag_mmu:
            open_screen<ScreenMMU>();
            return;
#endif
        case HomeModel::tag_print:
            if (print_active()) {
                open_screen<ScreenPrinting>(); // « Voir » : l'impression en cours
            } else if (file_state == HomeModel::File::file) {
                open_preview(file_path.data()); // « Avant l'impression » ; « Imprimer » y passe par print_start de Prusa
            } else if (file_state == HomeModel::File::no_file) {
                open_files(); // « Parcourir »
            }
            return;
        case HomeModel::tag_files:
            open_files();
            return;
        case HomeModel::tag_temps:
            open_temperatures();
            return;
        case HomeModel::tag_control:
            if (marlin_client::is_printing()) {
                ui::say_print_lock(); // l'impression vient de partir : la cible s'éteint au prochain tour
            } else if (accelerometer_off_nozzle()) { // le menu de Prusa chauffe et prend l'origine sans garde
                open_screen<ScreenMenuControl>();
            }
            return;
        default:
            break;
        }
    }

    if (event_in_progress) {
        return;
    }
    AutoRestore avoid_recursion(event_in_progress, true);

    if (media_event != MediaState_t::unknown) {
        if (media_event == MediaState_t::inserted && !usb_inserted) {
            usb_inserted = true;
            refresh_file();
            if (!usb_was_already_inserted) {
                usb_was_already_inserted = true;
                if (!GetFirstDialog()) { // NAV-4 : pas derrière une feuille ouverte, ses boutons ne répondraient plus
                    print.SetFocus(); // première clé depuis le démarrage : « Imprimer » ciblé
                }
            }
        } else if (media_event == MediaState_t::removed && usb_inserted) {
            usb_inserted = false;
            refresh_file();
        }
        media_event = MediaState_t::unknown;
    }

    if (event == GUI_event_t::LOOP) {
        if (file_stale()) {
            refresh_file(); // autre clé, ou fichier envoyé ou effacé par le réseau ; sinon le dossier n'est pas relu
        }
        if (!GetFirstDialog() && !sleep::screen_off()) {
            const bool waited = thumb.waiting_usb();
            if (thumb.load_step()) {
                model.no_thumb = true; // pas d'image : la case comme sans fichier
                mark(home_thumb);
            } else if (waited && !thumb.waiting_usb() && model.no_thumb) {
                model.no_thumb = false; // PAGES-13 : la clé est libre, la vignette se lit sur sa case
                mark(home_thumb);
            }
        }
        update_spools();
        update_temps();
        update_control();
        if (!GetFirstDialog() && !sleep::screen_off()) {
            update_facts();
        }

#if HAS_POWER_PANIC()
        if (TaskDeps::check(TaskDeps::Dependency::autostart_done) && !power_panic::is_power_panic_resuming())
#endif
        { // à chaque clé insérée, on cherche les identifiants Wi-Fi (.ini)
            if (usb_inserted) {
                if (!print_uses_usb()) {
                    crash::usb_step(usb_mount()); // l'erreur d'avant ce démarrage, dans OD3D_ERR.TXT
                }
                if (need_check_wifi_credentials) {
                    need_check_wifi_credentials = false;
                    screen_home_data_t::handle_wifi_credentials();
                }
            } else {
                need_check_wifi_credentials = true;
            }
        }

#if HAS_SELFTEST()
        // Impression en un clic : le dernier fichier de la clé qu'on vient d'insérer ; remise pendant une impression, elle sert à
        // la reprendre (audit du 22/12, n° 59)
        if (!DialogHandler::Access().IsOpen()) {
            if (HAS_HUMAN_INTERACTIONS() &&
    #if HAS_POWER_PANIC()
                TaskDeps::check(TaskDeps::Dependency::autostart_done) && !power_panic::is_power_panic_resuming() &&
    #endif
                GuiMediaEventsHandler::ConsumeOneClickPrinting() && !usbh_power_cycle::block_one_click_print() && !print_active() && !print_uses_usb()) {
                std::array<char, filename_defs::path_buffer_size> filepath;
                if (screen_home_data_t::find_latest_gcode(filepath.data(), filepath.size())) {
                    open_preview(filepath.data()); // comme l'aperçu Prusa : rien ne part sans « Imprimer »
                }
            }
        }
#endif
    }

    ui::PageScreen::windowEvent(sender, event, param);

#if HAS_NFC()
    update_nfc_state();
#endif
}

} // namespace od3d
