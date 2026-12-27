// OneDrop3D : textes de l'interface G (titres des menus Prusa, coupe « ... »).
#include <gui/od3d/text_od3d.hpp>

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <string>

namespace {

std::string titled(const char *s, bool nouns = false) {
    char buf[64];
    strcpy(buf, s);
    od3d::text::title_case(buf, nouns);
    return buf;
}

/// La place que prend s : les largeurs se donnent par le texte qui doit tenir juste
constexpr int as(std::string_view s) {
    return od3d::text::width(s);
}

std::string cut(const char *s, int max) {
    char buf[64];
    strcpy(buf, s);
    od3d::text::ellipsize(buf, max);
    return buf;
}

} // namespace

TEST_CASE("coupe : « ... » ne déborde jamais du tampon") {
    std::array<char, 24> buf {};
    strcpy(buf.data(), "iiiiiiiiiiiiiiiiiiiiiiM"); // 23 lettres, la dernière plus large que « ... »
    od3d::text::ellipsize(buf, od3d::text::width(buf.data()) - 1);
    CHECK(strlen(buf.data()) <= 23);
    CHECK(std::string_view(buf.data()).ends_with("..."));
}

TEST_CASE("titre : capitales Prusa → casse de la maquette") {
    CHECK(titled("RÉSEAU") == "Réseau");
    CHECK(titled("ÉTAT DU RÉSEAU") == "État du réseau");
    CHECK(titled("LANGUE & HEURE") == "Langue & heure");
    CHECK(titled("TÊTE D'IMPRESSION") == "Tête d'impression");
    CHECK(titled("RÉGLAGES WI-FI") == "Réglages Wi-Fi");
    CHECK(titled("PRUSA CONNECT") == "Prusa Connect");
    CHECK(titled("PRUSALINK") == "PrusaLink");
    CHECK(titled("FONCTIONS PRUSA") == "Fonctions Prusa");
    CHECK(titled("OK") == "OK");
    CHECK(titled("DÉTAILS") == "Détails");
    CHECK(titled("MMU") == "MMU");
    CHECK(titled("SYSTÈME") == "Système");
    CHECK(titled("INFOS VERSION") == "Infos version");
    CHECK(titled("DÉPLACEMENT DE L'AXE Z") == "Déplacement de l'axe Z");
    CHECK(titled("CALIBRATION XY") == "Calibration XY");
    CHECK(titled("AXE X") == "Axe X");
}

TEST_CASE("majuscule d'un texte seul sur sa ligne, dans les six langues") {
    const auto cap = [](std::string s) {
        od3d::text::capitalize(s.data());
        return s;
    };
    CHECK(cap("blanc") == "Blanc");
    CHECK(cap("černá") == "Černá");
    CHECK(cap("šedá") == "Šedá");
    CHECK(cap("žlutá") == "Žlutá");
    CHECK(cap("żółty") == "Żółty");
    CHECK(cap("échec") == "Échec");
    for (const char *const kept : { "", "Vert", "À mesurer", "2 PLA", "·" }) {
        CHECK(cap(kept) == kept);
    }
}

TEST_CASE("titre : capitales de Latin étendu-A (tchèque, polonais)") {
    CHECK(titled("VŠECHNY NÁSTROJE") == "Všechny nástroje");
    CHECK(titled("JAZYK A ČAS") == "Jazyk a čas");
    CHECK(titled("ČISTÍTKO TRYSKY") == "Čistítko trysky");
    CHECK(titled("WSZYSTKIE NARZĘDZIA") == "Wszystkie narzędzia");
    CHECK(titled("BŁĄD KOMUNIKACJI") == "Błąd komunikacji");
    CHECK(titled("ZAŻÓŁĆ GĘŚLĄ JAŹŃ ĽŔŤ ŐŰ") == "Zażółć gęślą jaźń ľŕť őű");
    CHECK(titled("AĿ") == "Aŀ"); // Ŀ (U+013F, C4 BF) → ŀ (U+0140, C5 80)
}

TEST_CASE("titre : en allemand, les noms gardent leur capitale") {
    CHECK(titled("PLATINEN INFO", true) == "Platinen Info");
    CHECK(titled("SPRACHE & ZEIT", true) == "Sprache & Zeit");
    CHECK(titled("TEMPERATUR & LÜFTER", true) == "Temperatur & Lüfter");
    CHECK(titled("KALIBRIERUNG DES TÜRSENSORS", true) == "Kalibrierung des Türsensors");
    CHECK(titled("Z-ACHSE BEWEGEN", true) == "Z-Achse bewegen");
    CHECK(titled("ERSTE-SCHICHT-KALIBRIERUNG", true) == "Erste-Schicht-Kalibrierung");
    CHECK(titled("WI-FI EINSTELLUNGEN", true) == "Wi-Fi Einstellungen");
    CHECK(titled("ÜBERSPRINGEN", true) == "Überspringen");
    CHECK(titled("DIE EINSTELLUNGEN", true) == "Die Einstellungen"); // 1er mot : capitale
}

