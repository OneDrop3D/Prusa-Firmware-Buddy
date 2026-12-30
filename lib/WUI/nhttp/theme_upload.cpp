/**
 * \file
 *
 * OneDrop3D : thèmes personnels par PrusaLink (theme_upload.h, doc/od3d/THEME_PERSO.md § 4)
 */
#include "theme_upload.h"
#include "handler.h"
#include "../link_content/od3d_themes.h"

#include <feature/od3d/store_od3d.hpp>
#include <gui/od3d/theme_od3d.hpp>
#include <gui/od3d/theme_perso_od3d.hpp>
#include "marlin_client.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <utility>

using http::Method;
using http::Status;
using nhttp::handler::StatusPage;
namespace tp = od3d::theme_perso;

namespace nhttp::printer {

namespace {

    std::atomic<bool> uploading = false; ///< un envoi à la fois (le fichier d'à côté est unique)

    void tmp_path(char (&out)[96]) {
        snprintf(out, sizeof out, "%s/od3d_theme_net.tmp", tp::dir);
    }

    void list_path(char (&out)[96]) {
        snprintf(out, sizeof out, "%s/od3d_themes.json", tp::dir);
    }

    /// Code HTTP d'un refus (THEME_PERSO.md § 5)
    Status status_of(tp::Error e) {
        switch (e) {
        case tp::Error::ok:
            return Status::Created;
        case tp::Error::too_big:
            return Status::PayloadTooLarge;
        case tp::Error::full_count:
        case tp::Error::full_space:
        case tp::Error::no_space:
            return Status::InsufficientStorage;
        case tp::Error::busy:
            return Status::Conflict;
        case tp::Error::write:
        case tp::Error::read:
            return Status::InternalServerError;
        case tp::Error::not_found:
            return Status::NotFound;
        default:
            return Status::UnprocessableEntity; // le fichier lui-même est refusé
        }
    }

    /// UI-28 : pendant une impression, l'interface ne reconstruit pas l'écran ouvert et ne recharge pas le thème en place :
    /// son fichier ne doit pas changer sous elle (il est rangé ou retiré après) ; les autres thèmes sont rangés
    std::optional<uint8_t> kept_slot() {
        const uint8_t v = od3d_store().od3d_theme.get();
        if (!marlin_client::is_printing() || v < tp::stored_base || v >= tp::stored_base + tp::slots) {
            return std::nullopt;
        }
        return uint8_t(v - tp::stored_base);
    }

    StatusPage refuse(tp::Error e, bool json) {
        return StatusPage(status_of(e), StatusPage::CloseHandling::ErrorClose, json, std::nullopt, tp::code(e));
    }

    /// Texte JSON : guillemets et barres obliques inverses échappés (les autres caractères de contrôle sont refusés à
    /// l'entrée du thème)
    void put_json_text(int fd, const char *text) {
        char out[2 * tp::name_size + 2];
        size_t n = 0;
        out[n++] = '"';
        for (const char *p = text; *p && n + 3 < sizeof out; ++p) {
            if (*p == '"' || *p == '\\') {
                out[n++] = '\\';
            }
            out[n++] = *p;
        }
        out[n++] = '"';
        (void)::write(fd, out, n);
    }

    void put(int fd, const char *text) {
        (void)::write(fd, text, strlen(text));
    }

    /// Ferme le petit fichier fd qui vient d'être écrit, et l'envoie
    handler::ConnectionState send_list(int fd, const char *path, const handler::RequestParser &parser) {
        if (::close(fd) != 0) {
            return refuse(tp::Error::write, parser.accepts_json);
        }
        FILE *f = fopen(path, "rb");
        if (!f) {
            return refuse(tp::Error::read, parser.accepts_json);
        }
        handler::SendFile send(f, path, http::ContentType::ApplicationJson, parser.can_keep_alive(), parser.accepts_json, 0);
        send.disable_caching();
        return std::move(send);
    }

