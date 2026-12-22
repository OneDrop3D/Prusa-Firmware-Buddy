// OneDrop3D : métadonnées des G-codes, durées et anneau de focus des écrans d'impression (interface G).
#include <gui/od3d/print_info_od3d.hpp>

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string>

using namespace od3d::print_info;

TEST_CASE("durée du trancheur") {
    CHECK(parse_duration("2h 14m 3s") == 2 * 3600 + 14 * 60 + 3);
    CHECK(parse_duration("1d 2h 3m 4s") == 86400 + 2 * 3600 + 3 * 60 + 4);
    CHECK(parse_duration("45s") == 45);
    CHECK(parse_duration("") == 0);

    char buf[16];
    format_hm(2 * 3600 + 14 * 60 + 59, buf, sizeof(buf));
    CHECK(std::string(buf) == "2 h 14");
    format_hm(32 * 60, buf, sizeof(buf));
    CHECK(std::string(buf) == "32 min");
    format_hm(3600, buf, sizeof(buf));
    CHECK(std::string(buf) == "1 h 00");
}

TEST_CASE("nom d'une pièce : sans la fin de PrusaSlicer, sans tirets bas") {
    const auto part = [](const char *name, size_t n = 40, bool whole = false, bool folder = false) {
        char buf[64];
        part_name(name, folder, whole, buf, n);
        return std::string(buf);
    };
    const auto layer = [](const char *name) {
        char buf[8];
        layer_height(name, buf);
        return std::string(buf);
    };
    // Noms de PrusaSlicer, avec ou sans buse, machine, durée
    CHECK(part("Cube_0.2mm_PLA_COREONE_2h14m.bgcode") == "Cube");
    CHECK(layer("Cube_0.2mm_PLA_COREONE_2h14m.bgcode") == "0.2 mm");
    CHECK(part("Rocket_engine_0.4n_0.28mm_PLA_COREONE_19h9m.bgcode") == "Rocket engine");
    CHECK(layer("Rocket_engine_0.4n_0.28mm_PLA_COREONE_19h9m.bgcode") == "0.28 mm");
    CHECK(part("flowrate_0_0.4n_0.2mm_PCTG_Prusa CORE One HF_1h1m.gcode") == "flowrate 0");
    CHECK(part("Frame _0.2mm_PLA_Ellego Neptune 4 pro_2h8m.gcode") == "Frame");
    CHECK(part("MonProjet_0.15mm_PLA,PETG_COREONEMMU3_3h02m.bgcode") == "MonProjet");
    CHECK(part("Clip_cable_0.2mm_PLA.gcode") == "Clip cable");
    CHECK(part("Garage_80cm_PETG_COREONE.gcode") == "Garage 80cm");
    CHECK(layer("Garage_80cm_PETG_COREONE.gcode").empty());
    // Ce qui n'est pas la fin de PrusaSlicer reste
    CHECK(part("Deux \xC3\xA9"
               "crous_37m.bgcode")
        == "Deux \xC3\xA9"
           "crous 37m");
    CHECK(part("Support_PLA.gcode") == "Support PLA");
    CHECK(part("Cube_20mm.gcode") == "Cube 20mm");
    CHECK(part("Porte_PLAQUE_COREONE_2h.gcode") == "Porte PLAQUE COREONE 2h");
    CHECK(part("Cube_0.2mm_PLA_COREONE_2h14m (1).bgcode") == "Cube 0.2mm PLA COREONE 2h14m (1)");
    CHECK(part("0.2mm_PLA_COREONE_2h14m.bgcode") == "0.2mm");
    CHECK(part("_0.2mm_PLA.bgcode") == "0.2mm PLA");
    CHECK(part("lama.bgcode") == "lama");
    CHECK(part("Pi\xC3\xA8"
               "ces_v1.2",
              40, false, true)
        == "Pi\xC3\xA8"
           "ces v1.2");
    // Deux fichiers de la même pièce : le nom entier les distingue
    CHECK(part("Cube_0.2mm_PETG_COREONE_2h14m.bgcode", 22, true) == "Cube 0.2mm PE... 2h14m");
    // Trop long : le dernier mot reste s'il est court
    CHECK(part("Support_de_bobine_mural_gauche.gcode", 22) == "Support de b... gauche");
    CHECK(part("Support_de_bobine_mural_droite.gcode", 22) == "Support de b... droite");
    CHECK(part("Tour_de_calibration_temperature.gcode", 22) == "Tour de calibration...");
    CHECK(part("Presentoirplaquedevantgauche.gcode", 10) == "Present...");
    char small[8];
    part_name("\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9.gcode", false, false, small, 22);
    CHECK(std::string(small) == "\xC3\xA9..."); // jamais coupé dans un caractère
}

