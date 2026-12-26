// OneDrop3D : les textes de l'interface dans les fichiers de langue (lang/texts_od3d.hpp). La lecture des textes écrits dans
// _("…") à la compilation, puis les vrais fichiers de compile_mo.py et mo_rapide.py : chaque adresse donne le même texte
// que la recherche de Prusa dans le .mo de msgfmt, dans deux langues et en anglais.
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

#include "i18n.h" // après la bibliothèque standard : ses macros textdomain() cassent le <libintl.h> de la glibc
#include "texts_od3d.hpp"
#include "translation_provider_FILE.hpp"

namespace {

std::string text(const string_view_utf8 &s) {
    char buffer[2048];
    s.copyToRAM(buffer, sizeof(buffer));
    return buffer;
}

std::string content(const char *path) {
    std::ifstream file(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(file), {} };
}

const char *address(size_t offset) { return reinterpret_cast<const char *>(od3d::texts::first + offset); }

constexpr const char *constexpr_label = N_("Label");

struct Item {
    const char *label = N_("Label");
    const char *key() const { return OD3D_TEXT_KEY(label); }
};

} // namespace

TEST_CASE("texts : _() lit le texte comme le compilateur", "[od3d][texts]") {
#define SAME(literal)                                         \
    CHECK(std::strcmp(OD3D_TEXT_KEY(literal), literal) == 0); \
    CHECK(std::strlen(OD3D_TEXT_KEY(literal)) == sizeof(literal) - 1)
    SAME("Settings");
    SAME("Two\nlines\t\"quoted\" \\ %d %%");
    SAME("60 \xC2\xB0"
         "C"); // littéraux collés
    SAME("d\u00e9j\u00e0 \303\251");
    SAME("un " /* commentaire */ "deux");
#undef SAME
    CHECK(OD3D_TEXT_KEY("Label") == static_cast<const char *>(N_("Label"))); // un seul texte pour _() et N_()
}

TEST_CASE("texts : _() laisse passer tout ce qui n'est pas écrit sur place", "[od3d][texts]") {
    char ram[] = "in RAM";
    const char *pointer = ram;
    const bool yes = pointer[0] == 'i';
    CHECK(OD3D_TEXT_KEY(ram) == ram);
    CHECK(OD3D_TEXT_KEY(pointer) == ram);
    CHECK(OD3D_TEXT_KEY(constexpr_label) == constexpr_label);
    CHECK(OD3D_TEXT_KEY(N_("Label")) == constexpr_label);
    CHECK(OD3D_TEXT_KEY(yes ? N_("Yes") : N_("No")) == static_cast<const char *>(N_("Yes")));
    CHECK(Item {}.key() == constexpr_label);
    CHECK([&] { return OD3D_TEXT_KEY(pointer); }() == ram);
    CHECK(*OD3D_TEXT_KEY("") == '\0');

    constexpr od3d::texts::InFlash kept = N_("Label");
    CHECK(std::strcmp(kept, "Label") == 0);
    CHECK(static_cast<const char *>(kept) != constexpr_label);
}

TEST_CASE("texts : chaque adresse donne sa traduction, l'anglais sinon", "[od3d][texts]") {
    const std::string section = content(OD3D_MO_DIR "/firmware.bin.texts");
    REQUIRE(section.size() > 50000);
    for (const char *lang : { "fr", "de", "en" }) {
        const std::string plain_path = std::string(OD3D_MO_DIR "/") + lang + ".msgfmt.mo", path = std::string(OD3D_MO_DIR "/") + lang + ".mo";
        const FILETranslationProvider plain(plain_path.c_str()), ours(path.c_str());
        size_t translated = 0;
        for (size_t place = 0; place < section.size();) {
            const std::string english = section.c_str() + place;
            const std::string expected = english.empty() ? "" : text(plain.GetText(english.c_str())); // sans fichier : l'anglais
            INFO(lang << " " << english);
            REQUIRE(text(ours.GetText(address(place))) == expected);
            translated += expected != english;
            place = (place + english.size()) / 4 * 4 + 4;
        }
        CHECK((translated > 1000) == (std::string(lang) != "en"));

        // Un texte resté dans le firmware se cherche par son contenu, même depuis la RAM (écran d'erreur)
        const char in_firmware[] = "Emergency stop invoked by G-code (M112).";
        CHECK(text(ours.GetText(in_firmware)) == text(plain.GetText(in_firmware)));
        CHECK((text(ours.GetText(in_firmware)) == in_firmware) == (std::string(lang) == "en"));
        CHECK(text(ours.GetText("OD3D test: no translation for this text")) == "OD3D test: no translation for this text");
        CHECK(text(ours.GetText("")).empty());
        if (std::string(lang) != "en") {
            CHECK(text(ours.GetText(address(0x000FFFFC))) == "?"); // hors du fichier : jamais autre chose qu'un texte lisible
        }
    }
}

TEST_CASE("texts : un texte de fichier se copie comme un texte de la RAM, coupé au même endroit", "[od3d][texts]") {
    const FILETranslationProvider fr(OD3D_MO_DIR "/fr.mo");
    const std::string section = content(OD3D_MO_DIR "/firmware.bin.texts");
    size_t cut_in_a_letter = 0;
    for (size_t place = 0; place < 8000;) {
        const string_view_utf8 view = fr.GetText(address(place));
        const std::string whole = text(view);
        for (size_t size = 1; size < whole.size() + 3; ++size) {
            std::string from_file(size, '#'), from_ram(size, '#');
            const string_view_utf8 ram = string_view_utf8::MakeRAM(whole.c_str());
            REQUIRE(view.copyToRAM(from_file.data(), size) == ram.copyToRAM(from_ram.data(), size));
            REQUIRE(std::string(from_file.c_str()) == from_ram.c_str());
            cut_in_a_letter += size > 1 && size <= whole.size() && std::strlen(from_ram.c_str()) < size - 1;
            REQUIRE(view.copyBytesToRAM(from_file.data(), size) == ram.copyBytesToRAM(from_ram.data(), size));
            REQUIRE(std::string(from_file.c_str()) == from_ram.c_str());
        }
        place = (place + std::strlen(section.c_str() + place)) / 4 * 4 + 4;
    }
    CHECK(cut_in_a_letter > 20);
}

TEST_CASE("texts : fichier absent ou d'un autre firmware", "[od3d][texts]") {
    const FILETranslationProvider missing("nOnExIsTiNg.mo"), plain(OD3D_MO_DIR "/fr.msgfmt.mo");
    CHECK(text(missing.GetText("Settings")) == "Settings");
    CHECK(text(missing.GetText(address(0))) == "?");
    CHECK(text(plain.GetText(address(0))) == "?"); // un .mo sans nos places
    StringViewUtf8Parameters<16> params;
    CHECK(text(missing.GetText(address(0)).formatted(params, 5, "x")) == "?"); // formatted() arrête sinon le firmware : pas de « % »
}