TEST_CASE("titre : déjà en casse mixte, inchangé") {
    CHECK(titled("Fonctions OneDrop3D") == "Fonctions OneDrop3D");
    CHECK(titled("Températures") == "Températures");
    CHECK(titled("") == "");
}

TEST_CASE("mesure : chaque lettre a sa chasse, les chiffres la même") {
    using od3d::text::fit;
    using od3d::text::width;
    static_assert(width("il") < width("WM"));
    for (const char d : { '1', '2', '3', '4', '5', '6', '7', '8', '9' }) {
        for (const auto role : { od3d::style::font_body, od3d::style::font_title, od3d::style::font_value, od3d::style::font_hero }) {
            CHECK(width({ &d, 1 }, role) == width("0", role)); // une température ne tremble pas
        }
    }
    static_assert(width("\xC3\xA9t\xC3\xA9") == width("\xC3\xA9") + width("t\xC3\xA9")); // en UTF-8
    static_assert(width("ab\ncdef") == width("ab")); // la première ligne
    static_assert(width("\xE6\x97\xA5") == width("?")); // absent de la police
    static_assert(width("") == 0);
    static_assert(fit("\xC3\xA9\xC3\xA9", width("\xC3\xA9") + 1).bytes == 2 && !fit("\xC3\xA9\xC3\xA9", width("\xC3\xA9") + 1).whole); // jamais un demi-caractère
}

TEST_CASE("coupe : à une largeur, « ... » compris") {
    CHECK(cut("Interface utilisateur", as("Interface utilisateur")) == "Interface utilisateur");
    CHECK(cut("Interface utilisateur", as("Interface utilisateur") - 1) == "Interface utilisate...");
    CHECK(cut("Réglages Wi-Fi", as("Régla...")) == "Régla...");
    CHECK(cut("abc", as("...") - 1) == "");
}

namespace {

std::string wrapped(const char *s, int max, uint8_t max_lines = UINT8_MAX, uint8_t *lines = nullptr) {
    char buf[128];
    strcpy(buf, s);
    const uint8_t n = od3d::text::wrap(buf, max, max_lines);
    if (lines) {
        *lines = n;
    }
    return buf;
}

} // namespace

TEST_CASE("paragraphe : coupé aux espaces (une seule coupure pour tous les textes)") {
    // Ceux de measure::wrap (Atelier)
    CHECK(wrapped("ab cd ef", as("ab cd")) == "ab cd\nef");
    CHECK(wrapped("ab cd ef", as("ab cd") - 1) == "ab\ncd ef");
    CHECK(wrapped("abcdefg h", as("abc")) == "abcdefg\nh"); // un mot trop long reste entier
    CHECK(wrapped("\xC3\xA9t\xC3\xA9 ab", as("\xC3\xA9t\xC3\xA9 ab")) == "\xC3\xA9t\xC3\xA9 ab"); // « é » : un caractère
    CHECK(wrapped("a\nbc de", as("bc de")) == "a\nbc de");
    // Ceux de print_info::wrap_lines (alertes d'« Avant l'impression »), lignes séparées par '\0'
    char text[] = "Emplacement 2 : 8 g requis, environ 5 g restants";
    CHECK(od3d::text::wrap(text, as("Emplacement 2 : 8 g"), UINT8_MAX, '\0') == 3);
    CHECK(std::string_view(text) == "Emplacement 2 : 8 g");
    CHECK(std::string_view(text + 20) == "requis, environ 5 g");
    CHECK(std::string_view(text + 40) == "restants");
    char accents[] = "Plateau : lit \xC3\xA0 60\xC2\xB0 au lieu de 45\xC2\xB0";
    CHECK(od3d::text::wrap(accents, as("Plateau : lit \xC3\xA0 60\xC2\xB0"), UINT8_MAX, '\0') == 2);
    CHECK(std::string_view(accents) == "Plateau : lit \xC3\xA0 60\xC2\xB0");
    char fits[] = "Court";
    CHECK(od3d::text::wrap(fits, as("Court"), UINT8_MAX, '\0') == 1);
    // Celui des calibrations : au-delà de max_lines, la dernière ligne garde la suite
    uint8_t n = 0;
    CHECK(wrapped("un deux trois quatre cinq", as("deux"), 2, &n) == "un\ndeux trois quatre cinq");
    CHECK(n == 2);
    CHECK(wrapped("", 50, 2, &n).empty());
    CHECK(n == 1);
}

