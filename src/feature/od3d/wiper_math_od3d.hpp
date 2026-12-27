/// @file
/// OneDrop3D (T226) : essuyeur de buse, partie pure (tests/unit/feature/od3d/wiper_test.cpp) : réglages gardés, droit de
/// nettoyer pendant l'impression, moment du nettoyage.
///
/// Sur la CORE One, la buse ne change jamais de hauteur : c'est le plateau qui monte et descend. Un essuyeur fixé au
/// plateau (brosse de Prusa) ne s'atteint donc qu'en remontant la pièce autour de la tête ; un essuyeur fixé au châssis,
/// à la hauteur de la buse, s'atteint à toute hauteur.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iterator>

namespace od3d::wiper {

enum class Kind : uint8_t {
    none,
    prusa, ///< brosse de Prusa (Gen 2) : place, palpage et gestes de Prusa (nozzle_cleaner_lite)
    silicone, ///< languette ou plot en silicone (Bambu Lab et semblables), à la place relevée
    brush, ///< autre brosse, à la place relevée
    count,
};

enum class Mount : uint8_t {
    bed, ///< solidaire du plateau
    frame, ///< fixé au châssis, à la hauteur de la buse
    count,
};

inline constexpr uint8_t max_rows = 4;
inline constexpr uint16_t max_layers = 1000;

struct Point {
    float x, y;
};

/// Gardé tel quel (od3d_store) : taille fixe, centièmes de mm. Pour la changer : un nouvel élément sous un autre nom
struct Saved {
    enum Known : uint8_t { corner_a = 1,
        corner_b = 2,
        height = 4 };

    Kind kind = Kind::none;
    Mount mount = Mount::bed;
    uint8_t known = 0;
    uint8_t rows = 0;
    uint16_t every = 0; ///< couches entre deux nettoyages ; 0 : seulement à la demande
    uint8_t depth = 5; ///< enfoncement sous le contact relevé [0,1 mm]
    uint8_t passes = 6; ///< allers-retours
    int16_t ax = 0, ay = 0, bx = 0, by = 0; ///< deux coins opposés
    int16_t z = 0; ///< contact de la buse avec le dessus (essuyeur du plateau)
    int16_t row[max_rows] = {}; ///< milieu des rangées, en travers de la longueur

