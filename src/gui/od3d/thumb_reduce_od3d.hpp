/// @file
/// OneDrop3D (images du 22/12) : vignettes gardées en mémoire externe, sans les couleurs du thème : un QOI transparent réduit
/// (ThumbReducer), puis dessiné sur le fond du thème (ThumbPainter). Pur, sans affichage, fichier ni tas : testé dans
/// tests/unit/feature/od3d/thumb_reduce_test.cpp.
#pragma once

#include "thumb_tint_od3d.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <gui/qoi_decoder.hpp>
#include <optional>
#include <span>
#include <utils/abstract_byte_reader.hpp>
#include <utils/color.hpp>

namespace od3d {

/// Images gardées, une par endroit de l'interface. « Avant l'impression » (62 × 34) se réduit au dessin depuis grid
enum class ThumbSize : uint8_t {
    grid, ///< 104 × 57
    printing, ///< 156 × 86
    home, ///< 176 × 97
};

/// Reçoit le flux QOI d'une image réduite, morceau par morceau ; false : arrêt
struct Sink {
    virtual bool write(std::span<const std::byte> bytes) = 0;
};

namespace thumb {

    /// La vignette lue dans les G-codes : celle de l'aperçu de Prusa
    inline constexpr uint16_t source_columns = 313, source_lines = 173;

    /// Réduction num / den
    struct Scale {
        uint8_t num, den;
        constexpr uint16_t of(uint16_t source) const { return uint32_t(source) * num / den; }
        constexpr bool operator==(const Scale &) const = default;
    };

    constexpr Scale scale(ThumbSize size) {
        return size == ThumbSize::grid ? Scale { 1, 3 } : size == ThumbSize::printing ? Scale { 1, 2 }
                                                                                      : Scale { 9, 16 };
    }
    inline constexpr Scale preview_scale { 3, 5 }; ///< de grid à « Avant l'impression »

    constexpr uint16_t width(ThumbSize size) { return scale(size).of(source_columns); }
    constexpr uint16_t height(ThumbSize size) { return scale(size).of(source_lines); }

    /// Octets visés : grid et les métadonnées dans un bloc de 4 Ko de la mémoire externe, printing et home ensemble dans neuf :
    /// assez pour garder le grain d'une vignette tel quel (au-delà, il s'étale en traits, visibles à ces tailles)
    constexpr uint32_t budget(ThumbSize size) {
        return size == ThumbSize::grid ? 3700 : size == ThumbSize::printing ? 15'000
                                                                            : 20'000;
    }
    inline constexpr uint8_t spread_step = 4, max_spread = 24;

    /// Un flux QOI, série par série : 90 à 94 % des points d'une vignette de PrusaSlicer répètent leur voisin
    class Runs {
    public:
        explicit Runs(AbstractByteReader &source)
            : source(source) {}

        /// Lit l'en-tête ; false si ce n'est pas un QOI
        bool open(uint16_t &w, uint16_t &h);

        /// Couleur des points suivants, n au plus (n devient leur nombre) ; false si la source s'arrête ou est abîmée
        bool next(qoi::Pixel &pixel, uint16_t &n);

    private:
        AbstractByteReader &source;
        qoi::Decoder decoder;
        std::array<std::byte, 64> input;
        uint8_t pos = 0, len = 0;
    };

    /// Somme des points d'une case, couleurs multipliées par leur opacité : un bord transparent ne tire pas vers le noir
    struct Cell {
        uint16_t r = 0, g = 0, b = 0, a = 0;
        qoi::Pixel rest { 0, 0, 0, 0 }; ///< moyenne de la ligne à cheval sur la rangée suivante, qui la reprend
    };

    /// Points d'un QOI de source_w, réduits ligne par ligne dans cells (une case par point réduit). Moyenne par surface : un
    /// point à cheval sur deux cases compte dans chacune pour sa part. Compté en unités : un point de la source en fait num de
    /// côté, une case den. Par points entiers, 9/16 prenait tantôt un point, tantôt deux : des lignes, et une image tordue
    class Rows {
    public:
        Rows(Runs &runs, Scale scale, uint16_t source_w, std::span<Cell> cells)
            : runs(runs)
            , cells(cells)
            , source_w(source_w)
            , scale(scale) {}