TEST_CASE("poids : grammes, kilos ronds") {
    char buf[16];
    format_grams(523.4f, buf, sizeof(buf));
    CHECK(std::string(buf) == "523 g");
    format_grams(1000.f, buf, sizeof(buf));
    CHECK(std::string(buf) == "1 kg");
    format_grams(2000.2f, buf, sizeof(buf));
    CHECK(std::string(buf) == "2 kg");
    format_grams(1250.f, buf, sizeof(buf));
    CHECK(std::string(buf) == "1250 g");
}

TEST_CASE("métadonnées : grammes, outils utilisés, matières") {
    FileInfo info;
    parse_metadata(info, "filament used [g]", "3.72, 0.00, 1.50, 0.0001");
    parse_metadata(info, "filament used [mm]", "1000.0, 0, 250.5");
    parse_metadata(info, "filament_type", "PLA;PETG;PLA;TPU");
    parse_metadata(info, "estimated printing time (normal mode)", "1h 5m 0s");
    parse_metadata(info, "printer_model", "COREONE");

    CHECK(info.is_used(0));
    CHECK_FALSE(info.is_used(1));
    CHECK(info.is_used(2));
    CHECK_FALSE(info.is_used(3)); // 0,0001 g : la purge seule ne compte pas
    CHECK(info.total_grams() > 5.21f);
    CHECK(info.total_grams() < 5.23f);
    CHECK(info.millimeters > 1250.4f);
    CHECK(std::string(info.types[1].data()) == "PETG");
    CHECK(std::string(info.types[3].data()) == "TPU");
    CHECK(info.seconds == 3900);

    // Plus d'outils que l'imprimante n'en a (ces tests : INDX, 8 têtes) : le reste est ignoré
    static_assert(max_tools == 8);
    FileInfo many;
    parse_metadata(many, "filament used [g]", "1, 1, 1, 1, 1, 1, 1, 1, 1");
    CHECK(many.used == 0xff);
    CHECK(many.given == max_tools);
}

TEST_CASE("métadonnées : températures impossibles ignorées") {
    FileInfo info;
    parse_metadata(info, "temperature", "nan,1e30,-5,240");
    parse_metadata(info, "bed_temperature", "inf");
    parse_metadata(info, "stylos", "1e30");
    CHECK(info.temps[0].nozzle == 0);
    CHECK(info.temps[1].nozzle == 0);
    CHECK(info.temps[2].nozzle == 0);
    CHECK(info.temps[3].nozzle == 240);
    CHECK(info.temps[0].bed == 0);
    CHECK(info.pens == 0);
}

TEST_CASE("métadonnées : INDX à 8 têtes, les têtes 6 à 8 comptent (IF-02)") {
    FileInfo info;
    parse_metadata(info, "filament used [g]", "1.0, 0, 0, 0, 0, 2.5, 0, 4.0");
    parse_metadata(info, "filament_type", "PLA;PLA;PLA;PLA;PLA;PETG;PLA;PVA");
    parse_metadata(info, "temperature", "215,215,215,215,215,240,215,220");
    CHECK(info.used == 0b10100001);
    CHECK(info.is_used(5));
    CHECK(info.is_used(7));
    CHECK(info.total_grams() > 7.49f);
    CHECK(info.total_grams() < 7.51f);
    CHECK(std::string(info.types[5].data()) == "PETG");
    CHECK(std::string(info.types[7].data()) == "PVA");
    CHECK(info.temps[7].nozzle == 220);
}

