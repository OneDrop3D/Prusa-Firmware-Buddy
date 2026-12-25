/// @file
/// OneDrop3D : les animations (motion_od3d.hpp) sur l'hôte, avec une horloge à la main. Ce que l'écran montre à la fin est,
/// point pour point, le dessin sans animation : menées au bout, coupées au milieu, changées en route ou d'un écran à
/// l'autre. Chaque mouvement est aussi écrit image par image (banc-od3d/mouvement/<nom>-<image>.ppm) avec ses octets.
#include "banc.hpp"

#include <gui/od3d/motion_od3d.hpp>
#include <gui/od3d/page_settings_od3d.hpp>
#include <gui/od3d/spool_draw.hpp>
#include <gui/od3d/ui_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace od3d;

namespace {

banc::Image *screen = nullptr; ///< ce que l'écran montre
std::vector<Rect16> sent;

void to_screen(Rect16 r, ui::BandFill fill, const void *ctx) {
    sent.push_back(r);
    std::vector<uint8_t> band(size_t(r.Width()) * 2 * 3, 0x5A);
    for (int y = r.Top(); y <= r.Bottom(); y += 2) {
        const Rect16 b(r.Left(), int16_t(y), r.Width(), uint16_t(std::min(2, r.Bottom() + 1 - y)));
        fill(ctx, band.data(), b);
        for (int k = 0; k < b.Height(); ++k) {
            std::copy_n(band.data() + size_t(k) * r.Width() * 3, r.Width() * 3, screen->px.data() + (size_t(y + k) * screen->w + r.Left()) * 3);
        }
    }
}

uint32_t bytes_sent() {
    uint32_t n = 0;
    for (const Rect16 &r : sent) {
        n += uint32_t(r.Width()) * r.Height() * 3;
    }
    return n;
}

constexpr Rect16 toggle_row(8, 46, 224, 40), bar_rect(8, 100, 224, 12), ring_rect(8, 120, 16, 16), percent_rect(40, 120, 100, 16), steps_rect(8, 144, 224, 57);
constexpr Rect16 card_rect(300, 60, 88, 88);
constexpr Rect16 tile_rect(int i) {
    return layout::column(Rect16(8, 214, 464, 48), 3, uint8_t(i));
}

/// Une page avec tout ce qui bouge
struct Model {
    ui::Chrome chrome;
    bool on = false;
    uint8_t percent = 10, done = 0;
    int8_t arc = 10;
    bool operator==(const Model &) const = default;
};

void draw(ui::Canvas &c, const Model &m) {
    c.background(ui::Ground::page);
    ui::button(c, toggle_row, { .label = ui::raw("Capteur"), .look = ui::Look::card, .accessory = m.on ? ui::Accessory::toggle_on : ui::Accessory::toggle_off }, {});
    ui::bar(c, bar_rect, m.percent);
    ui::spinner(c, ring_rect, 0, m.arc);
    ui::percent(c, percent_rect, m.percent);
    std::array<ui::StepSpec, 3> steps { ui::StepSpec { ui::raw("Chauffe") }, { ui::raw("Mesure") }, { ui::raw("Fini") } };
    for (uint8_t i = 0; i < steps.size(); ++i) {
        steps[i].mark = i < m.done ? ui::StepSpec::Mark::done : i == m.done ? ui::StepSpec::Mark::current
                                                                            : ui::StepSpec::Mark::todo;
    }
    ui::steps(c, steps_rect, steps);
    c.spool({ int16_t(card_rect.Left() + 12), int16_t(card_rect.Top() + 12) }, spool::Look { spool::tint::orange, 80 }, style::spool_xxl, style::accent);
    for (uint8_t i = 0; i < 3; ++i) {
        ui::tile(c, tile_rect(i), { .icon = &img::home_full_16x16, .title = ui::raw("Tuile"), .subtitle = ui::raw("essai") }, ui::state(m.chrome.focus, i));
    }
    ui::tab_bar(c, m.chrome);
}

void paint_of(ui::Canvas &c, const void *model) {
    draw(c, *static_cast<const Model *>(model));
}

/// Comme ui::PageScreen : des marques, un dessin
struct Page {
    Model model;
    std::vector<Rect16> marks;

