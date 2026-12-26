/// @file
#include "confirm_od3d.hpp"

#include "frost_od3d.hpp"
#include "gesture_od3d.hpp"
#include "page_screen_od3d.hpp"
#include "op_status_gui_od3d.hpp" // response_text
#include "page_status_od3d.hpp"
#include "text_od3d.hpp"

#include <knob_event.hpp>
#include <ScreenHandler.hpp>
#include <timing.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string_view>

namespace od3d {

namespace {

    class ConfirmSheet final : public ui::Sheet {
    public:
        ConfirmSheet(ConfirmModel &model, uint8_t first)
            : ui::Sheet(model.size, ui::paint<ConfirmModel, draw_confirm>, &model)
            , model(model)
            , zones(this, [&model](uint8_t i) { return status_sheet_button(std::min<uint8_t>(i, model.count - 1), model.count); }) {
            for (uint8_t i = model.count; i < std::size(zones); ++i) {
                zones[i].enable(false);
                zones[i].Hide();
            }
            zones[first].SetFocus();
            must_answer_ = model.must_answer(); // comme chez Prusa
        }

        int8_t answer = -1; ///< le bouton touché ; -1 : aucun

    protected:
        void windowEvent(window_t *sender, GUI_event_t event, void *param) override {
            if (event == GUI_event_t::LOOP && !get_focused_child_window()) {
                zones[model.count - 1].SetFocus(); // l'écran dessous a changé d'étape et repris la molette
            }
            if (event == GUI_event_t::CHILD_CLICK) {
                const auto tag = reinterpret_cast<uintptr_t>(param);
                if ((!tag || model.message) && ticks_diff(ticks_ms(), opened_ms) < gesture::double_tap_ms) {
                    return; // double toucher sur le bouton d'avant : rien n'a été lu
                }
                answer = int8_t(tag);
                close_dialog();
                return;
            }
            ui::Sheet::windowEvent(sender, event, param);
        }

        void draw() override {
            model.focus = focus();
            ui::Sheet::draw();
        }

        void on_dismiss() override {
            if (!must_answer()) {
                ui::Sheet::on_dismiss();
            }
        }

    private:
        ConfirmModel &model;
        ui::Zones<3> zones;
        const uint32_t opened_ms = ticks_ms();
    };

} // namespace

namespace {
    /// Ouvre la feuille et attend la réponse ; -1 : fermée sans réponse
    int8_t ask(ConfirmModel &model, uint8_t first, const stdext::inplace_function<void()> *loop = nullptr) {
        // L'appui long d'un écran (« Déplacer Z », la veille pendant l'impression) : ici, il ferme la feuille, sauf s'il faut choisir
        const auto old_long_press = gui::knob::GetLongPressScreenAction();
        gui::knob::RegisterLongPressScreenAction(model.must_answer() ? +[] {} : +[] { Screens::Access()->close_dialog(); });
        int8_t answer;
        {
            ConfirmSheet sheet(model, first);
            loop ? Screens::Access()->gui_loop_until_dialog_closed(*loop) : loop_until_closed_or_fsm();
            answer = sheet.answer;
        } // la feuille est détruite : l'écran dessous repeint sa place
        gui::knob::RegisterLongPressScreenAction(old_long_press);
        frost::close(); // une liste : sa place d'une passe (un écran migré la recompose)
        return answer;
    }
} // namespace

bool confirm(const char *question, style::Tone tone, const char *yes, const char *no) {
    return confirm_composed(_(question), tone, yes, no);
}

bool confirm_composed(const string_view_utf8 &question, style::Tone tone, const char *yes, const char *no) {
    ConfirmModel model { .tone = tone, .buttons = { ui::tr(yes), ui::tr(no) } };
    question.copyToRAM(model.text);
    model.fit();
    return ask(model, tone == style::Tone::neutral ? 0 : 1) == 0;
}

std::optional<Response> message(const MsgBoxBuilder &box) {
    const uint8_t n = uint8_t(std::ranges::find(box.responses, Response::_none) - box.responses.begin());
    if (!n || box.type == MsgBoxType::pepa_centered) {
        return std::nullopt;
    }
    ConfirmModel model {
        .tone = box.type == MsgBoxType::error ? style::Tone::danger : box.type == MsgBoxType::warning ? style::Tone::warning
                                                                                                     : style::Tone::neutral,
        .count = n,
        .message = true,
    };
    if (n > model.buttons.size()) {
        return std::nullopt;
    }
    const std::span<char> all(model.text);
    size_t used = box.title.isNULLSTR() ? 0 : box.title.copyToRAM(all); // le titre, puis le texte dessous
    if (used && used + 1 < all.size()) {
        all[used++] = '\n';
    }
    if (used + box.text.copyToRAM(all.subspan(used)) + 1 >= all.size()) {
        return std::nullopt; // coupé
    }
    // Prusa commence parfois par une ligne vide, ou en laisse une sous la première : le titre et le texte ont leur écart
    std::string_view rest(all.data());
    rest.remove_prefix(std::min(rest.find_first_not_of('\n'), rest.size()));
    const size_t head = rest.find('\n'), body = rest.find_first_not_of('\n', head);
    if (head != rest.npos && body != rest.npos) {
        char *const at = all.data() + (rest.data() - all.data()) + head + 1;
        memmove(at, rest.data() + body, rest.size() - body + 1);
    }
    memmove(all.data(), rest.data(), strlen(rest.data()) + 1);
    text::split_first_sentence(all.data()); // la première phrase en titre
    if (!model.fit()) {
        return std::nullopt;
    }
    std::array<std::array<char, 32>, 3> labels; // « ABANDONNER » chez Prusa, « Abandonner » comme les autres boutons
    static_assert(std::tuple_size_v<decltype(labels)> == std::tuple_size_v<decltype(model.buttons)>);
    for (uint8_t i = 0; i < n; ++i) {
        ui::copy_tr(labels[i], op_status::response_text(box.responses[i]));
        text::title_case(labels[i].data());
        model.buttons[i] = ui::raw(labels[i].data());
    }
    // Un seul bouton : comme nos feuilles, elle s'efface aussi quand une machine de Prusa ouvre son écran
    model.primary = std::min<uint8_t>(uint8_t(box.default_button), n - 1);
    const int8_t answer = ask(model, model.primary, n > 1 || box.loop_callback ? &box.loop_callback : nullptr);
    return answer >= 0 ? box.responses[answer] : n == 1 && !box.loop_callback ? box.responses[0] : Response::_none;
}

} // namespace od3d
