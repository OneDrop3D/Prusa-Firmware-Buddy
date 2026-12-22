/// @file
#include "screen_spool_od3d.hpp"

#include "confirm_od3d.hpp"
#include "menu_od3d.hpp"
#include "op_status_gui_od3d.hpp"
#include "page_mmu_speed_od3d.hpp" // measure::note_columns
#include "print_info_od3d.hpp"
#include "value_editor_od3d.hpp"

#include <algorithm>
#include <cmath>
#include <config_store/store_instance.hpp>
#include <cstdio>
#include <cstring>
#include <feature/od3d/e_jump_od3d.hpp>
#include <feature/od3d/filament_memory_od3d.hpp>
#include <feature/od3d/load_cancel_od3d.hpp>
#include <feature/od3d/pa_od3d.hpp>
#include <feature/od3d/spool_calib_od3d.hpp>
#include <feature/od3d/spool_usage_od3d.hpp>
#include <feature/od3d/tip_od3d.hpp>
#include <filament.hpp>
#include <filament_list.hpp>
#include <gui/dialogs/dialog_menu_virtual.hpp>
#include <i18n.h>
#include <img_resources.hpp>
#include <iterator>
#include <optional>
#include <WindowMenuItems.hpp>

namespace od3d {

namespace {

    using atelier::Op;

    /// État de l'assistant : il survit à l'écran, que l'écran de progression remplace pendant M705 et M704
    struct Wizard {
        uint8_t slot = 0;
        SpoolChange mode = SpoolChange::change;
        uint8_t step = 1; ///< 1 retirer, 2 insérer, 3 choisir
        FilamentType before {}; ///< la bobine de l'emplacement à l'ouverture
        uint8_t material = 0; ///< index dans material_names, ou kept_material
        FilamentType other {}; ///< MMU-4 : la matière de la case « Autre » (liste de Prusa), celle de la bobine à l'ouverture
        bool material_touched = false; ///< MMU-23 : une case de matière a été touchée ; avant, la bobine garde la sienne
        int8_t paint = -1; ///< index dans atelier::paints, -1 = couleur du préréglage, ou kept_paint
        uint16_t net_g = 1000; ///< poids net de la bobine neuve (F13)
        /// Un filament allait jusqu'à la tête : déchargé d'abord (M702), le préchargement (M704) part à la fin
        bool unload_first = false;
        uint8_t unloaded_slot = 0; ///< l'emplacement du déchargement, tel que l'écran de progression l'a pris
        bool shown_in_nozzle = false; ///< MMU-9 : l'étape 1 dit « encore dans la buse » (still_in_nozzle)
        bool finished = false; ///< « Terminé » : une bobine posée ensuite dans un emplacement vide propose les mêmes choix
    };
    Wizard wizard;

    using change_spool::kept_material;
    using change_spool::material_names;
    constexpr int8_t kept_paint = -2; ///< teinte hors de la liste : gardée, comme kept_material

    constexpr PresetFilamentType material_types[] = { // ceux de material_names
        PresetFilamentType::PLA, PresetFilamentType::PETG, PresetFilamentType::ASA,
        PresetFilamentType::PC, PresetFilamentType::FLEX, PresetFilamentType::PVB
    };
    static_assert(std::size(material_types) == std::size(material_names));

    // Poids neuf (F13) : 250 g à 2 kg, puis « Autre » (valeur libre), sur toute la largeur
    constexpr uint8_t weight_count = spool_usage::net_presets.size() + 1;
    constexpr const char *weight_labels[] = { "250 g", "500 g", "750 g", "1 kg", "2 kg" };
    static_assert(std::size(weight_labels) == spool_usage::net_presets.size());
    static_assert(kept_material + 1 == ChangeSpoolModel::materials && weight_count == ChangeSpoolModel::weights);
    static_assert(atelier::paints.size() == ChangeSpoolModel::paints);

    using Tag = ChangeSpoolModel::Tag;

    /// Le poids est-il l'un des choix fixes ? son rang, sinon le bouton « Autre »
    uint8_t weight_index(uint16_t net_g) {
        for (uint8_t i = 0; i < spool_usage::net_presets.size(); ++i) {
            if (spool_usage::net_presets[i] == net_g) {
                return i;
            }
        }
        return weight_count - 1;
    }