TEST_CASE("métadonnées : couleur demandée par outil, pas celles du profil") {
    using od3d::spool_assign::Family;
    FileInfo info;
    // Lu dans un vrai fichier : « filament_colour » est vide ; seul l'outil 4 a une couleur choisie
    parse_metadata(info, "filament_colour", ";;;;");
    parse_metadata(info, "extruder_colour", "#FF8000;#DB5182;#3EC0FF;#00FC00;#FBEB7D");
    parse_metadata(info, "filament used [g]", "0.00, 0.00, 12.00, 30.00, 0.00");
    parse_metadata(info, "filament_type", "PLA;PLA;PETG;PLA;PLA");
    CHECK_FALSE(info.colours[2]);
    CHECK(info.colours[3] == Color::from_raw(0x00FC00)); // la couleur exacte : l'écran la montre
    CHECK(info.tool(0).need_g == 0); // pas employé
    CHECK(info.tool(2).need_g == 14); // 12 g et 10 %, au gramme au-dessus
    CHECK(std::string(info.tool(2).material) == "PETG");
    CHECK(info.tool(3).family == Family::green);

    // Une couleur illisible ne compte pas ; un élément vide arrête la lecture, comme GCodeInfo au départ
    FileInfo odd;
    parse_metadata(odd, "extruder_colour", "\"\"; #FF0000 ;;#0000FF");
    CHECK_FALSE(odd.colours[0]);
    CHECK(odd.colours[1] == Color::from_raw(0xFF0000));
    CHECK_FALSE(odd.colours[3]);
}

TEST_CASE("Avant l'impression : 5 lignes, puis deux colonnes de 4 (IF-02)") {
    for (uint8_t k = 0; k < 5; ++k) {
        CHECK(row_place(k, 5) == RowPlace { 0, k }); // jusqu'à 5 outils : une colonne, comme avant
    }
    CHECK(row_place(0, 6) == RowPlace { 0, 0 });
    CHECK(row_place(3, 6) == RowPlace { 0, 3 });
    CHECK(row_place(4, 6) == RowPlace { 1, 0 });
    CHECK(row_place(7, 8) == RowPlace { 1, 3 }); // la 8e tête : en bas à droite, 4 lignes au plus
}

TEST_CASE("Avant l'impression : les alertes commencent sous la dernière ligne de la liste") {
    CHECK(list_rows(0) == 0);
    CHECK(list_rows(5) == 5);
    for (uint8_t used = 1; used <= 8; ++used) {
        uint8_t last = 0;
        for (uint8_t k = 0; k < used; ++k) {
            last = std::max(last, row_place(k, used).row);
        }
        CHECK(list_rows(used) == last + 1);
    }
}

TEST_CASE("Avant l'impression : une alerte en entier ou pas du tout") {
    // Bandeau de 5 lignes : manque de filament (2), autre matière (3), plateau (3)
    const uint8_t shortage_mismatch_plate[] = { 2, 3, 3 };
    CHECK(fit_alerts(shortage_mismatch_plate, 5) == 0b011);
    // La 2e ne tient plus, la 3e (plus courte) si
    const uint8_t long_long_short[] = { 3, 3, 2 };
    CHECK(fit_alerts(long_long_short, 5) == 0b101);
    const uint8_t plate_only[] = { 3 };
    CHECK(fit_alerts(plate_only, 5) == 0b1);
    CHECK(fit_alerts({}, 5) == 0);
    const uint8_t too_long[] = { 6, 1 };
    CHECK(fit_alerts(too_long, 5) == 0b10);
}

