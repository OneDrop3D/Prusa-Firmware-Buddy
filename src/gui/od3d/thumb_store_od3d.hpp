/// @file
/// OneDrop3D (22/12, « les images ne chargent pas en même temps que la page ») : images des G-code et leurs métadonnées,
/// gardées dans la flash externe par la tâche de fond (thumb_prep), dessinées dans le flux de la page. Deux fichiers par
/// G-code, « date + clé » : p/ (métadonnées et image de la grille, un bloc de 4 Ko) et g/ (écran Impression, accueil).
///
/// Ancien chemin (retiré avec celui de screen_files_od3d.cpp) : OneDrop3D (lenteurs du 08/12 : « en revenant sur une page déjà vue, les vignettes se rechargent ») : vignettes de la
/// grille des fichiers et leurs métadonnées, gardées dans la flash externe (/system/od3d_vign, un fichier par vignette).
/// Le cache en RAM (QoiCache) n'existe que tant que la grille est ouverte, et il dépend du tas libre (16 Ko au mieux,
/// 4 Ko s'il est serré : une seule vignette) ; ici, une page déjà vue (même après un redémarrage) se redessine sans
/// lire la clé, et aucun tas n'est pris. Partie pure (clé, en-tête) testée dans tests/unit/feature/od3d.
#pragma once

#include "print_info_od3d.hpp"
#include "thumb_reduce_od3d.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

#ifndef OD3D_THUMB_STORE_PURE // les tests n'ont que la partie pure
    #include <Rect16.h>
    #include <utils/abstract_byte_reader.hpp>
#endif

namespace od3d::thumb_store {

inline constexpr const char *dir = "/system/od3d_vign";

/// Fichiers gardés dans chaque dossier : 4 clés de 24 fichiers, ~1,5 Mo au plus sur les ~4 Mo libres de /system
inline constexpr int max_kept = 96;

/// Clé d'un G-code (FNV-1a) : son chemin et sa date (un fichier remplacé sous le même nom change de date)
constexpr uint32_t key(const char *path, uint32_t time) {
    uint32_t h = 2166136261u;
    const auto mix = [&](uint8_t b) { h = (h ^ b) * 16777619u; };
    for (const char *p = path; *p; ++p) {
        mix(uint8_t(*p));
    }
    for (int i = 0; i < 4; ++i) {
        mix(uint8_t(time >> (8 * i)));
    }
    return h ? h : 1;
}

/// Fin de chaque fichier. À la fin, pas au début : réécrire l'en-tête recopierait tout le fichier (LittleFS), et un fichier
/// coupé (courant, clé retirée) n'en a pas
struct Footer {
    std::array<char, 4> magic { 'O', 'D', 'V', '4' };
    uint32_t key = 0;
    std::array<uint32_t, 2> len {}; ///< octets des images : p/ grille, puis rien ; g/ Impression, puis accueil. p/ sans image : 0
    uint32_t info_size = 0; ///< métadonnées avant l'image (p/), 0 dans g/ ; une autre taille (FileInfo changé) : à refaire
};
static_assert(sizeof(Footer) == 20);

/// Le fichier de file_size octets qui finit par f est complet, et bien celui de key
inline bool valid(const Footer &f, uint32_t key, bool big, size_t file_size) {
    return f.magic == Footer {}.magic && f.key == key && f.info_size == (big ? 0 : sizeof(print_info::FileInfo))
        && file_size == size_t(f.info_size) + f.len[0] + f.len[1] + sizeof(Footer);
}

enum class State : uint8_t {
    absent, ///< pas préparée, ou à refaire
    no_image, ///< le G-code n'a pas de vignette, ou ne se lit pas : l'icône
    ready,
};

#ifndef OD3D_THUMB_STORE_PURE

/// L'image de cette taille, et les métadonnées du fichier (info : remplies sauf absent ; taille grid seulement). ~3 à 8 ms
State state(uint32_t key, uint32_t time, ThumbSize size, print_info::FileInfo *info = nullptr);

/// Dessine l'image gardée (draw_thumb) ; false : rien dessiné
bool draw(uint32_t key, uint32_t time, ThumbSize size, Rect16 at, uint16_t grey_rows = 0, uint16_t first = 0, uint16_t rows = 0);

/// Une écriture tourne : lire /system attendrait la fin d'un effacement (~50 ms, 400 au pire)
bool writing();

/// Écrit un fichier gardé, d'un trait, sans retenir l'image. Tâche de fond seulement (effacements), sauf la destruction : un
/// fichier pas fini reste sur place, sans fin donc ignoré, et la prochaine préparation l'écrase
class Writer final : public Sink {
public:
    enum class Open : uint8_t {
        ok,
        older, ///< dossier plein de fichiers plus récents : rien à garder
        error,
    };

    ~Writer();
    /// info : ce fichier est celui de p/, sinon celui de g/. keep : clés que l'écran attend, jamais chassées ; celle du
    /// fichier parmi elles : toujours gardé
    Open open(uint32_t key, uint32_t time, const print_info::FileInfo *info, std::span<const uint32_t> keep);
    bool write(std::span<const std::byte> bytes) override; ///< false : erreur, fichier déjà effacé
    bool failed() const { return fd < 0; } ///< après open() : une écriture a échoué
    void next_image() { ++image; } ///< la suite est l'image de l'accueil
    bool commit(); ///< false : pas gardé
    void cancel(bool full = false); ///< efface le fichier commencé ; full : et 4 anciens, la flash est pleine

private:

    int fd = -1;
    Footer footer;
    uint32_t time = 0;
    uint8_t image = 0;
};

/// Ménage d'un ancien firmware, un fichier par appel : images d'un autre format ; crée les dossiers. true : encore à faire
bool tidy();

#endif

// ---- Ancien chemin, retiré avec celui de screen_files_od3d.cpp ----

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
