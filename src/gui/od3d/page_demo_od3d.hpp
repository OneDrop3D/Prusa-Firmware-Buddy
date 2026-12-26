/// @file
/// OneDrop3D (refonte, PLAN_2026-12-10_interface.md §6.3, §7.2) : les 7 pages de référence, chacune un modèle et une
/// fonction de dessin pure, avec un modèle d'exemple. Elles servent au banc d'images (tests/unit/feature/od3d/banc), à
/// la page d'essai sur la machine (A5) et de modèle d'écriture aux écrans de la phase 2 (doc/od3d/STYLE.md). Aucun écran
/// ne les appelle ; B7 les supprime.
///
/// Une page : `struct XModel { ui::Chrome chrome; … }`, `void draw_x(ui::Canvas &, const XModel &)` (fond, en-tête,
/// contenu, onglets, feuille), des rectangles calculés par layout:: depuis style::page et les jetons, les textes en
/// ui::tr(N_("…")) (libellés) ou ui::raw(…) (données que l'écran met en forme), un numéro (Tag) par cible.
#pragma once

#include "layout_od3d.hpp"
#include "spool_draw.hpp"
#include "style_od3d.hpp"
#include "ui_od3d.hpp"

#include <array>
#include <cstdint>
#include <img_resources.hpp>

namespace od3d::demo {

/// L'image d'exemple d'un modèle (sur l'imprimante : la vignette du G-code, une fenêtre directe)
enum class Thumb : uint8_t { none, cube, plate, tower };

/// Une bobine de l'exemple
struct Slot {
    spool::Look look {};
    ui::Text label {}; ///< « 2 PLA » (accueil) ou « PLA » (atelier)
    ui::Text state {}; ///< « ~523 g », « Vide », « Chargé » (atelier)
    style::Tone tone = style::Tone::neutral; ///< accent : chargée ; warning : bientôt vide
};

// ---- 1. Accueil ----

struct HomeModel {
    enum Tag : uint8_t { tag_slot0 = 0, tag_mmu = 5, tag_print, tag_files, tag_temps, tag_control };
    ui::Chrome chrome = ui::no_chrome;
    std::array<Slot, 5> slots {};
    Thumb thumb = Thumb::cube;
    ui::Text file {}; ///< nom du dernier fichier
    ui::Text files_sub {}, temps_sub {}, control_sub {};
};
void draw_home(ui::Canvas &c, const HomeModel &m);
HomeModel demo_home();
HomeModel demo_home_busy(); ///< le bandeau d'état « Chargement 2 · Purge » dans l'en-tête

// ---- 2. Imprimer (fichiers) ----

struct FilesModel {
    struct File {
        ui::Text name, info; ///< « 2 h 14 · 38 g »
        Thumb thumb;
        std::array<spool::Look, 2> spools;
        uint8_t spool_count;
    };
    ui::Chrome chrome = ui::no_chrome;
    std::array<File, 4> files {};
    int count = 0, first = 0; ///< pour le curseur de défilement
};
void draw_files(ui::Canvas &c, const FilesModel &m);
FilesModel demo_files();

// ---- 3. Impression ----

struct PrintModel {
    enum Tag : uint8_t { tag_speed = 0, tag_live_z, tag_adjust, tag_pause, tag_stop, tag_retry, tag_close };
    ui::Chrome chrome = ui::no_chrome;
    Thumb thumb = Thumb::cube;
    uint8_t percent = 0;
    ui::Text hero {}; ///< « 47 % »
    spool::Look spool {};
    ui::Text spool_label {}, remaining {}, ends {}; ///< « 2 · PLA », « 1 h 23 restant · Z 12.4 mm », « se termine à 14:32 »
    ui::Status status {};
    ui::Text speed {}, live_z {};
    bool failure_sheet = false; ///< la feuille de l'échec, ouverte
    ui::SheetSpec sheet {};
};
void draw_print(ui::Canvas &c, const PrintModel &m);
PrintModel demo_print();
PrintModel demo_print_busy();
PrintModel demo_print_failed(); ///< bandeau d'échec et sa feuille ouverte

// ---- 4. Réglages ----

struct SettingsModel {
    struct Block {
        const img::Resource *icon;
        const Color *tile = &style::tile; ///< le jeton, lu au dessin : le thème change la palette (DESIGN.md § 1.3)
        ui::Text title, state;
        style::Tone tone = style::Tone::neutral;
    };
    ui::Chrome chrome = ui::no_chrome;
    std::array<Block, 12> blocks {};
};
void draw_settings(ui::Canvas &c, const SettingsModel &m);
SettingsModel demo_settings();
SettingsModel demo_settings_ask(); ///< le bandeau d'une question dans l'en-tête
SettingsModel demo_settings_failed(); ///< le bandeau d'un échec dans l'en-tête

// ---- 5. Sous-menu (liste) ----

struct ListModel {
    ui::Chrome chrome = ui::no_chrome;
    ui::Text section {};
    std::array<ui::RowSpec, 5> rows {};
    int count = 0; ///< lignes de la liste entière, pour le curseur
};
void draw_list(ui::Canvas &c, const ListModel &m);
ListModel demo_list();

// ---- 6. Calibration (écran de mesure) ----

struct CalibrationModel {
    enum Tag : uint8_t { tag_action = 0, tag_apply, tag_prusa };
    ui::Chrome chrome = ui::no_chrome;
    std::array<ui::ValueSpec, 2> axes {};
    ui::Text spectrum {};
    ui::Text note {};
    int8_t percent = -1;
    bool measuring = false; ///< le 1er bouton devient « Annuler »
    bool can_apply = false;
};
void draw_calibration(ui::Canvas &c, const CalibrationModel &m);
CalibrationModel demo_calibration();

// ---- 7. Atelier (MMU) ----

struct WorkshopModel {
    enum Tag : uint8_t { tag_slot0 = 0, tag_preload = 5, tag_motors, tag_pa, tag_options, tag_info, tag_sheet0 };
    ui::Chrome chrome = ui::no_chrome;
    std::array<Slot, 5> slots {};
    uint8_t loaded = 0xff;
    bool ask_sheet = false; ///< la feuille d'une question, ouverte
    ui::SheetSpec sheet {};
};
void draw_workshop(ui::Canvas &c, const WorkshopModel &m);
WorkshopModel demo_workshop();
WorkshopModel demo_workshop_ask();

} // namespace od3d::demo
