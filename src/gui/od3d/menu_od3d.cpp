/// @file
#include "menu_od3d.hpp"

#include "menu_items_od3d.hpp"

#include "knob_marker_od3d.hpp"
#include "motion_od3d.hpp"
#include "page_screen_od3d.hpp"
#include "screen_files_od3d.hpp"
#include "screen_mmu_od3d.hpp"
#include "screen_printing_od3d.hpp"
#include "text_od3d.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <optional>
#include <span>
#include <gui/menu_item/menu_item_select_menu.hpp>
#include <gui/menu_item/menu_item_toggle_switch.hpp>
#include <i_window_menu_item.hpp>
#include <img_resources.hpp>
#include <language_eeprom.hpp>
#include <marlin_client.hpp>
#include <option/has_mmu2.h>
#include <raii/auto_restore.hpp>
#include <screen_menu_filament.hpp>
#include <screen_menu_filament_mmu.hpp>
#include "screen_settings_od3d.hpp"
#include <translator.hpp>
#include <WindowMenuItems.hpp>

namespace window_menu_item_private {
// Élément ciblé, défini dans i_window_menu_item.cpp (voir draw_row)
extern IWindowMenuItem *focused_menu_item;
} // namespace window_menu_item_private

namespace od3d {

namespace {

    using ListKind = ui::ListItem::Kind;

    /// Accès aux membres protégés d'IWindowMenuItem, pour décrire la ligne au moteur et faire peindre sa valeur sans
    /// toucher à Prusa : un pointeur de membre formé par une classe dérivée vaut pour tout IWindowMenuItem
    struct ItemAccess : IWindowMenuItem {
        static const img::Resource *icon(const IWindowMenuItem &item) {
            return item.*(&ItemAccess::id_icon);
        }
        static Rect16 extension_rect(const IWindowMenuItem &item, Rect16 content) {
            return (item.*(&ItemAccess::getExtensionRect))(content);
        }
        static void print_extension(const IWindowMenuItem &item, Rect16 rect, Color fg, Color bg) {
            (item.*(&ItemAccess::printExtension))(rect, fg, bg, ropfn {});
        }
        /// La fonction de sa classe qui peint sa valeur
        using Print = void (*)(const IWindowMenuItem *, Rect16, Color, Color, ropfn);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpmf-conversions" // extension de GCC : l'adresse de la fonction virtuelle d'un objet
        static Print print_of(const IWindowMenuItem &item) {
            return Print(item.*(&ItemAccess::printExtension));
        }
        static inline const Print chevron = Print(&ItemAccess::printExtension);
#pragma GCC diagnostic pop
    };

    /// Les textes qu'un élément de Prusa voulait peindre dans sa police (un nombre et son unité, un choix et son « > »),
    /// relevés par render_text_hook et peints dans la nôtre, calés à droite
    struct ValueText {
        struct Piece {
            std::array<char, 40> chars {};
            int16_t left = 0;
        };
        std::array<Piece, 2> pieces {};
        uint8_t count = 0;
        Rect16 rect;
        Color fg, bg;
        bool off = false; ///< la ligne est éteinte : sa valeur aussi, chevron compris
    };
    ValueText *taken = nullptr; ///< pendant print_value() seulement

    bool take_text(Rect16 rc, const string_view_utf8 &text, Font, Color, Color fg, padding_ui8_t, text_flags, bool) {
        if (text.isNULLSTR() || taken->count == taken->pieces.size()) {
            return true; // sans texte : une pastille de couleur, que l'élément a déjà peinte
        }
        taken->rect += rc; // le reste de la place (pastille, flèche) n'est pas à nous
        taken->fg = taken->count ? taken->fg : fg; // le nombre d'abord : son unité prend sa couleur
        ValueText::Piece &p = taken->pieces[taken->count++];
        text.copyToRAM(p.chars.data(), p.chars.size());
        p.left = rc.Left();
        return true;
    }

    void paint_value(ui::Canvas &c, const void *model) {
        const ValueText &v = *static_cast<const ValueText *>(model);
        c.fill(v.rect, v.bg);
        Rect16 r = v.rect;
        const bool swapped = v.count == 2 && v.pieces[0].left > v.pieces[1].left; // « > » se peint avant son texte
        for (uint8_t i = 0; i < v.count; ++i) {
            const char *const s = v.pieces[(i == 0) != swapped ? v.count - 1 : 0].chars.data(); // du plus à droite au plus à gauche
            int16_t w = int16_t(text::width(s));
            if (std::string_view(s) == ">") {
                w = ui::accessory_w(ui::Accessory::chevron);
                ui::accessory(c, point_i16_t { int16_t(r.Left() + r.Width() - w), int16_t(r.Top() + r.Height() / 2) }, ui::Accessory::chevron, ui::State { .disabled = v.off });
            } else {
                ui::label(c, r, ui::raw(s), style::font_body, v.off ? style::text_faint : v.fg, Align_t::RightCenter());
            }
            r = layout::before(r, w, std::string_view(s) == ">" ? style::pad_s : text::width(" ")); // « 215 °C » : l'espace des textes d'une pièce
        }
    }

