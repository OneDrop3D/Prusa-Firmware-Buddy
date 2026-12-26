/// @file
#include "screen_filament_presets_od3d.hpp"
#include "confirm_od3d.hpp"

#include "value_editor_od3d.hpp"
#include "widgets_od3d.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <config_store/store_instance.hpp>
#include <cstdio>
#include <cstring>
#include <feature/od3d/filament_presets_od3d.hpp>
#include <feature/od3d/preset_priority_od3d.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <iterator>
#include <numeric_input_config_common.hpp>
#include <screen/filament/screen_filament_management.hpp>
#include <span>
#include <tool_index.hpp>
#include <utility>
#include <window_msgbox.hpp>
#include <feature/od3d/store_od3d.hpp>

static_assert(HAS_CHAMBER_API(), "Filaments : chambre de la CORE One");

namespace od3d {

namespace {

    /// Préréglage ouvert (fil de l'interface seulement) et titre de son écran, « Filament PLA » (« PLA » seul serait
    /// mis en casse de titre par l'en-tête : « Pla »)
    PresetFilamentType current = PresetFilamentType::PLA;
    std::array<char, 32> current_title {};

    constexpr const char *field_names[] = {
        N_("Nozzle"),
        N_("Nozzle standby"),
        N_("Bed"),
        N_("Chamber"),
        N_("Chamber minimum"),
        N_("Chamber maximum"),
    };
    static_assert(std::size(field_names) == fp::field_count);

    /// Son nom sur sa ligne : sous le titre « Buse », « Température », pas « Buse » une deuxième fois
    string_view_utf8 row_name(uint8_t field) {
        return _(field == fp::nozzle || field == fp::bed || field == fp::chamber_target ? N_("Temperature") : field_names[field]);
    }

    /// Une case par valeur, qui la nomme (retour du 20/12 : trois cases au même texte semblaient valoir pour tout)
    constexpr const char *priority_names[] = {
        N_("Nozzle has priority\nOff: the file decides"),
        N_("Bed has priority\nOff: the file decides"),
        N_("Chamber has priority\nOff: the file decides"),
    };
    static_assert(std::size(priority_names) == pp::param_count);

    fp::Override override_of(PresetFilamentType t) {
        return od3d_store().od3d_preset_overrides.get(std::to_underlying(t));
    }

    void set_override(PresetFilamentType t, const fp::Override &o) {
        od3d_store().od3d_preset_overrides.set(std::to_underlying(t), o);
    }

    /// Valeurs de la table de Prusa, et valeurs appliquées (modifications comprises)
    fp::Values prusa_values() {
        return fp::values(preset_filament_parameters(current));
    }
    fp::Values current_values() {
        return fp::values(FilamentType(current).parameters());
    }

    /// « 20 °C », ou « Aucun » (chambre sans valeur)
    void format_value(std::span<char> buf, int16_t v) {
        if (v == fp::none) {
            _("None").copyToRAM(buf.data(), buf.size());
        } else {
            snprintf(buf.data(), buf.size(), "%d\xC2\xB0"
                                             "C",
                v);
        }
    }

    /// Le paramètre prioritaire de la valeur f ; param_count : elle ne sert pas pendant une impression
    constexpr pp::Param param_of(fp::Field f) {
        return f == fp::nozzle ? pp::nozzle : f == fp::bed ? pp::bed
            : f == fp::chamber_target                      ? pp::chamber
                                                           : pp::param_count;
    }

    void set_priority(fp::Field f, bool on) {
        if (const pp::Param p = param_of(f); p != pp::param_count) {
            pp::set_enabled(p, current, on);
        }
    }

    /// Une case de priorité allumée (buse, plateau ou chambre) : « modifié » aussi, et à rétablir (H06-3)
    bool any_priority(PresetFilamentType t) {
        for (uint8_t p = 0; p < pp::param_count; ++p) {
            if (pp::enabled(pp::Param(p), t)) {
                return true;
            }
        }
        return false;
    }