    /// La matière de l'étape 3, sans la teinte choisie (MMU-4 : une matière ou une teinte hors des listes était remplacée
    /// par du PLA sans couleur). MMU-23 : tant qu'aucune matière n'est touchée, celle de la bobine, même nommée comme une
    /// de la liste (un filament reçu par M865 garde ses températures)
    FilamentType chosen_material() {
        if (!wizard.material_touched && wizard.before) {
            return wizard.before;
        }
        if (wizard.material == kept_material) {
            return wizard.other ? wizard.other : FilamentType(material_types[0]);
        }
        return FilamentType(material_types[wizard.material]);
    }

    /// MMU-4 : la case « Autre » : la liste des filaments de Prusa (visibles, comme « Précharger tout »), « Mes filaments »
    /// compris ; rien si on en sort sans choisir
    std::optional<FilamentType> pick_other_material() {
        FilamentList list;
        generate_filament_list(list, { .visible_only = true, .visible_first = true });
        const auto at = std::find(list.begin(), list.end(), chosen_material());
        const dialog_menu_virtual::Config config {
            .title = _("Filament"),
            .item_count = int(list.size()) + 1, // + Retour
            .focused_item = at != list.end() ? int(at - list.begin()) + 1 : -1,
            .setup_f = [&list](int index, dialog_menu_virtual::ItemVariant &variant) {
                if (index == 0) {
                    variant.emplace<MI_RETURN>();
                    return;
                }
                auto &item = variant.emplace<dialog_menu_virtual::MenuItem>();
                item.SetLabel(string_view_utf8::MakeCPUFLASH("%s").formatted(item.params, list[index - 1].parameters().name.data()));
            },
        };
        if (const auto result = dialog_menu_virtual::execute(config); result && *result > 0) {
            return list[*result - 1];
        }
        return std::nullopt;
    }

    /// Avec la teinte choisie
    FilamentTypeParameters chosen_params() {
        FilamentTypeParameters params = chosen_material().parameters();
        params.color = wizard.paint == kept_paint ? wizard.before.parameters().color
            : wizard.paint >= 0                   ? OptionalColor(atelier::paints[wizard.paint].color)
                                                  : OptionalColor(std::nullopt);
        return params;
    }

    /// Le bouton principal : les étapes 1 et 2 passent par le MMU ; aucune pendant une impression (UI-33 : l'étape 3
    /// efface les mesures de la bobine et change sa matière)
    bool primary_allowed() {
        if (wizard.step == 3) {
            // Ni pendant une opération : la fin d'un chargement réécrit l'ancienne matière (audit du 22/12, n° 22)
            return atelier::can_run() && !op_status::now().active;
        }
        // MMU-8 : rien tant qu'une opération est active ou demandée (un 2e toucher enverrait un 2e M704 ou M702) ; MMU-1 :
        // ni pendant l'assistant de calibration, ni derrière un G-code
        return atelier::machine_free() && !op_status::now().active && atelier::mmu_active();
    }

    const char *primary_why() {
        return !atelier::can_run() ? ui::why::printing : wizard.step == 3 || atelier::mmu_active() ? ui::why::busy
                                                                                                   : ui::why::mmu;
    }

    /// MMU-9 : étape 1, la bobine à retirer va encore jusqu'à la buse (déchargement annulé ou raté) : on ne peut pas la
    /// tirer par l'entrée du MMU. Pas pendant le déchargement : la consigne d'après reste lisible
    bool still_in_nozzle() {
        return wizard.step == 1 && !op_status::now().active && atelier::filament_in_nozzle() && filament_memory::loaded_slot().value_or(wizard.slot) == wizard.slot;
    }

