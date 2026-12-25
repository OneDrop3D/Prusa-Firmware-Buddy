/// @file
/// OneDrop3D (images du 22/12) : préparation d'un G-code, en tranches de la tâche de fond (thumb_prep) : ses métadonnées et ses
/// images, lues sur la clé et écrites au fil de l'eau en flash externe. Source est ThumbSource ; un faux dans les tests.
#pragma once

#include "thumb_store_od3d.hpp"

#include <buddy/filename_defs.hpp>

namespace od3d::thumb_prep {

/// Place i de la préparation de n fichiers, le plus récent d'abord : les deux fichiers gardés du premier (l'accueil montre sa
/// grande image), les petits des autres, puis leurs grands
struct Turn {
    uint8_t file;
    bool big;
};
constexpr Turn turn(int i, int n) {
    return i < 2 ? Turn { 0, i == 1 } : i <= n ? Turn { uint8_t(i - 1), false }
                                               : Turn { uint8_t(i - n), true };
}

/// Dans un bloc du tas, suivi des sommes du réducteur (cells) : l'interface le remplit et lit result entre deux tranches, la
/// tâche de fond l'a pendant
template <class Source>
struct Work {
    enum class Result : uint8_t {
        more,
        done, ///< gardé, déjà là, ou trop ancien pour l'être
        unreadable, ///< clé retirée ou fichier abîmé
        refused, ///< la flash externe n'en veut pas
    };

    Work(size_t read_buffer, std::span<thumb::Cell> cells)
        : source(read_buffer, cells) {}

    /// Octets des sommes : la plus large image du fichier préparé
    static constexpr size_t cells_bytes(bool big) {
        return thumb::width(big ? ThumbSize::home : ThumbSize::grid) * sizeof(thumb::Cell);
    }

    std::array<char, filename_defs::path_buffer_size> path {};
    uint32_t key = 0, time = 0;
    bool big = false; ///< le fichier de g/ (Impression, accueil), sinon celui de p/ (métadonnées, grille)
    bool give_up = false; ///< s'ouvre mais illisible deux fois : gardé sans image, l'icône au lieu d'une attente sans fin
    std::array<uint32_t, 8> keep {}; ///< ce que l'écran attend (Writer::open)

    Result result = Result::more;
    bool written = false, pictured = false; ///< un fichier vient d'être gardé, avec une image (mesure)

    /// Une tranche : une ouverture, ~us µs de lecture, ou une écriture
    void slice(uint32_t us) {
        using Step = typename Source::Step;
        switch (stage) {
        case Stage::check:
            if (thumb_store::state(key, time, big ? ThumbSize::printing : ThumbSize::grid) != thumb_store::State::absent) {
                result = Result::done;
            } else if (source.begin(path.data())) {
                stage = big ? Stage::open : Stage::infos;
            } else {
                result = give_up ? Result::done : Result::unreadable; // la clé elle-même ne répond pas : rien à en garder
            }
            return;
        case Stage::infos:
            // Image abandonnée : ce qui se lit des métadonnées est gardé quand même (audit du 25/12, B11)
            if (const Step step = source.infos(us, info); step == Step::unreadable && !give_up) {
                result = Result::unreadable;
            } else if (step != Step::more) {
                stage = Stage::open;
            }
            return;
        case Stage::open:
            size = big ? ThumbSize::printing : ThumbSize::grid;
            switch (writer.open(key, time, big ? nullptr : &info, keep)) {
            case thumb_store::Writer::Open::ok:
                stage = give_up ? Stage::commit : Stage::image;
                return;
            case thumb_store::Writer::Open::older:
                result = Result::done;
                return;
            case thumb_store::Writer::Open::error:
                result = Result::refused;
                return;
            }
            return;
        case Stage::image: {
            const Step step = source.image(size, us, writer);
            if (writer.failed()) {
                result = Result::refused;
            } else if (step == Step::unreadable) {
                result = Result::unreadable;
            } else if (step == Step::no_image && big) {
                writer.cancel(); // le petit fichier dira qu'il n'y a pas de vignette
                big = false;
                stage = Stage::infos;
            } else if (step == Step::done && size == ThumbSize::printing) {
                writer.next_image();
                size = ThumbSize::home;
            } else if (step != Step::more) {
                pictured = step == Step::done;
                stage = Stage::commit;
            }
            return;
        }
        case Stage::commit:
            written = writer.commit();
            result = written ? Result::done : Result::refused;
            return;
        }
    }

private:
    enum class Stage : uint8_t { check,
        infos,
        open,
        image,
        commit };

    Stage stage = Stage::check;
    ThumbSize size = ThumbSize::grid;
    print_info::FileInfo info;
    thumb_store::Writer writer;
    Source source; ///< détruit avant writer, où il écrit
};

} // namespace od3d::thumb_prep
