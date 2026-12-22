/// @file
#include "atelier_od3d.hpp"
#include "accelerometer_guide_od3d.hpp" // accelerometer_off_nozzle
#include "print_info_od3d.hpp"
#include "screen_calib_assistant_od3d.hpp"

#include <algorithm>
#include <cmath>
#include <utility>
#include <common/marlin_vars.hpp>
#include <config_store/store_instance.hpp>
#include <cstdio>
#include <cstring>
#include <display.hpp>
#include <display_helper.h>
#include <feature/filament_sensor/filament_sensors_handler.hpp>
#include <feature/od3d/load_cancel_od3d.hpp>
#include <feature/od3d/op_status_od3d.hpp>
#include <option/has_mmu2.h>
#if HAS_MMU2()
    #include <feature/od3d/spool_usage_od3d.hpp>
#endif
#include <feature/prusa/MMU2/mmu2_state.h>
#include <i18n.h>
#include <marlin_client.hpp>
#include <MItem_tools.hpp>
#include <timing.h>
#include <utils/color555.hpp>
#include <utils/string_builder.hpp>

namespace od3d {

// ---- Bouton ----
// style-debut: bouton de l'ancien dessin, gardé pour « Continuer en arrière-plan » du « Patientez » (dialog_wait_od3d.cpp)

Button::Button(window_t *parent, Rect16 body, uint8_t tag, Look look, const string_view_utf8 &label, const img::Resource *icon, Color back, uint8_t radius)
    : Card(parent, style::with_ring(body), nullptr, style::surface, back, radius)
    , tag(tag)
    , label(label)
    , icon(icon)
    , look(look) {}

Button::Colors Button::colors() const {
    // Couleurs de la maquette (SPEC_G.md §1.5)
    const Color &brown = style::choice;
    Colors c { back, back, style::text_soft, 0 };
    switch (look) {
    case Look::primary:
        c = { style::accent, style::accent, style::on_accent, 0 };
        break;
    case Look::secondary:
        c = { style::secondary, style::secondary, style::text, 0 };
        break;
    case Look::outline:
        c.border = style::line;
        c.border_w = 1;
        break;
    case Look::alert:
        c.border = c.fg = style::warning;
        c.border_w = 1;
        break;
    case Look::selected:
        c = { brown, style::accent, style::text_strong, 2 };
        break;
    case Look::card:
        c = { style::surface, style::surface, style::text, 0 };
        break;
    }
    if (!IsEnabled()) {
        c.fg = style::text_faint;
        if (look == Look::primary) {
            c.fill = c.border = style::secondary; // un bouton orange inactif tromperait
        }
    }
    if (IsFocused()) {
        c.fill = style::focused(c.fill); // focus : corps plus clair, sans anneau
    }
    return c;
}

Rect16 Button::draw_frame(Rect16 b, const Colors &c) {
    // Corps et contour d'une passe, marge comprise (le rect englobe la marge), autour du contenu ; rien pendant le relevé
    // (noted() d'un rect vide : vrai pendant un Record)
    if (!noted(Rect16())) {
        od3d::draw_frame(style::with_ring(b), back, c.border, c.fill, radius, c.border_w, around());
    }
    return Rect16(b.Left() + c.border_w, b.Top() + c.border_w, b.Width() - 2 * c.border_w, b.Height() - 2 * c.border_w);
}

namespace {
    const Parts *button_parts = nullptr; ///< contenu du bouton qui se dessine, relevé par Button::draw()
} // namespace

void Button::draw() {
    if (!IsInvalid() || !IsVisible() || GetRect().IsEmpty()) {
        return;
    }
    // Deux passes : le relevé de ce que le contenu peint lui-même (draw_frame ne peint rien), puis le corps autour de lui
    // et le contenu. Chaque pixel une fois : le texte ne clignote plus au focus.
    Parts parts;
    {
        Record record(parts);
        unconditionalDraw();
    }
    const Parts *was = std::exchange(button_parts, &parts);
    unconditionalDraw();
    button_parts = was;
}

std::span<const Rect16> Button::around() {
    return button_parts ? button_parts->span() : std::span<const Rect16>();
}

void Button::unconditionalDraw() {
    const Colors c = colors();
    const Rect16 b = body();
    draw_frame(b, c);
    const bool enabled = IsEnabled();
    const ropfn rop = (look == Look::primary && enabled) ? ropfn { .swap_bw = has_swapped_bw::yes } : (enabled ? ropfn {} : ropfn { .shadow = is_shadowed::yes });
    draw_label(Rect16(b.Left() + 6, b.Top() + 2, b.Width() - 12, b.Height() - 4), label, icon, font, c.fg, c.fill, rop);
}

void Button::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::CLICK || event == GUI_event_t::TOUCH_CLICK) {
        if (IsEnabled() && GetParent()) {
            GetParent()->WindowEvent(this, GUI_event_t::CHILD_CLICK, reinterpret_cast<void *>(static_cast<uintptr_t>(tag)));
        }
        return; // toujours consommé, comme Card
    }
    Card::windowEvent(sender, event, param);
}

