/// @file
#include "page_update_od3d.hpp"
#include "motion_od3d.hpp"

namespace od3d {

void draw_update(ui::Canvas &c, const UpdateModel &m) {
    namespace p = update_page;
    using T = UpdateModel::Tag;
    c.background(ui::Ground::page);

    if (c.touches(p::card)) {
        ui::panel(c, p::card, {});
        // La version au milieu de son anneau : il se remplit avec le téléchargement, et tourne pendant une recherche
        const int arc = m.percent < 0 ? 360 / 4 : motion::follow(motion::What::arc, p::ring, m.percent * 360 / 100, motion::medium).now();
        c.ring(p::ring, style::gap_s, style::line, style::tone_color(m.tone), m.percent < 0 ? m.turned : 0, uint16_t(arc));
        ui::label(c, p::ring, ui::raw(m.version.data()), style::font_title, style::text_strong, Align_t::Center());
        ui::paragraph(c, p::state, ui::raw(m.state.data()), style::font_body, m.tone == style::Tone::danger ? style::tone_text(m.tone) : style::text_soft, p::state_lines, Align_t::Center());
        const ui::Text words = m.action == UpdateModel::Action::install ? ui::tr(N_("Install")) : m.action == UpdateModel::Action::cancel ? ui::tr(N_("Cancel"))
                                                                                                                                          : ui::tr(N_("Check now"));
        ui::button(c, p::action, { .label = words, .look = m.action == UpdateModel::Action::cancel ? ui::Look::raised : ui::Look::primary }, ui::state(m.chrome.focus, T::tag_action, m.can_act));
    }

    const Rect16 in = ui::panel(c, p::progress, { .title = ui::tr(N_("An update, step by step")) });
    const std::array<ui::StepSpec, 3> steps { ui::StepSpec { ui::tr(N_("Find it")), m.steps[0] }, { ui::tr(N_("Download it")), m.steps[1] }, { ui::tr(N_("Install it, once cold")), m.steps[2] } };
    ui::steps(c, in, steps);

    ui::row(c, p::row(0), { .label = ui::tr(N_("Automatic\nWhen idle and cold")), .accessory = m.automatic ? ui::Accessory::toggle_on : ui::Accessory::toggle_off },
        ui::state(m.chrome.focus, T::tag_automatic), ui::Edge::first);
    ui::row(c, p::row(1), { .label = ui::tr(N_("Beta versions\nLess tested")), .accessory = m.beta ? ui::Accessory::toggle_on : ui::Accessory::toggle_off },
        ui::state(m.chrome.focus, T::tag_beta), ui::Edge::last);
}

} // namespace od3d