TEST_CASE("métadonnées : température de buse par outil (F6)") {
    FileInfo info;
    CHECK(info.temps[0].nozzle == 0); // absente : pas d'alerte
    parse_metadata(info, "first_layer_temperature", "230,250");
    CHECK(info.temps[0].nozzle == 0);
    parse_metadata(info, "temperature", "215,240,0,220");
    CHECK(info.temps[0].nozzle == 215);
    CHECK(info.temps[1].nozzle == 240);
    CHECK(info.temps[2].nozzle == 0);
    CHECK(info.temps[3].nozzle == 220);
    CHECK(info.temps[4].nozzle == 0);
}

TEST_CASE("métadonnées : lit du 1er outil, 1re couche d'abord (plateau froid, 08/12)") {
    FileInfo info;
    CHECK(info.bed() == 0);
    parse_metadata(info, "bed_temperature", "65,70");
    CHECK(info.bed() == 65);
    parse_metadata(info, "first_layer_bed_temperature", "60,70");
    CHECK(info.bed() == 60);
    parse_metadata(info, "bed_temperature", "80"); // vient après : la 1re couche reste
    CHECK(info.bed() == 60);
    // Seul le 3e outil sert : le M140 du départ est le sien
    parse_metadata(info, "first_layer_bed_temperature", "60,60,50,60,60");
    parse_metadata(info, "filament used [g]", "0.00, 0.00, 29.68, 0.00, 0.00");
    CHECK(info.bed() == 50);
}

TEST_CASE("anneau de focus : même règle que draw_rounded_rect") {
    // Rayon 4 sur 10 lignes : un pixel coupé sur la première et la dernière ligne seulement
    CHECK(corner_inset(0, 10, 4) == 1);
    CHECK(corner_inset(1, 10, 4) == 0);
    CHECK(corner_inset(5, 10, 4) == 0);
    CHECK(corner_inset(9, 10, 4) == 1);
    // Rayon 14 : retrait maximal en haut, nul au milieu, symétrique
    CHECK(corner_inset(0, 100, 14) == 14 - 6); // 6 colonnes avec x² + 13² < 14²
    CHECK(corner_inset(13, 100, 14) == 0);
    CHECK(corner_inset(99, 100, 14) == corner_inset(0, 100, 14));
}

TEST_CASE("frise de l'écran Impression : un pas ne repeint que les colonnes qui changent") {
    constexpr int w = 464, h = 20;
    // Tout pixel hors des colonnes annoncées est le même avant et après
    const auto bytes = [&](int from, int to) {
        const auto cols = strip_changed(w, from, to);
        REQUIRE(cols.first >= 0);
        REQUIRE(cols.second <= w);
        for (int x = 0; x < w; ++x) {
            if (x >= cols.first && x < cols.second) {
                continue;
            }
            for (int y = 0; y < h; ++y) {
                INFO("de " << from << " à " << to << " %, x " << x << " y " << y);
                REQUIRE(strip_part(x, y, w, h, from) == strip_part(x, y, w, h, to));
            }
        }
        return (cols.second - cols.first) * h * 3; // octets envoyés à l'écran (RGB666)
    };
    int worst = 0;
    for (int p = 0; p < 100; ++p) {
        worst = std::max(worst, bytes(p, p + 1));
    }
    CHECK(worst < 1024); // ~0,8 Ko au lieu de 27,8 Ko pour la frise entière
    bytes(0, 100);
    bytes(100, 0); // réimpression : la frise revient au début
    bytes(37, 52);

    // Les parties : piste au début, orange à moitié, curseur au bout de l'orange
    CHECK(strip_part(w / 2, 10, w, h, 0) == StripPart::track);
    CHECK(strip_part(w / 4, 10, w, h, 50) == StripPart::done);
    CHECK(strip_part(w / 2, 10, w, h, 50) == StripPart::cursor);
    CHECK(strip_part(w / 2, 0, w, h, 0) == StripPart::outside); // au-dessus de la piste
}