void draw_label(Rect16 area, const string_view_utf8 &label, const img::Resource *icon, Font font, Color fg, Color bg, ropfn rop) {
    constexpr int16_t gap = 6;
    const font_t &f = *resource_font(font); // width() et height() ne servent qu'à la compilation
    const uint16_t chars = label.isNULLSTR() ? 0 : label.computeNumUtf8Chars();
    const uint16_t text_w = chars * f.w;
    const uint16_t icon_w = icon ? icon->w + (chars ? gap : 0) : 0;
    if (icon_w + text_w <= area.Width()) {
        // Une ligne : icône et texte centrés ensemble
        int16_t x = area.Left() + (area.Width() - icon_w - text_w) / 2;
        if (icon) {
            draw_icon({ x, int16_t(area.Top() + (area.Height() - icon->h) / 2) }, *icon, bg, rop);
            x += icon_w;
        }
        if (chars) {
            draw_text(Rect16(x, area.Top() + (area.Height() - f.h) / 2, text_w, f.h), label, font, fg, bg);
        }
        return;
    }
    // Trop long : icône à gauche, texte sur deux lignes à côté
    int16_t x = area.Left();
    if (icon) {
        draw_icon({ x, int16_t(area.Top() + (area.Height() - icon->h) / 2) }, *icon, bg, rop);
        x += icon_w;
    }
    const uint16_t h = std::min<uint16_t>(area.Height(), 2 * f.h);
    if (const Rect16 text(x, area.Top() + (area.Height() - h) / 2, area.Left() + area.Width() - x, h); !noted(text)) {
        render_text_align(text, label, font, bg, fg, { 0, 0, 0, 0 }, text_flags(icon ? Align_t::LeftCenter() : Align_t::Center(), is_multiline::yes, check_overflow::no));
    }
}

// style-fin

bool try_gcode(const char *gcode) {
    if (marlin_client::gcode_try(gcode) == marlin_client::GcodeTryResult::Submitted) {
        return true;
    }
    show_notice(_("Printer busy.\nTry again."), true);
    return false;
}

namespace atelier {

    // Les teintes de spool::tint (une seule table) ; le nom se place selon la langue
    constexpr std::array<Paint, 9> paints { {
        { spool::tint::black, N_("black %s") },
        { spool::tint::white, N_("white %s") },
        { spool::tint::grey, N_("gray %s") },
        { spool::tint::red, N_("red %s") },
        { spool::tint::orange, N_("orange %s") },
        { spool::tint::yellow, N_("yellow %s") },
        { spool::tint::green, N_("green %s") },
        { spool::tint::blue, N_("blue %s") },
        { spool::tint::violet, N_("violet %s") },
    } };

    // La couleur enregistrée d'une matière n'a que 15 bits (Color555) : elle se compare ainsi (audit du 22/12, n° 19)
    static_assert([] {
        // Par raw : en expression constante, Color::from_raw ne se relit pas par r, g, b
        const auto saved = [](Color c) { return Color555::from_rgb(uint8_t(c.raw >> 16), uint8_t(c.raw >> 8), uint8_t(c.raw)); };
        for (size_t i = 0; i < paints.size(); ++i) {
            for (size_t j = i + 1; j < paints.size(); ++j) {
                if (saved(paints[i].color) == saved(paints[j].color)) {
                    return false;
                }
            }
        }
        return true;
    }(), "deux teintes se confondraient à la relecture");

    int paint_index(FilamentType type) {
        if (!type) {
            return -1;
        }
        const FilamentTypeParameters params = type.parameters();
        if (!params.color.has_value()) {
            return -1;
        }
        for (size_t i = 0; i < paints.size(); ++i) {
            if (Color555::from_color(paints[i].color) == Color555::from_color(*params.color)) {
                return int(i);
            }
        }
        return -1;
    }

    void spool_name(std::span<char> out, FilamentType type) {
        if (!type) {
            strlcpy(out.data(), "--", out.size()); // « — » n'est pas dans la police ; « -- » comme une valeur absente
            return;
        }
        const FilamentTypeParameters params = type.parameters();
        if (const int paint = paint_index(type); paint >= 0) {
            StringViewUtf8Parameters<filament_name_buffer_size + 2> args;
            _(paints[paint].name).formatted(args, params.name.data()).copyToRAM(out.data(), out.size());
        } else {
            strlcpy(out.data(), params.name.data(), out.size());
        }
    }

