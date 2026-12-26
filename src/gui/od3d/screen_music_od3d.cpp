/// @file
#include "screen_music_od3d.hpp"
#include "accelerometer_guide_od3d.hpp" // accelerometer_off_nozzle
#include "menu_items_od3d.hpp"
#include "menu_od3d.hpp"
#include "value_editor_od3d.hpp"

#include <cmath>
#include <common/marlin_vars.hpp>
#include <config_store/store_instance.hpp>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <filepath_operation.h>
#include <span>
#include <tuple>
#include <utility>
#include <i18n.h>
#include <img_resources.hpp>
#include <marlin_client.hpp>
#include <strings.h>
#include <timing.h>
#include <window_msgbox.hpp>
#include <feature/od3d/store_od3d.hpp>

namespace od3d {

namespace {

    // Les cibles, dans l'ordre de la molette, et leur case : (panneau, case) de page_panels_od3d.hpp
    enum Target : uint8_t {
        tag_previous = 0,
        tag_next,
        tag_voices,
        tag_tempo,
        tag_pitch,
        tag_play,
        tag_stop,
        tag_after_print,
    };
    static_assert(tag_after_print + 1 == ScreenMusic::targets);
    // Fichier : « < », le nom (4 colonnes), « > » ; puis trois boutons par panneau
    constexpr uint8_t target_panel(uint8_t k) {
        return k < tag_voices ? 0 : k < tag_play ? 1
                                                 : 2;
    }
    constexpr uint8_t target_cell(uint8_t k) {
        return k == tag_previous ? 0 : k == tag_next ? 2
            : k < tag_play                           ? k - tag_voices
                                                     : k - tag_play;
    }
    constexpr Rect16 target_body(uint8_t k) {
        return k == tag_previous ? panels::cell(0, 6, 0)
            : k == tag_next      ? panels::cell(0, 6, 5)
            : k == tag_after_print ? panels::cell(2, 4, 2, 2) // l'interrupteur et son nom : la moitié du panneau
                                   : panels::cell(target_panel(k), target_panel(k) == 2 ? 4 : 3, target_cell(k));
    }
    constexpr uint8_t file_name_cell = 1;

    constexpr NumericInputConfig tempo_config {
        .min_value = music::min_tempo,
        .max_value = music::max_tempo,
        .step = 5,
        .unit = Unit::percent,
    };

    constexpr NumericInputConfig pitch_config {
        .min_value = -music::max_transpose,
        .max_value = music::max_transpose,
    };

    /// Un fichier MIDI d'après son nom long (.mid ou .midi, sans tenir compte de la casse)
    bool is_midi(const char *name) {
        const char *dot = strrchr(name, '.');
        return dot && (strcasecmp(dot, ".mid") == 0 || strcasecmp(dot, ".midi") == 0);
    }

    /// Parcourt les .mid de la racine de la clé dans l'ordre du dossier ; pour le n° wanted (ou celui dont le nom
    /// court est wanted_short), copie le nom long et le nom court. Rend le nombre de fichiers et le n° trouvé.
    std::pair<int16_t, int16_t> list_midi(int16_t wanted, const char *wanted_short, std::span<char> name, std::span<char> short_name) {
        DIR *dir = opendir("/usb");
        if (!dir) {
            return { 0, -1 };
        }
        int16_t count = 0;
        int16_t found = -1;
        while (const dirent *ent = readdir(dir)) {
            const char *long_name = dirent_lfn(ent);
            // Fichiers seulement, sans les « ._x.mid » cachés que macOS laisse sur la clé
            if (!(ent->d_type & DT_REG) || (ent->d_type & DT_DIR) || long_name[0] == '.' || !is_midi(long_name) || strlen(ent->d_name) >= short_name.size()) {
                continue;
            }
            const bool match = wanted_short ? strcasecmp(ent->d_name, wanted_short) == 0 : count == wanted;
            if (match && found < 0) {
                found = count;
                strlcpy(name.data(), long_name, name.size());
                strlcpy(short_name.data(), ent->d_name, short_name.size());
            }
            if (count < INT16_MAX) {
                ++count;
            }
        }
        closedir(dir);
        return { count, found };
    }

