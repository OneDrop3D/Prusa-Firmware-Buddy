/// @file
#include "screen_home_od3d.hpp"
#include "accelerometer_guide_od3d.hpp" // accelerometer_off_nozzle
#include "theme_od3d.hpp"
#include "atelier_od3d.hpp"
#include "file_list_od3d.hpp"
#include "layout_od3d.hpp"
#include "op_status_gui_od3d.hpp"
#include "print_info_od3d.hpp"
#include "screen_files_od3d.hpp"
#include "screen_mmu_od3d.hpp"
#include "screen_printing_od3d.hpp"
#include "sleep_gui_od3d.hpp"
#include "spool_sheet_od3d.hpp"
#include "text_od3d.hpp"
#include "thumb_prep_od3d.hpp"

#include <buddy/filename_defs.hpp>
#include <common/gcode/gcode_info.hpp>
#include <common/marlin_server_shared.h>
#include <common/marlin_vars.hpp>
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

namespace od3d {

namespace {

    static_assert(home_image.Width() == thumb::width(ThumbSize::home) && home_image.Height() == thumb::height(ThumbSize::home));
    // Les illustrations des thèmes sont composées pour cette case (utils/od3d/themes_od3d.py, WIN) : la déplacer = refaire
    // les illustrations et leurs zones calmes (doc/od3d/DESIGN.md)
    static_assert(home_thumb == theme::scene, "case d'aperçu = fenêtre de la scène des thèmes");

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
    // MMU3 (les textes des cartes basses et larges de l'INDX et de la bobine seule sortent de la zone des bobines, comme
    // avant la refonte : leurs illustrations n'y sont pas assombries)
    static_assert(calm(layout::spool_parts(home_spool(0, 5, true), style::radius_for(home_spool(0, 5, true).Height()), false).label)
        && calm(layout::spool_parts(home_spool(4, 5, true), style::radius_for(home_spool(4, 5, true).Height()), false).label));
    static_assert(calm(layout::spool_parts(home_mmu, style::radius_for(home_mmu.Height()), false).label), "« MMU »");
    static_assert(calm(home_text) && calm(home_long_name), "textes de la carte du fichier");
    // La durée, le poids et le début de « Fichiers » en sortent : leur contraste est mesuré dans les 28 thèmes (pages_themes.cpp)
    static_assert(calm(layout::inset(home_bottom(1), style::pad_min)) && calm(layout::inset(home_bottom(2), style::pad_min)), "cartes du bas");

    // Disposition : les corps dans la page, leurs anneaux sans se toucher
    static_assert(home_mmu.Right() == style::page.Right() && home_spool(4, 5, true) == layout::column(home_spool_band, 6, 4, style::gap_s), "5 bobines et « MMU » : 6 colonnes égales");
    static_assert(home_bottom(0).Left() == home_spool(0, 5, true).Left() && home_bottom(0).Right() == home_spool(1, 5, true).Right(), "une carte du bas : deux bobines");
    static_assert(style::with_ring(home_spool_band).Bottom() < home_file.Top() && home_file.Bottom() < style::with_ring(home_bottom(0)).Top());
    static_assert(style::inside(home_file, style::with_ring(home_print)) && home_text.Bottom() < style::with_ring(home_print).Top() && home_info.Right() <= home_file.Right());
    static_assert(home_bottom(0).Height() >= style::h_tile && home_bottom(2).Bottom() == style::page.Bottom());
    static_assert(style::inside(style::content, style::with_ring(home_bottom(0))) && style::inside(style::content, style::with_ring(home_bottom(2))));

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
    constexpr int16_t name_w = home_name.Width();
    decltype(HomeModel::facts) file_facts {}; ///< sa durée et son poids
    bool facts_read = false;
    std::optional<uint32_t> facts_seen; ///< thumb_prep::changes() à la dernière recherche ; rien : pas encore cherchés
    bool print_file = false; ///< file_path est le fichier de l'impression, pas le dernier de la clé

    FileStamp latest_stamp; ///< sa date et sa taille (clé de son image)

    void forget_facts() {
        file_facts = {};
        facts_read = false;
        facts_seen = std::nullopt;
    }