TEST_CASE("paragraphe : pas de coupure entre un nombre et son unité, ni avant « : »") {
    using od3d::text::next_line;
    constexpr std::string_view pression = "Trop de pression : 60 g.";
    // « Trop de pression : 60 » tiendrait, « g. » partirait seul ; « 60 g. » passe à la ligne
    CHECK(pression.substr(0, next_line(pression, 0, as("Trop de pression : 60")).end) == "Trop de pression :");
    constexpr std::string_view feutre = "Un feutre peut le marquer : c'est normal.";
    // « Un feutre peut le marquer » tiendrait, « : » commencerait la ligne suivante
    CHECK(feutre.substr(0, next_line(feutre, 0, as("Un feutre peut le marquer")).end) == "Un feutre peut le");
    constexpr std::string_view degre = "Chauffe 215 \xC2\xB0" "C puis attendre";
    CHECK(degre.substr(0, next_line(degre, 0, as("Chauffe 215 \xC2\xB0")).end) == "Chauffe");
    constexpr std::string_view mot = "Il reste 3 bobines vides";
    CHECK(mot.substr(0, next_line(mot, 0, as("Il reste 3 ")).end) == "Il reste 3"); // « bobines » n'est pas une unité
    // Les guillemets restent avec leur mot, au début comme à la fin de la ligne
    constexpr std::string_view cite = "Touchez \xC2\xAB Non \xC2\xBB pour finir";
    CHECK(cite.substr(0, next_line(cite, 0, as("Touchez \xC2\xAB")).end) == "Touchez");
    CHECK(cite.substr(0, next_line(cite, 0, as("Touchez \xC2\xAB Non")).end) == "Touchez");
    CHECK(cite.substr(0, next_line(cite, 0, as("Touchez \xC2\xAB Non \xC2\xBB")).end) == "Touchez \xC2\xAB Non \xC2\xBB");
}

TEST_CASE("paragraphe : lignes de longueurs proches, jamais plus étroites que leur plus long mot") {
    using od3d::text::balanced;
    CHECK(balanced("Recommencez.", 400) >= as("Recommencez.")); // seul, il disparaissait (26/12)
    CHECK(balanced("Fichier_sans_espace", as("Fichier")) == as("Fichier")); // plus long que la place : elle ne bouge pas
    const char *deux = "Bobine 2 trop courte, reste 120 g";
    const int max = as("Bobine 2 trop courte, reste"), width = balanced(deux, max);
    CHECK(width < max);
    CHECK(wrapped(deux, width) == "Bobine 2 trop\ncourte, reste 120 g");
}

TEST_CASE("paragraphe : next_line donne les lignes sans toucher au texte") {
    constexpr std::string_view s = "Chargez la bobine puis Continuer";
    using od3d::text::next_line;
    static_assert(next_line(s, 0, as("Chargez la")).end == 10 && next_line(s, 0, as("Chargez la")).next == 11); // « Chargez la »
    static_assert(next_line(s, 11, as("bobine puis") - 1).end == 17); // « bobine » : « puis » ne tient plus
    const auto l = next_line(s, 11, as("bobine puis"));
    CHECK(s.substr(l.begin, l.end - l.begin) == "bobine puis");
    CHECK(l.width == as("bobine puis"));
    const auto w = next_line("Supercalifragilistique court", 0, 80);
    CHECK(w.end == 22);
    CHECK(w.width > 80); // plus que la ligne : l'appelant finit par « ... »
}

TEST_CASE("message : la première phrase passe en titre, jamais une abréviation ni un nombre") {
    const auto split = [](const char *text) {
        std::array<char, 80> s {};
        strlcpy(s.data(), text, s.size());
        od3d::text::split_first_sentence(s.data());
        return std::string(s.data());
    };
    CHECK(split("Imprimante occupée. Réessayez plus tard.") == "Imprimante occupée.\nRéessayez plus tard.");
    CHECK(split("Le MMU ne répond pas. Éteignez-le. Puis attendez.") == "Le MMU ne répond pas.\nÉteignez-le. Puis attendez."); // « É » : deux octets
    CHECK(split("Env. 10 min, puis fini.") == "Env. 10 min, puis fini.");
    CHECK(split("Stop?\nLost. Forever.") == "Stop?\nLost. Forever."); // déjà coupé
    CHECK(split("Une seule phrase.") == "Une seule phrase.");
}