    motion::Owner owner() {
        return { this, [](void *self, Rect16 r) { static_cast<Page *>(self)->marks.push_back(r); } };
    }
    void paint(bool whole) {
        const motion::Drawing moving(owner(), whole);
        if (whole) {
            marks = { style::screen_rect };
        }
        for (const Rect16 r : std::exchange(marks, {})) {
            ui::render(r, paint_of, &model, to_screen);
        }
        motion::send_fades(this, Rect16(), to_screen, [this](Rect16 r, ui::Sink out) { ui::render(r, paint_of, &model, out); });
        theme::release();
    }
    void focus(uint8_t to) {
        const uint8_t from = model.chrome.focus;
        model.chrome.focus = to;
        if (from < 3 && from != to && !motion::fade(owner(), style::with_ring(tile_rect(from)))) {
            marks.push_back(style::with_ring(tile_rect(from)));
        }
        if (to < 3) {
            marks.push_back(style::with_ring(tile_rect(to)));
        }
    }
    void set(const Model &to) {
        if (to.on != model.on) {
            marks.push_back(toggle_row);
        }
        if (to.percent != model.percent) {
            marks.push_back(bar_rect);
            marks.push_back(percent_rect);
        }
        if (to.arc != model.arc) {
            marks.push_back(ring_rect);
        }
        if (to.done != model.done) {
            marks.push_back(steps_rect);
        }
        const uint8_t was = model.chrome.focus;
        model = to;
        model.chrome.focus = was;
        focus(to.chrome.focus);
    }
    ~Page() { motion::forget(this); }
};

/// Le dessin sans animation
banc::Image still(const Model &m) {
    banc::Image image;
    banc::render(image, style::screen_rect, paint_of, &m);
    return image;
}

/// Chaque essai repart d'une horloge et d'une mémoire neuves
struct Fresh {
    banc::Image image;
    uint32_t now = 1000;
    Fresh() {
        motion::detail::engine = {};
        motion::step(now);
        motion::allow(true);
        screen = &image;
        sent.clear();
    }
    ~Fresh() {
        motion::detail::engine = {}; // les autres essais du banc : sans animation
        screen = nullptr;
    }
    /// Un tour de l'interface ; rend les octets envoyés
    uint32_t tick(Page &page, uint32_t ms = motion::frame_ms) {
        now += ms;
        sent.clear();
        if (motion::step(now) || !page.marks.empty()) {
            page.paint(false);
        }
        return bytes_sent();
    }
    void settle(Page &page) {
        for (int i = 0; i < 100 && (motion::busy() || !page.marks.empty()); ++i) {
            tick(page);
        }
        REQUIRE(!motion::busy());
        page.paint(false); // ce qu'un contact a rendu dû
    }
};

void write_ppm(const std::string &name, const banc::Image &image) {
    const std::filesystem::path path = std::filesystem::path(OD3D_BANC_DIR) / "mouvement" / (name + ".ppm");
    std::filesystem::create_directories(path.parent_path());
    std::ofstream f(path, std::ios::binary);
    f << "P6\n"
      << image.w << ' ' << image.h << "\n255\n";
    for (size_t i = 0; i < image.px.size(); i += 3) {
        const char rgb[3] = { char(image.px[i + 2]), char(image.px[i + 1]), char(image.px[i]) };
        f.write(rgb, 3);
    }
}

/// Un mouvement mené au bout, écrit image par image avec ses octets ; most : octets de la plus lourde image après la première
void film(const char *name, const Model &from, const Model &to, uint32_t most) {
    banc::use_theme(theme::Id::classic);
    Fresh t;
    Page page { from, {} };
    page.paint(true);
    write_ppm(std::string(name) + "-00", t.image);
    std::filesystem::create_directories(std::filesystem::path(OD3D_BANC_DIR) / "mouvement");
    std::ofstream cost(std::filesystem::path(OD3D_BANC_DIR) / "mouvement" / (std::string(name) + ".txt"));
    page.set(to);
    sent.clear();
    page.paint(false);
    cost << "0 " << bytes_sent() << "\n";
    write_ppm(std::string(name) + "-01", t.image);
    int n = 1;
    const uint32_t start = t.now;
    while (motion::busy()) {
        const uint32_t bytes = t.tick(page);
        CHECK(bytes <= most);
        cost << t.now - start << " " << bytes << "\n";
        char number[8];
        snprintf(number, sizeof number, "-%02d", ++n);
        write_ppm(name + std::string(number), t.image);
        REQUIRE(n < 40);
    }
    INFO(name);
    CHECK(t.now - start <= motion::slow + 2 * motion::frame_ms);
    CHECK(t.image == still(to));
}

} // namespace