    FileStamp listed_stamp(const char *path) {
        const auto item = file_list::find(path);
        return item ? FileStamp { item->time, item->size } : FileStamp {};
    }

    /// @param latest chemin du dernier fichier, nullptr s'il n'y en a pas ; lfn : son nom affiché, coupé ici ; @return il a changé
    bool set_file(bool usb, const char *latest, char *lfn) {
        const HomeModel::File s = !usb ? HomeModel::File::no_usb : (latest ? HomeModel::File::file : HomeModel::File::no_file);
        if (s == file_state && (!latest || strcmp(latest, file_path.data()) == 0)) {
            return false;
        }
        file_state = s;
        file_path[0] = file_name[0] = '\0';
        if (latest) {
            strlcpy(file_path.data(), latest, file_path.size());
            // Le même nom court que dans la grille ; une place de moins pour la coupure de split_name()
            print_info::part_name(lfn, false, false, std::span(file_name).first(file_name.size() - 1), 2 * name_w);
            split_name(file_name, name_w);
        }
        forget_facts();
        return true;
    }

    /// Ce que dit la carte : une clé qui ne se lit pas n'est pas une clé sans fichier
    HomeModel::File shown_file() {
        return file_state == HomeModel::File::no_file && file_list::state() == file_list::State::error ? HomeModel::File::unreadable : file_state;
    }

    /// La carte montre l'impression en cours : son fichier à la place du dernier de la clé, qui sera recherché après elle
    /// (print_file). Nom et chemin déjà connus de Prusa : la clé, prise par l'impression, n'est pas lue.
    /// @return le fichier a changé
    bool set_print_file() {
        const char *path = GCodeInfo::getInstance().GetGcodeFilepath();
        print_info::part_name(GCodeInfo::getInstance().GetGcodeFilename(), false, false, file_name, name_w);
        file_state = HomeModel::File::file;
        print_file = true;
        // Sa date, sans lire la clé : celle d'un écran (dossier, envoi suivi d'une impression), sinon celle de la liste
        FileStamp stamp = remembered_stamp(path);
        if (!stamp) {
            stamp = listed_stamp(path);
        }
        if (strcmp(path, file_path.data()) == 0 && (!stamp || stamp == latest_stamp)) {
            return false;
        }
        strlcpy(file_path.data(), path, file_path.size());
        latest_stamp = stamp;
        forget_facts();
        return true;
    }