        /// Remplit cells avec la ligne réduite suivante ; false si la source s'arrête avant
        bool next();

        /// Unités d'une case : le poids total de ses points
        uint16_t area() const { return scale.den * scale.den; }

    private:
        /// Une ligne de la source, ajoutée à cells avec ce poids ; keep : gardée aussi dans Cell::rest
        bool line(uint8_t weight, bool keep);

        Runs &runs;
        std::span<Cell> cells;
        uint16_t source_w;
        Scale scale;
        uint8_t carried = 0; ///< poids de Cell::rest dans la rangée suivante
    };

    /// Encodeur QOI avec transparence, vers un Sink
    class Encoder {
    public:
        explicit Encoder(Sink &sink)
            : sink(sink) {}

        void header(uint16_t w, uint16_t h);
        void push(qoi::Pixel p, uint16_t n = 1);
        /// Termine le flux ; false si le Sink a refusé un morceau
        bool finish();

        uint32_t size() const { return written + used; } ///< octets du flux jusqu'ici
        bool ok() const { return !refused; }

    private:
        void encode(qoi::Pixel p); ///< différent de prev
        void put(uint8_t byte);
        void flush();
        void flush_run();

        Sink &sink;
        uint32_t written = 0;
        qoi::Pixel prev { 0, 0, 0, 255 };
        std::array<qoi::Pixel, 64> index {};
        std::array<std::byte, 64> output;
        uint8_t used = 0;
        uint8_t run = 0;
        bool refused = false;
    };

} // namespace thumb

/// Réduit la vignette d'un G-code (QOI de 313 × 173) à une taille gardée et l'écrit en QOI transparent, ligne par ligne.
/// À poser dans le bloc de la tâche de fond, pas sur sa pile (~0,7 Ko, et cells)
class ThumbReducer {
public:
    enum class Step : uint8_t { more,
        done,
        no_image,
        unreadable };

    /// cells : au moins thumb::width(size) cases, à nous jusqu'à la fin
    ThumbReducer(AbstractByteReader &source, ThumbSize size, Sink &sink, std::span<thumb::Cell> cells)
        : cells(cells.first(thumb::width(size)))
        , runs(source)
        , rows(runs, thumb::scale(size), thumb::source_columns, this->cells)
        , encoder(sink)
        , size(size) {}

    /// Une ligne de l'image réduite. no_image : pas un QOI de 313 × 173 ; unreadable : coupée, ou refusée par le Sink
    Step step();

private:
    std::span<thumb::Cell> cells;
    thumb::Runs runs;
    thumb::Rows rows;
    thumb::Encoder encoder;
    ThumbSize size;
    uint8_t y = 0;
    uint8_t spread = 0; ///< écart entre les points remplacés par leur milieu (par composante), 0 : image exacte
    bool opened = false;
};

/// Pose une image gardée sur un fond, ligne par ligne, en octets de l'afficheur (bleu, vert, rouge)
class ThumbPainter {
public:
    /// grey_rows : lignes du haut en gris à 50 % (écran Impression : pas encore imprimé), le fond intact ; tint : les couleurs des
    /// bobines choisies
    ThumbPainter(AbstractByteReader &kept, Color back, uint16_t grey_rows, const ThumbTint &tint = {})
        : runs(kept)
        , tint(tint)
        , back(back)
        , grey_rows(grey_rows) {}

    /// Lit l'en-tête ; false si l'image n'est ni de w × h, ni à réduire de 3/5 pour y tenir
    bool open(uint16_t w, uint16_t h);

    /// Ligne suivante, dans out (3 × w octets) ; false si l'image s'arrête avant : la ligne est du fond
    bool row(uint8_t *out);

private:
    static constexpr uint16_t reduced_w = thumb::preview_scale.of(thumb::width(ThumbSize::grid));

    void put(uint8_t *&out, qoi::Pixel p, uint16_t n) const;

    thumb::Runs runs;
    ThumbTint tint;
    std::array<thumb::Cell, reduced_w> cells;
    std::optional<thumb::Rows> reduced; ///< vide : image à sa taille
    Color back;
    uint16_t grey_rows;
    uint16_t w = 0, y = 0;
    bool failed = false;
};

} // namespace od3d
