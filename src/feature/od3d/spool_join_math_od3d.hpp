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
inline constexpr Links no_links { none, none, none, none, none };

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

/// f(s) pour chaque emplacement de la chaîne qui part de slot, dans l'ordre ; au plus slots : une boucle (que
/// SpoolJoin::add_join refuse) ne bloquerait pas
template <class F>
constexpr void for_chain(const Links &next, uint8_t slot, F &&f) {
    for (uint8_t n = 0; slot < slots && n < slots; slot = next[slot], ++n) {
        f(slot);
    }
}

/// Emplacements des chaînes qui partent d'un emplacement employé, un bit chacun
constexpr uint8_t in_chains(const Links &next, uint8_t used) {
    uint8_t bits = 0;
    for (uint8_t slot = 0; slot < slots; ++slot) {
        if (used & (1 << slot)) {
            for_chain(next, slot, [&](uint8_t s) { bits |= uint8_t(1 << s); });
        }
    }
    return bits;
}

/// Relais du départ, ajoutés à ceux de next (choisis à la main, Connect), qui gardent la priorité :
/// - les règles « Quand n est vide » (rules) : n employé ou dans un relais, sans relais lui-même ; jamais vers une autre
///   matière (same_material) ;
/// - puis les automatiques : chaque emplacement employé (used) est relayé, en chaîne, par les emplacements où
///   same_spool(employé, libre) ; unusable : emplacement coupé, bobine finie.
/// Un relais va toujours vers un emplacement libre : ni employé, ni déjà dans un relais, ni retiré à la main (declined)
template <class SameMaterial, class SameSpool>
constexpr Links planned(Links next, uint8_t used, uint8_t declined, const Links &rules, uint8_t unusable, SameMaterial &&same_material, SameSpool &&same_spool) {
    uint8_t taken = used | declined;
    for (uint8_t s = 0; s < slots; ++s) {
        if (next[s] < slots) {
            taken |= uint8_t(1 << s | 1 << next[s]);
        }
    }
    // Un tour par maillon possible : réglée à rebours (5 → 1, 1 → 2), la règle de 1 ne vaut qu'une fois 1 relais de 5
    for (uint8_t i = 0; i < slots * slots; ++i) {
        const uint8_t s = i % slots;
        const uint8_t to = rules[s];
        if (to < slots && next[s] >= slots && (in_chains(next, used) & (1 << s)) && !(taken & (1 << to)) && same_material(s, to)) {
            next[s] = to;
            taken |= uint8_t(1 << to);
        }
    }
    taken |= unusable;
    for (uint8_t slot = 0; slot < slots; ++slot) {
        if (!(used & (1 << slot))) {
            continue;
        }
        uint8_t end = slot;
        for_chain(next, slot, [&](uint8_t s) { end = s; });
        for (uint8_t s = 0; s < slots; ++s) {
            if (!(taken & (1 << s)) && same_spool(slot, s)) {
                next[end] = s;
                taken |= uint8_t(1 << s);
                end = s;
            }
        }
    }
    return next;
}

/// Relais gardés quand les outils des emplacements a et b sont échangés : ils suivent leur outil (b prend le relais de a,
/// et inversement ; a peut relayer b). Sont retirés ceux que keep(avant, son relais, après, son relais) refuse, et la
/// suite de leur chaîne. used : emplacements employés après l'échange
template <class Keep>
constexpr Links exchanged(const Links &next, uint8_t a, uint8_t b, uint8_t used, Keep &&keep) {
    const auto moved = [=](uint8_t s) { return s == a ? b : s == b ? a : s; };
    Links all = no_links;
    for (uint8_t s = 0; s < slots; ++s) {
        if (next[s] < slots && keep(s, next[s], moved(s), moved(next[s]))) {
            all[moved(s)] = moved(next[s]);
        }
    }
    const uint8_t reached = in_chains(all, used);
    for (uint8_t s = 0; s < slots; ++s) {
        if (!(reached & (1 << s))) {
            all[s] = none;
        }
    }
    return all;
}

/// Reste de la bobine de slot et de ses relais [g] ; -1 si l'un d'eux est inconnu (comme gcode_compatibility.cpp) :
/// left(s), -1 inconnu
template <class Left>
constexpr int32_t chain_left(const Links &next, uint8_t slot, Left &&left) {
    int32_t total = 0;
    for_chain(next, slot, [&](uint8_t s) {
        const int32_t g = left(s);
        total = total < 0 || g < 0 ? -1 : total + g;
    });
    return total;
}

} // namespace od3d::spool_join_math
