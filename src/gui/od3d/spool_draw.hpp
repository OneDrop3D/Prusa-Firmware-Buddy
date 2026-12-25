/// @file
/// OneDrop3D (F1, interface G) : bobine vue de face, calculée pixel par pixel (SPEC_G.md §1.12).
/// Partie pure, sans affichage : testée dans tests/unit/feature/od3d. Le dessin est ui::Canvas::spool (canvas_od3d.hpp).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utils/color.hpp>

namespace od3d::spool {

struct Look {
    std::optional<Color> filament; ///< couleur de l'enroulement ; nullopt = emplacement sans bobine
    uint8_t fill_percent = 100; ///< reste / poids net [%]

    bool operator==(const Look &) const = default;
};

/// Anticrénelage (retour du 22/11 : « les icônes de filament ne sont pas lisses ») : un pixel à cheval sur le bord de
/// deux zones rondes prend le mélange de leurs couleurs, en quarts, selon la part d'une fenêtre de 1 px posée le long du
/// rayon qui tombe de chaque côté du bord. Distance au centre en px, depuis le centre du pixel.

/// Distance du centre du pixel (x, y) au centre du carré side × side
inline float radius_in_square(int x, int y, int side) {
    // En demi-pixels, les carrés restent entiers
    const int dx = 2 * x + 1 - side;
    const int dy = 2 * y + 1 - side;
    return std::sqrt(static_cast<float>(dx * dx + dy * dy)) * 0.5f;
}

/// Quarts (0 à 4) du pixel à la distance r du centre qui tombent au-delà du cercle de rayon edge
inline uint8_t beyond_quarters(float r, float edge) {
    // La fenêtre [r - 0,5 ; r + 0,5] : la part au-delà du bord, arrondie au quart
    // (tronquer + 0,5 arrondit les valeurs positives ; les négatives finissent à 0 de toute façon)
    return static_cast<uint8_t>(std::clamp(static_cast<int>((r - edge + 0.5f) * 4 + 0.5f), 0, 4));
}

/// inner pour 4 - q quarts, outer pour q quarts (q de 0 à 4)
[[gnu::always_inline]] inline Color mix_quarters(Color inner, Color outer, uint8_t q) {
    if (q == 0 || inner == outer) {
        return inner;
    }
    if (q >= 4) {
        return outer;
    }
    const auto ch = [q](uint8_t a, uint8_t b) { return static_cast<uint8_t>((a * (4 - q) + b * q + 2) / 4); };
    return Color::from_rgb(ch(inner.r, outer.r), ch(inner.g, outer.g), ch(inner.b, outer.b));
}

/// Coin arrondi de rayon r (cartes, boutons, dialogues ; retour du 22/11 : « les contours ne sont pas bien ») : quarts
/// du pixel (x, y) de son carré de coin r × r, (0, 0) au coin extérieur, qui tombent hors de l'arrondi. En ligne : la
/// couche d'affichage s'en sert aussi (display::draw_rounded_rect), sans dépendre de ce module.
inline uint8_t corner_beyond_quarters(int x, int y, int r) {
    return beyond_quarters(radius_in_square(x, y, 2 * r), r);
}

/// Couleur d'un pixel à la distance r : inside dans le cercle de rayon edge, outside au-delà, mélangées au bord
inline Color edge_color(float r, float edge, Color inside, Color outside) {
    return mix_quarters(inside, outside, beyond_quarters(r, edge));
}

/// Diamètre du moyeu d'une bobine de diamètre d, le tiers du disque : l'étagère y écrit le numéro d'une grande bobine
constexpr uint8_t hub_d(int d) {
    return uint8_t(2 * ((33 * (d / 2) + 50) / 100));
}

/// Disque d'une bobine de diamètre d (pair) : jante, flasque, partie vide, enroulement en anneaux
/// (2 px de la couleur, 1 px plus sombre), moyeu. Chaque bord de bande est anticrénelé.
class Disc {
public:
    static constexpr int max_diameter = 104; ///< style::spool_hero

    Disc(const Look &look, uint8_t diameter);

    /// Couleur du pixel (x, y) du carré d × d ; back hors du disque, mélangé au bord de la jante
    Color pixel(int x, int y, Color back) const;

    /// Même chose à la distance r du centre (déjà calculée par l'appelant). En ligne : cinq bobines de l'atelier, ce sont
    /// 20 000 points par page
    [[gnu::always_inline]] Color at_radius(float r, Color back) const {
        // Le bord de bande le plus proche (les bandes ont des rayons entiers) : mélange des deux bandes qui le bordent
        const float s = r + 0.5f;
        const int edge = static_cast<int>(s);
        return mix_quarters(band(edge - 1, back), band(edge, back), static_cast<uint8_t>((s - edge) * 4 + 0.5f));
    }

private:
    /// Couleur au rayon entier rho (centre du pixel entre rho et rho + 1), back au-delà du disque
    [[gnu::always_inline]] Color band(int rho, Color back) const {
        return rho >= radius ? back : bands[rho + 1];
    }

    int radius;
    std::array<Color, max_diameter / 2 + 1> bands; ///< du centre vers le bord, un pixel chacune ; la première : rho = -1
};

/// Anneau sombre de l'enroulement : chaque canal × 0,72 (maquette : shade(c, -0.28))
Color shade(Color c);

/// Les teintes de la maquette (SPEC_G.md §1.1), une seule table : la couleur d'une matière sans couleur (default_color)
/// et les couleurs proposées par l'assistant de bobine (atelier::paints). Une bobine enregistrée garde la sienne, que
/// paint_index() retrouve par égalité : ne pas les changer.
namespace tint {
    inline constexpr Color black = Color::from_raw(0x2A2A33);
    inline constexpr Color white = Color::from_raw(0xEDEDED);
    inline constexpr Color grey = Color::from_raw(0x8A8F96);
    inline constexpr Color red = Color::from_raw(0xD7263D);
    inline constexpr Color orange = Color::from_raw(0xF8651B);
    inline constexpr Color yellow = Color::from_raw(0xF2C14E);
    inline constexpr Color green = Color::from_raw(0x2E9E5B);
    inline constexpr Color blue = Color::from_raw(0x2F6FD6);
    inline constexpr Color violet = Color::from_raw(0x8E44C9); ///< retour du 16/12
} // namespace tint

/// Couleur d'une matière quand le préréglage n'en a pas (seuls les filaments ad hoc ont une couleur)
Color default_color(std::string_view material);

} // namespace od3d::spool
