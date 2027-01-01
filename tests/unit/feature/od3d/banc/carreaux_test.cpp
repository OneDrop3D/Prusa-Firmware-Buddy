/// @file
/// OneDrop3D (25/12) : ne renvoyer à l'écran que ce qui change (screen_tiles_od3d.hpp) ne laisse jamais un point périmé.
/// Le vrai pilote (ili9488.cpp, compilé ici tel quel) parle à un faux écran ILI9488 qui comprend ses commandes. Des centaines
/// de changements de page, de feuilles, de redessins partiels et d'écritures directes (celles des écrans de Prusa) se suivent
/// au hasard, avec la mémoire des carreaux d'un côté, sans elle de l'autre (tout part) : après chacun, les deux écrans sont
/// comparés point par point.
#include "banc.hpp"

#include <catch2/catch_test_macros.hpp>
#include <gui/od3d/page_demo_od3d.hpp>
#include <gui/od3d/ui_od3d.hpp>
#include <img_resources.hpp>

#include <algorithm>
#include <cstring>
#include <string>

#include <ili9488.cpp> // le vrai pilote, avec ses variables

namespace od3d::perf {
Counters counters;
uint32_t cycles() { return 0; }
} // namespace od3d::perf

namespace {

using namespace od3d;

/// L'écran : sa mémoire d'image, ses commandes de fenêtre et d'écriture. Un envoi DMA n'est lu qu'à sa fin (osSignalWait) :
/// un tampon réécrit trop tôt se voit
struct Panel {
    std::vector<uint8_t> px = std::vector<uint8_t>(size_t(ILI9488_COLS) * ILI9488_ROWS * 3, 0x55);
    int x0 = 0, x1 = 0, y0 = 0, y1 = 0, x = 0, y = 0;
    uint8_t cmd = 0, colmod = 0x66;
    std::vector<uint8_t> args; ///< paramètres d'une commande, ou octets d'un point encore incomplet
};
Panel *panel = nullptr;
struct {
    const uint8_t *data = nullptr;
    size_t size = 0;
} in_flight;
bool raised = false;
int refuse_one_in = 0; ///< envois DMA refusés (panne), un sur…
uint32_t sent = 0;

uint32_t seed = 0x25122026;
uint32_t dice(uint32_t n) { // xorshift32
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed % n;
}

void put_pixel(uint8_t b, uint8_t g, uint8_t r) {
    Panel &p = *panel;
    if (p.y > p.y1) {
        return; // fenêtre pleine
    }
    assert(p.x < ILI9488_COLS && p.y < ILI9488_ROWS);
    uint8_t *const at = &p.px[(size_t(p.y) * ILI9488_COLS + p.x) * 3];
    at[0] = b & 0xFC;
    at[1] = g & 0xFC;
    at[2] = r & 0xFC;
    if (++p.x > p.x1) {
        p.x = p.x0;
        ++p.y;
    }
}

void receive(const uint8_t *data, size_t size) {
    Panel &p = *panel;
    if (buddy::hw::displayRs.state == buddy::hw::Pin::State::low) {
        assert(size == 1);
        p.cmd = data[0];
        p.args.clear();
        if (p.cmd == CMD_RAMWR) {
            p.x = p.x0;
            p.y = p.y0;
        }
        return;
    }
    for (size_t i = 0; i < size; ++i) {
        p.args.push_back(data[i]);
        if (p.cmd == CMD_RAMWR && p.colmod == 0x61) {
            const auto level = [&](int bit) { return uint8_t(p.args[0] >> bit & 1 ? 0xFC : 0); };
            put_pixel(level(3), level(4), level(5));
            put_pixel(level(0), level(1), level(2));
            p.args.clear();
        } else if (p.cmd == CMD_RAMWR && p.args.size() == 3) {
            put_pixel(p.args[0], p.args[1], p.args[2]);
            p.args.clear();
        } else if ((p.cmd == CMD_CASET || p.cmd == CMD_RASET) && p.args.size() == 4) {
            const int from = p.args[0] << 8 | p.args[1], to = p.args[2] << 8 | p.args[3];
            assert(from <= to);
            (p.cmd == CMD_CASET ? p.x0 : p.y0) = from;
            (p.cmd == CMD_CASET ? p.x1 : p.y1) = to;
        } else if (p.cmd == CMD_COLMOD) {
            p.colmod = data[i];
        }
    }
}

} // namespace