    constexpr bool operator==(const Saved &) const = default;
};
static_assert(sizeof(Saved) == 26);

/// La brosse de Prusa n'est pas tout à fait à sa place : de combien décaler tous ses gestes [0,1 mm] (wiper_guide_od3d.hpp)
struct BrushShift {
    int8_t x = 0, y = 0;
    constexpr bool operator==(const BrushShift &) const = default;
};
static_assert(sizeof(BrushShift) == 2);

constexpr int16_t to_saved(float mm) {
    return int16_t(std::clamp(mm * 100.f + (mm < 0 ? -0.5f : 0.5f), -32000.f, 32000.f));
}
constexpr float mm(int16_t saved) {
    return saved / 100.f;
}

/// Gestes de départ de chaque sorte ; la place vient toujours de l'utilisateur (sauf la brosse de Prusa)
constexpr Saved with_preset(Saved s, Kind kind) {
    s.kind = kind;
    s.depth = kind == Kind::silicone ? 3 : 5;
    s.passes = kind == Kind::silicone ? 4 : 6;
    if (kind == Kind::prusa) {
        s.mount = Mount::bed;
    }
    return s;
}

struct Rect {
    float x0, y0, x1, y1;
};

constexpr Rect rect(const Saved &s) {
    return { mm(std::min(s.ax, s.bx)), mm(std::min(s.ay, s.by)), mm(std::max(s.ax, s.bx)), mm(std::max(s.ay, s.by)) };
}

/// On frotte le long du grand côté
constexpr bool along_x(const Rect &r) {
    return r.x1 - r.x0 >= r.y1 - r.y0;
}

/// L'essuyeur du plateau, jamais plus bas que cela : la tête toucherait le plateau
inline constexpr float lowest_mm = -1.f;
/// Plus court qu'un essuyage utile, ou plus grand que tout essuyeur : coins mal relevés
inline constexpr float min_length_mm = 5.f;
inline constexpr float max_length_mm = 80.f;

/// Place complète et plausible
constexpr bool placed(const Saved &s) {
    if (s.kind == Kind::none || s.kind >= Kind::count || s.mount >= Mount::count) {
        return false;
    }
    if (s.kind == Kind::prusa) {
        return true;
    }
    const uint8_t need = Saved::corner_a | Saved::corner_b | (s.mount == Mount::bed ? Saved::height : 0);
    const Rect r = rect(s);
    const float length = std::max(r.x1 - r.x0, r.y1 - r.y0);
    if (s.mount == Mount::bed && mm(s.z) - s.depth / 10.f < lowest_mm) {
        return false;
    }
    return (s.known & need) == need && length >= min_length_mm && length <= max_length_mm;
}

/// Le relevé d'une rangée : sa place en travers, seulement entre les deux coins. Faux : refusée
constexpr bool add_row(Saved &s, Point p) {
    constexpr uint8_t corners = Saved::corner_a | Saved::corner_b;
    if (s.rows >= max_rows || (s.known & corners) != corners) {
        return false;
    }
    const Rect r = rect(s);
    const bool x = along_x(r);
    const float across = x ? p.y : p.x;
    if (across < (x ? r.y0 : r.x0) - 0.5f || across > (x ? r.y1 : r.x1) + 0.5f) {
        return false;
    }
    s.row[s.rows++] = to_saved(across);
    return true;
}

// ---- Droit de nettoyer ----

enum class Refusal : uint8_t {
    none,
    not_placed, ///< place pas (ou mal) relevée
    ceiling, ///< la pièce remontée toucherait le haut de l'imprimante
    print_near, ///< la pièce remontée toucherait la tête ou le portique
};

/// Marges : autour de la tête, et sous la limite de Prusa (Z_CEILING_CLEARANCE)
inline constexpr float head_margin_mm = 5.f;
inline constexpr float ceiling_margin_mm = 5.f;
/// Rien d'imprimé plus bas ne peut toucher plus que le bout de la buse (ligne de purge, bordures)
inline constexpr float ignored_mm = 1.f;
/// Ce que la tête et le portique occupent derrière la buse (+Y), de la pointe à h mm au-dessus, par pas de 5 mm : modèle
/// de Prusa (PrusaSlicer, printer_gantries/prusa3d_coreone_gantry.stl). En Y seulement : le portique traverse en X
inline constexpr float behind_mm[] = { 36.9f, 46.9f, 54.0f, 59.9f, 64.4f, 68.3f, 76.0f, 78.2f, 79.5f, 81.4f, 81.4f, 83.0f, 85.4f, 87.7f, 90.1f, 92.4f, 94.7f };
/// Devant la buse (-Y), à toute hauteur
inline constexpr float front_mm = 20.f;

/// large : CORE One L, dont Prusa ne donne que le contour (geometries.json : 73 mm sous 23 mm, 96 au-dessus)
constexpr float reach_behind(float h, bool large) {
    if (large) {
        return h <= 20.f ? 73.f : 96.f;
    }
    const int i = std::max(0, int(std::ceil(h / 5.f)) - 1);
    return behind_mm[std::min<int>(i, std::size(behind_mm) - 1)];
}

/// Place en Y de ce qui est imprimé, par tranches de 10 mm de haut (le plafond arrête avant la dernière)
struct Printed {
    static constexpr int count = 10;
    static constexpr float step_mm = 10.f;
    struct Band {
        float y0 = 1e6f, y1 = -1e6f;
    };
    Band bands[count] {};
    bool unknown = false; ///< reprise après une coupure : ce qui est déjà imprimé n'a pas été vu