    /// La liste, écrite dans un petit fichier puis envoyée par SendFile (pas de tampon en RAM)
    handler::ConnectionState list(const handler::RequestParser &parser) {
        char path[96];
        list_path(path);
        const int fd = ::open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (fd < 0) {
            return refuse(tp::Error::write, parser.accepts_json);
        }
        uint8_t count = 0;
        const uint32_t used = tp::used(&count);
        const uint8_t stored = od3d_store().od3d_theme.get();
        char line[160];
        snprintf(line, sizeof line, "{\"version\":1,\"budget\":%lu,\"used\":%lu,\"free\":%lu,\"max\":%u,\"count\":%u,\"themes\":[", static_cast<unsigned long>(tp::budget),
            static_cast<unsigned long>(used), static_cast<unsigned long>(tp::room()), unsigned(tp::slots), unsigned(count));
        put(fd, line);
        bool first = true;
        tp::Header h;
        for (uint8_t s = 0; s < tp::slots; ++s) {
            if (!tp::read_slot(s, h)) {
                continue;
            }
            snprintf(line, sizeof line, "%s{\"id\":\"%08lx\",\"slot\":%u,\"name\":", first ? "" : ",", static_cast<unsigned long>(tp::id_of(h)), unsigned(s));
            put(fd, line);
            put_json_text(fd, h.name.data());
            put(fd, ",\"category\":");
            put_json_text(fd, h.category.data());
            snprintf(line, sizeof line, ",\"size\":%lu,\"crc\":\"%08lx\",\"active\":%s}", static_cast<unsigned long>(h.file_size), static_cast<unsigned long>(h.crc),
                stored == tp::stored_base + s ? "true" : "false");
            put(fd, line);
            first = false;
        }
        put(fd, "]}");
        return send_list(fd, path, parser);
    }

    /// Les thèmes d'origine puis les personnels, pour la maison connectée : la valeur à demander et le nom
    handler::ConnectionState home_list(const handler::RequestParser &parser) {
        char path[96];
        snprintf(path, sizeof path, "%s/od3d_home.json", tp::dir); // pas celui de list() : les deux peuvent partir en même temps
        const int fd = ::open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (fd < 0) {
            return refuse(tp::Error::write, parser.accepts_json);
        }
        const auto add = [fd](unsigned id, const char *name) {
            char line[24];
            snprintf(line, sizeof line, "%s{\"id\":%u,\"name\":", id ? "," : "[", id); // le premier est toujours Classique, 0
            put(fd, line);
            put_json_text(fd, name);
            put(fd, "}");
        };
        for (uint8_t i = 0; i < uint8_t(od3d::theme::Id::count); ++i) {
            add(i, od3d::theme::get(od3d::theme::Id(i)).name);
        }
        tp::Header h;
        for (uint8_t s = 0; s < tp::slots; ++s) {
            if (tp::read_slot(s, h)) {
                add(tp::stored_base + s, h.name.data());
            }
        }
        put(fd, "]");
        return send_list(fd, path, parser);
    }

    handler::ConnectionState remove(std::string_view id_text, const handler::RequestParser &parser) {
        uint32_t id = 0;
        bool ok = id_text.size() == 8;
        for (const char c : id_text) {
            const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                : c >= 'A' && c <= 'F'                                       ? c - 'A' + 10
                                                                              : -1;
            ok = ok && v >= 0;
            id = id << 4 | uint32_t(v & 15);
        }
        const auto slot = ok ? tp::find(id) : std::nullopt;
        if (!slot) {
            return refuse(tp::Error::not_found, parser.accepts_json);
        }
        // Le thème en place aussi : l'interface repasse en Classique (follow_theme_changes) ; pas pendant une impression
        if (slot == kept_slot()) {
            return refuse(tp::Error::busy, parser.accepts_json);
        }
        if (const tp::Error e = tp::remove(*slot); e != tp::Error::ok) {
            return refuse(e, parser.accepts_json);
        }
        return StatusPage(Status::NoContent, parser);
    }

} // namespace

std::variant<StatusPage, ThemeUpload> ThemeUpload::start(const handler::RequestParser &parser) {
    const bool json = parser.accepts_json;
    if (!parser.content_length.has_value()) {
        return StatusPage(Status::LengthRequired, StatusPage::CloseHandling::ErrorClose, json);
    }
    const size_t length = *parser.content_length;
    if (length > tp::max_file_size) {
        return refuse(tp::Error::too_big, json);
    }
    if (length < tp::header_size) {
        return refuse(tp::Error::too_small, json);
    }
    if (length > tp::disk_room()) {
        return refuse(tp::Error::no_space, json); // le budget de 2 Mo : install(), qui compte le thème remplacé (GUI-5)
    }
    if (uploading.exchange(true)) {
        return refuse(tp::Error::busy, json);
    }
    char path[96];
    tmp_path(path);
    const int fd = ::open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) {
        uploading = false;
        return refuse(tp::Error::write, json);
    }
    return ThemeUpload(fd, length, json, parser.can_keep_alive());
}