    struct SwitchAccess : WI_ICON_SWITCH_OFF_ON_t {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpmf-conversions"
        static inline const ItemAccess::Print print = ItemAccess::Print(&SwitchAccess::printExtension);
#pragma GCC diagnostic pop
    };

    struct TristateAccess : MenuItemToggleSwitch {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpmf-conversions"
        static inline const ItemAccess::Print print = ItemAccess::Print(&TristateAccess::printExtension);
#pragma GCC diagnostic pop
    };

    struct LambdaAccess : WI_LAMBDA_LABEL_t {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpmf-conversions"
        static inline const ItemAccess::Print print = ItemAccess::Print(&LambdaAccess::printExtension);
#pragma GCC diagnostic pop
        static int16_t width(const IWindowMenuItem &item) {
            std::array<char, GuiDefaults::infoDefaultLen> s {};
            (static_cast<const WI_LAMBDA_LABEL_t &>(item).*(&LambdaAccess::printAs))(s);
            return int16_t(text::width(s.data()));
        }
    };

    struct SelectAccess : MenuItemSelectMenu {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpmf-conversions"
        static inline const ItemAccess::Print print = ItemAccess::Print(&SelectAccess::printExtension);
#pragma GCC diagnostic pop
        /// Le choix en place et son chevron ; -1 : pas de choix, une flèche seule
        static int16_t width(const IWindowMenuItem &item) {
            const auto &select = static_cast<const MenuItemSelectMenu &>(item);
            if (select.current_item() < 0) {
                return -1;
            }
            std::array<char, 40> s {};
            StringViewUtf8Parameters<sizeof(s)> params;
            select.build_item_text(select.current_item(), params).copyToRAM(s);
            return int16_t(text::width(s.data()) + style::pad_s + ui::accessory_w(ui::Accessory::chevron));
        }
    };

    /// La largeur de la valeur d'une ligne, à cet instant ; -1 : autre chose qu'un texte. Prusa garde 22 lettres à chaque texte
    /// et 11 points par lettre d'un choix : l'explication, à gauche, finissait par « ... » à côté d'un grand vide
    int16_t text_w(const IWindowMenuItem &item) {
        const ItemAccess::Print print = ItemAccess::print_of(item);
        return print == LambdaAccess::print ? LambdaAccess::width(item) : print == SelectAccess::print ? SelectAccess::width(item)
                                                                                                       : int16_t(-1);
    }

    /// La valeur que le moteur sait peindre lui-même, dans le flux de la liste : le chevron et l'interrupteur, presque toutes
    /// les lignes ; none : pas de valeur, ou une valeur que l'élément de Prusa peint par-dessus (texte, choix)
    ui::Accessory accessory_of(const IWindowMenuItem &item) {
        const ItemAccess::Print print = ItemAccess::print_of(item);
        return print == ItemAccess::chevron                                    ? ui::Accessory::chevron
            : print != SwitchAccess::print                                     ? ui::Accessory::none
            : static_cast<const WI_ICON_SWITCH_OFF_ON_t &>(item).shown_value() ? ui::Accessory::toggle_on
                                                                               : ui::Accessory::toggle_off;
    }

    /// Couleur de la tuile d'après la famille de l'icône (SPEC_G.md §1.1)
    Color tile_color(const img::Resource *icon) {
        static constexpr const img::Resource *heat[] = { &img::temperature_16x16, &img::heatbed_16x16, &img::preheat_white_16x16, &img::nozzle_16x16, &img::fan_16x16, &img::turbine_16x16, &img::enclosure_16x16 };
        static constexpr const img::Resource *filament[] = { &img::spool_16x16, &img::finda_16x16, &img::filament_sensor_17x16, &img::user_filament_16x16, &img::cutter_16x16 };
        static constexpr const img::Resource *network[] = { &img::wifi_16x16, &img::lan_16x16, &img::connect_16x16 };
        static constexpr const img::Resource *motion[] = { &img::calibrate_white_16x16, &img::selftest_16x16, &img::wizard_16x16, &img::z_axis_16x16, &img::move_16x16, &img::speed_16x16, &img::power_16x16, &img::belt_16x16, &img::width_16x16 };
        const auto in = [icon](const auto &family) { return std::find(std::begin(family), std::end(family), icon) != std::end(family); };
        return in(heat) ? style::tile_heat : in(filament) ? style::tile_filament
            : in(network)                                 ? style::tile_network
            : in(motion)                                  ? style::tile_motion
                                                          : style::tile;
    }

