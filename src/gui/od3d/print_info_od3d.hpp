/// @file
/// OneDrop3D (F1, interface G) : parties pures des écrans Fichiers, Avant l'impression et Impression (SPEC_G.md §3.9–3.12) :
/// métadonnées d'un G-code, durées, anneau de focus. Sans affichage ni fichier : testées dans tests/unit/feature/od3d.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <feature/od3d/preset_priority_math_od3d.hpp>
#include <feature/od3d/spool_assign_math_od3d.hpp>
#include <option/has_toolchanger.h>
#include <span>
#include <string_view>
#include <utility>

namespace od3d::print_info {

/// Têtes de l'INDX (IF-02 : jusqu'à 8), emplacements du MMU3 ; 5 ailleurs : chaque outil de plus coûte 18 o par fichier
/// du cache de la grille
inline constexpr uint8_t max_tools = HAS_TOOLCHANGER() ? 8 : 5;
static_assert(max_tools <= 8, "used et given sur 8 bits");

/// Ce que l'écran montre d'un G-code, lu dans ses métadonnées (comme GCodeInfo::parse_comment)
struct FileInfo {
    uint32_t seconds = 0; ///< temps estimé (mode normal) [s], 0 s'il manque
    std::array<float, max_tools> grams {}; ///< filament par outil [g]
    float millimeters = 0; ///< filament de tous les outils [mm]
    std::array<std::array<char, 8>, max_tools> types {}; ///< matière par outil (« PLA »)
    std::array<OptionalColor, max_tools> colours {}; ///< couleur demandée par outil (spool_assign::file_colour : sans celles du profil)
    std::array<preset_priority::FileTemps, max_tools> temps {}; ///< buse et lit par outil, 1re couche et suivantes
    uint8_t used = 0; ///< bit i : l'outil i sert (au moins 0,0003 g, comme GCodeInfo::ExtruderInfo::used)
    uint8_t given = 0; ///< outils listés dans « filament used [g] »
    bool cold_sheet = false; ///< plaque « Cold » choisie dans PrusaSlicer 3 (plate::is_cold_sheet)
    uint8_t pens = 0; ///< fichier stylo (PrintForge, doc/od3d/STYLO.md §1.3) : « stylos = n » (1 à 8), 0 sinon

