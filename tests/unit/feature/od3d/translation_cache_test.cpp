// OneDrop3D (T112) : places des traductions gardées en RAM (lang/translation_cache_od3d.hpp). La table seule, puis le
// fournisseur de Prusa sur deux vrais .mo (français, allemand) : le même texte que la recherche dans le fichier, jamais
// celui d'une autre langue ni d'une autre clé, et un fichier absent comme avant. OD3D_TRANSLATION_CACHE_ON_HOST : le
// cache sert aussi sur l'hôte (des textes littéraux seulement, comme sur l'imprimante).
#include "translation_cache_od3d.hpp"
#include "translation_provider_FILE.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>

using namespace od3d::translation_cache;

namespace {

std::string text(const string_view_utf8 &s) {
    char buffer[128];
    s.copyToRAM(buffer, sizeof(buffer));
    return buffer;
}

int fr_owner, de_owner;
constexpr char settings[] = "Settings";
constexpr char language[] = "Language";

} // namespace

TEST_CASE("translation_cache : une place rangée se retrouve, 0 veut dire « pas de traduction »", "[od3d][translation_cache]") {
    Table t;
    CHECK_FALSE(t.find(&fr_owner, settings));
    t.put(&fr_owner, settings, 1234);
    REQUIRE(t.find(&fr_owner, settings));
    CHECK(*t.find(&fr_owner, settings) == 1234);

    static constexpr char untranslated[] = "No translation here";
    t.put(&fr_owner, untranslated, 0);
    REQUIRE(t.find(&fr_owner, untranslated)); // une réponse : le texte anglais, sans chercher dans le fichier
    CHECK(*t.find(&fr_owner, untranslated) == 0);

    t.clear();
    CHECK_FALSE(t.find(&fr_owner, settings));
    CHECK_FALSE(t.find(&fr_owner, untranslated));
}

TEST_CASE("translation_cache : deux clés dans la même place, la clé entière décide", "[od3d][translation_cache]") {
    alignas(4) static constexpr char pool[4096] = {};
    const char *first = pool;
    const char *second = nullptr;
    for (size_t i = 4; i < sizeof(pool) && !second; i += 4) {
        if (Table::slot(pool + i) == Table::slot(first)) {
            second = pool + i;
        }
    }
    REQUIRE(second);
    const char *neighbour = first + 1; // même mot de 4 octets : même place, adresse différente
    REQUIRE(Table::slot(neighbour) == Table::slot(first));

    Table t;
    t.put(&fr_owner, first, 100);
    CHECK_FALSE(t.find(&fr_owner, second)); // jamais la traduction de la première
    CHECK_FALSE(t.find(&fr_owner, neighbour));
    t.put(&fr_owner, second, 200); // la seconde chasse la première
    CHECK_FALSE(t.find(&fr_owner, first));
    REQUIRE(t.find(&fr_owner, second));
    CHECK(*t.find(&fr_owner, second) == 200);
}

TEST_CASE("translation_cache : une autre langue ne lit rien et vide la table", "[od3d][translation_cache]") {
    Table t;
    t.put(&fr_owner, settings, 10);
    CHECK_FALSE(t.find(&de_owner, settings)); // jamais la place d'une autre langue
    t.put(&de_owner, language, 20);
    CHECK_FALSE(t.find(&fr_owner, settings)); // vidée au changement
    CHECK_FALSE(t.find(&de_owner, settings));
    CHECK(*t.find(&de_owner, language) == 20);
    t.put(&fr_owner, settings, 11); // retour au français : rien de l'allemand
    CHECK_FALSE(t.find(&de_owner, language));
    CHECK_FALSE(t.find(&fr_owner, language));
    CHECK(*t.find(&fr_owner, settings) == 11);
}

TEST_CASE("translation_cache : seuls les textes de la flash interne sont gardés sur l'imprimante", "[od3d][translation_cache]") {
    CHECK(in_internal_flash(0x08000000));
    CHECK(in_internal_flash(0x08123456));
    CHECK(in_internal_flash(0x081FFFFF));
    CHECK_FALSE(in_internal_flash(0x07FFFFFF));
    CHECK_FALSE(in_internal_flash(0x08200000));
    CHECK_FALSE(in_internal_flash(0x10000000)); // CCM
    CHECK_FALSE(in_internal_flash(0x20001000)); // RAM
    CHECK_FALSE(in_internal_flash(0));
}

TEST_CASE("translation_cache : deux recherches qui se croisent ne touchent pas la table", "[od3d][translation_cache]") {
    table.clear();
    {
        const Lookup mine;
        {
            const Lookup other; // un autre fil traduit pendant la mienne
            other.remember(&fr_owner, settings, 5);
        }
        mine.remember(&fr_owner, settings, 7); // j'ai pu lire au mauvais endroit
    }
    CHECK_FALSE(table.find(&fr_owner, settings));

    {
        const Lookup mine;
        mine.remember(&fr_owner, settings, 9); // seule : rangée
        const Lookup other;
        CHECK_FALSE(other.recall(&fr_owner, settings)); // pas pendant une autre recherche
    }
    REQUIRE(table.find(&fr_owner, settings));
    CHECK(*table.find(&fr_owner, settings) == 9);
    const Lookup alone;
    REQUIRE(alone.recall(&fr_owner, settings));
    CHECK(*alone.recall(&fr_owner, settings) == 9);
}