    void paint_name(std::span<char> out, int paint) {
        out[0] = '\0';
        if (paint < 0 || paint >= int(paints.size())) {
            return;
        }
        // Le format sans matière, puis sans les espaces qui l'entouraient (« blanc %s » / « %s blanc »)
        StringViewUtf8Parameters<2> args;
        std::array<char, 24> text;
        _(paints[paint].name).formatted(args, "").copyToRAM(text.data(), text.size());
        const char *begin = text.data();
        while (*begin == ' ') {
            ++begin;
        }
        strlcpy(out.data(), begin, out.size());
        for (size_t len = strlen(out.data()); len && out[len - 1] == ' '; --len) {
            out[len - 1] = '\0';
        }
    }

    void family_name(std::span<char> out, spool_assign::Family family) {
        using spool_assign::Family;
        static_assert(size_t(Family::violet) == paints.size(), "les familles suivent les couleurs de l'assistant, puis rose et marron");
        if (family > Family::violet) {
            _(family == Family::pink ? N_("pink") : N_("brown")).copyToRAM(out.data(), out.size());
        } else {
            paint_name(out, int(family) - 1);
        }
    }

    bool mmu_active() {
        return MMU2::xState(marlin_vars().mmu2_state.get()) == MMU2::xState::Active;
    }

    bool mmu_enabled() {
#if HAS_MMU2()
        return config_store().mmu2_enabled.get();
#else
        return false; // INDX : des têtes, pas de MMU
#endif
    }

    uint8_t visible_tools() {
        return std::clamp<uint8_t>(VirtualToolIndex::enabled_range_size(), 1, VirtualToolIndex::count);
    }

    void remaining_text(std::span<char> out, float grams) {
        std::array<char, 12> text;
        print_info::format_grams(grams, text.data(), text.size());
        snprintf(out.data(), out.size(), "%s%s", text[0] == '<' ? "" : "~", text.data()); // pas « ~< 1 g »
    }

    string_view_utf8 slot_state(const Slot &slot, uint8_t index, std::span<char> buf, Color &color) {
        color = style::text_muted;
        if (slot.loaded) {
            color = style::accent;
            return _("Loaded");
        }
        if (!slot.look.filament) {
            return _("Empty");
        }
#if HAS_MMU2()
        if (const auto usage = spool_usage::report(index)) {
            // Reste (F13 ou étiquette OpenPrintTag), en jaune sous le seuil d'alerte
            remaining_text(buf, usage->remaining_g);
            if (usage->low()) {
                color = style::warning;
            }
            return string_view_utf8::MakeRAM(buf.data());
        }
#endif
        paint_name(buf, paint_index(FilamentType::for_tool(VirtualToolIndex::from_raw(index))));
        return string_view_utf8::MakeRAM(buf.data());
    }

    bool filament_in_nozzle() {
        return FSensors_instance().WhereIsFilament() == MMU2::FilamentState::AT_FSENSOR;
    }

    bool can_run() {
        return !marlin_client::is_printing();
    }

    namespace {
        Request request {};
        bool request_valid = false;
        bool served = false;
        uint32_t valid_until_ms = 0;
        uint32_t sent_ms = 0;
        std::array<uint8_t, VirtualToolIndex::count> series_slots {}; ///< MMU-6 : « Précharger tout », dans l'ordre d'envoi
        uint8_t series_size = 0;

        constexpr uint32_t first_wait_ms = 30'000; ///< le G-code peut attendre que la file se vide
        constexpr uint32_t open_ms = 3'600'000; ///< tant que l'écran de progression est ouvert (attente du filament…)
        constexpr uint32_t chain_ms = 3'000; ///< entre deux écrans d'une même opération
        constexpr uint32_t settle_ms = 1'000; ///< MMU-8 : le temps que Marlin publie le G-code qu'on vient d'envoyer

        bool send(const char *gcode, Op op, uint8_t slot) {
            if (!gui_try_gcode_with_msg(gcode)) {
                return false;
            }
            request = { op, slot };
            request_valid = true;
            served = false;
            sent_ms = ticks_ms();
            valid_until_ms = sent_ms + first_wait_ms;
            return true;
        }
    } // namespace

    bool machine_free() {
        // MMU-8 : demandée, pas encore vue par Marlin (is_processing suit d'un tour) : un 2e toucher l'enverrait deux fois
        const bool just_sent = request_valid && !served && ticks_diff(ticks_ms(), sent_ms) < int32_t(settle_ms);
        return can_run() && !calibration_assistant_active() && !marlin_vars().is_processing.get() && !just_sent;
    }

