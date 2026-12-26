/// @file
/// OneDrop3D (demande du 08/12 la nuit) : thèmes personnels, faits dans PrintForge ou par utils/od3d/theme_perso.py.
/// Format, envoi par le réseau, erreurs et limites : doc/od3d/THEME_PERSO.md (le contrat, à garder à jour).
///
/// Un thème = un fichier « OD3T » : en-tête de 128 octets (nom, catégorie, 5 couleurs, LED, 4 sections), puis ses images
/// .art (fond 480 × 320, vignette 220 × 94, démarrage 480 × 320) et ses sons. Tout vient de l'extérieur : tout est vérifié
/// avant d'être rangé (tailles, somme, images, contraste des textes), un fichier abîmé est ignoré, jamais de plantage.
/// Rangement : un fichier par emplacement dans la flash externe (/system/od3d_theme_NN.t), écrit à côté puis renommé.
#pragma once

#include "theme_od3d.hpp"

#include <feature/od3d/ui_sounds_od3d.hpp>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace od3d::theme_perso {

inline constexpr uint32_t header_size = 128;
inline constexpr uint32_t max_file_size = 400 * 1024; ///< un fichier (fond, vignette et démarrage au pire : ~350 Ko)
inline constexpr uint32_t budget = 2 * 1024 * 1024; ///< tous les thèmes personnels ensemble, dans la flash externe
inline constexpr uint8_t slots = 32; ///< thèmes personnels au plus
inline constexpr uint8_t stored_base = 200; ///< réglage « OD3D Theme » : 200 + emplacement (les nôtres : 0 à 27)
inline constexpr size_t name_size = 32, category_size = 24; ///< UTF-8 terminés par 0 (31 et 23 octets utiles)
inline constexpr size_t max_notes = 64; ///< notes de tous les sons d'un thème
inline constexpr size_t max_cue_notes = 16; ///< notes d'un son
inline constexpr size_t cues = size_t(ui_sounds::Cue::count);
inline constexpr size_t category_tiles = 5; ///< catégories personnelles montrées (au-delà : réunies dans « Mes thèmes »)

/// Pourquoi un fichier est refusé ; code() le nomme pour PrintForge (THEME_PERSO.md § 5)
enum class Error : uint8_t {
    ok,
    too_small,
    too_big,
    magic,
    version,
    size, ///< taille annoncée ≠ taille du fichier
    crc,
    layout, ///< section hors du fichier, chevauchante, octet réservé non nul
    name,
    category,
    contrast, ///< texte ou accent sous 4,5:1
    colors, ///< couleurs trop proches pour les couleurs clés
    art,
    tile,
    boot,
    sounds,
    text_zone, ///< un texte de l'accueil posé sur l'image passe sous son contraste
    full_count,
    full_space, ///< budget de 2 Mo atteint
    no_space, ///< flash externe pleine
    write,
    read,
    busy,
    not_found,
    count,
};

/// Code court, stable (réponses de PrusaLink) : "bad_crc", "full_space"…
const char *code(Error e);

/// Message pour l'écran (msgid anglais, traduit)
const char *message(Error e);

struct Section {
    uint32_t at = 0, size = 0; ///< size 0 : absente
};

/// Couleurs du fichier, dans leur ordre : accent, haut et bas du fond des pages, cartes, barre d'onglets
enum ColorIndex : uint8_t { accent, page_top, page_bottom, surface, tab_bar, color_count };

struct Header {
    std::array<char, name_size> name {};
    std::array<char, category_size> category {}; ///< vide : « Mes thèmes »
    std::array<Color, color_count> colors {};
    std::optional<Color> led;
    Section art, tile, boot, sounds;
    uint32_t file_size = 0, crc = 0;
};

/// En-tête (128 octets) d'un fichier de file_size octets : tout sauf la somme et le contenu des sections
Error parse_header(std::span<const uint8_t, header_size> h, uint32_t file_size, Header &out);

/// Palette complète, dérivée des 5 couleurs comme utils/od3d/themes_od3d.py (derive), et ses contrôles
Error make_theme(const Header &h, theme::External &out);