    /// Retour du 16/12 (« il faut désactiver le fait qu'il faille obligatoirement pas de filament dans la buse ») : le MMU
    /// refuse de bouger son sélecteur si un filament va jusqu'à la tête (E32773 FILAMENT_ALREADY_LOADED, Prusa grise
    /// « Précharger »). Au lieu de griser « Insérer une bobine », on décharge d'abord la bobine de la buse (M702 W2), puis
    /// on précharge (continue_after_unload)
    void start_insert() {
        wizard.step = 2;
        if (atelier::filament_in_nozzle()) {
            wizard.unloaded_slot = filament_memory::loaded_slot().value_or(wizard.slot);
            wizard.unload_first = atelier::run(Op::unload, wizard.unloaded_slot);
            return;
        }
        wizard.unload_first = false;
        atelier::run(Op::preload, wizard.slot); // le MMU attend le filament et l'arrête au FINDA
    }

    /// Le déchargement d'abord est fini (machine de Prusa refermée, plus rien au capteur de la tête) : le préchargement.
    /// Pas avant : la demande de l'atelier nomme l'opération du bandeau et ce que permet « Annuler ». Un déchargement qui
    /// échoue laisse le filament au capteur : rien ne part, « Précharger » le relance. Rend vrai si l'étape change
    bool continue_after_unload() {
        if (!wizard.unload_first || !atelier::request_served(Op::unload, wizard.unloaded_slot) || op_status::now().active || atelier::filament_in_nozzle() || !atelier::machine_free()) {
            return false;
        }
        wizard.unload_first = false;
        atelier::run(Op::preload, wizard.slot);
        return true;
    }

