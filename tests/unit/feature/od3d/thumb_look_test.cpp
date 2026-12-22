// OneDrop3D (images du 22/12) : une case attend son image sans relire la mémoire externe pour rien, ni pendant une écriture
#include <catch2/catch_test_macros.hpp>
#include <gui/od3d/thumb_look_od3d.hpp>

namespace {

struct Card {
    enum class State { absent,
        no_image,
        ready } kept
        = State::absent;
    bool writing = false;
    uint32_t files = 0;
    int reads = 0;
};
struct Prep {
    using State = Card::State;
    Card *card;
    bool busy() const { return card->writing; }
    uint32_t changes() const { return card->files; }
    State state() const {
        ++card->reads;
        return card->kept;
    }
};
using Look = od3d::ThumbLook<Prep>;
using State = Card::State;

} // namespace

TEST_CASE("image déjà préparée : prête au premier regard, plus rien à relire") {
    Card c { .kept = State::ready };
    Look l { Prep { &c } };
    l.look();
    CHECK(l.ready());
    CHECK_FALSE(l.refresh());
    CHECK(c.reads == 1);
}

TEST_CASE("image pas encore préparée : regardée une fois par fichier fini") {
    Card c;
    Look l { Prep { &c } };
    l.look();
    for (int i = 0; i < 10; ++i) {
        CHECK_FALSE(l.refresh());
    }
    CHECK(c.reads == 1);
    ++c.files; // un autre fichier
    CHECK_FALSE(l.refresh());
    c.kept = State::ready;
    ++c.files;
    CHECK(l.refresh());
    CHECK(l.ready());
    CHECK(c.reads == 3);
}

TEST_CASE("pas de vignette : l'icône, une seule fois") {
    Card c;
    Look l { Prep { &c } };
    l.look();
    c.kept = State::no_image;
    ++c.files;
    CHECK(l.refresh());
    ++c.files;
    CHECK_FALSE(l.refresh());
}

TEST_CASE("pendant une écriture : rien n'est lu ni dessiné, puis l'image dès sa fin, sans attendre un autre fichier") {
    Card c { .kept = State::ready, .writing = true };
    Look l { Prep { &c } };
    l.look();
    CHECK_FALSE(l.ready());
    CHECK_FALSE(l.refresh());
    CHECK(c.reads == 0);
    c.writing = false;
    CHECK(l.refresh());
    CHECK(l.ready());
    c.writing = true; // entre ready() et le dessin
    CHECK_FALSE(l.ready());
    l.failed();
    c.writing = false;
    CHECK(l.refresh());
}

TEST_CASE("image abîmée : pas redessinée à chaque tour, regardée au prochain fichier préparé") {
    Card c { .kept = State::ready };
    Look l { Prep { &c } };
    l.look();
    l.failed();
    CHECK_FALSE(l.refresh());
    CHECK_FALSE(l.refresh());
    ++c.files;
    CHECK(l.refresh());
}
