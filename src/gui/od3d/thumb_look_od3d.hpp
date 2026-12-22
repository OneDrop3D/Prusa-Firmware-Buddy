/// @file
/// OneDrop3D (images du 22/12) : où en est l'image attendue par une case, sans affichage : quand regarder la mémoire externe,
/// et quand s'en abstenir. Prep est thumb_prep (busy, changes, state) ; un faux dans tests/unit/feature/od3d/thumb_look_test.cpp.
#pragma once

#include <cstdint>

namespace od3d {

template <class Prep>
class ThumbLook {
public:
    using State = typename Prep::State;

    explicit ThumbLook(Prep prep)
        : prep(prep) {}

    State state = State::absent;

    /// Regarde maintenant ; pendant une écriture, la lire attendrait la fin d'un effacement (~50 ms, 400 au pire) : au LOOP
    /// suivant
    template <class... Info>
    void look(Info... info) {
        const bool busy = prep.busy();
        seen = prep.changes() - busy;
        state = busy ? State::absent : prep.state(info...);
    }

    /// Un fichier de plus est préparé, ou l'écriture est finie : regarder de nouveau. Vrai si l'on sait maintenant ce que
    /// devient l'image
    template <class... Info>
    bool refresh(Info... info) {
        if (state != State::absent || seen == prep.changes() || prep.busy()) {
            return false;
        }
        look(info...);
        return state != State::absent;
    }

    bool ready() const { return state == State::ready && !prep.busy(); }

    /// Pas dessinée : une écriture vient de commencer (regardée dès sa fin), ou l'image est abîmée (au prochain fichier préparé)
    void failed() {
        if (state == State::ready) {
            seen = prep.changes() - prep.busy();
            state = State::absent;
        }
    }

    Prep prep;

private:
    uint32_t seen = 0; ///< changes() au dernier regard
};

} // namespace od3d
