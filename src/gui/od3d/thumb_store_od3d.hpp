/// @file
/// OneDrop3D (22/12, « les images ne chargent pas en même temps que la page ») : images des G-code et leurs métadonnées,
/// gardées dans la flash externe par la tâche de fond (thumb_prep), dessinées dans le flux de la page. Deux fichiers par
/// G-code, « date + clé » : p/ (métadonnées et image de la grille, un bloc de 4 Ko) et g/ (écran Impression, accueil).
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

/// Fichiers gardés dans chaque dossier : p/, 4 clés de 24 fichiers, un bloc de 4 Ko chacun ; g/ (big), les 36 plus récents,
/// jusqu'à 9 blocs. ~1,7 Mo au plus sur les ~4 Mo libres de /system
constexpr int max_kept(bool big) {
    return big ? 36 : 96;
}

/// Clé d'un G-code (FNV-1a) : son chemin, sa date et ses octets (renvoyé sous le même nom sans heure réseau, il garde sa date)
constexpr uint32_t key(const char *path, uint32_t time, uint32_t bytes) {
    uint32_t h = 2166136261u;
    const auto mix = [&](uint8_t b) { h = (h ^ b) * 16777619u; };
    for (const char *p = path; *p; ++p) {
        mix(uint8_t(*p));
    }
    for (int i = 0; i < 4; ++i) {
        mix(uint8_t(time >> (8 * i)));
        mix(uint8_t(bytes >> (8 * i)));
    }
    return h ? h : 1;
}

/// Fin de chaque fichier. À la fin, pas au début : réécrire l'en-tête recopierait tout le fichier (LittleFS), et un fichier
/// coupé (courant, clé retirée) n'en a pas
struct Footer {
    std::array<char, 4> magic { 'O', 'D', 'V', '5' }; ///< 5 : images réduites par surface (27/12) ; les autres sont refaites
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
bool draw(uint32_t key, uint32_t time, ThumbSize size, Rect16 at, uint16_t grey_rows = 0, uint16_t first = 0, uint16_t rows = 0, const ThumbTint &tint = {});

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

/// Au démarrage, avant les autres tâches et le chien de garde : crée les dossiers, efface les images des firmwares jusqu'à la .58
/// (64 dans un seul dossier). metadata_max : 4096 le temps d'effacer. À 1024, le premier effacement découpe ce dossier : 4 à 18 s
/// la mémoire externe prise, et la .59, qui le faisait en fond, redémarrait sans fin
void startup(void (*metadata_max)(uint32_t bytes));

/// REGL-6 : efface toutes les vignettes gardées (réinitialisation d'usine sans « Réglages de l'interface »)
void forget_all();

#endif

} // namespace od3d::thumb_store
