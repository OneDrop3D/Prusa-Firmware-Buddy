/// @file
#include "confirm_od3d.hpp"

#include "frost_od3d.hpp"
#include "page_screen_od3d.hpp"
#include "page_status_od3d.hpp"

#include <knob_event.hpp>
#include <ScreenHandler.hpp>

namespace od3d {

namespace {

    class ConfirmSheet final : public ui::Sheet {
    public:
        ConfirmSheet(const string_view_utf8 &question, style::Tone tone, ui::Text yes_text, ui::Text no_text)
            : ui::Sheet(ui::SheetSize::small, ui::paint<ConfirmModel, draw_confirm>, &model)
            , yes(this, status_sheet_button(0, 2), 0)
            , no(this, status_sheet_button(1, 2), 1) {
            question.copyToRAM(model.text);
            model.tone = tone;
            model.yes = yes_text;
            model.no = no_text;
            (tone == style::Tone::neutral ? yes : no).SetFocus();
        }

        bool accepted = false;

    protected:
        void windowEvent(window_t *sender, GUI_event_t event, void *param) override {
            if (event == GUI_event_t::LOOP && !get_focused_child_window()) {
                no.SetFocus(); // l'écran dessous a changé d'étape et repris la molette
            }
            if (event == GUI_event_t::CHILD_CLICK) {
                accepted = reinterpret_cast<uintptr_t>(param) == yes.tag;
                close_dialog();
                return;
            }
            ui::Sheet::windowEvent(sender, event, param);
        }

        void draw() override {
            model.focus = focus();
            ui::Sheet::draw();
        }

    private:
        ConfirmModel model;
        ui::Zone yes, no;
    };

} // namespace

bool confirm(const string_view_utf8 &question, style::Tone tone, ui::Text yes, ui::Text no) {
    bool accepted = false;
    {
        // L'appui long d'un écran (« Déplacer Z », la veille pendant l'impression) : ici, il ferme la feuille
        const auto old_long_press = gui::knob::GetLongPressScreenAction();
        gui::knob::RegisterLongPressScreenAction([] { Screens::Access()->close_dialog(); });
        ConfirmSheet sheet(question, tone, yes, no);
        loop_until_closed_or_fsm();
        gui::knob::RegisterLongPressScreenAction(old_long_press);
        accepted = sheet.accepted;
    } // la feuille est détruite : l'écran dessous repeint sa place
    frost::close(); // une liste : sa place d'une passe (un écran migré la recompose)
    return accepted;
}

} // namespace od3d