    /// Éditeur de f : limites de Prusa ; pour la chambre (0 = « Aucun »), bornes qui gardent min <= cible <= max (la cible
    /// peut dépasser le maximum de la matière : click() la ramène et dit pourquoi)
    NumericInputConfig field_config(fp::Field f, const fp::Values &now) {
        switch (f) {
        case fp::nozzle:
            return numeric_input_config::filament_nozzle_temperature(AllTools {});
        case fp::nozzle_preheat:
            return numeric_input_config::nozzle_temperature(AllTools {});
        case fp::bed:
            return numeric_input_config::bed_temperature;
        default:
            break;
        }
        NumericInputConfig config = numeric_input_config::chamber_temp_with_none();
        const auto bound = [&](fp::Field a, fp::Field b, float otherwise) {
            return now[a] != fp::none ? float(now[a]) : now[b] != fp::none ? float(now[b]) : otherwise;
        };
        if (f == fp::chamber_target) {
            config.min_value = bound(fp::chamber_min, fp::chamber_min, config.min_value);
        } else if (f == fp::chamber_min) {
            config.max_value = bound(fp::chamber_target, fp::chamber_max, config.max_value);
        } else {
            config.min_value = bound(fp::chamber_target, fp::chamber_min, config.min_value);
            if (const int16_t prusa = prusa_values()[fp::chamber_max]; prusa != fp::none && prusa > 0) {
                config.max_value = std::min(config.max_value, float(prusa)); // chamber_limit() garde le plus bas : plus haut, ignoré
            }
        }
        // Prusa vise 60 à 75 °C là où la chambre s'arrête à 55 : l'éditeur s'ouvre quand même sur la valeur présente, et
        // les bornes restent dans l'ordre (audit du 22/12, n° 20)
        config.max_value = std::max({ config.max_value, config.min_value, float(now[f]) });
        return config;
    }

} // namespace

// ---- Filaments ----

MI_FILAMENT_PRESETS::MI_FILAMENT_PRESETS()
    : IWindowMenuItem(_("Filaments\nTemperatures of PLA, PETG... editable"), &img::spool_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_FILAMENT_PRESETS::click(IWindowMenu &) {
    open_screen<ScreenFilamentPresets>();
}

MI_PRESET::MI_PRESET(uint8_t list_index)
    : IWindowMenuItem(string_view_utf8::MakeNULLSTR(), &img::spool_16x16, is_enabled_t::yes,
        list_index < preset_filament_type_count ? is_hidden_t::no : is_hidden_t::yes, expands_t::yes)
    , list_index(list_index) {
    if (list_index >= preset_filament_type_count) {
        return; // ligne en trop : préréglage absent de cette imprimante
    }
    // « PLA · modifié », puis « Buse 215° · plateau 60° · chambre 20° » (valeurs appliquées)
    const PresetFilamentType t = preset_filament_types[list_index];
    const FilamentTypeParameters p = FilamentType(t).parameters();
    char changed[24] = "";
    if (override_of(t).any() || any_priority(t)) {
        strcpy(changed, " \xC2\xB7 ");
        _("modified").copyToRAM(changed + strlen(changed), sizeof(changed) - strlen(changed));
    }
    char chamber[32] = "";
    if (p.chamber_target_temperature.has_value()) {
        StringViewUtf8Parameters<8> params;
        strcpy(chamber, " \xC2\xB7 ");
        _("chamber %d°").formatted(params, int(*p.chamber_target_temperature)).copyToRAM(chamber + strlen(chamber), sizeof(chamber) - strlen(chamber));
    }
    char heat[40];
    StringViewUtf8Parameters<12> params;
    _("Nozzle %d° · bed %d°").formatted(params, int(p.nozzle_temperature), int(p.heatbed_temperature)).copyToRAM(heat);
    snprintf(label.data(), label.size(), "%s%s\n%s%s", p.name.data(), changed, heat, chamber);
    SetLabel(string_view_utf8::MakeRAM(label.data()));
}

void MI_PRESET::click(IWindowMenu &) {
    current = preset_filament_types[list_index];
    _("Filament").copyToRAM(current_title.data(), current_title.size());
    const size_t len = strlen(current_title.data());
    snprintf(current_title.data() + len, current_title.size() - len, " %s", preset_filament_parameters(current).name.data());
    open_screen<ScreenFilamentPreset>();
}

MI_USER_FILAMENTS::MI_USER_FILAMENTS()
    : IWindowMenuItem(_("My filaments\nYour own, order and visibility (Prusa)"), &img::user_filament_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_USER_FILAMENTS::click(IWindowMenu &) {
    open_screen<ScreenFilamentManagement>();
}

ScreenFilamentPresets::ScreenFilamentPresets()
    : BasicScreenMenu(_("Filaments")) {}

// ---- Un préréglage ----

// Sans icône au constructeur : WI_LAMBDA_LABEL_t réserverait alors à la valeur la place d'une icône
MI_PRESET_FIELD::MI_PRESET_FIELD(fp::Field field)
    : WI_LAMBDA_LABEL_t(string_view_utf8::MakeNULLSTR(), nullptr, is_enabled_t::yes, is_hidden_t::no, [field](const std::span<char> &buffer) {
        format_value(buffer, current_values()[field]);
    })
    , field(field) {
    SetIconId(field == fp::bed ? &img::heatbed_16x16 : field >= fp::chamber_target ? &img::enclosure_16x16
                                                                                   : &img::nozzle_16x16);
    update_label();
}

// Une cible remontée par son minimum n'est plus la valeur de Prusa, sans être modifiée (audit du 22/12, n° 84)
bool MI_PRESET_FIELD::differs() const {
    return override_of(current).modified(field) || current_values()[field] != prusa_values()[field];
}

void MI_PRESET_FIELD::Loop() {
    if (differs() != noted) { // une autre ligne l'a changée
        update_label();
        InValidateLabel();
        InValidateExtension();
    }
}

// Nom, puis « Valeur Prusa », ou « modifié · Prusa 20 °C »
void MI_PRESET_FIELD::update_label() {
    char name[24], note[32];
    row_name(field).copyToRAM(name, sizeof(name));
    noted = differs();
    if (noted) {
        char changed[16], prusa[12];
        _("modified").copyToRAM(changed, sizeof(changed));
        format_value(prusa, prusa_values()[field]);
        snprintf(note, sizeof(note), "%s \xC2\xB7 Prusa %s", changed, prusa);
    } else {
        _("Prusa value").copyToRAM(note, sizeof(note));
    }
    snprintf(label.data(), label.size(), "%s\n%s", name, note);
    SetLabel(string_view_utf8::MakeRAM(label.data()));
}

// Vaut tout de suite pour la suite (préchauffage, chargement, impression suivante) ; une valeur en cours ne change pas
void MI_PRESET_FIELD::click(IWindowMenu &menu) {
    const fp::Values now = current_values();
    const NumericInputConfig config = field_config(field, now);
    const auto v = ValueEditor::exec(_(field_names[field]), now[field] == fp::none ? 0 : now[field], config, nullptr, nullptr, ValueEditor::row(menu, *this));
    if (!v) {
        return;
    }
    auto value = static_cast<int16_t>(std::lround(*v));
    if (const int16_t limit = pp::chamber_limit(current); field == fp::chamber_target && limit > 0 && value > limit) {
        StringViewUtf8Parameters<12> params;
        MsgBoxWarning(_("%s: the chamber stays at %d°C at most. Hotter, the filament softens in the extruder and jams.")
                          .formatted(params, preset_filament_parameters(current).name.data(), int(limit)),
            Responses_Ok);
        value = limit;
    }
    if (value == std::max<int16_t>(now[field], 0)) {
        return; // rien de changé : la case non plus
    }
    const fp::Override o = fp::with(override_of(current), field, value, prusa_values());
    set_override(current, o);
    // La chambre modifiée passe devant le fichier ; buse et plateau seulement si l'on coche leur case (retour du 20/12) :
    // une case cochée à la main n'est pas décochée par une valeur remise à celle de Prusa
    if (field == fp::chamber_target) {
        set_priority(field, o.modified(field));
    }
    update_label();
    InValidateLabel(); // même tampon : SetLabel() ne voit pas le changement
    InValidateExtension();
}

MI_PRESET_PRIORITY::MI_PRESET_PRIORITY(pp::Param param)
    : WI_ICON_SWITCH_OFF_ON_t(pp::enabled(param, current), _(priority_names[param]), &img::print_16x16)
    , param(param) {}

void MI_PRESET_PRIORITY::OnChange(size_t) {
    pp::set_enabled(param, current, value());
}

void MI_PRESET_PRIORITY::Loop() {
    set_value(pp::enabled(param, current)); // ne redessine que si elle change
}

MI_PRESET_RESTORE::MI_PRESET_RESTORE()
    : IWindowMenuItem(_("Restore Prusa value\nOne value or the whole preset"), &img::arrow_left_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {
    set_enabled(modified());
}

bool MI_PRESET_RESTORE::modified() const {
    return override_of(current).any() || any_priority(current);
}

void MI_PRESET_RESTORE::Loop() {
    set_enabled(modified()); // grisé tant que rien n'est à rétablir (valeur ou case) : l'écran ne montrerait que du gris
}

void MI_PRESET_RESTORE::click(IWindowMenu &) {
    open_screen<ScreenPresetRestore>();
}

ScreenFilamentPreset::ScreenFilamentPreset()
    : BasicScreenMenu(string_view_utf8::MakeRAM(current_title.data())) {}

// ---- Rétablir la valeur de Prusa ----

MI_PRESET_RESET::MI_PRESET_RESET(uint8_t field)
    : IWindowMenuItem(string_view_utf8::MakeNULLSTR(), &img::arrow_left_16x16, is_enabled_t::yes, is_hidden_t::no)
    , field(field) {
    if (field == fp::field_count) {
        SetLabel(_("Whole preset\nAll values back to Prusa's"));
    } else {
        char name[24], prusa[12];
        row_name(field).copyToRAM(name, sizeof(name));
        format_value(prusa, prusa_values()[field]);
        snprintf(label.data(), label.size(), "%s\nPrusa %s", name, prusa);
        SetLabel(string_view_utf8::MakeRAM(label.data()));
    }
    set_enabled(modified());
}

bool MI_PRESET_RESET::modified() const {
    const fp::Override o = override_of(current);
    if (field == fp::field_count) {
        return o.any() || any_priority(current);
    }
    const pp::Param p = param_of(fp::Field(field));
    return o.modified(fp::Field(field)) || (p != pp::param_count && pp::enabled(p, current));
}

void MI_PRESET_RESET::Loop() {
    set_enabled(modified()); // ne redessine que si l'état change
}

void MI_PRESET_RESET::click(IWindowMenu &) {
    if (field == fp::field_count && !confirm(_("Reset the whole preset to the Prusa values? Your values are lost."), style::Tone::danger, ui::tr(N_("Reset all")), ui::tr(N_("Keep mine")))) {
        return;
    }
    set_override(current, field == fp::field_count ? fp::Override {} : fp::without(override_of(current), fp::Field(field)));
    for (uint8_t f = 0; f < fp::field_count; ++f) {
        if (field == fp::field_count || f == field) {
            set_priority(fp::Field(f), false);
        }
    }
}

ScreenPresetRestore::ScreenPresetRestore()
    : BasicScreenMenu(_("Prusa values")) {}

} // namespace od3d