TEST_CASE("od3d files: the folder window is borrowed before the thumbnails (P-04)") {
    constexpr size_t reserve = 32 * 1024, folder = 5200, infos = 1348, overhead = 560;

    // 45 000 o libres : l'ancien ordre prenait métadonnées et 8 Ko de vignettes, puis plus de place pour la fenêtre du
    // dossier (relu tous les deux crans) ; maintenant la fenêtre d'abord, et les vignettes avec ce qui reste
    CachePlan plan = plan_caches(45000, reserve, folder, infos, overhead);
    CHECK(plan.folder);
    CHECK(plan.infos);
    CHECK(plan.thumbs == 4 * 1024);

    plan = plan_caches(60000, reserve, folder, infos, overhead);
    CHECK((plan.folder && plan.infos && plan.thumbs == 16 * 1024));

    plan = plan_caches(48100, reserve, folder, infos, overhead); // 8 Ko dès 48 068 o
    CHECK((plan.folder && plan.infos && plan.thumbs == 8 * 1024));

    // Juste la fenêtre : les métadonnées ne laisseraient plus la réserve
    plan = plan_caches(folder + reserve, reserve, folder, infos, overhead);
    CHECK((plan.folder && !plan.infos && plan.thumbs == 0));

    // Rien sous la réserve : le réseau garde ses 32 Ko
    plan = plan_caches(reserve + 1000, reserve, folder, infos, overhead);
    CHECK((!plan.folder && !plan.infos && plan.thumbs == 0));

    // Déjà pris (taille 0) : seulement ce qui manque, au repos après un envoi
    plan = plan_caches(52000, reserve, 0, 0, overhead);
    CHECK((!plan.folder && !plan.infos && plan.thumbs == 16 * 1024));
    plan = plan_caches(60000, reserve, folder, 0, 0);
    CHECK((plan.folder && !plan.infos && plan.thumbs == 0));
}

TEST_CASE("métadonnées : G-code mono-outil ou multi-matériaux (préréglage d'imprimante de PrusaSlicer)") {
    FileInfo single; // préréglage sans MMU3 : un seul outil listé
    parse_metadata(single, "filament used [g]", "12.30");
    CHECK(single.single_tool());

    FileInfo slot3; // préréglage MMU3, objet sur l'extrudeur 3 : les cinq listés
    parse_metadata(slot3, "filament used [g]", "0.00, 0.00, 12.30, 0.00, 0.00");
    CHECK_FALSE(slot3.single_tool());
    FileInfo slot1;
    parse_metadata(slot1, "filament used [g]", "12.30, 0.00, 0.00, 0.00, 0.00");
    CHECK_FALSE(slot1.single_tool());
    CHECK_FALSE(FileInfo {}.single_tool()); // métadonnées absentes
}

TEST_CASE("métadonnées : fichier stylo (STYLO.md §1.3)") {
    FileInfo info;
    CHECK(info.pens == 0);
    parse_metadata(info, "stylos", "2");
    CHECK(info.pens == 2);
    FileInfo bad;
    parse_metadata(bad, "stylos", "9"); // 8 au plus : pas un fichier stylo
    CHECK(bad.pens == 0);

    Pen pen;
    REQUIRE(parse_pen("stylo_2", "Rouge ; E53935 ; bille ; vitesse 40 ; levee 2.00 ; appui 0.25", pen));
    CHECK(pen.index == 1);
    CHECK(pen.name == "Rouge");
    CHECK(pen.has_colour);
    CHECK(pen.rgb == 0xE53935u);
    REQUIRE(parse_pen("stylo_1", "Noir ; 000000", pen));
    CHECK(pen.index == 0);
    CHECK(pen.rgb == 0);
    CHECK(pen.has_colour);
    REQUIRE(parse_pen("stylo_8", " Vert d'eau ;12G456", pen)); // couleur mal écrite : pas de pastille
    CHECK(pen.name == "Vert d'eau");
    CHECK_FALSE(pen.has_colour);
    REQUIRE(parse_pen("stylo_3", "Bleu", pen));
    CHECK_FALSE(pen.has_colour);
    CHECK_FALSE(parse_pen("stylo_9", "X ; 000000", pen));
    CHECK_FALSE(parse_pen("stylos", "2", pen));
    CHECK_FALSE(parse_pen("stylo_10", "X ; 000000", pen));
}