    /// « Précharger » a rentré le filament (MMU-5 : annulé ou raté, l'assistant reste à l'étape 2, « Précharger » recommence)
    bool inserted() {
        return wizard.step == 2 && atelier::request_served(Op::preload, wizard.slot) && load_cancel::instance.preloaded();
    }

} // namespace

void open_change_spool(uint8_t slot, SpoolChange mode) {
    const FilamentType type = FilamentType::for_tool(VirtualToolIndex::from_raw(slot));
    // Poids proposé : celui de la bobine suivie, sinon 1 kg
    const spool_usage::Record usage = spool_usage::record(slot);
    uint16_t net_g = spool_usage::is_tracked(usage) ? usage.net_g : 1000;
    const FilamentTypeParameters params = type.parameters();
    int8_t paint = int8_t(atelier::paint_index(type));
    if (type && params.color.has_value() && paint < 0) {
        paint = kept_paint;
    }
    uint8_t material = change_spool::material_index(type ? params.name.data() : "");
    if (!type && wizard.finished) {
        // Emplacement vide : la matière, la couleur et le poids de la dernière bobine posée, au lieu de « PLA » sans couleur.
        // « Autre » n'est pas repris : ce filament peut avoir changé depuis
        material = wizard.material < kept_material ? wizard.material : 0;
        paint = std::max<int8_t>(wizard.paint, -1);
        net_g = wizard.net_g;
    }
    wizard = { .slot = slot, .mode = mode, .step = 3, .before = type, .material = material, .other = material == kept_material ? type : FilamentType {}, .paint = paint, .net_g = net_g };
    open_screen<ScreenChangeSpool>();
    switch (mode) {
    case SpoolChange::change:
        wizard.step = 1;
        // Le filament sort par l'arrière, côté bobine (retour de l'utilisateur, 21/11 : l'éjection M705 le poussait
        // toujours vers l'avant). Chargé dans la buse : on le décharge jusqu'au MMU, galet libéré ; sinon il y est
        // déjà, et on le tire à la main par l'entrée de l'emplacement.
        if (Slot::read(slot).loaded) {
            atelier::run(Op::unload, slot);
        }
        break;
    case SpoolChange::insert:
        start_insert();
        break;
    case SpoolChange::material:
        break;
    }
}

void open_spool_usage(uint8_t slot) {
    Screens::Access()->Open(ScreenFactory::ScreenWithArg<ScreenSpoolUsage>(slot));
}

// ---- Assistant ----

ScreenChangeSpool::ScreenChangeSpool()
    : ScreenChangeSpool(std::make_index_sequence<ChangeSpoolModel::tag_count>()) {}

template <size_t... I>
ScreenChangeSpool::ScreenChangeSpool(std::index_sequence<I...>)
    : ui::PageScreen(true, ui::paint<ChangeSpoolModel, draw_change_spool>, &model, &model.chrome, style::page_area)
    , header(this,
          _("Slot %i").formatted(header_params, wizard.slot + 1),
          true)
    , zones { ui::Zone(this, change_spool::target(I), I)... }
    , tabs(this, section_tab()) { // O1 : l'onglet d'où l'on vient (Atelier, ou Accueil depuis une bobine de l'accueil)
    ClrMenuTimeoutClose(); // l'assistant attend l'utilisateur, pas un délai
    for (uint8_t i = 0; i < kept_material; ++i) {
        model.material[i] = ui::raw(material_names[i]);
    }
    for (uint8_t i = 0; i < ChangeSpoolModel::paints; ++i) {
        model.paint[i] = spool::Look { atelier::paints[i].color, 100 };
    }
    for (uint8_t i = 0; i < ChangeSpoolModel::weights; ++i) {
        model.weight[i] = ui::raw(i < std::size(weight_labels) ? weight_labels[i] : other_weight.data());
    }
    model.slot = wizard.slot;
    continue_after_unload();
    // L'écran de progression a montré le préchargement pendant que l'assistant était fermé : étape 3
    if (inserted()) {
        wizard.step = 3;
    }
    layout();
}

void ScreenChangeSpool::layout(bool refocus) {
    static constexpr const char *labels[] = { N_("1 · Remove"), N_("2 · Insert"), N_("3 · Choose") };
    using Mark = ui::StepSpec::Mark;
    for (uint8_t i = 0; i < 3; ++i) {
        // Étapes sautées éteintes (« Matière et couleur » seule : 1 et 2 ; emplacement vide : rien à retirer)
        const uint8_t step = i + 1;
        const bool skipped = (wizard.mode == SpoolChange::material && step < 3) || (wizard.mode == SpoolChange::insert && step == 1);
        model.steps[i] = { ui::tr(labels[i]), step == wizard.step ? Mark::current : skipped ? Mark::skipped
                                                     : step < wizard.step                    ? Mark::done
                                                                                             : Mark::todo };
    }
    const bool choose = wizard.step == 3;
    model.step = wizard.step;
    for (uint8_t i = Tag::tag_material0; i < Tag::tag_primary; ++i) {
        zones[i].set_visible(choose);
        zones[i].enable(choose);
    }
    // Étape 3 : les choix courants ; « Autre » montre la valeur libre choisie (MMU-4 : la matière hors de la liste)
    model.material_chosen = wizard.material;
    if (wizard.material == kept_material && wizard.other) {
        strlcpy(other_material.data(), wizard.other.parameters().name.data(), other_material.size());
    } else {
        _("Other").copyToRAM(other_material.data(), other_material.size());
    }
    model.material[kept_material] = ui::raw(other_material.data());
    model.paint_chosen = wizard.paint;
    if (wizard.paint >= 0) {
        atelier::paint_name(paint_text, wizard.paint);
        model.paint_name = ui::raw(paint_text.data());
    } else {
        model.paint_name = ui::tr(wizard.paint == kept_paint ? N_("Color of the spool kept") : N_("No color chosen"));
    }
    model.weight_chosen = weight_index(wizard.net_g);
    if (model.weight_chosen == weight_count - 1) {
        spool_usage::format_weight(other_weight.data(), other_weight.size(), wizard.net_g);
    } else {
        _("Other").copyToRAM(other_weight.data(), other_weight.size());
    }

    // 17/12 : une bobine posée n'est pas toujours pleine, et la règle des bobines compte sur son reste. MMU-12 : de même
    // quand le suivi commence par « Matière et couleur »
    model.partial = choose && (wizard.mode != SpoolChange::material || !spool_usage::is_tracked(spool_usage::record(wizard.slot)));
    zones[Tag::tag_partial].set_visible(model.partial);
    zones[Tag::tag_primary].move(change_spool::target(Tag::tag_primary, model.partial));
    zones[Tag::tag_cancel].move(change_spool::target(Tag::tag_cancel, model.partial));

    const bool primary_on = primary_allowed();
    model.waiting = wizard.step == 2 && !wizard.unload_first && op_status::now().active;
    wizard.shown_in_nozzle = still_in_nozzle(); // toujours relu : la boucle compare (MMU-9)
    StringViewUtf8Parameters<4> params;
    switch (wizard.step) {
    case 1:
        // Étape 1 : la bobine de l'emplacement sort ; étape 2 : une bobine neuve entre
        model.picture = Slot::read(wizard.slot).look;
        _("Remove the spool from slot %d").formatted(params, wizard.slot + 1).copyToRAM(model.title);
        if (wizard.shown_in_nozzle) {
            _("Filament %d is still in the nozzle: unload it first.").formatted(params, wizard.slot + 1).copyToRAM(model.text);
            model.primary = ui::tr(N_("Unload"));
        } else {
            _("Pull the filament out of input %d at the back of the MMU, remove the spool, then press.").formatted(params, wizard.slot + 1).copyToRAM(model.text);
            model.primary = ui::tr(N_("It's done"));
        }
        break;
    case 2:
        model.picture = spool::Look { spool::default_color("PLA"), 100 };
        _("Insert the new spool").copyToRAM(model.title);
        if (wizard.unload_first) {
            // Rien n'attrape le filament tant que la buse se vide (audit du 22/12, n° 82)
            StringViewUtf8Parameters<8> both;
            _("Spool %d is unloaded first. Then push the filament into input %d.").formatted(both, wizard.unloaded_slot + 1, wizard.slot + 1).copyToRAM(model.text);
        } else {
            _("Push the filament into input %d: the MMU grabs it by itself.").formatted(params, wizard.slot + 1).copyToRAM(model.text);
        }
        model.primary = ui::tr(model.waiting ? N_("Waiting for the filament") : N_("Preload"));
        break;
    default: {
        char name[24];
        const FilamentTypeParameters chosen = chosen_params();
        if (wizard.paint >= 0) {
            StringViewUtf8Parameters<filament_name_buffer_size + 2> args;
            _(atelier::paints[wizard.paint].name).formatted(args, chosen.name.data()).copyToRAM(name, sizeof(name));
        } else {
            strlcpy(name, chosen.name.data(), sizeof(name));
        }
        if (model.partial) {
            strlcpy(done_name.data(), name, done_name.size()); // le poids choisi est écrit juste au-dessus
        } else {
            char weight_text[12];
            spool_usage::format_weight(weight_text, sizeof(weight_text), wizard.net_g);
            snprintf(done_name.data(), done_name.size(), "%s · %s", name, weight_text);
        }
        StringViewUtf8Parameters<36> done_params;
        _("Done · %s").formatted(done_params, done_name.data()).copyToRAM(primary_text);
        model.primary = ui::raw(primary_text.data());
        // La bobine de la couleur choisie (ou de la matière) devant le texte (SPEC_G.md §3.6)
        model.done = spool::Look { chosen.color.has_value() ? *chosen.color : spool::default_color(chosen.name.data()), 100 };
        break;
    }
    }
    text::wrap(model.text.data(), change_spool::text_chars);
    model.primary_enabled = primary_on;
    zones[Tag::tag_primary].enable(primary_on, primary_why());
    zones[Tag::tag_partial].enable(model.partial && primary_on, primary_why());
    mark(style::page_area);

    // Focus de départ (SPEC_G.md) : le bouton principal, ou la matière choisie à l'étape 3 (« Autre » compris, MMU-4).
    // NAV-12 : pas après un choix de l'étape 3 : touché, il ne déplace pas le repère de la molette ; cliqué, il l'a déjà
    if (!refocus) {
        return;
    }
    zones[choose ? Tag::tag_material0 + wizard.material : primary_on ? Tag::tag_primary
                                                                    : Tag::tag_cancel]
        .SetFocus();
}

void ScreenChangeSpool::finish(bool partial) {
    float remaining_g = wizard.net_g;
    if (partial) {
        const NumericInputConfig config = {
            .max_value = float(wizard.net_g),
            .step = 10,
        };
        const auto v = ValueEditor::exec(_("Remaining"), float(wizard.net_g / 20 * 10), config, nullptr, "g"); // la moitié : une entamée n'est pas pleine
        if (!v) {
            return; // fermé sans OK : rien n'est enregistré, le choix reste ouvert
        }
        remaining_g = *v;
    }
    // UI-33 : écran, ou éditeur, ouvert avant le départ d'une impression ; la bobine en cours garde ses mesures
    if (!primary_allowed()) {
        show_notice(_(primary_why()), true);
        return;
    }
    const VirtualToolIndex tool = VirtualToolIndex::from_raw(wizard.slot);
    // F4, F5, F6, M2000 : PA, débit maximal, température minimale et saut de l'extrudeur appartiennent à la bobine.
    // Bobine neuve : effacés ; « Matière et couleur » seul : effacés si la matière change (la couleur ne les change pas)
    const FilamentTypeParameters chosen = chosen_params();
    if (wizard.mode != SpoolChange::material || !wizard.before || strcmp(wizard.before.parameters().name.data(), chosen.name.data()) != 0) {
        pa::clear(wizard.slot);
        calib::clear(wizard.slot);
        e_jump::clear(wizard.slot);
        tip::clear(wizard.slot); // MMU-10
    }
    // Comme le menu Prusa « Changer tous les filaments » : préréglage + couleur = filament ad hoc de l'emplacement
    FilamentType type = chosen_material();
    if (chosen.color != type.parameters().color) {
        type = FilamentType::pending_adhoc;
        type.set_parameters(chosen);
    }
    config_store().set_filament_type(tool, type);
    // F13 : bobine neuve = compteur remis à zéro, reste = poids neuf ; « Matière et couleur » seul garde le reste
    // (au plus le nouveau poids net)
    if (wizard.mode == SpoolChange::material) {
        spool_usage::set_net(wizard.slot, wizard.net_g);
    } else {
        spool_usage::new_spool(wizard.slot, wizard.net_g);
    }
    if (partial) {
        spool_usage::set_remaining(wizard.slot, remaining_g);
    }
    wizard.finished = true;
    close_screen();
}

void ScreenChangeSpool::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        if (continue_after_unload()) {
            layout();
        } else if (inserted()) {
            wizard.step = 3;
            layout();
        } else if (still_in_nozzle() != wizard.shown_in_nozzle) {
            layout(); // MMU-9 : le déchargement a fini, ou a échoué
        } else {
            // Le MMU peut redémarrer, une impression partir, l'attente du filament commencer ou finir
            const bool waiting = wizard.step == 2 && !wizard.unload_first && op_status::now().active;
            if (primary_allowed() != model.primary_enabled || waiting != model.waiting) {
                layout(false);
            }
            zones[Tag::tag_primary].enable(model.primary_enabled, primary_why()); // la raison peut changer sans que l'état change
            zones[Tag::tag_partial].enable(model.partial && model.primary_enabled, primary_why());
        }
        break;