    /// Durée et poids du dernier fichier, gardés avec sa vignette par la préparation en fond ; la clé n'est jamais lue ici
    bool find_facts() {
        const auto info = cached_file_info(file_path.data(), latest_stamp);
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

    using file_list::usb_mount;

    /// Un écran du firmware avec MMU (le même firmware suit le matériel : MMU activé ou non)
    constexpr bool with_mmu = HAS_MMU2();

} // namespace

// ---- Écran ----

bool ScreenHome::usb_was_already_inserted = false;
bool ScreenHome::need_check_wifi_credentials = true;
uint32_t ScreenHome::scanned_list = 0;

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
    , thumb(this, home_image, ThumbSize::home)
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
    // L'étagère de l'onglet Atelier ; « MMU » seulement avec un MMU activé (sans lui, l'icône seule). INDX : l'onglet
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
    model.file = shown_file();
    model.facts = file_facts;
    follow_print();
    update_print();
    if (!usb_inserted || file_state == HomeModel::File::no_usb) {
        refresh_file();
    }
    show_image();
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
    thumb_prep::want({});
    GuiMediaEventsHandler::ConsumeOneClickPrinting();
}

bool ScreenHome::file_stale() const {
    if (!usb_inserted) {
        return file_state != HomeModel::File::no_usb; // retirée pendant une impression : oubliée après elle
    }
    // La tâche de fond lit la liste (thumb_prep) : la carte ne change qu'une fois lue
    const file_list::State list = file_list::state();
    return (list == file_list::State::ready || list == file_list::State::error) && (print_file || file_state == HomeModel::File::no_usb || file_list::version() != scanned_list);
}

void ScreenHome::refresh_file() {
    show_usb();
    // La clé est à l'impression : relue après (file_stale). Retirée un moment pendant une impression, son dernier fichier reste
    // sur la carte (audit du 22/12, n° 146)
    if (model.printing || (usb_inserted ? print_uses_usb() : marlin_client::is_printing())) {
        return;
    }
    // Peut-être une autre clé, ou un fichier renvoyé sous le même nom (PrusaSlicer) : une autre date, une autre image
    if (usb_inserted && !file_stale()) {
        if (file_state == HomeModel::File::no_usb && model.file != HomeModel::File::reading) {
            model.file = HomeModel::File::reading;
            mark(home_file);
            update_print(); // « Imprimer » : pourquoi il attend
        }
        return;
    }
    const bool changed = usb_inserted || model.file == HomeModel::File::reading; // retirée avant d'être lue
    std::array<char, filename_defs::path_buffer_size> latest;
    std::array<char, filename_defs::filename_buffer_size> lfn;
    const bool found = usb_inserted && file_list::latest(latest, lfn);
    if (std::exchange(print_file, false)) {
        file_path[0] = '\0'; // même si c'est le même fichier : son nom se recoupe sur deux lignes
    }
    scanned_list = file_list::version();
    if (set_file(usb_inserted, found ? latest.data() : nullptr, lfn.data()) || changed) {
        if (const FileStamp stamp = listed_stamp(file_path.data()); !(stamp == latest_stamp)) {
            latest_stamp = stamp;
            forget_facts(); // renvoyé sous le même nom : une autre durée
        }
        model.file = shown_file();
        model.facts = file_facts;
        show_image();
        mark(home_file); // la carte entière, l'image dedans
    }
    update_print();
    if (usb_inserted && !usb_was_already_inserted) { // première clé depuis le démarrage : « Imprimer » ciblé
        usb_was_already_inserted = true;
        if (!GetFirstDialog()) { // NAV-4 : pas derrière une feuille ouverte, ses boutons ne répondraient plus
            print.SetFocus();
        }
    }
}

void ScreenHome::update_print() {
    print.enable(model.printing || file_state != HomeModel::File::no_usb, usb_inserted ? ui::why::reading_usb : ui::why::insert_usb); // inactif sans clé, montré quand même (sa cible passe le focus à la voisine)
}

void ScreenHome::show_image() {
    model.no_thumb = false;
    if (file_state != HomeModel::File::file || !latest_stamp) {
        model.no_thumb = model.printing; // sinon un envoi vient de finir : la liste se relit, puis la carte
        thumb.hide();
        thumb_prep::want({});
        return;
    }
    thumb.show(file_path.data(), latest_stamp);
    model.no_thumb = !thumb.waiting();
    // Son petit fichier aussi : il porte la durée et le poids (find_facts)
    thumb_prep::want(std::array<thumb_prep::Want, 2> { { { file_path.data(), latest_stamp.time, latest_stamp.bytes, ThumbSize::home }, { file_path.data(), latest_stamp.time, latest_stamp.bytes, ThumbSize::grid } } });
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
            // Vide : le mot s'il tient sur la carte étroite, sinon « -- » ; la large l'écrit dessous, après le numéro seul
            const Rect16 card = home_spool(i, model.spool_count, model.mmu);
            const layout::SpoolParts parts = layout::spool_parts(card, style::radius_for(card.Height()), false);
            const char *what = s.material.data();
            std::array<char, 12> empty {};
            if (s.enabled && !s.look.filament) {
                _("Empty").copyToRAM(empty);
                if (!parts.state.IsEmpty()) {
                    what = "";
                } else if (text::width(empty.data()) + text::width("0 ") <= std::min<int>(parts.label.Width(), card.Width() - 2 * style::pad_s)) {
                    what = empty.data();
                }
            }
            snprintf(shown.label.data(), shown.label.size(), "%d %s", i + 1, what);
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
        const img::Resource *icon; ///< celle de l'en-tête
        int current, target;
    };
    const Heater heaters[] = {
        { &img::nozzle_16x16, t.nozzle, nozzle_shown().target },
        { &img::heatbed_16x16, t.bed, int(marlin_vars().target_bed.get()) },
        { &img::enclosure_16x16, t.chamber, int(std::lround(static_cast<float>(buddy::chamber().effective_target_temperature().value_or(0)))) },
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
    const img::Resource *icon = heating ? heating->icon : &img::temperature_16x16;
    using Kind = ui::Status::Kind;
    if (const Kind k = model.chrome.status.kind; k == Kind::busy || k == Kind::ask || k == Kind::failed) {
        // Le bandeau d'état a pris la place des températures dans l'en-tête : les trois, sans icône
        icon = nullptr;
        sb.append_printf("%d\xC2\xB0 %d\xC2\xB0", t.nozzle, t.bed);
        if (t.chamber >= 0) {
            sb.append_printf(" %d\xC2\xB0", t.chamber);
        }
    } else if (heating) {
        sb.append_printf("%d/%d\xC2\xB0", heating->current, heating->target);
    } else {
        sb.append_string_view(hot ? _("Still hot") : on ? _("At target")
                                                        : _("Heating off"));
    }
    if (text != model.temps_sub || icon != model.temps_icon) {
        model.temps_sub = text;
        model.temps_icon = icon;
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
            forget_facts(); // le fichier imprimé reste sur la carte jusqu'à la recherche du dernier (file_stale)
            model.facts = {};
        } else if (set_print_file()) {
            show_image();
        }
        model.file = shown_file();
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
    const bool paused = state == State::Paused; // pas pendant la mise en pause : la tête bouge encore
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
    if (!both || text::width(left_text.data()) + text::width(" \xC2\xB7 ") + text::width(state_text.data()) <= name_w) {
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
    // Dans le petit fichier de sa vignette : cherchés une fois, puis chaque fois que la préparation en finit un
    if (facts_read || model.printing || !latest_stamp || file_state != HomeModel::File::file || facts_seen == thumb_prep::changes() || thumb_prep::busy()) {
        return;
    }
    facts_seen = thumb_prep::changes();
    if (find_facts()) {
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

/// À part, jamais dans windowEvent : ses tampons (~0,8 Ko) resteraient sur la pile sous la fiche d'une bobine et ses questions
[[gnu::noinline]] void ScreenHome::loop() {
    if (file_stale()) {
        refresh_file(); // autre clé, ou fichier envoyé ou effacé par le réseau ; sinon le dossier n'est pas relu
    }
    if (!GetFirstDialog() && !sleep::screen_off()) {
        if (thumb.refresh()) {
            model.no_thumb = !thumb.waiting(); // pas d'image : la case comme sans fichier
            mark(model.no_thumb ? home_thumb : home_image);
        }
    }
    update_spools();
    const op_status::Sample &op = op_status::now();
    const bool turns = op.active && op.slot < model.spool_count;
    motion::turn(moves(), turns ? home_spool(op.slot, model.spool_count, model.mmu) : Rect16(), turns ? motion::spool_way(op.phase) : 0);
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
            file_list::state() == file_list::State::ready && GuiMediaEventsHandler::ConsumeOneClickPrinting() && !usbh_power_cycle::block_one_click_print() && !print_active() && !print_uses_usb()) {
            std::array<char, filename_defs::path_buffer_size> filepath;
            std::array<char, filename_defs::filename_buffer_size> lfn;
            if (file_list::latest(filepath, lfn)) {
                open_preview(filepath.data()); // comme l'aperçu Prusa : rien ne part sans « Imprimer »
            }
        }
    }
#endif
}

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
                open_preview(file_path.data(), nullptr, listed_stamp(file_path.data())); // « Avant l'impression » ; « Imprimer » y passe par print_start de Prusa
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
        } else if (media_event == MediaState_t::removed && usb_inserted) {
            usb_inserted = false;
            refresh_file();
        }
        media_event = MediaState_t::unknown;
    }

    if (event == GUI_event_t::LOOP) {
        loop();
    }

    ui::PageScreen::windowEvent(sender, event, param);

#if HAS_NFC()
    update_nfc_state();
#endif
}

} // namespace od3d