    // style-debut: valeur d'un élément de Prusa : il la peint lui-même (WiSpin, interrupteur, choix, chevron), par-dessus la ligne que le flux vient de poser

    /// Sa place dans la ligne row : à droite, à pad du bord, au moins 8 caractères laissés au libellé ; vide si l'élément
    /// n'en montre pas ; w : text_w
    Rect16 value_rect(const IWindowMenuItem &item, Rect16 row, int16_t w) {
        const int16_t label_x = row.Left() + layout::text_indent; // comme ui::row
        const Rect16 content(label_x, row.Top() + style::ring, row.Left() + row.Width() - style::pad - label_x, row.Height() - 2 * style::ring);
        Rect16 ext = w < 0 ? ItemAccess::extension_rect(item, content) : layout::right(content, w);
        if (w < 0 && ext.Width() > 0 && accessory_of(item) == ui::Accessory::none && ItemAccess::print_of(item) != TristateAccess::print) {
            // Un texte, mesuré par Prusa dans sa police (9 points par lettre) : plus large dans la nôtre (« 0 », « 45 °C », « 100 % »)
            const int16_t more = ext.Width() / 8 + style::gap;
            ext = Rect16(int16_t(ext.Left() - more), ext.Top(), uint16_t(ext.Width() + more), ext.Height());
        }
        const int16_t min_left = content.Left() + 8 * style::char_w(style::font_body);
        if (ext.Left() < min_left) {
            ext = Rect16::fromLTRB(min_left, ext.Top(), content.Left() + content.Width(), ext.Top() + ext.Height());
        }
        return ext.Width() > 0 && (item.IsEnabled() || item.DoesShowDisabledExtension()) ? ext : Rect16();
    }

    /// La place d'une valeur que l'élément de Prusa peint lui-même ; vide si le moteur la peint, ou sans valeur
    Rect16 direct_value(const IWindowMenuItem &item, Rect16 row, int16_t w) {
        return accessory_of(item) == ui::Accessory::none ? value_rect(item, row, w) : Rect16();
    }

    /// La ligne que la molette éclaire : seulement quand on s'en sert, comme sur nos pages (knob_marker_od3d.hpp)
    bool knob_on(const IWindowMenuItem &item) {
        return item.is_focused() && (item.is_edited() || !knob_marker::hidden());
    }

    /// La valeur, sur le fond de sa ligne tel que ui::row l'a peint (réglée : choice ; ciblée : éclaircie)
    void print_value(const IWindowMenuItem &item, Rect16 rect, bool pressed) {
        const Color bg = item.is_edited() ? style::choice : ui::skin(ui::Look::card, ui::State { .focused = knob_on(item) || pressed }, ui::Ground::page).fill;
        // Les valeurs Prusa prennent leur couleur « ciblée » (gris foncé) pour un fond blanc : sur nos lignes sombres, on
        // les dessine comme non ciblées (la valeur en cours d'édition garde la sienne)
        AutoRestore unfocus(window_menu_item_private::focused_menu_item, static_cast<IWindowMenuItem *>(nullptr), !item.is_edited());
        const Color fg = item.IsEnabled() ? style::text_muted : style::text_faint;
        ValueText value { .rect = Rect16(), .fg = fg, .bg = bg, .off = !item.IsEnabled() };
        taken = &value;
        {
            AutoRestore hook(render_text_hook, &take_text);
            ItemAccess::print_extension(item, rect, fg, bg);
        }
        if (value.count) {
            value.rect = value.rect.Intersection(rect);
            ui::render(value.rect, paint_value, &value, ui::screen_sink);
        }
    }

    // style-fin

