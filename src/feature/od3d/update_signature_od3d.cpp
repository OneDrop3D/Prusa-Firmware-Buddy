/// @file
#include "update_signature_od3d.hpp"

#include <array>

#include <mbedtls/base64.h>
#include <mbedtls/ecdsa.h>
#include <mbedtls/sha256.h>

namespace od3d::update {

bool signature_ok(std::string_view text, std::string_view base64, std::span<const uint8_t, 65> key) {
    const auto bytes = [](std::string_view s) { return reinterpret_cast<const unsigned char *>(s.data()); };
    std::array<uint8_t, 80> der; // 72 octets au plus en P-256
    size_t der_size = 0;
    std::array<uint8_t, 32> hash;
    if (mbedtls_base64_decode(der.data(), der.size(), &der_size, bytes(base64), base64.size()) != 0
        || mbedtls_sha256_ret(bytes(text), text.size(), hash.data(), 0) != 0) {
        return false;
    }
    mbedtls_ecdsa_context ctx;
    mbedtls_ecdsa_init(&ctx);
    const bool ok = mbedtls_ecp_group_load(&ctx.grp, MBEDTLS_ECP_DP_SECP256R1) == 0
        && mbedtls_ecp_point_read_binary(&ctx.grp, &ctx.Q, key.data(), key.size()) == 0
        && mbedtls_ecp_check_pubkey(&ctx.grp, &ctx.Q) == 0
        && mbedtls_ecdsa_read_signature(&ctx, hash.data(), hash.size(), der.data(), der_size) == 0;
    mbedtls_ecdsa_free(&ctx);
    return ok;
}

} // namespace od3d::update