    case GUI_event_t::CHILD_CLICK: {
        const uint8_t tag = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param));
        if (tag < Tag::tag_paint0) {
            if (const uint8_t i = tag - Tag::tag_material0; i < kept_material) {
                wizard.material = i;
                wizard.material_touched = true;
            } else if (const auto type = pick_other_material()) {
                // RG1-10 : une matière de la liste, aux paramètres du préréglage, s'affiche dans sa propre case
                const uint8_t index = change_spool::material_index(type->parameters().name.data());
                const bool preset = index < kept_material && *type == FilamentType(material_types[index]);
                wizard.material = preset ? index : kept_material;
                wizard.other = preset ? FilamentType {} : *type;
                wizard.material_touched = true;
            }
            layout(false);
        } else if (tag < Tag::tag_weight0) {
            const int8_t paint = tag - Tag::tag_paint0;
            wizard.paint = wizard.paint == paint ? -1 : paint; // un 2e clic revient à la couleur du préréglage
            layout(false);
        } else if (tag < Tag::tag_primary) {
            const uint8_t i = tag - Tag::tag_weight0;
            if (i < spool_usage::net_presets.size()) {
                wizard.net_g = spool_usage::net_presets[i];
            } else {
                // Valeur libre, avec l'éditeur commun
                static constexpr NumericInputConfig config = {
                    .min_value = spool_usage::min_net_g,
                    .max_value = spool_usage::max_net_g,
                    .step = 10,
                };
                if (const auto v = ValueEditor::exec(_("New spool net weight"), wizard.net_g, config, nullptr, "g")) {
                    wizard.net_g = uint16_t(*v);
                }
            }
            layout(false);
        } else if (tag == Tag::tag_cancel) {
            // MMU-5 (STYLE.md §7) : « Annuler » arrête aussi l'opération de l'assistant (le préchargement pousse sans limite)
            const op_status::Sample &s = op_status::now();
            const bool ours = (s.action == op_status::Action::preload || s.action == op_status::Action::unload) && (s.slot == wizard.slot || s.slot == wizard.unloaded_slot);
            if (wizard.step < 3 && s.active && ours) {
                op_status::cancel();
            }
            wizard.unload_first = false; // plus de préchargement lancé seul après le déchargement
            close_screen();
        } else if (tag == Tag::tag_partial) {
            finish(true);
        } else if (tag == Tag::tag_primary) {
            switch (wizard.step) {
            case 1:
                if (still_in_nozzle()) {
                    atelier::run(Op::unload, wizard.slot); // MMU-9
                } else {
                    start_insert();
                }
                layout();
                break;
            case 2:
                start_insert(); // le filament a pu revenir à la tête : déchargé d'abord
                layout();
                break;
            default:
                finish(false);
                break;
            }
        }
        return;
    }

    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