/// Sons d'un thème : pour chaque moment (ui_sounds::Cue), ses notes (aucune : le son d'origine)
struct Sounds {
    std::array<ui_sounds::Note, max_notes> notes {};
    std::array<uint8_t, cues + 1> at {}; ///< notes du moment c : at[c] à at[c + 1]

    std::span<const ui_sounds::Note> of(ui_sounds::Cue c) const {
        return std::span<const ui_sounds::Note>(notes.data() + at[size_t(c)], at[size_t(c) + 1] - at[size_t(c)]);
    }
};
Error parse_sounds(std::span<const uint8_t> in, Sounds &out);

/// CRC-32 de zlib (IEEE, réfléchi), à continuer : crc32(crc32(0, a), b) = crc32(0, a + b)
uint32_t crc32(uint32_t crc, const uint8_t *p, size_t n);

/// Identifiant d'un thème pour PrintForge : CRC-32 de son nom, d'un 0 et de sa catégorie (même nom et même catégorie :
/// le même thème, qui remplace l'ancien)
uint32_t id_of(const Header &h);

// ---- Rangement (flash externe) ----

/// Dossier des thèmes rangés (les tests en prennent un autre)
inline const char *dir = "/system";
/// Dossier de la clé USB où « Importer » cherche des fichiers *.od3t
inline const char *usb_dir = "/usb/OD3D_THEMES";

/// Change à chaque thème rangé ou retiré (toute tâche) : l'interface remet en place le thème actif s'il a changé
inline std::atomic<uint32_t> changes = 0;

/// Chemin du fichier de l'emplacement slot
void slot_path(uint8_t slot, std::span<char> out);

/// Le fichier path en entier : en-tête, somme, sections, palette, zones de texte de l'accueil
Error check_file(const char *path, Header &out);

/// En-tête et palette de l'emplacement slot (sans relire tout le fichier) ; false : vide ou abîmé
bool read_slot(uint8_t slot, Header &out);

/// Un bit par emplacement qui a un fichier
uint32_t stored_slots();

/// Vérifie path (un fichier écrit à côté), puis le range à la place du thème de même nom et même catégorie, sinon dans
/// un emplacement libre (renommage : jamais de thème à moitié écrit). path est effacé dans tous les cas. keep : un
/// emplacement qui ne doit pas changer (UI-28 : le thème en place pendant une impression) ; le remplacer : Error::busy
Error install(const char *path, uint8_t *slot = nullptr, std::optional<uint8_t> keep = std::nullopt);

/// Retire le thème de l'emplacement slot
Error remove(uint8_t slot);

/// Emplacement du thème id, s'il existe
std::optional<uint8_t> find(uint32_t id);

/// Place prise par les thèmes rangés, et leur nombre
uint32_t used(uint8_t *count = nullptr);

/// Place que le budget laisse encore (bornée par la place libre de la flash externe)
uint32_t room();

/// Place de la flash externe où écrire un fichier à côté, sans regarder le budget : install() le juge, lui seul sait
/// quel fichier est remplacé (GUI-5)
uint32_t disk_room();

/// Tuiles des catégories personnelles, dans l'ordre des thèmes rangés
struct Categories {
    std::array<std::array<char, category_size>, category_tiles> names {}; ///< vide : « Mes thèmes »
    uint8_t n = 0;
    bool overflow = false; ///< plus de catégories que de tuiles : les autres vont dans « Mes thèmes »

    /// La tuile où va un thème de catégorie category : la sienne, sinon « Mes thèmes » ; category_tiles : aucune
    size_t tile_of(const char *category) const;
    /// La catégorie d'un thème rangé : une tuile de plus si elle n'a pas encore la sienne
    void add(const std::array<char, category_size> &category);
    /// Après le dernier add() : s'il en manque, la dernière tuile devient « Mes thèmes », sauf s'il y est déjà
    void finish();

private:
    size_t find(const char *category) const; ///< exactement cette catégorie, sinon category_tiles
};

/// Thème complet de l'emplacement slot, prêt pour theme::apply ; sons et LED si demandés
bool load(uint8_t slot, theme::External &theme, Sounds *sounds = nullptr, std::optional<Color> *led = nullptr);

} // namespace od3d::theme_perso
