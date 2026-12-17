/**
 * \file
 *
 * OneDrop3D : route /api/v1/od3d/error de PrusaLink (od3d_error.h, doc/od3d/ERREURS.md § 5)
 */
#include "od3d_error.h"
#include "od3d_error_json.h"

#include "../nhttp/send_json.h"
#include "../nhttp/status_page.h"

#include <feature/od3d/crash_od3d.hpp>

using namespace json;

namespace nhttp::link_content {

namespace {

    // Relue en flash à chaque morceau : elle ne change pas avant le prochain plantage
    JsonResult render_error(size_t resume_point, JsonOutput &output) {
        od3d::crash::Report r;
        return od3d::crash::load_report(r) ? render_error_json(r, resume_point, output) : JsonResult::Abort;
    }

} // namespace

handler::ConnectionState od3d_error(const handler::RequestParser &parser) {
    if (parser.method != http::Method::Get) {
        return handler::StatusPage(http::Status::MethodNotAllowed, handler::StatusPage::CloseHandling::ErrorClose, parser.accepts_json);
    }
    if (!od3d::crash::has_report()) {
        return handler::StatusPage(http::Status::NoContent, parser);
    }
    return handler::SendJson(handler::EmptyRenderer(render_error), parser.can_keep_alive());
}

} // namespace nhttp::link_content