    /// Ce que la liste montre à ce dessin, sur la pile : ui::list le lit place par place (rien n'est copié des lignes)
    struct ListView {
        IWindowMenu *menu;
        Rect16 rect;
        int16_t pitch;
        int first; ///< index de la ligne du haut
        int count; ///< lignes entières
        IWindowMenuItem *next; ///< la ligne coupée en bas, s'il y en a une
        int selected; ///< MenuListBase::selected
        int pressed; ///< ligne sous le doigt, éclairée ; -1 : aucune
        bool icons; ///< au moins la moitié des lignes ont leur icône ; sinon aucune
        bool partial; ///< une liste virtuelle : ses lignes hors de l'écran n'existent pas
        std::span<char> text; ///< le libellé d'une ligne éteinte avec sa raison, refait à chaque place
        const int16_t *text_w; ///< text_w de chaque ligne entière
    };

    IWindowMenuItem *item_of(const ListView &v, int place) {
        return place < v.count ? v.menu->item_at(v.first + place) : v.next;
    }

    /// La ligne prise de « Ordre des filaments » (screen_filaments_reorder.cpp), la seule d'une liste virtuelle à porter cette icône
    bool is_taken(const ListView &v, const img::Resource *icon) {
        return v.partial && icon == &img::move_16x16;
    }

    /// Une ligne éclairée : sous la molette, sous le doigt, ou prise (au doigt, le repère de la molette est éteint)
    bool is_lit(const ListView &v, const IWindowMenuItem &item, int place) {
        return knob_on(item) || place == v.pressed || is_taken(v, ItemAccess::icon(item));
    }

    bool section_at(IWindowMenu &menu, int index) {
        const IWindowMenuItem *i = index >= 0 && index < menu.item_count() ? menu.item_at(index) : nullptr;
        return i && MI_SECTION_BASE::is_section(*i);
    }

    /// REGL-15 : lignes éteintes par enable_or_say (adresses, jamais lues) et leur raison ; les autres disent ui::why::other.
    /// Oubliées à chaque nouvelle liste (BindContainer) : une ligne détruite ne prête pas sa raison à une autre à la même
    /// adresse ; celles de la liste reviennent à leur LOOP
    struct Locked {
        const IWindowMenuItem *item = nullptr;
        const char *why = nullptr;
    };
    std::array<Locked, 16> locked {};
    uint8_t next_locked = 0;

    /// Une ligne éteinte montre sa raison à la place de l'explication, sans attendre qu'on la touche ; faux sans raison donnée
    bool label_with_reason(const IWindowMenuItem &item, std::span<char> out) {
        const auto lock = std::ranges::find(locked, &item, &Locked::item);
        if (item.IsEnabled() || lock == locked.end()) {
            return false;
        }
        item.GetLabel().copyToRAM(out.data(), out.size());
        const size_t title = strcspn(out.data(), "\n");
        if (title + 2 >= out.size()) {
            return false;
        }
        out[title] = '\n';
        char *const reason = &out[title + 1];
        ui::copy_tr({ reason, out.size() - title - 1 }, lock->why);
        std::replace(reason, reason + strlen(reason), '\n', ' '); // écrite sur deux lignes pour l'en-tête
        return true;
    }

    /// La place place telle que ui::list la dessine : titre de section, note, ou ligne (une carte par groupe de lignes :
    /// coins du haut après un titre, coins du bas avant un titre et sur la dernière ligne, sauf si la ligne coupée la
    /// prolonge)
    void describe(const void *ctx, uint8_t place, ui::ListItem &out) {
        const ListView &v = *static_cast<const ListView *>(ctx);
        const IWindowMenuItem *item = item_of(v, place);
        if (!item) {
            return;
        }
        const img::Resource *icon = ItemAccess::icon(*item);
        if (MI_SECTION_BASE::is_section(*item)) {
            out.kind = icon ? ListKind::note : ListKind::section;
            out.row.label = ui::of(item->GetLabel());
            out.row.tone = icon == &img::warning_16x16 ? style::Tone::warning : style::Tone::neutral;
            return;
        }
        if (!icon) {
            icon = v.selected == MenuListBase::no_choice ? &img::settings_16x16 : nullptr; // un choix : le même engrenage à chaque ligne ne disait rien
        } else if (icon == &img::folder_up_16x16) {
            icon = &img::arrow_left_16x16; // « ‹ Retour » : la flèche de l'en-tête
        }
        // Deux lignes décalées par leur icône au milieu des autres : les mots zigzaguaient. Une icône qui dit un état reste
        if (!v.icons && !is_taken(v, icon) && std::ranges::find(img::spinner_16x16_stages, icon) == img::spinner_16x16_stages.end()) {
            icon = nullptr;
        }
        const bool cut = place >= v.count; // sa valeur n'est pas peinte
        const Rect16 value = cut ? Rect16() : value_rect(*item, layout::list_row(v.rect, v.pitch, place), v.text_w[place]);
        const ui::Accessory accessory = value.IsEmpty() ? ui::Accessory::none : accessory_of(*item);
        out.kind = ListKind::row;
        out.row = {
            .icon = icon,
            .tile = tile_color(icon),
            .label = label_with_reason(*item, v.text) ? ui::raw(v.text.data()) : ui::of(item->GetLabel()),
            .accessory = accessory,
            .value_w = accessory == ui::Accessory::none ? uint16_t(value.Width()) : uint16_t(0),
            .edited = item->is_edited(),
            .selected = v.first + place == v.selected,
        };
        out.state = { .focused = is_lit(v, *item, place), .disabled = !item->IsEnabled() };
        const bool opens = place == 0 || section_at(*v.menu, v.first + place - 1);
        const bool closes = (place == v.count - 1 && !v.next) || section_at(*v.menu, v.first + place + 1);
        out.edge = ui::Edge(uint8_t(opens ? ui::Edge::first : ui::Edge::middle) | uint8_t(closes ? ui::Edge::last : ui::Edge::middle));
    }