TEST_CASE("od3d banc : animations, la courbe et la goutte") {
    int before = 0;
    for (int t = 0; t <= 256; ++t) {
        CHECK(motion::ease(t) >= before);
        before = motion::ease(t);
        const motion::Shown there { 0, 100, t }, back { 100, 0, t };
        CHECK(there.front() >= there.back()); // le bord de devant mène dans les deux sens
        CHECK(back.front() <= back.back());
    }
    CHECK(motion::Shown { 0, 100, 256 }.back() == 100);
    CHECK(motion::Shown { 0, 100, 0 }.front() == 0);
}

TEST_CASE("od3d banc : animations, image par image") {
    Model a;
    a.chrome.tab = 0;
    a.chrome.focus = 0;
    const auto with = [&a](auto change) {
        Model m = a;
        change(m);
        return m;
    };
    film("interrupteur-allume", a, with([](Model &m) { m.on = true; }), 2000);
    film("interrupteur-eteint", with([](Model &m) { m.on = true; }), a, 2000);
    film("avancement", a, with([](Model &m) { m.percent = 72; m.arc = 72; }), 8000);
    film("avancement-1", a, with([](Model &m) { m.percent = 11; m.arc = 11; }), 3500);
    film("coche", a, with([](Model &m) { m.done = 1; }), 800);
    film("selection", a, with([](Model &m) { m.chrome.focus = 1; }), 156 * 13 * 3);
}

TEST_CASE("od3d banc : animations, le repère glisse d'un écran à l'autre") {
    for (const theme::Id id : { theme::Id::classic, theme::Id::legend }) {
        for (uint8_t from = 0; from < 4; ++from) {
            for (uint8_t to = 0; to < 4; ++to) {
                for (const int cut : { 100, 3 }) { // mené au bout ; un troisième écran s'ouvre au milieu
                    banc::use_theme(id);
                    Fresh t;
                    Model m;
                    m.chrome.tab = from;
                    {
                        Page first { m, {} };
                        first.paint(true);
                        CHECK(t.image == still(m)); // le premier écran est posé d'un coup
                        CHECK(!motion::forget(&first));
                    }
                    m.chrome.tab = to;
                    auto second = std::make_unique<Page>(Page { m, {} });
                    second->paint(true);
                    CHECK(motion::busy() == (from != to));
                    const bool film = id == theme::Id::classic && from == 0 && to == 2 && cut == 100;
                    for (int i = 0; i < cut && motion::busy(); ++i) {
                        if (film) {
                            char name[24];
                            snprintf(name, sizeof name, "onglet-%02d", i);
                            write_ppm(name, t.image);
                        }
                        CHECK(t.tick(*second) <= 480 * 3 * 3);
                    }
                    if (film) {
                        write_ppm("onglet-99", t.image);
                    }
                    if (motion::busy()) {
                        CHECK(motion::forget(second.get())); // au milieu : la barre n'est pas gardée telle quelle
                        m.chrome.tab = uint8_t((to + 1) % 4);
                        second = std::make_unique<Page>(Page { m, {} });
                        second->paint(true);
                    }
                    t.settle(*second);
                    CHECK(t.image == still(m));
                }
            }
        }
    }
}