ThemeUpload::ThemeUpload(int fd, size_t length, bool json, bool keep_alive)
    : fd(fd)
    , left(length)
    , json(json)
    , keep_alive(keep_alive) {}

ThemeUpload::ThemeUpload(ThemeUpload &&other)
    : fd(std::exchange(other.fd, -1))
    , left(std::exchange(other.left, 0))
    , json(other.json)
    , keep_alive(other.keep_alive) {}

ThemeUpload &ThemeUpload::operator=(ThemeUpload &&other) {
    drop();
    fd = std::exchange(other.fd, -1);
    left = std::exchange(other.left, 0);
    json = other.json;
    keep_alive = other.keep_alive;
    return *this;
}

ThemeUpload::~ThemeUpload() {
    drop();
}

void ThemeUpload::drop() {
    if (fd >= 0) {
        // Envoi interrompu : le fichier d'à côté est effacé, rien n'est rangé
        ::close(fd);
        fd = -1;
        char path[96];
        tmp_path(path);
        ::unlink(path);
        uploading = false;
    }
}

void ThemeUpload::step(std::string_view input, bool terminated_by_client, uint8_t *, size_t, handler::Step &out) {
    const size_t n = std::min(input.size(), left);
    if (n && ::write(fd, input.data(), n) != ssize_t(n)) {
        drop();
        out = handler::Step { n, 0, refuse(tp::Error::write, json) };
        return;
    }
    left -= n;
    if (left) {
        if (terminated_by_client) {
            drop();
            out = handler::Step { n, 0, StatusPage(Status::BadRequest, StatusPage::CloseHandling::ErrorClose, json, std::nullopt, "truncated") };
        } else {
            out = handler::Step { n, 0, handler::Continue() };
        }
        return;
    }
    // Tout est là : vérifié en entier, puis rangé (ou effacé)
    const bool closed = ::close(fd) == 0;
    fd = -1;
    char path[96];
    tmp_path(path);
    uint8_t slot = 0;
    const tp::Error e = closed ? tp::install(path, &slot, kept_slot()) : (::unlink(path), tp::Error::write);
    uploading = false;
    if (e != tp::Error::ok) {
        out = handler::Step { n, 0, refuse(e, json) };
        return;
    }
    static char id[12]; // la page d'état ne garde qu'un pointeur sur son texte (comme od3d/pair)
    tp::Header h;
    snprintf(id, sizeof id, "%08lx", static_cast<unsigned long>(tp::read_slot(slot, h) ? tp::id_of(h) : 0));
    out = handler::Step { n, 0, StatusPage(Status::Created, keep_alive ? StatusPage::CloseHandling::KeepAlive : StatusPage::CloseHandling::Close, json, std::nullopt, id) };
}

} // namespace nhttp::printer

namespace nhttp::link_content {

handler::ConnectionState od3d_home_themes(const handler::RequestParser &parser) {
    return printer::home_list(parser);
}

handler::ConnectionState od3d_themes(std::string_view rest, const handler::RequestParser &parser) {
    if (rest.empty() || rest == "/") {
        switch (parser.method) {
        case Method::Get:
            return printer::list(parser);
        case Method::Put:
        case Method::Post: {
            auto upload = printer::ThemeUpload::start(parser);
            handler::ConnectionState state;
            std::visit([&](auto &&u) { state = std::move(u); }, std::move(upload));
            return state;
        }
        default:
            return StatusPage(Status::MethodNotAllowed, StatusPage::CloseHandling::ErrorClose, parser.accepts_json);
        }
    }
    if (rest.front() == '/' && parser.method == Method::Delete) {
        return printer::remove(rest.substr(1), parser);
    }
    return StatusPage(parser.method == Method::Delete ? Status::NotFound : Status::MethodNotAllowed, StatusPage::CloseHandling::ErrorClose, parser.accepts_json);
}

} // namespace nhttp::link_content
