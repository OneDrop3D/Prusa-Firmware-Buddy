/**
 * \file
 *
 * OneDrop3D (T288) : routes /api/v1/od3d/home de PrusaLink, pour la maison connectée (doc/od3d/MAISON.md)
 */
#pragma once

#include "../nhttp/handler.h"

#include <string_view>

namespace nhttp::link_content {

/// rest : ce qui suit "/api/v1/od3d/home" ("", "/themes" ou "/<réglage>/<valeur>") ; la clé PrusaLink est déjà vérifiée
handler::ConnectionState od3d_home(std::string_view rest, const handler::RequestParser &parser);

} // namespace nhttp::link_content