HAL_StatusTypeDef HAL_SPI_Transmit(SPI_HandleTypeDef *, uint8_t *data, uint16_t size, uint32_t) {
    assert(!in_flight.data); // jamais une commande pendant un envoi
    receive(data, size);
    return HAL_OK;
}
HAL_StatusTypeDef HAL_SPI_Transmit_DMA(SPI_HandleTypeDef *, uint8_t *data, uint16_t size) {
    assert(!in_flight.data && !raised);
    if (refuse_one_in && dice(refuse_one_in) == 0) {
        return HAL_ERROR;
    }
    in_flight = { data, size };
    sent += size;
    return HAL_OK;
}
void osSignalSet(osThreadId, int32_t) {
    raised = true;
}
void osSignalWait(int32_t, uint32_t) {
    if (raised) {
        raised = false;
        return;
    }
    assert(in_flight.data); // sinon l'imprimante attendrait sans fin
    receive(in_flight.data, in_flight.size);
    in_flight = {};
}
HAL_StatusTypeDef HAL_SPI_Receive(SPI_HandleTypeDef *, uint8_t *data, uint16_t size, uint32_t) {
    Panel &p = *panel;
    int x = p.x0, y = p.y0;
    for (size_t i = 0; i + 2 < size; i += 3) {
        memcpy(data + i, &p.px[(size_t(y) * ILI9488_COLS + x) * 3], 3);
        if (++x > p.x1) {
            x = p.x0;
            y = y == p.y1 ? p.y0 : y + 1;
        }
    }
    return HAL_OK;
}
HAL_StatusTypeDef HAL_SPI_Abort(SPI_HandleTypeDef *) {
    return HAL_OK;
}

HAL_StatusTypeDef HAL_SPI_TransmitReceive(SPI_HandleTypeDef *, uint8_t *, uint8_t *in, uint16_t size, uint32_t) {
    memset(in, 0xE0, size);
    return HAL_OK;
}