// ---- Utilisation ----

namespace {
    using UsageTag = SpoolUsageModel::Tag;

    /// Valeur d'une ligne : « 1 kg » comme le poids choisi dans l'assistant (pas « 1000 g »)
    void set_grams(std::array<char, 16> &out, float grams) {
        print_info::format_grams(grams, out.data(), out.size());
    }
} // namespace

ScreenSpoolUsage::ScreenSpoolUsage(uint8_t slot)
    : ScreenSpoolUsage(slot, std::make_index_sequence<SpoolUsageModel::tag_count>()) {}

template <size_t... I>
ScreenSpoolUsage::ScreenSpoolUsage(uint8_t slot, std::index_sequence<I...>)
    : ui::PageScreen(true, ui::paint<SpoolUsageModel, draw_spool_usage>, &model, &model.chrome, style::page_area)
    , slot(slot)
    , header(this, _("Slot %i").formatted(title_params, slot + 1), true)
    , zones { ui::Zone(this, spool_usage_page::target(I), I)... }
    , tabs(this, section_tab()) { // O1 : l'onglet d'où l'on vient
    refresh();
    // Focus de départ (SPEC_G.md §3.7) : le reste, à corriger après une pesée
    if (model.enabled[UsageTag::tag_remaining]) {
        zones[UsageTag::tag_remaining].SetFocus();
    } else if (model.enabled[UsageTag::tag_net]) {
        zones[UsageTag::tag_net].SetFocus();
    } else {
        zones[UsageTag::tag_full].SetFocus(); // inactif aussi (étiquette) : le cadre a quand même un élément ciblé
    }
}

