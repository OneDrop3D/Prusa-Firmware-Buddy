/// @file
/// OneDrop3D (27/12, « qu'il effectue l'amorçage à l'intérieur [du bac] ») : bac de purge posé au fond de l'imprimante, devant
/// le plateau. Partie pure (tests/unit/feature/od3d/purge_bin_test.cpp) : le réglage gardé, et la purge du G-code de départ
/// suivie mouvement par mouvement pour être versée dans le bac au lieu d'être tracée sur la plaque.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace od3d::purge_bin {

/// Place de la buse. Au milieu, la plaque commence à Y -5 ; la brosse de Prusa va de X 163 à 210 ; ses deux pattes avant, sous
/// X 45 et au-delà de X 215, avancent à Y -13. Le bac est profond à gauche de la brosse
inline constexpr float spot_y = -18.f;
inline constexpr uint8_t x_min = 50, x_max = 155;

/// Gardé tel quel (od3d_store) : pour le changer, un nouvel élément sous un autre nom
struct Saved {
    bool on = false; ///< un bac est posé
    uint8_t x = 140; ///< [mm]
    uint8_t retract = 20; ///< recul du filament pendant la brosse et le trajet vers la pièce [0,1 mm] ; 2 mm : celui de Prusa au départ

    constexpr bool operator==(const Saved &) const = default;
};
static_assert(sizeof(Saved) == 3);

inline constexpr uint8_t retract_min = 5, retract_max = 30; ///< au-delà, le filament fondu remonte dans le froid

constexpr Saved clamped(Saved s) {
    s.x = std::clamp(s.x, x_min, x_max);
    s.retract = std::clamp(s.retract, retract_min, retract_max);
    return s;
}

/// Les G0 et G1 du G-code de départ, de la place de la purge (« G0 X249 Y-2.5 Z15 » chez Prusa) à la fin de la ligne de purge.
/// Reconnus à leur place : devant le plateau (Y < 0), avant tout tracé sur la plaque. Un autre départ n'est pas changé
class StartPurge {
public:
    enum class Do : uint8_t {
        nothing, ///< tel que le fichier le demande
        go, ///< va vers la place de la purge : au-dessus du bac, à la hauteur demandée
        hold, ///< descend ou se déplace devant le plateau avant de purger : rien, la tête reste au-dessus du bac
        pour, ///< trace la purge : la même quantité, sur place
        back, ///< quitte la place sans avoir purgé : la tête va d'abord là où le fichier la croit
        finish, ///< premier autre mouvement après la purge : essuyer, puis comme back
    };
    static constexpr float min_travel_z = 5.f; ///< plus bas, c'est le début du tracé, pas l'attente de la chauffe

    void arm() { step = Step::waiting; }
    void forget() { step = Step::off; }
    bool active() const { return step != Step::off; }
    bool at_bin() const { return step == Step::over || step == Step::pouring; }
    /// M2030 a mis la tête au-dessus du bac lui-même
    void arrived() {
        if (active()) {
            step = Step::over;
        }
    }

    /// Un G0 ou G1. moves : X, Y ou Z changent dans le fichier ; e : filament poussé ; y, z : arrivée dans le fichier ;
    /// there : la tête est bien au-dessus du bac (un G28 ou un G29 a pu l'emmener)
    constexpr Do move(bool moves, float e, float y, float z, bool there) {
        if (at_bin() && !there) {
            step = Step::waiting;
        }
        switch (step) {
        case Step::off:
            return Do::nothing;
        case Step::waiting:
            if (moves && e <= 0 && y < 0 && z >= min_travel_z) {
                step = Step::over;
                return Do::go;
            }
            if (moves && e > 0) {
                step = Step::off; // un tracé qui n'est pas passé par la place de la purge
            }
            return Do::nothing;
        case Step::over:
            if (!moves) {
                return Do::nothing; // filament seul : le chargement du MMU, le désamorçage
            }
            if (y >= 0) {
                step = Step::off;
                return Do::back;
            }
            if (e > 0) {
                step = Step::pouring;
                return Do::pour;
            }
            return z >= min_travel_z ? Do::go : Do::hold;
        case Step::pouring:
            if (!moves) {
                return Do::nothing;
            }
            if (y < 0 && e > 0) {
                return Do::pour;
            }
            step = Step::off;
            return Do::finish;
        }
        return Do::nothing;
    }

private:
    enum class Step : uint8_t {
        off,
        waiting, ///< du départ à la place de la purge
        over,
        pouring,
    };
    Step step = Step::off;
};

/// Vitesse du filament versé sur place [mm/s] : celle du tracé de path_mm à feedrate_mm_s qui le poussait
constexpr float pour_mm_s(float e, float path_mm, float feedrate_mm_s) {
    constexpr float most = 6.f; ///< 14 mm³/s
    return path_mm > 0 && feedrate_mm_s > 0 ? std::min(e * feedrate_mm_s / path_mm, most) : most;
}

} // namespace od3d::purge_bin
