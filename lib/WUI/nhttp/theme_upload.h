/**
 * \file
 *
 * OneDrop3D : thèmes personnels par PrusaLink (doc/od3d/THEME_PERSO.md § 4), pour PrintForge. Tout passe par la clé
 * PrusaLink (check_auth, comme le reste de /api/v1) :
 * - GET    /api/v1/od3d/themes        liste, place prise et libre (JSON) ;
 * - PUT    /api/v1/od3d/themes        un fichier .od3t dans le corps : vérifié en entier, puis rangé ;
 * - DELETE /api/v1/od3d/themes/<id>   retire un thème (id : 8 chiffres hexadécimaux de la liste).
 */
#pragma once

#include "req_parser.h"
#include "status_page.h"

#include <string_view>
#include <variant>

namespace nhttp::printer {

/// Le corps d'un PUT : écrit à côté dans la flash externe, puis vérifié et rangé (theme_perso::install)
class ThemeUpload {
public:
    static std::variant<handler::StatusPage, ThemeUpload> start(const handler::RequestParser &parser);

    bool want_read() const { return left > 0; }
    bool want_write() const { return false; }
    void step(std::string_view input, bool terminated_by_client, uint8_t *output, size_t output_size, handler::Step &out);

    ThemeUpload(const ThemeUpload &) = delete;
    ThemeUpload &operator=(const ThemeUpload &) = delete;
    ThemeUpload(ThemeUpload &&other);
    ThemeUpload &operator=(ThemeUpload &&other);
    ~ThemeUpload();

private:
    ThemeUpload(int fd, size_t length, bool json, bool keep_alive);
    void drop();

    int fd = -1;
    size_t left = 0;
    bool json = false;
    bool keep_alive = false;
};

} // namespace nhttp::printer
