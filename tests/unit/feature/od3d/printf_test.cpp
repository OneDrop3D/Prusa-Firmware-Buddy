// OneDrop3D (plantage du 26/12) : le snprintf de l'imprimante (lib/printf), pas celui de l'ordinateur, qui pardonnait.
#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <string>
#include <string_view>

extern "C" {
int snprintf_(char *buffer, size_t count, const char *format, ...);
void _putchar(char) {}
}

namespace {
template <class... Args>
std::string print(const char *format, Args... args) {
    char out[64];
    const int n = snprintf_(out, sizeof(out), format, args...);
    CHECK(n == int(std::string_view(out).size()));
    return out;
}
} // namespace

TEST_CASE("printf : un texte vide ou nul n'est pas lu") {
    const std::string_view none; // data() nul : lire l'adresse 0 arrête l'imprimante (MPU)
    CHECK(print("%.*s...%.*s", 5, "Socle final", int(none.size()), none.data()) == "Socle...");
    CHECK(print("%s", static_cast<const char *>(nullptr)) == "");
    CHECK(print("[%4s|%-4s]", static_cast<const char *>(nullptr), static_cast<const char *>(nullptr)) == "[    |    ]");
}

TEST_CASE("printf : les autres textes comme avant") {
    CHECK(print("%.*s", 0, "abc") == "");
    CHECK(print("%.2s|%s|%5s|%-5s|", "abc", "abc", "abc", "abc") == "ab|abc|  abc|abc  |");
}
