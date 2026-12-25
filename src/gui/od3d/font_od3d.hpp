/// @file
/// OneDrop3D : les lettres de nos écrans, Atkinson Hyperlegible Next (utils/od3d/polices_od3d.py). Chaque lettre a sa
/// chasse, les dix chiffres la même. Ici les rôles et les chasses, pour mesurer (text::width) même à la compilation ; les
/// dessins sont dans canvas_od3d.cpp. Les écrans de Prusa gardent leurs polices.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>

namespace od3d::style {

/// Les quatre rôles de lettres. Notre énumération, pas celle de Prusa (`Font`), qui change selon l'imprimante compilée
/// (les tests se compilent comme une MINI)
enum class FontRole : uint8_t { body, title, value, hero };
inline constexpr FontRole font_body = FontRole::body; ///< 17 de haut : libellés, valeurs de ligne, boutons, notes
inline constexpr FontRole font_title = FontRole::title; ///< gras, 20 de haut : titres de page, de carte, de section
inline constexpr FontRole font_value = FontRole::value; ///< gras, 22 de haut : valeur clé d'une carte de valeur
inline constexpr FontRole font_hero = FontRole::hero; ///< gras, 53 de haut, chiffres seuls : temps restant, éditeur de valeur

/// Hauteur d'une ligne
constexpr uint8_t line_h(FontRole role) {
    constexpr uint8_t h[] = { 17, 20, 22, 53 }; // style: hauteurs des dessins (polices_od3d.py : ascent + descent)
    return h[uint8_t(role)];
}

} // namespace od3d::style

namespace od3d::font {

#include "font_widths_od3d.inc"

struct Widths {
    const uint16_t *chars; ///< triés
    const uint8_t *advance;
    uint8_t count;
    bool ascii; ///< les 95 premiers sont 0x20 à 0x7E, sans trou
};

constexpr Widths widths(style::FontRole role) {
    switch (role) {
    case style::FontRole::title:
        return { title_chars, title_advance, uint8_t(std::size(title_chars)), true };
    case style::FontRole::value:
        return { value_chars, value_advance, uint8_t(std::size(value_chars)), true };
    case style::FontRole::hero:
        return { hero_chars, hero_advance, uint8_t(std::size(hero_chars)), false };
    default:
        return { body_chars, body_advance, uint8_t(std::size(body_chars)), true };
    }
}

/// Place du caractère dans les tables d'un rôle ; count : absent
constexpr size_t find(const Widths &f, uint32_t ch) {
    if (f.ascii && ch >= 0x20 && ch < 0x7F) {
        return ch - 0x20;
    }
    const uint16_t *at = std::lower_bound(f.chars, f.chars + f.count, ch);
    return at != f.chars + f.count && *at == ch ? size_t(at - f.chars) : f.count;
}

/// La même, « ? » à la place d'un caractère absent (noms de fichiers)
constexpr size_t index(const Widths &f, uint32_t ch) {
    const size_t i = find(f, ch);
    return i < f.count ? i : find(f, '?');
}

} // namespace od3d::font
