/// @file
/// OneDrop3D (images du 22/12) : un G-code ouvert pour en tirer les métadonnées et les images à garder en mémoire externe,
/// par tranches. Sans globale ni accès à l'écran : fait pour la tâche de fond (thumb_prep).
#pragma once

#include "print_info_od3d.hpp"
#include "thumb_reduce_od3d.hpp"

#include <gcode/gcode_reader_any.hpp>
#include <optional>
#include <Rect16.h>

namespace od3d {

/// À poser dans le bloc de la tâche de fond, pas sur sa pile (~1 Ko, et cells)
class ThumbSource {
public:
    using Step = ThumbReducer::Step; ///< more : rappeler ; done ; no_image : pas de vignette ; unreadable : clé retirée, fichier abîmé

    /// read_buffer : octets lus d'un coup sur la clé, pris au tas pendant qu'un fichier est ouvert (4096, sinon 1024).
    /// cells : thumb::width() cases de la plus large image demandée (grid 1248 octets, home 2112)
    ThumbSource(size_t read_buffer, std::span<thumb::Cell> cells)
        : cells(cells)
        , read_buffer(read_buffer) {}

    /// Ouvre le G-code : une recherche dans le dossier, qui ne se coupe pas en tranches
    bool begin(const char *path);

    /// Les métadonnées, ~us µs par appel ; dans n'importe quel ordre avec les images
    Step infos(uint32_t us, print_info::FileInfo &out);

    /// L'image à cette taille, en QOI, ~us µs par appel. Le fichier reste ouvert : une passe par taille. Le même Sink
    /// jusqu'à la fin de la passe. unreadable aussi quand le Sink refuse
    Step image(ThumbSize size, uint32_t us, Sink &out);

    void close();

private:
    enum class Reading : uint8_t { nothing,
        infos,
        image };

    AnyGcodeFormatReader gcode;
    std::span<thumb::Cell> cells;
    std::optional<ThumbReducer> reducer; ///< après gcode : il lit sa vignette
    uint16_t read_buffer;
    Reading reading = Reading::nothing;
    bool binary = false;
};

/// Métadonnées suivantes du G-code (après stream_metadata_start), ajoutées à info pendant ~us µs ; true à la fin
bool read_info_lines(AnyGcodeFormatReader &gcode, print_info::FileInfo &info, uint32_t us = UINT32_MAX);

/// Dessine une image gardée dans at, sur le fond des vignettes du thème : à sa taille, ou réduite de 3/5 (« Avant
/// l'impression », depuis grid). grey_rows : lignes du haut en gris. rows lignes à partir de first, 0 : toutes.
/// false : rien dessiné (illisible, ou d'une autre taille)
bool draw_thumb(AbstractByteReader &kept, Rect16 at, uint16_t grey_rows = 0, uint16_t first = 0, uint16_t rows = 0, const ThumbTint &tint = {});

} // namespace od3d