namespace {

using Pages = std::vector<banc::Draw>;

template <class Model>
banc::Draw page_of(void (*draw)(ui::Canvas &, const Model &), Model m) {
    return [draw, m](ui::Canvas &c) { draw(c, m); };
}

void paint_page(ui::Canvas &c, const void *draw) {
    (*static_cast<const banc::Draw *>(draw))(c);
}

struct Reader final : AbstractByteReader {
    uint32_t offset;
    explicit Reader(uint32_t offset)
        : offset(offset) {}
    WritableBytes read(WritableBytes buffer) override {
        const size_t n = ui::read_resource(offset, buffer);
        offset += uint32_t(n);
        return buffer.first(n);
    }
};

Rect16 random_rect(int max_w, int max_h) {
    const int w = 1 + int(dice(max_w)), h = 1 + int(dice(max_h));
    return Rect16(int16_t(dice(ILI9488_COLS - w + 1)), int16_t(dice(ILI9488_ROWS - h + 1)), uint16_t(w), uint16_t(h));
}

/// Une chose qui arrive à l'écran, tirée au sort ; rejouée à l'identique sur l'autre écran (même graine). now : la page
/// montrée, à laquelle un redessin partiel appartient
void something(const Pages &pages, size_t &now) {
    const auto show = [&](Rect16 r) { ui::render(r, paint_page, &pages[now], ili9488_draw_bands); };
    const Rect16 page = style::page_area;
    const uint32_t raw = dice(4) ? dice(0x1000000) & 0xFCFCFC : dice(2) ? 0
                                                                        : 0xFCFCFC;
    switch (dice(12)) {
    case 0: // un autre onglet : tout l'écran
        now = dice(uint32_t(pages.size()));
        show(style::screen_rect);
        break;
    case 1:
    case 2:
    case 3: // un autre écran, sous le même en-tête et les mêmes onglets
        now = dice(uint32_t(pages.size()));
        show(page);
        break;
    case 4: // une feuille se pose, puis se referme
        ui::render(
            ui::sheet_rect(ui::SheetSize::small), [](ui::Canvas &c, const void *) { c.background(ui::Ground::page); ui::sheet(c, ui::SheetSize::small, {}); }, &now, ili9488_draw_bands);
        show(ui::sheet_rect(ui::SheetSize::small));
        break;
    case 5:
    case 6: // une valeur, un bouton, une ligne
        show(random_rect(480, 60));
        break;
    case 7: { // une page à trous (vignettes)
        const Rect16 holes[] = { random_rect(156, 86), Rect16(0, 0, 8, 8) };
        ui::render(page, paint_page, &pages[now], ili9488_draw_bands, ui::Holes { std::span<const Rect16>(holes, 1), [](void *, size_t) {}, nullptr });
        break;
    }
    case 8: { // un aplat de Prusa, une couleur clé comprise
        const Rect16 r = random_rect(480, 90);
        ili9488_fill_rect_colorFormat666(r.Left(), r.Top(), r.Width(), r.Height(), dice(5) ? raw : style::screen.raw);
        break;
    }
    case 9: { // un texte de Prusa, par le tampon emprunté
        const Rect16 r = random_rect(100, 19);
        uint8_t *const b = ili9488_borrow_buffer();
        for (int i = 0; i < 3 * r.Width() * r.Height(); ++i) {
            b[i] = uint8_t(raw + i * 7);
        }
        ili9488_return_buffer();
        ili9488_draw_from_buffer(r.Left(), r.Top(), r.Width(), r.Height());
        break;
    }
    case 10: { // une icône de Prusa, un point, une capture
        const int x = int(dice(400)), y = int(dice(300));
        Reader reader(img::ok_16x16.offset);
        ili9488_draw_qoi_ex(Rect16(x, y, img::ok_16x16.w, img::ok_16x16.h), reader, Color::from_raw(raw), ropfn {});
        ili9488_set_pixel(uint16_t(dice(479)), uint16_t(dice(319)), raw);
        ili9488_get_block(0, 0, ILI9488_COLS - 1, ILI9488_BUFF_ROWS - 1);
        break;
    }
    default: // l'écran a perdu sa mémoire et se réinitialise ; le voile d'un dialogue relit et réécrit une bande
        if (dice(4) == 0) {
            std::fill(panel->px.begin(), panel->px.end(), uint8_t(0xA8));
            ili9488_init();
            show(style::screen_rect);
        } else if (uint8_t *const b = ili9488_read_rect(16, 100, 400, 4)) {
            for (int i = 0; i < 400 * 4 * 3; ++i) {
                b[i] = b[i] / 2;
            }
            ili9488_draw_from_buffer(16, 100, 400, 4);
        }
        break;
    }
    theme::release();
}

Pages demo_pages() {
    return { page_of(demo::draw_home, demo::demo_home()), page_of(demo::draw_files, demo::demo_files()), page_of(demo::draw_print, demo::demo_print()),
        page_of(demo::draw_print, demo::demo_print_busy()), page_of(demo::draw_settings, demo::demo_settings()), page_of(demo::draw_list, demo::demo_list()),
        page_of(demo::draw_calibration, demo::demo_calibration()), page_of(demo::draw_workshop, demo::demo_workshop()) };
}

std::string where_differs(const Panel &a, const Panel &b) {
    const auto it = std::mismatch(a.px.begin(), a.px.end(), b.px.begin()).first;
    const size_t i = size_t(it - a.px.begin()) / 3;
    return it == a.px.end() ? "aucun" : "(" + std::to_string(i % ILI9488_COLS) + ", " + std::to_string(i / ILI9488_COLS) + ")";
}

ScreenTiles nothing_known;

} // namespace

TEST_CASE("od3d carreaux: jamais un point périmé, au hasard") {
    for (const theme::Id id : { theme::Id::classic, theme::Id::legend }) {
        banc::use_theme(id);
        const Pages pages = demo_pages();
        Panel kept, whole; // avec la mémoire des carreaux ; sans elle
        size_t now = 0;
        for (Panel *p : { &whole, &kept }) {
            panel = p;
            ili9488_init();
        }
        uint32_t bytes_kept = 0, bytes_whole = 0;
        for (int step = 0; step < 1500; ++step) {
            const uint32_t s = seed;
            const size_t was = now;
            panel = &kept;
            sent = 0;
            something(pages, now);
            bytes_kept += sent;
            const ScreenTiles memory = tiles;

            seed = s;
            now = was;
            panel = &whole;
            tiles = nothing_known;
            sent = 0;
            something(pages, now);
            bytes_whole += sent;
            tiles = memory;

            INFO("étape " << step << ", premier écart " << where_differs(kept, whole));
            REQUIRE(kept.px == whole.px);
        }
        UNSCOPED_INFO(bytes_kept << " octets au lieu de " << bytes_whole);
        CHECK(bytes_kept < bytes_whole * 5 / 6);

        // Le dessin complet, sans le pilote
        for (now = 0; now < pages.size(); ++now) {
            panel = &kept;
            ui::render(style::screen_rect, paint_page, &pages[now], ili9488_draw_bands);
            theme::release();
            banc::Image image;
            banc::render(image, style::screen_rect, paint_page, &pages[now]);
            std::transform(image.px.begin(), image.px.end(), image.px.begin(), [](uint8_t v) { return uint8_t(v & 0xFC); });
            CHECK(kept.px == image.px);
        }
    }
    banc::use_theme(theme::Id::classic);
}