TEST_CASE("translation_cache : le fournisseur de Prusa avec deux vrais fichiers", "[od3d][translation_cache]") {
    table.clear();
    static constexpr char untranslated[] = "OD3D test: no translation for this text";
    const FILETranslationProvider fr(OD3D_MO_DIR "/fr.mo");
    const FILETranslationProvider de(OD3D_MO_DIR "/de.mo");
    const FILETranslationProvider missing("nOnExIsTiNg.mo");

    // Lue dans le fichier, rangée, puis lue dans le cache (sans le fseek de GetOffset : le lecteur se replace seul)
    CHECK(text(fr.GetText(language)) == "Langue");
    REQUIRE(table.find(&fr, language));
    CHECK(text(fr.GetText(settings)) == "Réglages");
    CHECK(text(fr.GetText(language)) == "Langue");
    const string_view_utf8 both[] = { fr.GetText(language), fr.GetText(settings) };
    CHECK(text(both[1]) == "Réglages"); // deux textes du même FILE lus l'un après l'autre
    CHECK(text(both[0]) == "Langue");

    // Pas de traduction : le texte anglais, rangé aussi
    CHECK(text(fr.GetText(untranslated)) == untranslated);
    REQUIRE(table.find(&fr, untranslated));
    CHECK(*table.find(&fr, untranslated) == 0);
    CHECK(text(fr.GetText(untranslated)) == untranslated);

    // Changement de langue : jamais le texte de la précédente
    CHECK(text(de.GetText(language)) == "Sprache");
    CHECK_FALSE(table.find(&fr, language));
    CHECK(text(de.GetText(language)) == "Sprache");
    CHECK(text(fr.GetText(language)) == "Langue");
    CHECK(text(de.GetText(language)) == "Sprache");

    // Fichier absent : le texte anglais, comme avant ; la table n'y est pour rien
    CHECK_FALSE(missing.EnsureFile());
    CHECK(text(missing.GetText(language)) == "Language");
    CHECK(text(missing.GetText(settings)) == "Settings");

    // Le fichier rouvert a pu changer : la table est vidée
    CHECK(text(fr.GetText(language)) == "Langue");
    REQUIRE(table.find(&fr, language));
    const FILETranslationProvider fr_again(OD3D_MO_DIR "/fr.mo");
    REQUIRE(fr_again.EnsureFile());
    CHECK_FALSE(table.find(&fr, language));
    CHECK(text(fr.GetText(language)) == "Langue");
}

TEST_CASE("translation_cache : la table rapide (utils/od3d/mo_rapide.py) donne les mêmes traductions", "[od3d][translation_cache]") {
    for (const char *lang : { "fr", "de" }) {
        const std::string plain = std::string(OD3D_MO_DIR "/") + lang + ".mo", fast = std::string(OD3D_MO_DIR "/") + lang + "-rapide.mo";
        FILE *const a = fopen(plain.c_str(), "rb"), *const b = fopen(fast.c_str(), "rb");
        REQUIRE(a);
        REQUIRE(b);
        gettext_hash_table before, after;
        REQUIRE(before.Init(a));
        REQUIRE(after.Init(b));
        const auto at = [](FILE *f, long offset) {
            std::string s;
            fseek(f, offset, SEEK_SET);
            for (int c; (c = fgetc(f)) > 0;) {
                s += char(c);
            }
            return s;
        };
        // Chaque texte anglais du fichier : la table des originaux, à la position donnée par l'en-tête
        uint32_t head[7];
        rewind(a);
        REQUIRE(fread(head, sizeof(head), 1, a) == 1);
        REQUIRE(head[2] > 2000);
        for (uint32_t i = 1; i < head[2]; ++i) {
            uint32_t place[2];
            fseek(a, head[3] + 8 * i, SEEK_SET);
            REQUIRE(fread(place, sizeof(place), 1, a) == 1);
            const std::string key = at(a, place[1]);
            const int32_t was = before.GetOffset(key.c_str()), now = after.GetOffset(key.c_str());
            INFO(key);
            REQUIRE(was > 0);
            REQUIRE(now > 0);
            REQUIRE(at(b, now) == at(a, was));
        }
        CHECK(after.GetOffset("OD3D test: no translation for this text") == gettext_hash_table::TranslationNotFound);
        CHECK(after.GetOffset("") == gettext_hash_table::TranslationNotFound);
        fclose(a);
        fclose(b);
    }
}