void ScreenSpoolUsage::refresh() {
    const auto usage = spool_usage::report(slot);
    const spool_usage::Record rec = spool_usage::record(slot);
    const bool tag = usage && usage->from_tag;
    const bool tracked = usage && !tag;

    // La bobine (remplissage réel : F13 ou étiquette), son reste, sa longueur, son nom
    model.look = Slot::read(slot).look;
    strlcpy(model.weight.data(), "--", model.weight.size());
    model.detail[0] = '\0';
    model.low = usage && usage->low();
    if (usage) {
        set_grams(model.weight, usage->remaining_g);
        if (usage->g_per_mm > 0) {
            snprintf(model.detail.data(), model.detail.size(), "~%d m · %d %%", int(usage->remaining_g / usage->g_per_mm / 1000), usage->fill_percent());
        }
        set_grams(model.values[UsageTag::tag_net], usage->net_g);
        set_grams(model.values[UsageTag::tag_remaining], usage->remaining_g);
    } else {
        strlcpy(model.values[UsageTag::tag_net].data(), "--", model.values[UsageTag::tag_net].size());
        strlcpy(model.values[UsageTag::tag_remaining].data(), "--", model.values[UsageTag::tag_remaining].size());
    }
    atelier::spool_name(model.name, FilamentType::for_tool(VirtualToolIndex::from_raw(slot)));
    if (tag) {
        strlcpy(model.values[UsageTag::tag_alert].data(), "--", model.values[UsageTag::tag_alert].size());
    } else {
        set_grams(model.values[UsageTag::tag_alert], rec.alert_g);
    }
    shown_g = usage ? int(std::lround(usage->remaining_g)) : -1;

    const bool enabled[] = { !tag, tracked, tracked, tracked }; // poids net, reste, alerte, bobine pleine
    for (uint8_t i = 0; i < SpoolUsageModel::tag_count; ++i) {
        model.enabled[i] = enabled[i];
        zones[i].enable(enabled[i], tag ? ui::why::from_tag : ui::why::net_first);
    }

    // Consommations, ou pourquoi il n'y en a pas
    std::array<char, 112> &note = model.note;
    StringViewUtf8Parameters<8> params;
    if (tag) {
        _("Data from the NFC tag (OpenPrintTag).").copyToRAM(note);
    } else if (tracked) {
        _("Used since loaded: %d g").formatted(params, int(std::lround(usage->used_g))).copyToRAM(note);
        size_t len = strlen(note.data());
        if (len + 2 < note.size()) {
            note[len++] = '\n';
            StringViewUtf8Parameters<8> params2;
            _("Last print: %d g").formatted(params2, int(std::lround(usage->last_print_g))).copyToRAM(note.data() + len, note.size() - len);
        }
    } else {
        _("Set the net weight of the spool to start tracking it.").copyToRAM(note);
    }
    text::wrap(note.data(), spool_usage_page::note_chars);

    mark(spool_usage_page::card);
    mark(style::with_ring(spool_usage_page::rows));
    mark(spool_usage_page::note);
}