    /// La liste, recomposée par le moteur : le fond de la page, puis ses places et son curseur
    void paint_list(ui::Canvas &c, const void *spec) {
        c.background(ui::Ground::page);
        ui::list(c, *static_cast<const ui::ListSpec *>(spec));
    }

} // namespace

// ---- En-tête ----

MenuHeader::MenuHeader(window_t *parent, const string_view_utf8 &title, bool has_back, bool compact)
    : header(parent, string_view_utf8::MakeRAM(title_text.data()), has_back, menu_back, compact)
    , back(has_back) {
    SetText(title);
}

void MenuHeader::show_back(bool show) {
    back = show;
    header.show_back(show);
}

void MenuHeader::SetText(const string_view_utf8 &title) {
    title.copyToRAM(title_text.data(), title_text.size());
    text::title_case(title_text.data(), LangEEPROM::getInstance().getLanguage() == Translations::MakeLangCode("de"));
    // Coupé à sa place par le titre lui-même (« ... ») : 16 caractères en police normale à côté du retour, 19 sans
    header.set_title(string_view_utf8::MakeRAM(title_text.data()));
}

// ---- Liste ----

MenuListBase::MenuListBase(window_t *parent, Rect16 rect)
    // Toute la largeur de son parent : la liste peint aussi ses marges, dans le même flux, et l'écran sait quels carreaux
    // n'ont pas changé d'une liste à l'autre (screen_tiles_od3d.hpp)
    : window_frame_t(parent, Rect16(parent->GetRect().Left(), rect.Top(), parent->GetRect().Width(), rect.Height())) {
    SetBackColor(style::screen);
    Enable(); // la molette entre dans la liste depuis l'en-tête ou les onglets
    knob_hidden = knob_marker::hidden();
    below = std::exchange(top_list, this);
}

MenuListBase::~MenuListBase() {
    motion::forget(this);
    MenuListBase **p = &top_list;
    while (*p && *p != this) {
        p = &(*p)->below;
    }
    *p = *p ? below : nullptr;
}

void MenuListBase::release() {
    if (top_list && top_list->pressed >= 0) {
        top_list->press(-1);
    }
}

bool MenuListBase::owns(const window_t *w) {
    return top_list && (w == top_list || w->GetParent() == top_list);
}

bool MenuListBase::aims() {
    return top_list && top_list->list->focused_item_index();
}

void MenuListBase::moved(Rect16 r) {
    const int16_t pitch = list->item_height() + GuiDefaults::MenuItemDelimeterHeight;
    const int place = (r.Top() - Top()) / pitch;
    if (place < 0 || place >= list->current_items_on_screen_count()) {
        return;
    }
    if (IWindowMenuItem *item = list->item_at(list->scroll_offset() + place)) {
        item->InValidateExtension();
    }
}

void MenuListBase::attach(IWindowMenu &menu) {
    list = &menu;
    menu.SetFocus();
}

void MenuListBase::draw() {
    if (!IsVisible() || !list) {
        return;
    }
    IWindowMenu &menu = *list;
    const Rect16 rect = menu.GetRect();
    const int first = menu.scroll_offset();
    const int count = menu.current_items_on_screen_count();
    const int16_t pitch = menu.item_height() + GuiDefaults::MenuItemDelimeterHeight;
    // La ligne coupée en bas : celle qui suit les lignes entières, s'il y en a une (une liste virtuelle la prépare aussi,
    // window_menu_virtual.cpp) ; sa valeur ne compte pas, elle n'est pas peinte
    const int16_t peek_h = std::min<int>(rect.Top() + rect.Height() - (rect.Top() + count * pitch), pitch - 1);
    IWindowMenuItem *next = (count == menu.max_items_on_screen_count() && peek_h > 0 && first + count < menu.item_count()) ? menu.item_at(first + count) : nullptr;
    const uint8_t rows = count + (next ? 1 : 0);
    const bool all = IsInvalid() || menu.IsInvalid() || drawn_rows != rows;

    const int total = menu.item_count();
    int own_icons = 0; // moins les lignes sans icône
    bool partial = false;
    for (int i = 0; i < total; ++i) {
        const IWindowMenuItem *item = menu.item_at(i); // nul hors de l'écran dans une liste virtuelle
        partial |= !item;
        if (item && !MI_SECTION_BASE::is_section(*item)) {
            own_icons += ItemAccess::icon(*item) ? 1 : -1;
        }
    }
    if (!partial || total != icons_of) { // une liste virtuelle : décidé une fois, sinon les mots sautaient de côté au défilement
        icons_of = total;
        icons = own_icons >= 0;
    }
    partial_ = partial;
    std::array<char, 96> text; // un titre et une raison
    std::array<int16_t, max_rows> widths {};
    for (int place = 0; place < std::min(count, max_rows); ++place) {
        const IWindowMenuItem *item = menu.item_at(first + place);
        widths[place] = item ? text_w(*item) : int16_t(-1);
    }
    const ListView view { &menu, rect, pitch, first, count, next, selected, pressed, icons, partial, text, widths.data() };
    const ui::ListSpec spec { .rect = rect, .pitch = pitch, .places = rows, .count = total, .first = first, .shown = menu.max_items_on_screen_count(), .item = describe, .ctx = &view };

    // La liste entière, ou les lignes changées (la molette : la ligne quittée et la ligne atteinte) ; une valeur seule : sa
    // place
    const motion::Owner moves { this, [](void *self, Rect16 r) { static_cast<MenuListBase *>(self)->moved(r); } };
    const motion::Drawing moving(moves, all);
    Rect16 redrawn = all ? rect : Rect16();
    for (int place = 0; place < rows; ++place) {
        const IWindowMenuItem *item = item_of(view, place);
        const bool wider = place < count && widths[place] != drawn_w[place]; // sa valeur a changé de largeur : le libellé aussi change de place
        if (all || !item || !(wider || (item->IsInvalid() && (item->IsIconInvalid() || item->IsLabelInvalid())))) {
            continue;
        }
        redrawn += layout::list_row(rect, pitch, place).Intersection(rect);
    }
    drawn_w = widths;

    // Un seul balayage de haut en bas (T135) : redrawn part d'un flux, marges comprises, coupé seulement après une ligne dont la
    // valeur est peinte par l'élément de Prusa (print_value), qui passe aussitôt après
    int16_t top = redrawn.Top();
    const auto slice_to = [&](int16_t bottom) {
        if (!redrawn.IsEmpty() && bottom >= top) {
            ui::render(Rect16::fromLTRB(Left(), top, Left() + Width(), bottom + 1), paint_list, &spec, ui::screen_sink);
            top = bottom + 1;
        }
    };
    for (int place = 0; place < rows; ++place) {
        IWindowMenuItem *item = item_of(view, place);
        if (!item) {
            continue;
        }
        const Rect16 row = layout::list_row(rect, pitch, place).Intersection(rect);
        const bool in_flow = redrawn.HasIntersection(row);
        if (place < count && (in_flow || item->IsInvalid()) && !MI_SECTION_BASE::is_section(*item)) {
            const Rect16 value = value_rect(*item, row, widths[place]), direct = direct_value(*item, row, widths[place]);
            if (in_flow && !direct.IsEmpty()) {
                slice_to(std::min<int16_t>(row.Bottom(), redrawn.Bottom()));
            } else if (!in_flow && !value.IsEmpty() && (direct.IsEmpty() || !motion::moving(this, value))) {
                ui::render(value, paint_list, &spec, ui::screen_sink); // sa valeur seule : sa place d'abord
            }
            if (!direct.IsEmpty()) {
                print_value(*item, direct, place == pressed);
            }
        }
        item->Validate();
    }
    slice_to(redrawn.Bottom());

    drawn_rows = rows;
    menu.Validate();
}

void MenuListBase::paint_top(ui::Canvas &c) {
    const MenuListBase *const top = top_list;
    if (!top || !top->list || !top->HasVisibleFlag() || !c.touches(top->GetRect())) { // pas IsVisible : la feuille la couvre
        return;
    }
    IWindowMenu &menu = *top->list;
    const Rect16 rect = menu.GetRect();
    const int first = menu.scroll_offset(), count = menu.current_items_on_screen_count();
    const int16_t pitch = menu.item_height() + GuiDefaults::MenuItemDelimeterHeight;
    std::array<char, 96> text;
    const ListView view { &menu, rect, pitch, first, count, top->drawn_rows > count ? menu.item_at(first + count) : nullptr, top->selected, -1, top->icons, top->partial_, text, top->drawn_w.data() };
    const ui::ListSpec spec { .rect = rect, .pitch = pitch, .places = top->drawn_rows, .count = menu.item_count(), .first = first, .shown = menu.max_items_on_screen_count(), .item = describe, .ctx = &view };
    ui::Canvas inside = c.within(top->GetRect());
    paint_list(inside, &spec);
}

void MenuListBase::press(int slot) {
    for (const int s : { int(pressed), slot }) { // celle qui s'éteint, celle qui s'éclaire
        if (s >= 0 && s < list->current_items_on_screen_count()) {
            if (IWindowMenuItem *item = list->item_at(list->scroll_offset() + s)) {
                item->Invalidate();
            }
        }
    }
    pressed = int8_t(slot);
}

void MenuListBase::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP && list) {
        if (!GetFocusedWindow() && !Screens::Access()->Get()->HasDialog()) {
            list->SetFocus(); // une alerte venue sur une liste de choix l'a emporté : la molette repartait des onglets
        }
        if (const bool hidden = knob_marker::hidden(); hidden != std::exchange(knob_hidden, hidden)) { // un doigt se pose, ou la molette reprend
            const int top = list->scroll_offset();
            if (const auto focused = list->focused_item_index(); !hidden && list->IsFocused() && (!focused || *focused < top || *focused >= top + list->current_items_on_screen_count())) {
                // Le doigt a fait défiler la liste : la molette repart d'une ligne qu'on voit. Le clic ouvrait celle hors de l'écran, ou
                // rien (une liste virtuelle l'a oubliée)
                list->move_focus_to_index(top, gui_event::FocusInEvent::Reason::forward_focus_chain);
            }
            if (const auto focused = list->focused_item_index()) {
                if (IWindowMenuItem *item = list->item_at(*focused)) {
                    item->Invalidate();
                }
            }
        }
        // Tout de suite, comme un bloc ; une liste qui défile, au 2e LOOP (30 ms, gui_loop_od3d.inc) : un défilement commence comme un
        // toucher, sa première ligne clignoterait
        const auto finger = finger_on(GetParent());
        const int slot = finger && list->GetRect().Contain(*finger) ? list->slot_at_point(*finger).value_or(-1) : -1;
        const bool sure = slot == finger_slot || list->item_count() <= list->max_items_on_screen_count();
        const IWindowMenuItem *item = slot >= 0 && sure ? list->item_at(list->scroll_offset() + slot) : nullptr;
        finger_slot = int8_t(slot);
        if (const int lit = item && item->IsEnabled() && !MI_SECTION_BASE::is_section(*item) ? slot : -1; lit != pressed) {
            press(lit);
        }
    }
    // Comme WindowExtendedMenu : le cadre a le focus, le menu reçoit la molette et le clic ; au bout de la liste,
    // le pas refusé fait passer le focus à l'élément suivant de l'écran (en-tête, onglets)
    if ((event == GUI_event_t::KNOB || event == GUI_event_t::CLICK) && list) {
        list->WindowEvent(sender, event, param);
        // La molette arrive en haut de l'écran sur la 1re ligne d'un groupe : son titre de section reste visible
        const std::optional<int> focused = list->focused_item_index();
        if (event == GUI_event_t::KNOB && focused && *focused > 0 && *focused == list->scroll_offset()) {
            if (const IWindowMenuItem *above = list->item_at(*focused - 1); above && MI_SECTION_BASE::is_section(*above)) {
                list->set_scroll_offset(*focused - 1);
            }
        }
        return;
    }
    // Demi-ligne touchée : la liste défile d'une ligne et la cible (le menu Prusa n'a pas de ligne à cet endroit) ; un
    // titre de section n'est pas ciblé : la ligne qui le suit l'est
    if (event == GUI_event_t::TOUCH_CLICK && list) {
        const point_ui16_t at = event_conversion_union { .pvoid = param }.point;
        const int shown = list->max_items_on_screen_count();
        if (at.y >= list->Top() + shown * (list->item_height() + GuiDefaults::MenuItemDelimeterHeight)) {
            list->move_focus_to_index(list->scroll_offset() + shown, gui_event::FocusInEvent::Reason::forward_focus_chain);
            return;
        }
        // UI-49 : une ligne éteinte dit pourquoi (elle ne prend pas le toucher)
        if (const auto slot = list->slot_at_point(at)) {
            if (const IWindowMenuItem *item = list->item_at(*slot + list->scroll_offset()); item && !item->IsEnabled() && !MI_SECTION_BASE::is_section(*item)) {
                const auto lock = std::ranges::find(locked, item, &Locked::item);
                show_notice(_(lock != locked.end() ? lock->why : ui::why::other), true);
                return;
            }
        }
    }
    window_frame_t::windowEvent(sender, event, param);
}