    float total_grams() const;
    /// Lit de la 1re couche, sinon des suivantes, du premier outil employé [°C] ; 0 : absent
    int16_t bed() const;
    bool is_used(uint8_t tool) const { return used & (1 << tool); }
    /// Ce que le fichier demande à l'outil tool, pour la règle des bobines (spool_assign ; MMU : 5 outils)
    spool_assign::Tool tool(uint8_t tool) const;
    /// G-code mono-outil (comme GCodeInfo::is_singletool_gcode) : un seul outil listé, le T0, utilisé
    bool single_tool() const { return given == 1 && is_used(0); }
};

/// Emplacement (MMU) ou tête (INDX) de chaque outil du fichier
using Slots = std::array<uint8_t, max_tools>;
inline constexpr Slots own_slots = [] {
    Slots slots {};
    for (uint8_t t = 0; t < max_tools; ++t) {
        slots[t] = t;
    }
    return slots;
}();

/// Prend une ligne « nom = valeur » des métadonnées ; les autres noms sont ignorés
void parse_metadata(FileInfo &info, std::string_view name, std::string_view value);

/// Un stylo de l'en-tête d'un fichier stylo : « stylo_2 = Rouge ; E53935 ; bille ; … » (STYLO.md §1.3)
struct Pen {
    uint8_t index = 0; ///< 0 pour stylo_1
    std::string_view name; ///< dans value : la ligne lue doit vivre tant qu'on s'en sert
    uint32_t rgb = 0;
    bool has_colour = false; ///< 6 chiffres hexadécimaux
};
/// Prend une ligne « nom = valeur » des métadonnées si c'est un stylo (stylo_1 à stylo_8)
bool parse_pen(std::string_view name, std::string_view value, Pen &out);

/// « 1d 2h 3m 4s » (temps estimé du trancheur) → secondes
uint32_t parse_duration(std::string_view text);

/// « 2 h 14 » : heures, puis minutes sur deux chiffres (maquette) ; sous une heure, « 25 min »
void format_hm(uint32_t seconds, char *buf, size_t size);

/// « 523 g » ; un nombre rond de kilos en kilos, comme les poids neufs proposés (« 1 kg », « 2 kg »)
void format_grams(float grams, char *buf, size_t size);

/// Hauteur de couche écrite par PrusaSlicer dans un nom de fichier (« Cube_0.4n_0.2mm_PLA_COREONE_2h14m.bgcode » :
/// « 0.2 mm ») ; vide si le nom ne finit pas ainsi
void layer_height(const char *name, std::span<char> out);

/// Nom d'une pièce, facile à lire : sans extension, sans la fin ajoutée par PrusaSlicer (buse, couche, matière, machine,
/// durée ; whole : gardée, pour distinguer deux fichiers de la même pièce), les « _ » en espaces. Au plus n caractères : trop
/// long, « ... » laisse le dernier mot, s'il est court (« Support de b... gauche », « ... droite »). folder : pas d'extension
void part_name(const char *name, bool folder, bool whole, std::span<char> out, size_t n);

/// Retrait du bord gauche (et du droit) d'un rectangle arrondi de hauteur h et de rayon r à la ligne y,
/// même règle que display::draw_rounded_rect (dedans si dx² + dy² < r²)
int corner_inset(int y, int h, int r);

/// « Avant l'impression » : place de la k-ième ligne parmi used outils utilisés. Cinq lignes tiennent au-dessus de
/// « Imprimer » ; au-delà (INDX 6 à 8 têtes), deux colonnes de quatre
struct RowPlace {
    uint8_t col;
    uint8_t row;
    constexpr bool operator==(const RowPlace &) const = default;
};
constexpr RowPlace row_place(uint8_t k, uint8_t used) {
    return used > 5 ? RowPlace { uint8_t(k / 4), uint8_t(k % 4) } : RowPlace { 0, k };
}

/// Lignes de la liste pour used outils utilisés (row_place) : les alertes commencent dessous
constexpr uint8_t list_rows(uint8_t used) {
    return used > 5 ? 4 : used;
}

/// « Avant l'impression » : alertes montrées dans un bandeau de max_lines lignes, lines[i] étant les lignes de la
/// i-ième, par ordre d'importance. Une alerte paraît en entier ou pas du tout ; une suivante plus courte peut encore
/// tenir. Bit i : la i-ième est montrée
constexpr uint8_t fit_alerts(std::span<const uint8_t> lines, uint8_t max_lines) {
    uint8_t shown = 0;
    for (size_t i = 0; i < lines.size() && i < 8; ++i) {
        if (lines[i] <= max_lines) {
            max_lines -= lines[i];
            shown |= uint8_t(1 << i);
        }
    }
    return shown;
}

/// Frise de progression de l'écran Impression (w × h) : ce que montre le pixel (x, y) à percent %
enum class StripPart : uint8_t {
    outside, ///< fond de l'écran
    track, ///< reste à imprimer
    done, ///< imprimé (orange)
    cursor, ///< curseur blanc de 3 px
};
StripPart strip_part(int x, int y, int w, int h, int percent);

/// Colonnes [first, second) de la frise qui changent de from à to % : tout ce qui diffère est dedans
std::pair<int, int> strip_changed(int w, int from, int to);

/// Ce que la grille des fichiers emprunte au tas (P-04)
struct CachePlan {
    bool folder = false; ///< fenêtre du dossier
    bool infos = false; ///< métadonnées
    uint16_t thumbs = 0; ///< place des vignettes [o], 0 : aucune
};

/// Par ordre d'utilité : la fenêtre du dossier (sans elle, le dossier est relu sur la clé tous les deux crans de molette),
/// les métadonnées, puis les vignettes avec ce qui reste (16, 8 ou 4 Ko de place, plus thumbs_overhead). Un bloc n'est
/// pris que s'il reste reserve octets libres après lui ; une taille 0 : bloc déjà pris (ou pas voulu)
CachePlan plan_caches(size_t free, size_t reserve, size_t folder, size_t infos, size_t thumbs_overhead);

} // namespace od3d::print_info