TEST_CASE("od3d carreaux: la même page ne renvoie rien, un envoi refusé est refait") {
    const Pages pages = demo_pages();
    Panel p;
    panel = &p;
    ili9488_init();
    const auto show = [&](size_t i) {
        sent = 0;
        ui::render(style::page_area, paint_page, &pages[i], ili9488_draw_bands);
    };
    show(4);
    CHECK(sent == 480u * 234 * 3);
    show(4);
    CHECK(sent <= 480u * 10 * 3); // les quelques lignes renvoyées à tour de rôle
    ili9488_forget_tiles(); // l'essai de l'affichage mesure un envoi entier
    show(4);
    CHECK(sent == 480u * 234 * 3);

    for (int k = 0; k < 40; ++k) {
        refuse_one_in = 5;
        show(k % pages.size());
        refuse_one_in = 0;
        show(k % pages.size());
        banc::Image image;
        banc::render(image, style::page_area, paint_page, &pages[k % pages.size()]);
        for (int y = style::page_area.Top(); y <= style::page_area.Bottom(); ++y) {
            for (int x = 0; x < 480 * 3; ++x) {
                REQUIRE(p.px[size_t(y) * 480 * 3 + x] == (image.px[size_t(y) * 480 * 3 + x] & 0xFC));
            }
        }
    }

    // Un point abîmé par un parasite : la même page ne le voit pas, l'oubli de chrome::next_screen() le remplace
    const std::vector<uint8_t> good = p.px;
    p.px[(150 * 480 + 200) * 3] ^= 0xFC;
    show(39 % pages.size());
    CHECK(p.px != good);
    ili9488_forget_tiles();
    show(39 % pages.size());
    CHECK(p.px == good);
}

TEST_CASE("od3d carreaux: hors de l'écran, rien n'est dessiné ni retenu (« Live Adjust Z », 27/12)") {
    const Pages pages = demo_pages();
    Panel p;
    panel = &p;
    ili9488_init();
    ui::render(style::screen_rect, paint_page, &pages[1], ili9488_draw_bands);
    const std::vector<uint8_t> before = p.px;
    sent = 0;
    for (const Rect16 r : { Rect16(180, 367, 11, 1), Rect16(180, 13'741, 11, 1), Rect16(180, -20'000, 11, 1), Rect16(-40, 10, 30, 5), Rect16(480, 0, 10, 320) }) {
        ili9488_draw_bands(
            r, [](const void *, uint8_t *out, Rect16 band) { std::fill_n(out, 3 * band.Width() * band.Height(), 0xFC); }, nullptr);
    }
    CHECK(sent == 0);
    CHECK(p.px == before);
    // À cheval sur le bord : seule la part visible
    ili9488_draw_bands(
        Rect16(470, 310, 40, 40), [](const void *, uint8_t *out, Rect16 band) { std::fill_n(out, 3 * band.Width() * band.Height(), 0xFC); }, nullptr);
    CHECK(p.px[(319 * 480 + 479) * 3] == 0xFC);
    CHECK(p.px[(309 * 480 + 479) * 3] == before[(309 * 480 + 479) * 3]);
}

TEST_CASE("od3d carreaux: deux carreaux qui diffèrent n'ont pas la même empreinte") {
    // Des dessins réguliers (aplats, damiers, un seul point changé, une couleur pour une autre) : le pire cas d'une empreinte
    ScreenTiles t;
    const Rect16 tile(120, 41, 120, 2);
    std::array<uint8_t, 720> px {};
    int same = 0;
    for (int k = 0; k < 400000; ++k) {
        const std::array<uint8_t, 720> was = px;
        const uint8_t a = uint8_t(dice(64) << 2), b = uint8_t(dice(64) << 2);
        const uint32_t kind = dice(4), step = 1 + dice(8), from = dice(720);
        for (uint32_t i = 0; i < px.size(); ++i) {
            px[i] = kind == 0 ? a : kind == 1 ? (i / 3 / step & 1 ? a : b)
                : kind == 2                   ? (px[i] == a ? b : px[i])
                                              : (i == from ? uint8_t(px[i] ^ 4) : px[i]);
        }
        same += px != was && t.note(px.data(), tile).empty();
    }
    CHECK(same == 0);
}
