// OneDrop3D : ThemeUpload (thèmes personnels, nhttp/theme_upload.cpp) est dans le variant des états de connexion ; ces
// tests ne l'utilisent pas, il suffit qu'il existe
#include <nhttp/handler.h>

namespace nhttp::printer {

ThemeUpload::ThemeUpload(int fd, size_t length, bool json, bool keep_alive)
    : fd(fd)
    , left(length)
    , json(json)
    , keep_alive(keep_alive) {}

ThemeUpload::ThemeUpload(ThemeUpload &&other)
    : fd(other.fd)
    , left(other.left)
    , json(other.json) {
    other.left = 0;
}

ThemeUpload &ThemeUpload::operator=(ThemeUpload &&other) {
    fd = other.fd;
    left = other.left;
    json = other.json;
    other.left = 0;
    return *this;
}

ThemeUpload::~ThemeUpload() = default;

void ThemeUpload::drop() {}

void ThemeUpload::step(std::string_view, bool, uint8_t *, size_t, handler::Step &out) {
    out = handler::Step { 0, 0, handler::Terminating::for_handling(http::ConnectionHandling::Close) };
}

} // namespace nhttp::printer
