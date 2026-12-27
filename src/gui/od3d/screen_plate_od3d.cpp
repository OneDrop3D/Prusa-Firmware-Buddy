/// @file
#include "screen_plate_od3d.hpp"
#include "menu_od3d.hpp"

#include <i18n.h>
#include <img_resources.hpp>

namespace od3d {

namespace {
    constexpr NumericInputConfig temp_config = {
        .min_value = plate::temp_min,
        .max_value = plate::temp_max,
        .unit = Unit::celsius,
    };

    constexpr NumericInputConfig height_config = {
        .min_value = -plate::height_max / 100.f,
        .max_value = plate::height_max / 100.f,
        .step = 0.01f,
        .max_decimal_places = 2,
        .unit = Unit::millimeter,
    };

    uint8_t &field(plate::Temps &t, plate::Id id, plate::Material m) {
        const bool pla = m == plate::Material::pla;
        return id == plate::Id::cryogrip_glacier ? (pla ? t.glacier_pla : t.glacier_petg) : (pla ? t.frostbite_pla : t.frostbite_petg);
    }
} // namespace

string_view_utf8 plate_name(plate::Id id) {
    switch (id) {
    case plate::Id::prusa:
        return _("Prusa satin (original)");
    case plate::Id::prusa_smooth:
        return _("Prusa smooth PEI");
    case plate::Id::prusa_textured:
        return _("Prusa textured");
    case plate::Id::bambu_smooth:
        return _("Bambu smooth PEI");
    case plate::Id::bambu_textured:
        return _("Bambu textured PEI");
    case plate::Id::cryogrip_glacier:
        return string_view_utf8::MakeCPUFLASH("CryoGrip Glacier"); // nom du produit, pas traduit
    case plate::Id::cryogrip_frostbite:
        return string_view_utf8::MakeCPUFLASH("CryoGrip Frostbite");
    case plate::Id::count:
        break;
    }
    return string_view_utf8::MakeNULLSTR();
}

MI_PLATE_SETTINGS::MI_PLATE_SETTINGS()
    : MenuLink(N_("Build plate\nPrusa, Bambu 257 mm, CryoGrip"), &img::heatbed_16x16) {}

void MI_PLATE_SETTINGS::click(IWindowMenu &) {
    open_screen<ScreenPlate>();
}

MI_PLATE::MI_PLATE()
    : MenuItemSelectMenu(_("Plate on the bed\nCold plates: cooler bed")) {
    SetIconId(&img::heatbed_16x16);
    set_current_item(plate::place_in_list(plate::current()));
}

int MI_PLATE::item_count() const {
    return int(plate::Id::count);
}

string_view_utf8 MI_PLATE::build_item_text(int index, StringViewUtf8ParamBase &) const {
    return plate_name(plate::listed[size_t(index)]);
}

bool MI_PLATE::on_item_selected(const OnItemSelectedArgs &args) {
    plate::set_current(plate::listed[size_t(args.new_index)]); // ScreenPlate montre ou cache les températures au LOOP
    return true;
}

MI_PLATE_TEMP::MI_PLATE_TEMP(plate::Material m, const string_view_utf8 &label)
    : WiSpin(0, temp_config, label, &img::heatbed_16x16)
    , material(m) {
    sync(plate::current());
}

void MI_PLATE_TEMP::sync(plate::Id id) {
    set_is_hidden(!plate::cold(id));
    if (plate::cold(id)) {
        plate::Temps t = plate::temps();
        set_value(field(t, id, material));
    }
}

void MI_PLATE_TEMP::OnClick() {
    const plate::Id id = plate::current();
    if (!plate::cold(id)) {
        return;
    }
    plate::Temps t = plate::temps();
    field(t, id, material) = uint8_t(value());
    plate::set_temps(t);
}

// Le lit n'est jamais plus chaud que ce que demande le fichier, sauf tranché pour la plaque « Cold » : c'est cette valeur
MI_PLATE_PLA::MI_PLATE_PLA()
    : MI_PLATE_TEMP(plate::Material::pla, _("PLA bed\nLimit, or exact for a Cold file")) {}

MI_PLATE_PETG::MI_PLATE_PETG()
    : MI_PLATE_TEMP(plate::Material::petg, _("PETG bed\nLimit, or exact for a Cold file")) {}

MI_PLATE_Z::MI_PLATE_Z()
    : WiSpin(plate::first_layer_z(), height_config, _("1st layer height\nMinus: closer, for a coarse grain"), &img::nozzle_16x16) {}

void MI_PLATE_Z::OnClick() {
    plate::set_first_layer_z(value());
}

ScreenPlate::ScreenPlate()
    : BasicScreenMenu(_("Build plate"))
    , shown(plate::current()) {
    lock_while_printing(Item<MI_PLATE>());
}

void ScreenPlate::sync() {
    // Le plateau posé change la consigne des M140/M190 qui suivent : pas pendant une impression (UI-32, revue) ; ses
    // températures restent réglables, comme celle du lit dans « Paramètres »
    lock_while_printing(Item<MI_PLATE>());
    lock_while_printing(Item<MI_PLATE_Z>()); // lue au départ ; pendant l'impression, Live Z
    const plate::Id id = plate::current();
    if (id == shown) {
        return;
    }
    shown = id;
    Item<MI_PLATE_Z>().set_value(plate::first_layer_z());
    Item<MI_PLATE_PLA>().sync(id);
    Item<MI_PLATE_PETG>().sync(id);
}

void ScreenPlate::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP) {
        sync();
    }
    BasicScreenMenu::windowEvent(sender, event, param);
}

} // namespace od3d