// ---- Titres de section ----

MenuLink::MenuLink(const char *msgid, const img::Resource *icon, expands_t expands)
    : IWindowMenuItem(_(msgid), icon, is_enabled_t::yes, is_hidden_t::no, expands) {}

MI_SECTION_BASE::MI_SECTION_BASE(const char *msgid, Kind kind)
    : MI_SECTION_BASE(_(msgid), kind) {}

MI_SECTION_BASE::MI_SECTION_BASE(const string_view_utf8 &label, Kind kind)
    : IWindowMenuItem(label, kind == Kind::title ? nullptr : kind == Kind::warning ? &img::warning_16x16
                                                                                   : &img::info_16x16) {
    set_color_scheme(&IWindowMenuItem::color_scheme_title);
}

bool MI_SECTION_BASE::is_section(const IWindowMenuItem &item) {
    return item.deduce_color_scheme() == &IWindowMenuItem::color_scheme_title;
}

void MenuWithSections::BindContainer(IWinMenuContainer &cont) {
    WindowMenu::BindContainer(cont);
    locked = {};
    set_item_height(uint16_t(layout::row_pitch(item_count(), Height()) - int(GuiDefaults::MenuItemDelimeterHeight)));
    if (!focused_item_index() && should_focus_item_on_init()) {
        move_focus_to_index(0, gui_event::FocusInEvent::Reason::forward_focus_chain); // WindowMenu visait la 1re ligne, ici peut-être un titre
    }
}