    bool run(Op op, uint8_t slot) {
        // MMU-1 : la garde de screen_ptfe_od3d.cpp (printer_free) ; en-tête, pas de boîte (RET-22)
        if (!can_run()) {
            ui::say_print_lock();
            return false;
        }
        if (!machine_free()) {
            show_notice(_("Printer busy.\nTry again."), true);
            return false;
        }
        // Il redémarre : M701 oublierait l'emplacement et chaufferait pour un chargement à la main (audit du 22/12, n° 58)
        if (mmu_enabled() && !mmu_active()) {
            show_notice(_(ui::why::mmu), true);
            return false;
        }
        if ((op == Op::load || op == Op::unload) && (!accelerometer_off_nozzle() || !cleaner_ready())) {
            return false; // la buse chaufferait ; INDX (IF-01) : nettoyeur non calibré, « Ok » : rien
        }
        ArrayStringBuilder<MAX_CMD_SIZE> gcode;
        // P : emplacement du MMU. INDX : M701 et M702 ignorent P et prennent la tête active ; T désigne la tête
        constexpr char tool_letter = HAS_MMU2() ? 'P' : 'T';
        switch (op) {
        case Op::load:
            // Comme MI_MMU_LOAD_TO_NOZZLE_I : la matière de l'emplacement donne la température. Sans matière (imprimante
            // sans MMU, buse vide), pas de S : Prusa demande la matière à charger.
            if (const FilamentType type = FilamentType::for_tool(VirtualToolIndex::from_raw(slot))) {
                gcode.append_string("M701 S\"");
                type.build_encoded_gcode_param(gcode);
                gcode.append_printf("\" W2 %c%i", tool_letter, slot);
            } else {
                gcode.append_printf("M701 W2 %c%i", tool_letter, slot);
            }
            break;
        case Op::unload:
            if (HAS_MMU2()) {
                gcode.append_string("M702 W2");
            } else {
                gcode.append_printf("M702 W2 T%i", slot);
            }
            break;
        case Op::preload:
            gcode.append_printf("M704 P%i", slot);
            break;
        case Op::preload_all: {
            // Une commande par emplacement, comme MI_MMU_PRELOAD_ALL, sans changer leur matière. « Annuler » arrête aussi
            // celles qui restent (T95) : la tâche Marlin compte la série. MMU-6 : seulement ceux qui ont une matière (« Vide »
            // sur l'étagère) : le MMU attendait un filament dans le premier vide, et « Annuler » perdait les suivants
            series_size = 0;
            for (const VirtualToolIndex tool : VirtualToolIndex::all()) {
                // BOB-4 : « Réessayer » reprend la série à l'emplacement qui a échoué (0 ou sans emplacement : toute la série)
                if (tool.is_enabled() && FilamentType::for_tool(tool) && (slot == op_status::no_slot || tool.to_raw() >= slot)) {
                    series_slots[series_size++] = tool.to_raw();
                }
            }
            load_cancel::instance.series(series_size);
            for (uint8_t i = 0; i < series_size; ++i) {
                char line[16];
                snprintf(line, sizeof(line), "M704 P%i", series_slots[i]);
                if (!send(line, op, slot)) {
                    load_cancel::instance.series(0); // série incomplète : celles envoyées restent seules
                    series_size = 0; // et sans numéro (plus de compte)
                    return i > 0;
                }
            }
            return series_size > 0;
        }
        case Op::eject:
            gcode.append_printf("M705 P%i", slot);
            break;
        case Op::cut:
            gcode.append_printf("M706 P%i", slot);
            break;
        }
        return send(gcode.str(), op, slot);
    }

    std::optional<Request> take_request() {
        if (!request_valid || ticks_diff(valid_until_ms, ticks_ms()) < 0) {
            request_valid = false;
            return std::nullopt;
        }
        served = true;
        valid_until_ms = ticks_ms() + open_ms; // l'écran peut être recréé (retour d'un autre écran) sans perdre le nom
        return request;
    }

    std::optional<Request> peek_request() {
        if (!request_valid || ticks_diff(valid_until_ms, ticks_ms()) < 0) {
            return std::nullopt;
        }
        Request r = request;
        if (r.op == Op::preload_all) {
            // MMU-6 : l'emplacement en cours de la série (la tâche Marlin compte celles qui restent), pour « Préchargement 3 »
            const uint8_t left = load_cancel::instance.left_in_series();
            r.slot = left < series_size ? series_slots[series_size - left - 1] : op_status::no_slot;
        }
        return r;
    }

    void release_request() {
        if (request_valid) {
            valid_until_ms = ticks_ms() + chain_ms;
        }
    }

    bool request_served(Op op, uint8_t slot) {
        return served && request.op == op && request.slot == slot;
    }

    bool write_register(uint8_t reg, uint16_t value) {
        char gcode[24];
        snprintf(gcode, sizeof(gcode), "M708 A0x%02x X%u", reg, unsigned(value));
        return gui_try_gcode_with_msg(gcode);
    }

} // namespace atelier

} // namespace od3d
