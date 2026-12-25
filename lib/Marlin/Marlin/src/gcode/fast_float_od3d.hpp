/// OneDrop3D : lire un nombre de G-code sans strtof, qui passe par des doubles émulés (1 250 cycles par nombre, trois ou quatre par ligne)
#pragma once

#include <cstdint>

namespace od3d {

/// Même résultat que strtof, au bit près : jusqu'à 2^24 et 10^10 les deux termes sont des float exacts, l'unique division arrondit donc une seule fois.
/// S'arrête au premier caractère qui n'est ni chiffre ni point (« Y0X10 » : 0, là où strtof lit 0x10).
/// \returns false si le nombre sort de ces bornes ou n'a pas de chiffre : à lire avec strtof
inline bool fast_float(const char *p, float &out) {
    static constexpr float power_of_ten[] { 1e0f, 1e1f, 1e2f, 1e3f, 1e4f, 1e5f, 1e6f, 1e7f, 1e8f, 1e9f, 1e10f };
    const bool negative = *p == '-';
    if (negative || *p == '+') {
        ++p;
    }
    uint32_t digits = 0;
    uint32_t decimals = 0;
    bool point = false;
    bool any = false;
    for (;; ++p) {
        if (*p >= '0' && *p <= '9') {
            digits = digits * 10 + uint32_t(*p - '0');
            decimals += point;
            any = true;
            if (digits > (1u << 24) || decimals > 10) {
                return false;
            }
        } else if (*p == '.' && !point) {
            point = true;
        } else {
            break;
        }
    }
    if (!any) {
        return false;
    }
    const float value = float(digits) / power_of_ten[decimals];
    out = negative ? -value : value;
    return true;
}

} // namespace od3d
