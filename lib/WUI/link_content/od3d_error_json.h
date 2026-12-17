/**
 * \file
 *
 * OneDrop3D : la dernière erreur en JSON, à part pour être testée (tests/unit/feature/od3d/crash_report_test.cpp)
 */
#pragma once

#include <feature/od3d/crash_math_od3d.hpp>
#include <segmented_json.h>
#include <segmented_json_macros.h>

namespace nhttp::link_content {

inline json::JsonResult render_error_json(const od3d::crash::Report &r, size_t resume_point, json::JsonOutput &output) {
    // Keep the indentation of the JSON in here!
    // clang-format off
    JSON_START;
    JSON_OBJ_START;
        JSON_FIELD_INT("id", r.id) JSON_COMMA;
        JSON_FIELD_INT("time", r.time) JSON_COMMA;
        JSON_FIELD_STR("type", od3d::crash::type_name(r.type)) JSON_COMMA;
        JSON_FIELD_INT("code", r.code) JSON_COMMA;
        JSON_FIELD_STR("title", r.title) JSON_COMMA;
        JSON_FIELD_STR("message", r.message) JSON_COMMA;
        JSON_FIELD_STR("version", r.version) JSON_COMMA;
        JSON_FIELD_STR("model", r.model);
    JSON_OBJ_END;
    JSON_END;
    // clang-format on
}

} // namespace nhttp::link_content
