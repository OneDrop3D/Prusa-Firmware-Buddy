/// @file
#include "dialog_wait_od3d.hpp"

#include "island_od3d.hpp"
#include "spinner_od3d.hpp"

#include <feature/print_status_message/print_status_message_formatter_buddy.hpp>
#include <feature/print_status_message/print_status_message_mgr.hpp>
#include <i18n.h>
#include <timing.h>
#include <utils/string_builder.hpp>

namespace od3d {

DialogWait::DialogWait(fsm::BaseData)
    : ui::Sheet(ui::SheetSize::small, ui::paint<StatusSheetModel, draw_status_sheet>, &model)
    , background(this, status_sheet_button(0, 1), 0) {
    model.busy = true;
    ui::copy_tr(model.title, N_("Please wait"));
    model.buttons[0] = ui::tr(N_("Continue in background"));
    model.looks[0] = ui::Look::raised;
    model.count = 1;
    update();
    background.SetFocus(); // la molette passe par le bouton (window_frame_t)
}

void DialogWait::update() {
    decltype(model.text) text {};
    StringBuilder sb(text);
    PrintStatusMessageFormatterBuddy::format(sb, print_status_message().current_message().message);
    if (text != model.text) {
        model.text = text;
        mark(ui::sheet_text(model.size));
    }
    if (const uint8_t spin = spinner::step_at(ticks_ms()); spin != model.spin) {
        model.spin = spin;
        mark(ui::sheet_mark(model.size));
    }
}

void DialogWait::draw() {
    model.focus = focus(); // la cible ciblée, lue par la page au dessin
    ui::Sheet::draw();
}

void DialogWait::on_dismiss() {
    island::minimize_wait(); // DialogHandler ferme le dialogue au tour suivant, hors de ses événements
}

void DialogWait::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    if (event == GUI_event_t::LOOP) {
        update();
    }
    if (event == GUI_event_t::CHILD_CLICK) {
        on_dismiss();
        return;
    }
    ui::Sheet::windowEvent(sender, event, param);
}

} // namespace od3d