void enable_or_say(IWindowMenuItem &item, bool enabled, const char *why) {
    item.set_enabled(enabled);
    auto lock = std::ranges::find(locked, &item, &Locked::item);
    if (enabled) {
        if (lock != locked.end()) {
            *lock = {};
        }
        return;
    }
    if (lock == locked.end()) {
        lock = std::ranges::find_if(locked, [](const Locked &l) { return !l.item; });
    }
    if (lock == locked.end()) {
        lock = locked.begin() + next_locked++ % locked.size();
    }
    if (lock->item != &item || lock->why != why) {
        *lock = { &item, why };
        item.InValidateLabel(); // elle est écrite sur la ligne
    }
}

void lock_while_printing(IWindowMenuItem &item) {
    enable_or_say(item, !marlin_client::is_printing(), ui::why::printing);
}

bool MenuWithSections::is_item_focusable(int index) const {
    const IWindowMenuItem *item = const_cast<MenuWithSections *>(this)->item_at(index); // item_at n'a pas de version const
    return item && !MI_SECTION_BASE::is_section(*item) && item->IsEnabled(); // inactive : la molette la saute, comme une cible
}

TabBar::Tab section_tab() {
    const auto on_stack = [](bool (*is)(const screen_node &)) {
        return Screens::Access()->any_screen_on_stack(is);
    };
    if (on_stack([](const screen_node &n) { return n.creator.is_screen<ScreenSettings>(); })) {
        return TabBar::Tab::settings;
    }
#if HAS_MMU2()
    if (on_stack([](const screen_node &n) { return n.creator.is_screen<ScreenMMU>() || n.creator.is_screen<ScreenMenuFilamentMMU>() || n.creator.is_screen<ScreenMenuFilament>(); })) {
#else
    if (on_stack([](const screen_node &n) { return n.creator.is_screen<ScreenMMU>() || n.creator.is_screen<ScreenMenuFilament>(); })) { // INDX : l'étagère
#endif
        return TabBar::Tab::workshop;
    }
    if (on_stack([](const screen_node &n) { return n.creator.is_screen<ScreenFiles>() || n.creator.is_screen<ScreenPrinting>(); })) {
        return TabBar::Tab::print; // par exemple « Paramètres » (menu Prusa) ouvert depuis l'écran Impression
    }
    return TabBar::Tab::home;
}

} // namespace od3d