    constexpr void grow(float y, float z) {
        if (z <= ignored_mm) {
            return;
        }
        Band &b = bands[std::min(int(z / step_mm), count - 1)];
        b.y0 = std::min(b.y0, y);
        b.y1 = std::max(b.y1, y);
    }
};

/// wiper_y0, wiper_y1 : où va la buse pendant le nettoyage ; low_z : sa hauteur la plus basse ; top : hauteur imprimée ;
/// ceiling : Z_CEILING_CLEARANCE. Essuyeur du châssis : le plateau ne remonte pas
constexpr Refusal check(Mount mount, float wiper_y0, float wiper_y1, float low_z, const Printed &printed, float top, float ceiling, bool large) {
    if (mount == Mount::frame || top <= ignored_mm) {
        return Refusal::none;
    }
    if (top - low_z > ceiling - ceiling_margin_mm) {
        return Refusal::ceiling;
    }
    if (printed.unknown) {
        return Refusal::print_near;
    }
    bool seen = false;
    for (int i = 0; i < Printed::count; ++i) {
        const Printed::Band &b = printed.bands[i];
        if (b.y1 < b.y0) {
            continue;
        }
        seen = true;
        const float h = std::min((i + 1) * Printed::step_mm, top) - low_z;
        if (b.y0 < wiper_y1 + reach_behind(h, large) + head_margin_mm && b.y1 > wiper_y0 - front_mm - head_margin_mm) {
            return Refusal::print_near;
        }
    }
    return seen ? Refusal::none : Refusal::print_near; // imprimé, mais rien vu : place inconnue
}

// ---- Moment du nettoyage ----

/// Compte les couches et attend un trajet sûr : filament rétracté par le fichier, et de peu. Pendant un changement de
/// bobine, le filament est reculé de bien plus, et le G92 E0 qui le finit remet le compte à zéro.
class Trigger {
public:
    static constexpr float layer_step_mm = 0.03f;
    static constexpr float min_retract_mm = 0.2f;
    static constexpr float max_retract_mm = 5.f;

    void reset() { *this = Trigger {}; }

    const Printed &printed() const { return printed_; }
    uint16_t layer() const { return layer_; }

    /// Impression reprise en route : ce qui est déjà imprimé n'est pas connu
    void forget_printed() { printed_.unknown = true; }
    /// La file d'injection était pleine : au prochain trajet sûr
    void retry() { due_ = true; }
    /// Buse nettoyée à l'instant, ici ou à l'arrêt du mode Soigné : pas deux fois dans la même couche (audit du 22/12, n° 9)
    void cleaned() {
        due_ = false;
        cleaned_at_ = layer_;
    }
    bool just_cleaned() const { return layer_ && cleaned_at_ == layer_; }

    /// Un G0/G1/G2/G3, E en absolu ; bulge : ce qu'un arc peut dépasser de ses deux bouts. \returns vrai : nettoyer
    /// après ce mouvement
    bool move(float x0, float y0, float e0, float x1, float y1, float z1, float e1, uint16_t every, float bulge = 0.f) {
        if (std::abs(e0 - last_e_) > 0.001f) {
            high_e_ = e0; // G92 E0, changement d'outil…
        }
        last_e_ = e1;
        const bool travels = x0 != x1 || y0 != y1;
        if (e1 > e0 && travels) {
            printed_.grow(std::min(y0, y1) - bulge, z1);
            printed_.grow(std::max(y0, y1) + bulge, z1);
            if (z1 <= ignored_mm && layer_z_ > z1 + ignored_mm) {
                layer_z_ = 0.f; // objets l'un après l'autre : le suivant commence, ses couches comptent aussi (audit du 22/12, n° 12)
            }
            if (z1 > layer_z_ + layer_step_mm) {
                layer_z_ = z1;
                ++layer_;
                if (every && layer_ > 1 && (layer_ - 1) % every == 0) {
                    due_ = true; // « every » couches finies
                }
            }
        }
        high_e_ = std::max(high_e_, e1);
        const float retracted = high_e_ - e1;
        if (!due_ || !every || just_cleaned() || !travels || e1 != e0 || retracted < min_retract_mm || retracted > max_retract_mm) {
            return false;
        }
        due_ = false;
        return true;
    }

private:
    Printed printed_ {};
    float layer_z_ = 0.f;
    float last_e_ = 0.f;
    float high_e_ = 0.f;
    uint16_t layer_ = 0;
    uint16_t cleaned_at_ = 0; ///< couche du dernier nettoyage
    bool due_ = false;
};

} // namespace od3d::wiper
