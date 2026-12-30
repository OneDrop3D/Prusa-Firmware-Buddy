/// @file
#include "screen_wiper_guide_od3d.hpp"

#include "accelerometer_guide_od3d.hpp" // may_start_measure
#include "atelier_od3d.hpp" // try_gcode
#include "confirm_od3d.hpp"
#include "menu_od3d.hpp" // section_tab
#include "screen_move_od3d.hpp"
#include "spinner_od3d.hpp"
#include "why_od3d.hpp"

#include <common/marlin_vars.hpp>
#include <cstdio>
#include <feature/od3d/wiper_od3d.hpp>
#include <feature/od3d/wiper_presets_od3d.hpp>
#include <i18n.h>
#include <marlin_client.hpp>
#include <ScreenHandler.hpp>
#include <timing.h>

namespace od3d {

namespace {

    using M = WiperGuideModel;
    using wiper_guide::Step;
    using wiper::Action;

    constexpr const char *corner_texts[] = {
        N_("Bring the tip above the front left corner."),
        N_("Bring the tip above the front right corner."),
        N_("Bring the tip above the back right corner."),
        N_("Bring the tip above the back left corner."),
    };

    /// Devant, au milieu de la place de la brosse de Prusa ; un autre essuyeur peut être plus haut
    const char *bring_gcode(bool prusa) {
        return prusa ? "G27 X181.5 Y-15 Z10 P1" : "G27 X181.5 Y-10 Z25 P1";
    }

} // namespace

ScreenWiperGuide::ScreenWiperGuide()
    : ui::PageScreen(true, ui::paint<WiperGuideModel, draw_wiper_guide>, &model, &model.chrome, style::page_area)
    , header(this, ui::tr(N_("Wiper position")), true)
    , zones(this, wiper_guide_page::key)
    , tabs(this, section_tab())
    , prusa(wiper::settings().kind == wiper::Kind::prusa)
    , height(!prusa && wiper::settings().mount == wiper::Mount::bed) {
    ClrMenuTimeoutClose(); // on quitte l'écran des yeux pour amener la tête
    // Préréglage (30/12) : la place donnée par son auteur, il ne manque que la hauteur ; ou sa taille, il manque aussi un coin
    const wiper::Saved s = wiper::settings();
    constexpr uint8_t both = wiper::Saved::corner_a | wiper::Saved::corner_b;
    if (wiper::only_size(s)) {
        first = Step::corner3;
        pad = { wiper::mm(s.bx), wiper::mm(s.by) };
    } else if (height && (s.known & both) == both && !(s.known & wiper::Saved::height)) {
        first = Step::top;
        const wiper::Rect r = wiper::rect(s);
        corners = { { { r.x0, r.y0 }, { r.x1, r.y0 }, { r.x1, r.y1 }, { r.x0, r.y1 } } };
    }
    show();
    zones[M::tag_next].SetFocus();
}

bool ScreenWiperGuide::send(const char *gcode, Wait what) {
    const uint8_t before = wiper::run_count();
    if (!may_start_measure() || (gcode && !try_gcode(gcode))) {
        return false;
    }
    char action[12];
    snprintf(action, sizeof(action), "M2031 S%u", unsigned(what == Wait::release ? Action::release : what == Wait::measure ? Action::measure
                                                               : what == Wait::clean                                       ? Action::clean
                                                                                                                           : Action::locate));
    if (!try_gcode(action)) {
        return false;
    }
    runs = before;
    wait = what;
    problem = nullptr;
    show();
    return true;
}

void ScreenWiperGuide::say(const char *msgid) {
    problem = msgid;
    show();
}

void ScreenWiperGuide::go(Step s) {
    model.step = s;
    problem = nullptr;
    char gcode[40] = ""; // Z5 P2 : le plateau descend de 5 mm avant le trajet, la pointe a pu être laissée dans l'essuyeur
    if (s == Step::corner4) { // il se déduit des trois autres : la tête y va, il reste à vérifier
        const wiper::Point p = wiper_guide::fourth(corners);
        snprintf(gcode, sizeof(gcode), "G27 X%.1f Y%.1f Z5 P2", double(p.x), double(p.y));
    } else if (s == Step::top) {
        if (const auto r = wiper_guide::rectangle(corners)) {
            snprintf(gcode, sizeof(gcode), "G27 X%.1f Y%.1f Z5 P2", double((r->x0 + r->x1) / 2), double((r->y0 + r->y1) / 2));
        }
    }
    if (!gcode[0] || !send(gcode, Wait::bring)) {
        show();
    }
}

void ScreenWiperGuide::next() {
    switch (model.step) {
    case Step::intro:
        (void)send(bring_gcode(prusa), Wait::bring);
        return;
    case Step::test:
        if (may_start_measure() && confirm(N_("Is the bed empty?\nAny print left on it would hit the head."), style::Tone::warning, N_("The bed is empty"), N_("Not now"))) {
            (void)send(nullptr, Wait::clean);
        }
        return;
    default:
        (void)send(nullptr, by_hand ? Wait::measure : Wait::locate);
    }
}

void ScreenWiperGuide::hand() {
    if (model.step == Step::test) {
        Screens::Access()->close_screen();
    } else {
        (void)send(nullptr, Wait::release);
    }
}

void ScreenWiperGuide::back() {
    if (by_hand) { // la tête a pu bouger : elle se mesure d'abord
        (void)send(nullptr, Wait::measure);
        return;
    }
    go(model.step == first || (pad.x > 0 && model.step == Step::top) ? (model.step == first ? Step::intro : first) : wiper_guide::previous(model.step));
}

void ScreenWiperGuide::keep() {
    const auto r = wiper_guide::rectangle(corners);
    if (!r) {
        model.step = first = Step::corner1;
        pad = {};
        return say(N_("These 4 points do not make a rectangle. Start again from the first corner."));
    }
    if (prusa) {
        const auto shift = wiper_guide::brush_shift(*r);
        if (!shift) {
            model.step = Step::corner1;
            return say(N_("The Prusa brush is not at its place. Refit it, or start again from the first corner."));
        }
        wiper::set_brush_shift({ int8_t(std::lround(shift->x * 10)), int8_t(std::lround(shift->y * 10)) });
    } else {
        const wiper::Saved s = wiper_guide::with_place(wiper::settings(), *r, top, bottom);
        if (!wiper::placed(s)) {
            model.step = Step::top;
            return say(N_("Too low: the head would touch the bed. Save the top again."));
        }
        wiper::set_settings(s);
    }
    go(Step::test);
}

void ScreenWiperGuide::located() {
    const wiper::Place p = wiper::place();
    if (wiper_guide::is_corner(model.step)) {
        corners[wiper_guide::corner_of(model.step)] = { p.x, p.y };
        if (pad.x > 0) { // la taille du tampon donne les trois autres
            corners = { { { p.x - pad.x, p.y - pad.y }, { p.x, p.y - pad.y }, { p.x, p.y }, { p.x - pad.x, p.y } } };
            return height ? go(Step::top) : keep();
        }
    } else if (model.step == Step::top) {
        top = p.z;
    } else {
        bottom = p.z;
        if (top - bottom > wiper_guide::max_depth / 10.f || bottom > top) {
            return say(bottom > top ? N_("The tip is above the top: raise the bed a little.") : N_("Too deep: 2 mm at most."));
        }
    }
    const Step following = wiper_guide::next(model.step, height);
    if (following == Step::test) {
        keep();
    } else {
        if (model.step == Step::corner4 && !wiper_guide::rectangle(corners)) {
            return keep(); // le dit, et reprend au premier
        }
        go(following);
    }
}

void ScreenWiperGuide::finished() {
    const Wait was = std::exchange(wait, Wait::nothing);
    using R = wiper::Result;
    const R result = wiper::last_result();
    if (result == R::not_homed) {
        by_hand = false;
        model.step = Step::intro; // l'origine se refait au départ
        return say(N_("The printer lost its home position. Start again."));
    }
    switch (was) {
    case Wait::nothing:
        return;
    case Wait::bring:
        if (model.step == Step::intro) {
            if (first == Step::top) {
                return go(first);
            }
            model.step = first;
        }
        return show();
    case Wait::release:
        by_hand = result == R::done;
        return show();
    case Wait::measure:
        by_hand = false;
        return result == R::done ? show() : say(N_("The printer did not find the head. Place it again."));
    case Wait::locate:
        return result == R::done ? located() : say(N_("The action did not finish. Try again."));
    case Wait::clean:
        return result == R::done ? show() : say(N_("The cleaning did not finish. Check that nothing blocks the head, then try again."));
    }
}

void ScreenWiperGuide::show() {
    const bool busy = wait != Wait::nothing, corner = wiper_guide::is_corner(model.step);
    model.busy = busy;
    model.warning = !busy && problem;
    model.jog = !busy && !by_hand && model.step != Step::intro && model.step != Step::test;
    model.hand = !busy && ((corner && !by_hand) || model.step == Step::test);
    model.back = !busy && model.step != Step::intro;
    model.next = model.text = model.second = {};

    if (corner && pad.x > 0) {
        ui::copy_tr(model.title, N_("Back right corner"));
    } else if (corner) {
        ui::copy_tr(model.title, N_("Corner %d of 4"), wiper_guide::corner_of(model.step) + 1);
    } else {
        static constexpr const char *titles[] = { N_("Where is the wiper?"), nullptr, nullptr, nullptr, nullptr, N_("Top of the wiper"), N_("Wiping depth"), N_("Position saved") };
        ui::copy_tr(model.title, titles[size_t(model.step)]);
    }
    if (busy) {
        model.text = ui::tr(wait == Wait::measure ? N_("The printer finds where you put the head. Keep your hands away.")
                : wait == Wait::clean             ? N_("Cleaning. Check that the tip stays on the wiper.")
                                                  : N_("The head moves. Keep your hands away."));
    } else {
        const char *text = nullptr, *next = nullptr;
        switch (model.step) {
        case Step::intro:
            text = prusa ? N_("Show the printer the 4 corners of the brush: it then wipes in the middle. It measures the height itself.\nRemove any print. The printer homes, then the head comes to the front.")
                : first == Step::top ? N_("The place is the one its author gives: only the height is missing.\nRemove any print. The printer homes, then the head goes above the wiper.")
                : pad.x > 0          ? N_("Show the printer one corner of the pad, then its height.\nRemove any print. The printer homes, then the head comes to the front.")
                         : N_("Show the printer the 4 corners of the wiper, then its height.\nRemove any print. The printer homes, then the head comes to the front.");
            next = N_("Start");
            break;
        case Step::top:
            text = N_("Raise the bed until the tip just touches the top.");
            next = N_("Save the top");
            break;
        case Step::depth:
            text = N_("Raise it a little more: the tip will wipe this deep.");
            next = N_("Save the depth");
            break;
        case Step::test:
            text = N_("The printer now knows where the wiper is.\nTry it, and stay near the power switch the first time.");
            next = N_("Clean now");
            model.second = ui::tr(N_("Done"));
            break;
        default:
            text = by_hand ? N_("The motors are off. Push the head gently to the marked corner, then take your hand out.") : corner_texts[wiper_guide::corner_of(model.step)];
            next = by_hand ? N_("In place, hand out") : N_("Save the corner");
            model.second = ui::tr(N_("Move it by hand"));
        }
        model.text = ui::tr(problem ? problem : text);
        model.next = ui::tr(next);
    }
    for (uint8_t tag = 0; tag < M::tag_count; ++tag) {
        const bool on = tag < M::keys ? model.jog : tag == M::tag_next ? !busy : tag == M::tag_hand ? model.hand : model.back;
        on ? zones[tag].Show() : zones[tag].Hide();
    }
    if (!busy) {
        zones[M::tag_next].SetFocus();
    }
    live();
    mark(style::page_area);
}

void ScreenWiperGuide::live() {
    auto &vars = marlin_vars();
    const float z = vars.native_pos[Z_AXIS].get();
    std::array<char, 24> value {};
    std::array<char, 12> z_text {};
    snprintf(z_text.data(), z_text.size(), "Z %.1f", double(z));
    if (model.step == Step::depth) {
        snprintf(value.data(), value.size(), "%.1f mm", double(top - z));
    } else {
        snprintf(value.data(), value.size(), "X%.1f Y%.1f", double(vars.native_pos[X_AXIS].get()), double(vars.native_pos[Y_AXIS].get()));
    }
    if (model.jog && (value != model.value || z_text != model.z_text)) {
        mark(wiper_guide_page::panel);
        mark(move::value_line(0));
    }
    model.value = value;
    model.z_text = z_text;
    if (const uint8_t spin = spinner::step_at(ticks_ms()); model.busy && spin != model.spin) {
        model.spin = spin;
        const Rect16 in = ui::panel_inner(wiper_guide_page::text_panel(false), false);
        mark(layout::left(layout::top(in, style::line_h(style::font_title)), style::icon));
    }
}

void ScreenWiperGuide::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP && !GetFirstDialog()) {
        if (wait != Wait::nothing) {
            if (wiper::run_count() != runs && !marlin_vars().is_processing.get()) { // la suite peut demander un autre mouvement
                finished();
            }
        } else if (marlin_client::is_printing()) {
            Screens::Access()->close_screen(); // lancée à distance : la tête n'est plus à l'assistant
            return;
        }
        live();
    } else if (event == GUI_event_t::CHILD_CLICK) {
        const uint8_t tag = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param));
        if (tag == M::tag_step) {
            model.jog_step = (model.jog_step + 1) % 3;
            mark(style::with_ring(move::key(tag)));
        } else if (tag < M::keys) {
            move::jog(tag, model.jog_step);
        } else if (wait == Wait::nothing) {
            tag == M::tag_next ? next() : tag == M::tag_hand ? hand() : back();
        }
        return;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

} // namespace od3d
