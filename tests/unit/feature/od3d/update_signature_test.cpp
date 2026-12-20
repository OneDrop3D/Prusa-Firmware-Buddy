// OneDrop3D : signature des mises à jour (update_signature_od3d.hpp), avec le mbedtls de l'imprimante. L'annonce vient de
// utils/od3d/signer_maj.py (openssl) et d'une clé jetable.
#include <feature/od3d/update_math_od3d.hpp>
#include <feature/od3d/update_signature_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <array>
#include <string>

using namespace od3d::update;

namespace {
const std::string text = "OD3D-MAJ 1 coreone 18367 5371492 f9cd15dea57bbc110062df9876119ce62642a192e1a1a5445db460dfdc5392e5 9.2.1.56";
const std::string signature = "MEYCIQCto2JvZr2ehff8Id/8/8E8cgpC3wl3oINAE2aFjDHCNgIhAIKOpv41Jt9xaYPR8dreM+30P4YxqGPuJi0OXk+M7WAl";
constexpr std::array<uint8_t, 65> key { 0x04, 0xe1, 0xbc, 0xf6, 0xeb, 0x4c, 0xa5, 0xad, 0xeb, 0xb7, 0xbc, 0xba, 0x54, 0x69, 0xaa, 0xe1, 0x57, 0xe9, 0x51, 0x8c, 0xc3, 0x13, 0xe6, 0x17, 0x51, 0xe7, 0xd0, 0x9e, 0x68, 0xb1, 0xda, 0xcd, 0x1e, 0xf8, 0xce, 0x08, 0x5d, 0x88, 0x93, 0x0e, 0x09, 0x0c, 0x8b, 0x50, 0x89, 0xe0, 0xd2, 0xf7, 0x8b, 0x8f, 0xe3, 0x29, 0x2c, 0x38, 0xb5, 0xfc, 0x5e, 0xef, 0x9f, 0x54, 0x4d, 0x9a, 0x54, 0x41, 0xd9 };
} // namespace

TEST_CASE("update signature: the signed manifest is accepted") {
    const std::string file = text + "\n" + signature + "\n";
    const auto m = parse(file, "coreone");
    REQUIRE(m);
    CHECK(m->build == 18367);
    CHECK(signature_ok(m->signed_text, m->signature, key));
}

TEST_CASE("update signature: anything else is refused") {
    for (size_t i = 0; i < text.size(); ++i) { // un seul caractère changé, où qu'il soit
        std::string changed = text;
        changed[i] ^= 1;
        CHECK_FALSE(signature_ok(changed, signature, key));
    }
    CHECK_FALSE(signature_ok(text + " ", signature, key));
    CHECK_FALSE(signature_ok(text, "", key));
    CHECK_FALSE(signature_ok(text, "pas du base64 !", key));
    CHECK_FALSE(signature_ok(text, signature.substr(0, 40), key));
    CHECK_FALSE(signature_ok(text, signature + signature, key));
    std::string changed = signature;
    changed[20] = changed[20] == 'A' ? 'B' : 'A';
    CHECK_FALSE(signature_ok(text, changed, key));
    auto other = key;
    other[40] ^= 1; // plus un point de la courbe
    CHECK_FALSE(signature_ok(text, signature, other));
    CHECK_FALSE(signature_ok(text, signature, std::array<uint8_t, 65> {})); // aucune clé
}
