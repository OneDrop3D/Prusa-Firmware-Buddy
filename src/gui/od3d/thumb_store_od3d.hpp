/// @file
/// OneDrop3D (lenteurs du 08/12 : « en revenant sur une page déjà vue, les vignettes se rechargent ») : vignettes de la
/// grille des fichiers et leurs métadonnées, gardées dans la flash externe (/system/od3d_vign, un fichier par vignette).
/// Le cache en RAM (QoiCache) n'existe que tant que la grille est ouverte, et il dépend du tas libre (16 Ko au mieux,
/// 4 Ko s'il est serré : une seule vignette) ; ici, une page déjà vue (même après un redémarrage) se redessine sans
/// lire la clé, et aucun tas n'est pris. Partie pure (clé, en-tête) testée dans tests/unit/feature/od3d.
#pragma once

#include "print_info_od3d.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

#ifndef OD3D_THUMB_STORE_PURE // les tests n'ont que la partie pure
    #include <utils/abstract_byte_reader.hpp>
#endif

namespace od3d::thumb_store {

inline constexpr const char *dir = "/system/od3d_vign";
/// shortcut: au-delà, un fichier gardé pris au hasard (le premier du dossier) est effacé ; à revoir (ancienneté) si les
/// clés de l'utilisateur dépassent souvent 64 fichiers. 64 × 4 Ko (un bloc de la W25X chacun) = 256 Ko sur ~7,7 Mo.
inline constexpr size_t max_files = 64;

/// Clé d'une vignette (FNV-1a) : le chemin, la date du fichier sur la clé (un fichier remplacé sous le même nom change
/// de date) et le fond sous les pixels transparents (couleur du thème : l'image gardée en dépend)
constexpr uint32_t key(const char *path, uint64_t time, uint32_t back) {
    uint32_t h = 2166136261u;
    const auto mix = [&](uint8_t b) { h = (h ^ b) * 16777619u; };
    for (const char *p = path; *p; ++p) {
        mix(uint8_t(*p));
    }
    for (int i = 0; i < 8; ++i) {
        mix(uint8_t(time >> (8 * i)));
    }
    for (int i = 0; i < 4; ++i) {
        mix(uint8_t(back >> (8 * i)));
    }
    return h ? h : 1;
}

/// Début de chaque fichier, suivi des métadonnées (FileInfo tel quel), puis de l'image QOI (en-tête compris) s'il y en a
struct Header {
    std::array<char, 4> magic { 'O', 'D', 'V', '3' }; ///< 3 (20/12) : plaque froide (même taille de FileInfo)
    uint32_t key = 0;
    uint16_t info_size = sizeof(print_info::FileInfo); ///< une autre taille (FileInfo changé) : fichier ignoré
    uint16_t reserved = 0;
    uint32_t image_len = 0; ///< octets de l'image ; 0 : le G-code n'a pas de vignette (l'icône reste)
};
static_assert(sizeof(Header) == 16);

inline constexpr size_t head_size = sizeof(Header) + sizeof(print_info::FileInfo);

/// Le fichier de file_size octets qui commence par h est bien la vignette key, complète
inline bool valid(const Header &h, uint32_t key, size_t file_size) {
    return memcmp(h.magic.data(), Header {}.magic.data(), h.magic.size()) == 0 && h.key == key && h.info_size == sizeof(print_info::FileInfo)
        && file_size == head_size + h.image_len;
}

/// D'où vient la clé en flash externe d'une grande vignette (big_thumb::store_key, T114) : épinglée par l'écran
/// Impression, mémorisée (dernier stat), lue sur la clé USB (stat permis), ou aucune. Les deux premières ne demandent
/// aucun stat : elles passent avant le test de la clé USB.
enum class KeyFrom : uint8_t { pinned, memo, usb, none };
constexpr KeyFrom key_from(uint32_t big, uint32_t pin_big, uint32_t pin_store, uint32_t memo_big, uint32_t memo_store, bool usb_free) {
    return big == pin_big && pin_store ? KeyFrom::pinned
        : big == memo_big && memo_store ? KeyFrom::memo
        : usb_free ? KeyFrom::usb
                   : KeyFrom::none;
}

#ifndef OD3D_THUMB_STORE_PURE

/// Une vignette gardée, ouverte : ses métadonnées, puis son image lue par read() (display::draw_img). Fermée à la
/// destruction ; ok() faux si elle n'est pas gardée, est abîmée ou incomplète.
class Entry final : public AbstractByteReader {
public:
    explicit Entry(uint32_t key);
    ~Entry();
    Entry(const Entry &) = delete;
    Entry &operator=(const Entry &) = delete;

    bool ok() const { return fd >= 0; }
    bool has_image() const { return header.image_len != 0; }
    const print_info::FileInfo &info() const { return file_info; }

    WritableBytes read(WritableBytes buffer) override; ///< l'image seulement

private:
    int fd = -1;
    Header header;
    print_info::FileInfo file_info;
    uint32_t left = 0; ///< octets de l'image pas encore lus
};

/// La vignette key est gardée (sans l'ouvrir)
bool exists(uint32_t key);

/// Garde la vignette key : ses métadonnées, et son image (flux QOI complet) si image n'est pas nul. ~50 ms (effacement
/// d'un bloc de la W25X), jusqu'à ~0,4 s au pire : appelé seulement par la tâche de fond de Prusa (AsyncJob, travail de
/// fond de screen_files_od3d.cpp, 08/12 la nuit), jamais par l'interface. Après une erreur d'écriture (flash pleine), plus
/// rien n'est gardé jusqu'au redémarrage.
void save(uint32_t key, const print_info::FileInfo &info, AbstractByteReader *image);

/// REGL-6 : efface toutes les vignettes gardées (réinitialisation d'usine sans « Réglages de l'interface »)
void forget_all();

#endif

} // namespace od3d::thumb_store
