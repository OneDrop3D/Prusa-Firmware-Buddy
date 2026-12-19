/// @file
/// OneDrop3D : clé publique des mises à jour automatiques (ECDSA P-256, point non compressé). La clé privée n'est que dans
/// le secret OD3D_MAJ_CLE du dépôt ; utils/od3d/signer_maj.py refuse de signer avec une autre clé que celle-ci.
/// Que des zéros : aucune clé, rien n'est cherché ni installé.
#pragma once

#include <array>
#include <cstdint>

namespace od3d::update {

inline constexpr std::array<uint8_t, 65> public_key {};

inline constexpr bool has_key = public_key[0] == 0x04;

} // namespace od3d::update
