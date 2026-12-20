/// @file
/// OneDrop3D : signature d'une annonce de mise à jour (ECDSA P-256 sur le SHA-256 du texte, DER en base64 : ce que donne
/// « openssl dgst -sha256 -sign »). Le relais passe en HTTP simple : c'est la seule garantie d'origine.
#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace od3d::update {

bool signature_ok(std::string_view text, std::string_view base64, std::span<const uint8_t, 65> key);

} // namespace od3d::update