    /// msgid de l'état de la lecture ; nullptr sans état
    const char *status_text(music::Status s) {
        switch (s) {
        case music::Status::idle:
            return nullptr;
        case music::Status::playing:
            return N_("Playing...");
        case music::Status::done:
            return N_("Finished");
        case music::Status::stopped:
            return N_("Stopped");
        case music::Status::no_file:
            return N_("File not found");
        case music::Status::bad_file:
            return N_("Unreadable MIDI file");
        case music::Status::no_notes:
            return N_("No notes to play");
        case music::Status::printing:
            return N_("Not while printing.");
        case music::Status::no_room:
            return N_("No room on this axis");
        case music::Status::no_memory:
            return N_("Not enough memory, try again later.");
        case music::Status::no_home:
            return N_("Homing impossible");
        }
        return nullptr;
    }

    // Retour du 26/11 : les voix (moteurs du haut A et B, plateau en Z) au lieu d'un seul axe
    constexpr const char *motors_labels[music::motors_count] = { N_("3 voices"), N_("2 voices"), N_("Melody") };

} // namespace

ScreenMusic::ScreenMusic()
    : ScreenMusic(std::make_index_sequence<targets>()) {}

template <size_t... I>
ScreenMusic::ScreenMusic(std::index_sequence<I...>)
    : ui::PageScreen(true, ui::paint<PanelsModel, draw_panels>, &model, &model.chrome, style::page_area)
    , header(this, _("Motor music"), true)
    , zones { ui::Zone(this, target_body(I), panels::tag(target_panel(I), target_cell(I)))... }
    , tabs(this, section_tab()) {
    ClrMenuTimeoutClose(); // l'écran reste ouvert pendant la lecture
    PanelsModel::Panel &file = model.panel[0];
    file = { .title = ui::tr(N_("File")), .note = ui::raw(count_text.data()), .columns = 6, .cells = 3 };
    file.cell[target_cell(tag_previous)] = { .icon = &img::arrow_left_10x16, .first = 0 };
    file.cell[file_name_cell] = { .text = true, .first = 1, .span = 4 };
    file.cell[target_cell(tag_next)] = { .icon = &img::arrow_right_10x16, .first = 5 };
    model.panel[1] = { .title = ui::tr(N_("Sound settings")), .columns = 3, .cells = 3 };
    model.panel[2] = { .title = ui::tr(N_("Playback")), .columns = 4, .cells = 3 };
    for (uint8_t i = 0; i < 3; ++i) {
        model.panel[1].cell[i].first = model.panel[2].cell[i].first = i;
    }
    model.panel[1].cell[target_cell(tag_tempo)].label = ui::raw(tempo_text.data());
    model.panel[1].cell[target_cell(tag_pitch)].label = ui::raw(pitch_text.data());
    model.panel[2].cell[target_cell(tag_play)] = { .label = ui::tr(N_("Play")), .icon = &img::print_16x16, .look = ui::Look::primary, .first = 0 };
    model.panel[2].cell[target_cell(tag_stop)] = { .label = ui::tr(N_("Stop")), .icon = &img::cancel_16x16, .look = ui::Look::outline, .first = 1 };
    model.panel[2].cell[target_cell(tag_after_print)].span = 2; // comme sa cible (target_body)

    media = marlin_vars().media_inserted.get();
    scan();
    show_after_print();
    shown_status = music::status();
    shown_playing = music::is_playing();
    show_status();
    update();
    if (model.panel[2].cell[target_cell(tag_play)].enabled) {
        zones[tag_play].SetFocus();
    } else if (window_t *first = GetFirstEnabledSubWin()) {
        first->SetFocus();
    }
}

void ScreenMusic::enable(uint8_t k, bool on, const char *reason) {
    model.panel[target_panel(k)].cell[target_cell(k)].enabled = on;
    zones[k].enable(on, reason); // repeinte si elle change ; inactive, elle passe le focus
}

void ScreenMusic::scan() {
    const auto saved = od3d_store().od3d_music_file.get();
    const bool has_saved = saved[0] != '\0' && memchr(saved.data(), '\0', saved.size());
    auto [n, found] = has_saved ? list_midi(-1, saved.data(), name, short_name) : std::pair<int16_t, int16_t> { 0, -1 };
    if (found < 0) {
        std::tie(n, found) = list_midi(0, nullptr, name, short_name);
        if (found >= 0) {
            od3d_store().od3d_music_file.set(short_name); // REGL-7 : le morceau montré est celui joué après l'impression
        }
    }
    count = n;
    index = found;
    if (index < 0) {
        name[0] = '\0';
        short_name[0] = '\0';
    }
    tuning = index >= 0 ? music::load_tuning(music::tuning_path, short_name.data()) : music::Tuning {};
    show_tuning();

    PanelsModel::Cell &shown = model.panel[0].cell[file_name_cell];
    if (count == 0) {
        count_text[0] = '\0';
        shown.label = marlin_vars().media_inserted.get() ? ui::tr(N_("No .mid file")) : ui::tr(N_("Insert a USB drive"));
        shown.muted = true;
    } else {
        snprintf(count_text.data(), count_text.size(), "%d/%d", index + 1, count);
        shown.label = ui::raw(name.data());
        shown.muted = false;
    }
    mark(panels::panel(0));
}

void ScreenMusic::select(int wanted) {
    if (count <= 0) {
        return;
    }
    wanted = (wanted % count + count) % count;
    const auto [n, found] = list_midi(int16_t(wanted), nullptr, name, short_name);
    if (found >= 0) {
        // Retenu tout de suite : c'est aussi le morceau joué après chaque impression
        od3d_store().od3d_music_file.set(short_name);
    }
    scan();
    (void)n;
}

void ScreenMusic::show_tuning() {
    const uint8_t chosen = od3d_store().od3d_music_motors.get();
    model.panel[1].cell[target_cell(tag_voices)].label = ui::tr(motors_labels[chosen < music::motors_count ? chosen : 0]);
    StringViewUtf8Parameters<5> params;
    _("Speed %d%%").formatted(params, int(tuning.tempo)).copyToRAM(tempo_text);
    _("Pitch %+d").formatted(params, int(tuning.transpose)).copyToRAM(pitch_text);
    mark(panels::buttons(1));
}

void ScreenMusic::edit_tuning(bool pitch) {
    // Chaque pas s'entend tout de suite si le morceau joue ; Annuler remet la valeur de départ
    const auto v = pitch
        ? ValueEditor::exec(_("Pitch (semitones)"), tuning.transpose, pitch_config, [](float v) {
              auto t = music::live_tuning();
              t.transpose = int8_t(std::lround(v));
              music::set_live_tuning(t);
          })
        : ValueEditor::exec(_("Speed"), tuning.tempo, tempo_config, [](float v) {
              auto t = music::live_tuning();
              t.tempo = uint8_t(std::lround(v));
              music::set_live_tuning(t);
          });
    if (!v) {
        return;
    }
    const music::Tuning before = tuning;
    if (pitch) {
        tuning.transpose = int8_t(std::lround(*v));
    } else {
        tuning.tempo = uint8_t(std::lround(*v));
    }
    const bool saved = music::save_tuning(music::tuning_path, short_name.data(), tuning);
    if (!saved) { // l'écran et le morceau gardent la valeur qui est sur la clé
        tuning = before;
        music::set_live_tuning(before);
    }
    show_tuning();
    if (!saved) {
        MsgBoxWarning(_("Not saved: the USB drive refused the file."), Responses_Ok);
    }
}

void ScreenMusic::show_after_print() {
    const bool on = od3d_store().od3d_music_at_print_end.get();
    PanelsModel::Cell &after = model.panel[2].cell[target_cell(tag_after_print)];
    after.label = ui::tr(N_("After print")); // un réglage oui/non : l'interrupteur, comme dans les listes
    after.accessory = on ? ui::Accessory::toggle_on : ui::Accessory::toggle_off;
    mark(style::with_ring(target_body(tag_after_print)));
}

void ScreenMusic::show_status() {
    const char *text = shown_pending ? N_("Starting...") : status_text(shown_playing ? music::Status::playing : shown_status);
    model.panel[2].note = text ? ui::tr(text) : ui::Text {};
    mark(ui::panel_head(panels::panel(2)));
}

void ScreenMusic::update() {
    const bool inserted = marlin_vars().media_inserted.get();
    if (inserted != media) {
        media = inserted;
        scan();
    }

    const bool now_playing = music::is_playing();
    if (marlin_vars().is_processing.get()) {
        request_ms = ticks_ms(); // M1991 peut encore attendre en file : les 30 s ne comptent que Marlin au repos (audit du 22/12, n° 154)
    }
    if (pending && (now_playing || music::run_count() != runs_at_request || ticks_ms() - request_ms > 30000)) {
        pending = false;
    }
    const music::Status s = music::status();
    if (now_playing != shown_playing || s != shown_status || pending != shown_pending) {
        shown_playing = now_playing;
        shown_status = s;
        shown_pending = pending;
        show_status();
    }

    const bool busy = now_playing || pending;
    const bool printing = marlin_client::is_printing();
    window_t *const was = get_focused_child_window();
    // REGL-28 : rien ne lit ni n'écrit la clé pendant une impression (le fichier imprimé y est)
    const auto why = [&](const char *reason) { return printing ? ui::why::printing : busy ? ui::why::music_playing
                                                                                          : reason; };
    enable(tag_previous, !busy && !printing && count > 1, why(count ? ui::why::other_music : ui::why::no_music));
    enable(tag_next, !busy && !printing && count > 1, why(count ? ui::why::other_music : ui::why::no_music));
    enable(tag_voices, !busy, ui::why::music_playing);
    // Vitesse et hauteur restent réglables pendant l'écoute
    const char *const no_file = printing ? ui::why::printing : ui::why::no_music;
    enable(tag_tempo, index >= 0 && !printing, no_file);
    enable(tag_pitch, index >= 0 && !printing, no_file);
    enable(tag_play, !busy && !printing && index >= 0, why(ui::why::no_music));
    enable(tag_stop, busy, ui::why::music_silent);

    // Un élément éteint passe son focus à une voisine (Zone::enable) ; NAV-1 : il va à « Arrêter » au lancement, à « Jouer »
    // à la fin, pas au retour de l'en-tête
    if (window_t *focused = get_focused_child_window(); !focused || focused != was) {
        window_t *const to = busy      ? &zones[tag_stop]
            : zones[tag_play].IsEnabled() ? &zones[tag_play]
            : focused                     ? nullptr // la voisine choisie par Zone::enable
                                          : GetFirstEnabledSubWin();
        if (to) {
            to->SetFocus();
        }
    }
}

void ScreenMusic::play() {
    if (marlin_client::is_printing()) {
        MsgBoxWarning(_("Not while printing."), Responses_Ok);
        return;
    }
    if (index < 0 || !accelerometer_off_nozzle()) { // les moteurs jouent : origine, puis la tête bouge
        return;
    }
    od3d_store().od3d_music_file.set(short_name);
    const uint16_t before = music::run_count();
    if (marlin_client::gcode_try("M1991") == marlin_client::GcodeTryResult::Submitted) {
        runs_at_request = before;
        request_ms = ticks_ms();
        pending = true;
    }
}

void ScreenMusic::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        update();
        break;

