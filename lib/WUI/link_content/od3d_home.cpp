/**
 * \file
 *
 * OneDrop3D (T288) : routes /api/v1/od3d/home de PrusaLink (od3d_home.h, doc/od3d/MAISON.md)
 */
#include "od3d_home.h"
#include "od3d_themes.h"

#include "../nhttp/send_json.h"
#include "../nhttp/status_page.h"

#include <feature/od3d/home_od3d.hpp>
#include <feature/od3d/store_od3d.hpp>
#include <gui/od3d/sleep_gui_od3d.hpp>
#include <gui/od3d/theme_od3d.hpp>
#include <gui/od3d/theme_perso_od3d.hpp>
#include <leds/led_manager.hpp>
#include <leds/side_strip_handler.hpp>
#include <segmented_json_macros.h>

#include <cstdio>

using namespace json;
using http::Method;
using http::Status;
using nhttp::handler::StatusPage;
namespace home = od3d::home;
namespace tp = od3d::theme_perso;

namespace nhttp::link_content {

namespace {

    JsonResult render_home(size_t resume_point, JsonOutput &output) {
        const int32_t bar = home::bar, wanted = home::wanted_theme;
        char color[8] = "auto";
        if (bar != home::bar_auto) {
            snprintf(color, sizeof color, "%06lx", static_cast<unsigned long>(bar));
        }
        const int theme = wanted != home::no_theme ? int(wanted) : int(od3d_store().od3d_theme.get());
        // Keep the indentation of the JSON in here!
        // clang-format off
        JSON_START;
        JSON_OBJ_START;
            JSON_FIELD_INT("version", 1) JSON_COMMA;
            JSON_FIELD_INT("theme", theme) JSON_COMMA;
            JSON_FIELD_BOOL("theme_waiting", wanted != home::no_theme) JSON_COMMA;
            JSON_FIELD_INT("themes_revision", static_cast<int>(tp::changes.load())) JSON_COMMA;
            JSON_FIELD_INT("screen", leds::LEDManager::instance().get_lcd_brightness()) JSON_COMMA;
            JSON_FIELD_BOOL("screen_on", !od3d::sleep::screen_off()) JSON_COMMA;
            JSON_FIELD_INT("light", leds::SideStripHandler::instance().get_max_brightness()) JSON_COMMA;
            JSON_FIELD_STR("bar", color);
        JSON_OBJ_END;
        JSON_END;
        // clang-format on
    }

    bool theme_exists(uint8_t value) {
        tp::Header h;
        return value < uint8_t(od3d::theme::Id::count) || (value >= tp::stored_base && value < tp::stored_base + tp::slots && tp::read_slot(value - tp::stored_base, h));
    }

    Status run(const home::Command &c) {
        using Key = home::Command::Key;
        switch (c.key) {
        case Key::theme:
            if (!theme_exists(uint8_t(c.value))) {
                return Status::NotFound;
            }
            home::wanted_theme = c.value; // mis en place par le fil de l'interface
            break;
        case Key::screen:
            leds::LEDManager::instance().set_lcd_brightness(uint8_t(c.value));
            break;
        case Key::screen_on:
            home::wanted_screen = int8_t(c.value);
            break;
        case Key::light:
            leds::SideStripHandler::instance().set_max_brightness(uint8_t(c.value));
            break;
        case Key::bar:
            home::bar = c.value;
            break;
        }
        return Status::NoContent;
    }

} // namespace

handler::ConnectionState od3d_home(std::string_view rest, const handler::RequestParser &parser) {
    const auto refuse = [&](Status s) { return StatusPage(s, StatusPage::CloseHandling::ErrorClose, parser.accepts_json); };
    if (rest.empty()) {
        if (parser.method != Method::Get) {
            return refuse(Status::MethodNotAllowed);
        }
        return handler::SendJson(handler::EmptyRenderer(render_home), parser.can_keep_alive());
    }
    if (rest == "/themes") {
        return parser.method == Method::Get ? od3d_home_themes(parser) : handler::ConnectionState(refuse(Status::MethodNotAllowed));
    }
    if (parser.method != Method::Put) {
        return refuse(Status::MethodNotAllowed);
    }
    const auto command = rest.front() == '/' ? home::parse(rest.substr(1)) : std::nullopt;
    if (!command) {
        return refuse(Status::BadRequest);
    }
    const Status s = run(*command);
    return s == Status::NoContent ? StatusPage(s, parser) : refuse(s);
}

} // namespace nhttp::link_content
