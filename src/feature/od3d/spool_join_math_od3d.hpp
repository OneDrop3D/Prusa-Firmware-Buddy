/// @file
/// OneDrop3D (F3) : choix des relais de bobine, partie pure, testée dans tests/unit/feature/od3d (spool_join_test.cpp).
/// Les relais de Prusa (SpoolJoin) et les bobines sont lus et posés par spool_join_od3d.cpp.
#pragma once

#include <array>
#include <cstdint>

namespace od3d::spool_join_math {

inline constexpr uint8_t slots = 5; ///< MMU3
inline constexpr uint8_t none = 0xff;

/// Une valeur par outil du fichier, ou par emplacement : l'emplacement d'un outil, ou le relais d'un emplacement
using Links = std::array<uint8_t, slots>;

/// Emplacements où passe un outil employé par le fichier, un bit chacun. mapping[g] : emplacement de l'outil g (none :
/// aucun) ; bit g de used_tools : le fichier s'en sert. Sans association, l'ordre 1→1 … 5→5 ne veut pas dire que les
/// 5 emplacements servent : c'est ce qui empêchait tout relais depuis « Imprimer »
constexpr uint8_t used_slots(const Links &mapping, uint8_t used_tools) {
    uint8_t used = 0;
    for (uint8_t g = 0; g < slots; ++g) {
        if ((used_tools & (1 << g)) && mapping[g] < slots) {
            used |= uint8_t(1 << mapping[g]);
        }
    }
    return used;
}

/// Relais automatiques, ajoutés à ceux de next : chaque emplacement employé (used) est relayé, en chaîne, par les
/// emplacements libres où same(employé, libre) ; libre : ni employé, ni déjà dans un relais, ni inutilisable (unusable :
/// emplacement coupé, bobine finie)
template <class Same>
constexpr Links automatic(Links next, uint8_t used, uint8_t unusable, Same &&same) {
    uint8_t taken = used | unusable;
    for (uint8_t s = 0; s < slots; ++s) {
        if (next[s] < slots) {
            taken |= uint8_t(1 << s | 1 << next[s]);
        }
    }
    for (uint8_t slot = 0; slot < slots; ++slot) {
        if (!(used & (1 << slot))) {
            continue;
        }
        uint8_t end = slot;
        while (next[end] < slots) { // jamais une boucle : SpoolJoin::add_join la refuse
            end = next[end];
        }
        for (uint8_t s = 0; s < slots; ++s) {
            if (!(taken & (1 << s)) && same(slot, s)) {
                next[end] = s;
                taken |= uint8_t(1 << s);
                end = s;
            }
        }
    }
    return next;
}

} // namespace od3d::spool_join_math