    case GUI_event_t::CHILD_CLICK: {
        const uint8_t cell = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param));
        uint8_t tag = targets;
        for (uint8_t k = 0; k < targets; ++k) {
            if (zones[k].tag == cell) {
                tag = k;
            }
        }
        if (tag == tag_previous) {
            select(index - 1);
        } else if (tag == tag_next) {
            select(index + 1);
        } else if (tag == tag_voices) {
            od3d_store().od3d_music_motors.set(uint8_t((od3d_store().od3d_music_motors.get() + 1) % music::motors_count));
            show_tuning();
        } else if (tag == tag_tempo || tag == tag_pitch) {
            edit_tuning(tag == tag_pitch);
        } else if (tag == tag_play) {
            play();
        } else if (tag == tag_stop) {
            // Morceau déjà fini, « Stop » pas encore éteint : la demande arrêterait le suivant (audit du 22/12, n° 159)
            if (music::is_playing() || (pending && music::run_count() == runs_at_request)) {
                music::request_stop();
            }
        } else if (tag == tag_after_print) {
            const bool on = !od3d_store().od3d_music_at_print_end.get();
            od3d_store().od3d_music_at_print_end.set(on);
            if (on && index >= 0) {
                od3d_store().od3d_music_file.set(short_name);
            }
            show_after_print();
        }
        update();
        return;
    }

    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

// ---- Contrôle › Musique des moteurs ----

MI_MOTOR_MUSIC::MI_MOTOR_MUSIC()
    : IWindowMenuItem(_("Motor music"), &img::music_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_MOTOR_MUSIC::click(IWindowMenu &) {
    open_screen<ScreenMusic>();
}

} // namespace od3d
