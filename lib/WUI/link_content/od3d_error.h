/**
 * \file
 *
 * OneDrop3D : route /api/v1/od3d/error de PrusaLink, pour PrintForge (doc/od3d/ERREURS.md § 5)
 */
#pragma once

#include "../nhttp/handler.h"

namespace nhttp::link_content {

/// GET : la dernière erreur en JSON, 204 s'il n'y en a pas ; la clé PrusaLink est déjà vérifiée
handler::ConnectionState od3d_error(const handler::RequestParser &parser);

} // namespace nhttp::link_content