void ScreenSpoolUsage::edit(uint8_t tag) {
    const spool_usage::Record rec = spool_usage::record(slot);
    const auto usage = spool_usage::report(slot);
    switch (tag) {
    case UsageTag::tag_net: {
        static constexpr NumericInputConfig config = {
            .min_value = spool_usage::min_net_g,
            .max_value = spool_usage::max_net_g,
            .step = 10,
        };
        if (const auto v = ValueEditor::exec(_("Net weight (new)"), spool_usage::is_tracked(rec) ? rec.net_g : 1000, config, nullptr, "g")) {
            spool_usage::set_net(slot, uint16_t(*v));
        }
        break;
    }
    case UsageTag::tag_remaining: {
        if (!usage) {
            return;
        }
        const NumericInputConfig config = {
            .max_value = usage->net_g,
            .step = 10,
        };
        if (const auto v = ValueEditor::exec(_("Remaining"), usage->remaining_g, config, nullptr, "g")) {
            spool_usage::set_remaining(slot, *v);
        }
        break;
    }
    case UsageTag::tag_alert: {
        static constexpr NumericInputConfig config = {
            .max_value = spool_usage::max_alert_g,
            .step = 10,
        };
        if (const auto v = ValueEditor::exec(_("Low-spool alert"), rec.alert_g, config, nullptr, "g")) {
            spool_usage::set_alert(slot, uint16_t(*v));
        }
        break;
    }
    case UsageTag::tag_full:
        if (usage && usage->remaining_g < usage->net_g) {
            // Un toucher à côté perdait le poids suivi, sans retour
            std::array<char, 12> net;
            print_info::format_grams(usage->net_g, net.data(), net.size());
            StringViewUtf8Parameters<12> params;
            if (confirm(_("Set the remaining weight to %s?\nThe weight counted so far is lost.").formatted(params, net.data()), style::Tone::danger)) {
                spool_usage::set_remaining(slot, usage->net_g);
            }
        }
        break;
    default:
        return;
    }
    refresh();
}

void ScreenSpoolUsage::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::CHILD_CLICK:
        edit(static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param)));
        return;
    case GUI_event_t::LOOP:
        // Pendant une impression, le reste baisse : recomposé quand il change d'un gramme
        if (const auto usage = spool_usage::report(slot); usage && int(std::lround(usage->remaining_g)) != shown_g) {
            refresh();
        }
        break;
    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

} // namespace od3d
