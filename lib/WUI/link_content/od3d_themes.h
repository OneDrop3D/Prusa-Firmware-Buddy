/**
 * \file
 *
 * OneDrop3D : routes /api/v1/od3d/themes de PrusaLink (nhttp/theme_upload.h, doc/od3d/THEME_PERSO.md § 4)
 */
#pragma once

#include "../nhttp/handler.h"

#include <string_view>

namespace nhttp::link_content {

/// rest : ce qui suit "/api/v1/od3d/themes" ("" ou "/<id>") ; la clé PrusaLink est déjà vérifiée
handler::ConnectionState od3d_themes(std::string_view rest, const handler::RequestParser &parser);

/// Maison connectée (od3d_home.h) : les thèmes d'origine et les personnels, avec la valeur à demander
handler::ConnectionState od3d_home_themes(const handler::RequestParser &parser);

} // namespace nhttp::link_content