TEST_CASE("od3d banc : animations, au hasard") {
    // Des changements à n'importe quel instant, des contacts, des images en retard, des réglages coupés : à tout moment
    // l'écran est cohérent (rien ne reste d'une image passée), et au repos c'est le dessin sans animation
    std::mt19937 random(20261225);
    const auto pick = [&random](int n) { return int(random() % uint32_t(n)); };
    for (const theme::Id id : { theme::Id::classic, theme::Id::ferrari }) {
        banc::use_theme(id);
        Fresh t;
        auto page = std::make_unique<Page>();
        page->model.chrome.focus = 0;
        page->paint(true);
        for (int i = 0; i < 1500; ++i) {
            Model next = page->model;
            switch (pick(9)) {
            case 0:
                next.on = !next.on;
                break;
            case 1:
                next.percent = uint8_t(pick(101));
                next.arc = int8_t(next.percent);
                break;
            case 2:
                next.done = uint8_t(pick(4));
                break;
            case 3:
                next.chrome.focus = uint8_t(pick(3));
                break;
            case 4:
                motion::finish(); // un nouveau contact
                break;
            case 5:
                motion::allow(pick(4) != 0);
                break;
            case 6:
                motion::turn(page->owner(), card_rect, pick(3) - 1);
                break;
            case 7:
                if (pick(4) == 0) { // un autre écran
                    next.chrome.tab = uint8_t(pick(4));
                    motion::forget(page.get());
                    page = std::make_unique<Page>(Page { next, {} });
                    page->paint(true);
                }
                break;
            default:
                break;
            }
            page->set(next);
            t.tick(*page, uint32_t(pick(5) == 0 ? 200 : 5 + pick(40)));
            page->paint(false);
            const bool fading = std::ranges::any_of(motion::detail::engine.fades, [](const auto &f) { return f.due != 0; });
            if (!fading) {
                banc::Image all;
                screen = &all;
                {
                    const motion::Drawing moving(page->owner(), false);
                    ui::render(style::screen_rect, paint_of, &page->model, to_screen);
                }
                screen = &t.image;
                INFO("tour " << i);
                REQUIRE(all == t.image);
            }
            if (i % 5 == 0) {
                motion::turn(page->owner(), card_rect, 0);
                t.settle(*page);
                INFO("tour " << i);
                REQUIRE(t.image == still(page->model));
            }
        }
    }
}

TEST_CASE("od3d banc : animations, un geste de trop pendant qu'une lumière s'en va") {
    banc::use_theme(theme::Id::classic);
    Fresh t;
    Page page;
    page.model.chrome.focus = 0;
    page.paint(true);
    page.focus(1);
    t.tick(page);
    motion::finish(); // le geste suivant ne change rien : personne d'autre ne demande de dessin
    t.tick(page, 5);
    CHECK(t.image == still(page.model));

    // Un dessin entier (une liste qui défile) montre l'état final : plus une ligne ne part ensuite, elle effacerait une valeur
    page.focus(2);
    t.tick(page);
    page.paint(true);
    CHECK(t.tick(page) == 0);
}

TEST_CASE("od3d banc : animations, la feuille monte sans un octet de plus") {
    banc::use_theme(theme::Id::classic);
    Fresh t;
    Model m;
    const Rect16 r = ui::sheet_rect(ui::SheetSize::small);
    motion::rise(r, paint_of, &m, to_screen);
    CHECK(bytes_sent() == uint32_t(r.Width()) * r.Height() * 3);
    CHECK(sent.front().Bottom() == r.Bottom());
    for (size_t i = 1; i < sent.size(); ++i) {
        CHECK(sent[i].Bottom() + 1 == sent[i - 1].Top());
    }
    const banc::Image risen = t.image;
    t.image = {};
    ui::render(r, paint_of, &m, to_screen);
    CHECK(risen == t.image);
}

TEST_CASE("od3d banc : animations, une bobine qui se charge tourne") {
    banc::use_theme(theme::Id::classic);
    Fresh t;
    Page page;
    page.paint(true);
    motion::turn(page.owner(), card_rect, 1);
    page.paint(false);
    std::set<std::vector<uint8_t>> images;
    for (int i = 0; i < motion::turn_steps; ++i) {
        images.insert(t.image.px);
        char name[24];
        snprintf(name, sizeof name, "bobine-%02d", i);
        write_ppm(name, t.image);
        CHECK(t.tick(page, motion::turn_ms) == 56 * 56 * 3); // la part de la bobine où passent les rayons
    }
    CHECK(images.size() == motion::turn_steps);
    CHECK(motion::busy());
    motion::turn(page.owner(), card_rect, 0);
    t.settle(page);
    CHECK(t.image == still(page.model));
}

TEST_CASE("od3d banc : animations coupées, le dessin d'avant") {
    banc::use_theme(theme::Id::classic);
    Fresh t;
    motion::allow(false);
    Page page;
    page.model.chrome.focus = 0;
    page.paint(true);
    Model next = page.model;
    next.on = true;
    next.percent = 80;
    next.done = 2;
    next.chrome.focus = 1;
    page.set(next);
    motion::turn(page.owner(), card_rect, 1);
    page.paint(false);
    CHECK(!motion::busy());
    CHECK(t.image == still(next));
}
