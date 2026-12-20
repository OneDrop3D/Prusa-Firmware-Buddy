// OneDrop3D : textes de l'interface G (titres des menus Prusa, coupe « ... »).
#include <gui/od3d/text_od3d.hpp>

#include <catch2/catch_test_macros.hpp>
#include <string>

namespace {

std::string titled(const char *s, bool nouns = false) {
    char buf[64];
    strcpy(buf, s);
    od3d::text::title_case(buf, nouns);
    return buf;
}

std::string cut(const char *s, size_t n) {
    char buf[64];
    strcpy(buf, s);
    od3d::text::ellipsize(buf, n);
    return buf;
}

} // namespace

TEST_CASE("titre : capitales Prusa → casse de la maquette") {
    CHECK(titled("RÉSEAU") == "Réseau");
    CHECK(titled("ÉTAT DU RÉSEAU") == "État du réseau");
    CHECK(titled("LANGUE & HEURE") == "Langue & heure");
    CHECK(titled("TÊTE D'IMPRESSION") == "Tête d'impression");
    CHECK(titled("RÉGLAGES WI-FI") == "Réglages Wi-Fi");
    CHECK(titled("PRUSA CONNECT") == "Prusa Connect");
    CHECK(titled("PRUSALINK") == "PrusaLink");
    CHECK(titled("MMU") == "MMU");
    CHECK(titled("SYSTÈME") == "Système");
    CHECK(titled("INFOS VERSION") == "Infos version");
    CHECK(titled("DÉPLACEMENT DE L'AXE Z") == "Déplacement de l'axe Z");
    CHECK(titled("CALIBRATION XY") == "Calibration XY");
    CHECK(titled("AXE X") == "Axe X");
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

TEST_CASE("coupe : n caractères affichés, « ... » compris") {
    CHECK(cut("Interface utilisateur", 21) == "Interface utilisateur");
    CHECK(cut("Interface utilisateur", 19) == "Interface utilis...");
    CHECK(cut("Réglages Wi-Fi", 8) == "Régla...");
    CHECK(cut("abc", 2) == "");
}

namespace {

std::string wrapped(const char *s, size_t columns, uint8_t max_lines = UINT8_MAX, uint8_t *lines = nullptr) {
    char buf[128];
    strcpy(buf, s);
    const uint8_t n = od3d::text::wrap(buf, columns, max_lines);
    if (lines) {
        *lines = n;
    }
    return buf;
}

} // namespace

TEST_CASE("paragraphe : coupé aux espaces (une seule coupure pour tous les textes)") {
    // Ceux de measure::wrap (Atelier)
    CHECK(wrapped("ab cd ef", 5) == "ab cd\nef");
    CHECK(wrapped("ab cd ef", 4) == "ab\ncd\nef");
    CHECK(wrapped("abcdefg h", 3) == "abcdefg\nh"); // un mot trop long reste entier
    CHECK(wrapped("\xC3\xA9t\xC3\xA9 ab", 6) == "\xC3\xA9t\xC3\xA9 ab"); // « é » : un caractère
    CHECK(wrapped("a\nbc de", 5) == "a\nbc de");
    // Ceux de print_info::wrap_lines (alertes d'« Avant l'impression »), lignes séparées par '\0'
    char text[] = "Emplacement 2 : 8 g requis, environ 5 g restants";
    CHECK(od3d::text::wrap(text, 25, UINT8_MAX, '\0') == 3);
    CHECK(std::string_view(text) == "Emplacement 2 : 8 g");
    CHECK(std::string_view(text + 20) == "requis, environ 5 g");
    CHECK(std::string_view(text + 40) == "restants");
    char accents[] = "Plateau : lit \xC3\xA0 60\xC2\xB0 au lieu de 45\xC2\xB0";
    CHECK(od3d::text::wrap(accents, 21, UINT8_MAX, '\0') == 2);
    CHECK(std::string_view(accents) == "Plateau : lit \xC3\xA0 60\xC2\xB0");
    char fits[] = "Court";
    CHECK(od3d::text::wrap(fits, 25, UINT8_MAX, '\0') == 1);
    // Celui des calibrations : au-delà de max_lines, la dernière ligne garde la suite
    uint8_t n = 0;
    CHECK(wrapped("un deux trois quatre cinq", 6, 2, &n) == "un\ndeux trois quatre cinq");
    CHECK(n == 2);
    CHECK(wrapped("", 6, 2, &n).empty());
    CHECK(n == 1);
}

TEST_CASE("paragraphe : pas de coupure entre un nombre et son unité, ni avant « : »") {
    using od3d::text::next_line;
    constexpr std::string_view pression = "Trop de pression : 60 g.";
    // 21 colonnes : « Trop de pression : 60 » tiendrait, « g. » partirait seul ; « 60 g. » passe à la ligne
    CHECK(pression.substr(0, next_line(pression, 0, 21).end) == "Trop de pression :");
    constexpr std::string_view feutre = "Un feutre peut le marquer : c'est normal.";
    // 25 colonnes : « Un feutre peut le marquer » tiendrait, « : » commencerait la ligne suivante
    CHECK(feutre.substr(0, next_line(feutre, 0, 25).end) == "Un feutre peut le");
    constexpr std::string_view degre = "Chauffe 215 \xC2\xB0" "C puis attendre";
    CHECK(degre.substr(0, next_line(degre, 0, 13).end) == "Chauffe");
    constexpr std::string_view mot = "Il reste 3 bobines vides";
    CHECK(mot.substr(0, next_line(mot, 0, 11).end) == "Il reste 3"); // « bobines » n'est pas une unité
}

TEST_CASE("paragraphe : next_line donne les lignes sans toucher au texte") {
    constexpr std::string_view s = "Chargez la bobine puis Continuer";
    using od3d::text::next_line;
    static_assert(next_line(s, 0, 10).end == 10 && next_line(s, 0, 10).next == 11); // « Chargez la »
    static_assert(next_line(s, 11, 10).end == 17); // « bobine » : « puis » ne tient plus
    const auto l = next_line(s, 11, 11);
    CHECK(s.substr(l.begin, l.end - l.begin) == "bobine puis");
    CHECK(l.columns_used == 11);
    const auto w = next_line("Supercalifragilistique court", 0, 10);
    CHECK(w.end == 22);
    CHECK(w.columns_used == 22); // plus que la ligne : l'appelant finit par « ... »
}

TEST_CASE("nom de fichier : l'extension du nom entier, coupé entre deux caractères") {
    const auto named = [](const char *name, bool strip, size_t size, size_t n) {
        char buf[64];
        od3d::text::file_name(name, strip, buf, size, n);
        return std::string(buf);
    };
    // PAGES-1 : coupé au tampon, le « . » de « 0.2mm » n'est pas pris pour l'extension
    CHECK(named("MonProjet_0.2mm_PLA_COREONEMMU3_2h14m.bgcode", true, 32, 22) == "MonProjet_0.2mm_PLA...");
    CHECK(named("MonProjet_0.15mm_PLA_COREONEMMU3_3h02m.bgcode", true, 32, 22) == "MonProjet_0.15mm_PL...");
    CHECK(named("Vase.gcode", true, 32, 22) == "Vase");
    CHECK(named("Dossier.v2", false, 32, 22) == "Dossier.v2");
    CHECK(named(".gcode", true, 32, 22) == ".gcode");
    // PAGES-2 : tout tient à l'écran mais pas au tampon : « ... » à la fin, jamais un demi-« ô »
    CHECK(named("Etagere_pour_le_garage_grande_largeur_80cm_PETG_COREONE.gcode", true, 48, 47) == "Etagere_pour_le_garage_grande_largeur_80cm_...");
    const std::string accents = named("Boîte à outils pour l'établi numéro 2 à côté de l'entrée.gcode", true, 48, 47);
    CHECK(accents.size() <= 47);
    CHECK(accents.ends_with("..."));
    CHECK((accents[accents.size() - 4] & 0xC0) != 0xC0); // pas d'octet de tête sans sa suite avant « ... »
    CHECK(named("court.gcode", true, 48, 47) == "court");
}
