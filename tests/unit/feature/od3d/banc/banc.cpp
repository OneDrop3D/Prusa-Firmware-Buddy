/// @file
/// OneDrop3D : banc d'images (banc.hpp) : la sortie, les liaisons du moteur pour l'hôte, les vérifications.
#include "banc.hpp"

#include <catch2/catch_test_macros.hpp>
#include <font_data/font_data.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace banc {

namespace {

    Options options;
    Image *target = nullptr;
    uint32_t band_max = 0; ///< points écrits par bande, en % de la bande, au plus
    bool collect = false; ///< relever les textes (vérification 5)
    bool draw_texts = true;
    bool labels = false; ///< légende d'une planche : hors du contrôle de contraste
    bool long_texts = false; ///< vérification 7 : chaque texte fait ~150 octets

    /// s allongé à ~150 octets, accents compris (sous les 160 octets du tampon de Frame::chars)
    std::string lengthen(std::string s) {
        while (s.size() < 140) {
            s += " \xC3\xA9t\xC3\xA9 tr\xC3\xA8s long";
        }
        return s;
    }

    /// Un tampon du modèle allongé, à la même adresse d'une bande à l'autre (ui::test_ram)
    std::span<const char> long_ram(const char *chars) {
        static std::unordered_map<std::string, std::string> kept;
        const std::string &s = kept.try_emplace(chars, lengthen(chars)).first->second;
        return { s.data(), s.size() };
    }

    struct Seen {
        Rect16 box;
        Color fg;
        style::FontRole font;
        std::string text;
    };
    std::vector<Seen> seen;

    bool on_text(Rect16 box, Color fg, style::FontRole font, std::span<const char> utf8) {
        if (labels) {
            return true;
        }
        if (collect) {
            const std::string text(utf8.begin(), utf8.end());
            const bool known = std::any_of(seen.begin(), seen.end(), [&](const Seen &s) { return s.box == box && s.fg == fg && s.text == text; });
            if (!known) {
                seen.push_back({ box, fg, font, text });
            }
        }
        return draw_texts;
    }

    /// Comme ili9488_draw_bands : une bande après l'autre dans un tampon qui garde les restes de la précédente
    void sink(Rect16 rect, ui::BandFill fill, const void *ctx) {
        const int w = rect.Width(), h = rect.Height();
        const int rows = options.rows ? options.rows : w * h * 3 <= 2880 ? h
                                                                          : std::max(1, std::min(960 / w, std::max(4, h / 8)));
        std::vector<uint8_t> band(size_t(rows) * w * 3);
        int n = 0;
        for (int y = rect.Top(); y <= rect.Bottom(); y += rows, ++n) {
            const Rect16 b(rect.Left(), y, uint16_t(w), uint16_t(std::min(rows, rect.Bottom() + 1 - y)));
            std::fill(band.begin(), band.end(), uint8_t(0x5A + 37 * n)); // d'autres restes à chaque bande : un point oublié se voit
            const uint32_t before = ui::test_written;
            fill(ctx, band.data(), b);
            band_max = std::max(band_max, (ui::test_written - before) * 100 / uint32_t(b.Width() * b.Height()));
            for (int r = 0; r < b.Height(); ++r) {
                std::copy_n(band.data() + size_t(r) * w * 3, w * 3, target->px.data() + (size_t(y + r) * target->w + rect.Left()) * 3);
            }
        }
    }

    void write_ppm(const std::filesystem::path &path, const Image &image) {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream f(path, std::ios::binary);
        f << "P6\n"
          << image.w << ' ' << image.h << "\n255\n";
        for (size_t i = 0; i < image.px.size(); i += 3) {
            const char rgb[3] = { char(image.px[i + 2]), char(image.px[i + 1]), char(image.px[i]) };
            f.write(rgb, 3);
        }
    }

    std::filesystem::path out_path(const std::string &name) {
        return std::filesystem::path(OD3D_BANC_DIR) / name;
    }

    /// Luminance relative (WCAG) telle que l'écran l'affiche (6 bits par canal), comme theme_od3d_test.cpp
    double luminance(Color c) {
        const auto linear = [](int v) {
            const double x = (v & 0xFC) / 255.0;
            return x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(c.r) + 0.7152 * linear(c.g) + 0.0722 * linear(c.b);
    }

    double contrast(Color a, Color b) {
        double x = luminance(a), y = luminance(b);
        if (x < y) {
            std::swap(x, y);
        }
        return (x + 0.05) / (y + 0.05);
    }

    /// Premier point qui diffère, pour le message
    std::string first_difference(const Image &a, const Image &b) {
        for (int y = 0; y < a.h; ++y) {
            for (int x = 0; x < a.w; ++x) {
                if (a.at(x, y) != b.at(x, y)) {
                    char s[96];
                    snprintf(s, sizeof s, "(%d, %d) : %06X au lieu de %06X", x, y, unsigned(a.at(x, y).raw & 0xFFFFFF), unsigned(b.at(x, y).raw & 0xFFFFFF));
                    return s;
                }
            }
        }
        return "aucun";
    }

    void check_same(const Image &got, const Image &want, const std::string &what, const std::string &name) {
        INFO(name << " : " << what << ", premier écart " << first_difference(got, want));
        CHECK(got == want);
        if (got != want) {
            write_ppm(out_path(name + ".ecart.ppm"), got);
        }
    }

    // ---- 8. Changement de page (T135) ----

    std::vector<Rect16> sent; ///< les rectangles envoyés à l'écran, dans l'ordre

    void recording_sink(Rect16 rect, ui::BandFill fill, const void *ctx) {
        sent.push_back(rect);
        sink(rect, fill, ctx);
    }

    struct Sweep {
        ui::Paint paint;
        const void *model;
        const std::vector<Rect16> *directs;
        std::vector<bool> painted; ///< peinte dans son trou
    };

    /// Comme PageScreen::draw_whole_page (page_screen_od3d.cpp) pour un écran à en-tête et onglets : l'en-tête (la fenêtre
    /// Header, rendue par le moteur sur son rectangle), la page d'un flux sur style::page_area, chaque fenêtre directe prête
    /// peinte à son tour dans son trou (ici : la page sur son rectangle, d'une passe, comme l'image qui la couvre), puis la
    /// barre d'onglets, enfin les fenêtres directes qui n'ont pas eu de trou (au-delà de ui::max_holes : peintes après,
    /// comme sur l'imprimante). La page du banc peint aussi l'en-tête et les onglets : chaque rectangle n'en garde que sa
    /// part
    void check_sweep(const std::string &name, ui::Paint paint, const void *model, const std::vector<Rect16> &directs, const Image &full) {
        Image image;
        sent.clear();
        target = &image;
        Sweep sweep { paint, model, &directs, std::vector<bool>(directs.size()) };
        ui::render(Rect16::fromLTRB(0, 0, style::screen_w, style::page_area.Top()), paint, model, recording_sink);
        if (directs.empty()) {
            ui::render(style::page_area, paint, model, recording_sink);
        } else {
            ui::render(style::page_area, paint, model, recording_sink, ui::Holes { std::span<const Rect16>(directs), [](void *p, size_t i) {
                Sweep &s = *static_cast<Sweep *>(p);
                s.painted[i] = true;
                ui::render((*s.directs)[i], s.paint, s.model, recording_sink);
            }, &sweep });
        }
        ui::render(Rect16::fromLTRB(0, style::page_area.Bottom() + 1, style::screen_w, style::screen_h), paint, model, recording_sink);
        for (size_t i = 0; i < directs.size(); ++i) {
            if (!sweep.painted[i]) {
                ui::render(directs[i], paint, model, recording_sink);
            }
        }
        theme::release();
        target = nullptr;

        check_same(image, full, "changement de page de haut en bas", name);
        uint32_t area = 0;
        for (size_t i = 0; i < sent.size(); ++i) {
            const Rect16 &r = sent[i];
            area += uint32_t(r.Width()) * r.Height();
            if (i > 0) {
                const Rect16 &before = sent[i - 1];
                INFO(name << " : rectangle " << i << " {" << r.Left() << ", " << r.Top() << ", " << r.Width() << ", " << r.Height() << "} après {"
                          << before.Left() << ", " << before.Top() << ", " << before.Width() << ", " << before.Height() << "}");
                CHECK((r.Top() > before.Top() || (r.Top() == before.Top() && r.Left() > before.Right()))); // jamais plus haut
            }
            for (size_t k = 0; k < i; ++k) {
                INFO(name << " : rectangle " << i << " repasse sur le rectangle " << k);
                CHECK(!r.HasIntersection(sent[k])); // jamais deux passes au même endroit
            }
        }
        CHECK(area == uint32_t(style::screen_w) * style::screen_h); // tout l'écran, une fois
    }

    uint32_t next_random(uint32_t &s) { // xorshift32 : le même tirage sur toutes les machines
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }

    /// Rend la page entière, la vérifie (1, 2, 3, 5, 6, 7 ; 8 pour une page : directs non nul) et l'écrit dans name.ppm ;
    /// rend l'image
    Image check_image(const std::string &name, ui::Paint paint, const void *model, bool strict_contrast, const std::vector<Rect16> *directs = nullptr) {
        ui::test_text = on_text;
        std::filesystem::create_directories(out_path(name).parent_path());
        const Rect16 screen = style::screen_rect;
        seen.clear();
        collect = true;
        ui::test_written = 0;
        band_max = 0;
        Image full;
        render(full, screen, paint, model);
        collect = false;
        const uint32_t written = ui::test_written, worst_band = band_max;

        // 2. Hauteur des bandes ; 3. sans place au tas
        for (const int rows : { 1, 2, 6 }) {
            Image other;
            render(other, screen, paint, model, { .rows = rows });
            check_same(other, full, "bandes de " + std::to_string(rows) + " lignes", name);
        }
        Image no_heap;
        render(no_heap, screen, paint, model, { .heap_full = true });
        check_same(no_heap, full, "Frame sans place au tas", name);
        Image short_heap;
        render(short_heap, screen, paint, model, { .frame_max = 3072 });
        check_same(short_heap, full, "Frame de 3 Ko (tas court)", name);

        // 1. Redessins partiels, depuis une image où ces rectangles sont effacés ; 7. les mêmes avec des textes trop longs
        // (traductions et tampons du modèle) : un composant qui déborde de son rectangle n'y serait pas toujours repeint
        Image full_long;
        for (const bool too_long : { false, true }) {
            long_texts = too_long;
            ui::test_ram = too_long ? long_ram : nullptr;
            if (too_long) {
                render(full_long, screen, paint, model);
            }
            const Image &want = too_long ? full_long : full;
            uint32_t s = 0x0D3D2026;
            for (int k = 0; k < 20; ++k) {
                const int x = int(next_random(s) % style::screen_w), y = int(next_random(s) % style::screen_h);
                const int w = 1 + int(next_random(s) % std::min(200, style::screen_w - x)), h = 1 + int(next_random(s) % std::min(120, style::screen_h - y));
                const Rect16 r(x, y, uint16_t(w), uint16_t(h));
                Image part = want;
                for (int yy = y; yy < y + h; ++yy) {
                    std::fill_n(part.px.data() + (size_t(yy) * part.w + x) * 3, w * 3, uint8_t(0xC3));
                }
                render(part, r, paint, model);
                check_same(part, want, std::string(too_long ? "textes trop longs, " : "") + "redessin de {" + std::to_string(x) + ", " + std::to_string(y) + ", " + std::to_string(w) + ", " + std::to_string(h) + "}", name);
            }
        }
        long_texts = false;
        ui::test_ram = nullptr;

        // 8. Changement de page : un seul balayage de haut en bas
        if (directs) {
            check_sweep(name, paint, model, *directs, full);
        }

        // 5. Contraste de chaque texte contre la moyenne des points dessous (la page sans ses textes)
        draw_texts = false;
        Image bare;
        render(bare, screen, paint, model);
        draw_texts = true;
        std::ostringstream lines;
        for (const Seen &t : seen) {
            const Rect16 box = t.box.Intersection(screen);
            uint64_t sum[3] {};
            for (int y = box.Top(); y <= box.Bottom(); ++y) {
                for (int x = box.Left(); x <= box.Right(); ++x) {
                    const Color c = bare.at(x, y);
                    sum[0] += c.r;
                    sum[1] += c.g;
                    sum[2] += c.b;
                }
            }
            const uint64_t n = std::max<uint64_t>(1, uint64_t(box.Width()) * box.Height());
            const Color under = Color::from_rgb(uint8_t(sum[0] / n), uint8_t(sum[1] / n), uint8_t(sum[2] / n));
            const double ratio = contrast(t.fg, under);
            const bool bold_on_accent = t.font != style::font_body && t.fg == style::on_accent;
            const double need = bold_on_accent ? 3.0 : 4.5;
            const bool active = t.fg != style::text_faint;
            if (ratio < need) {
                char line[160];
                snprintf(line, sizeof line, "%s\t%.2f:1 (%.1f)\t%06X sur %06X\t%s\t%s\n", name.c_str(), ratio, need, unsigned(t.fg.raw & 0xFFFFFF),
                    unsigned(under.raw & 0xFFFFFF), active ? "actif" : "inactif", t.text.c_str());
                lines << line;
                if (strict_contrast && active) {
                    INFO(name << " : contraste " << ratio << ":1 pour « " << t.text << " »");
                    CHECK(ratio >= need);
                }
            }
        }
        std::ofstream(out_path(name + ".contrastes.txt")) << lines.str();

        // 6. Coût
        const uint32_t area = uint32_t(screen.Width()) * screen.Height();
        std::ofstream(out_path(name + ".cout.txt")) << name << "\t" << written << " points écrits pour " << area << " (" << (written * 100 / area)
                                                    << " %), bande la plus chère " << worst_band << " %\n";

        write_ppm(out_path(name + ".ppm"), full);
        return full;
    }

    void paint_draw(ui::Canvas &c, const void *draw) {
        (*static_cast<const Draw *>(draw))(c);
    }

} // namespace

Color Image::at(int x, int y) const {
    const uint8_t *p = px.data() + (size_t(y) * w + x) * 3;
    return Color::from_rgb(p[2], p[1], p[0]);
}

const char *theme_name(theme::Id id) {
    switch (id) {
    case theme::Id::classic:
        return "classique";
    case theme::Id::legend:
        return "legende";
    default:
        return theme::get(id).art ? theme::get(id).art : "theme";
    }
}

void use_theme(theme::Id id) {
    // theme_od3d.cpp compose le chemin d'une illustration dans 96 caractères : le dossier du banc en CI
    // (/home/runner/work/…/banc/gen/art) n'y tient pas. Tous les autres chemins du banc sont absolus.
    std::filesystem::current_path(OD3D_BANC_ART);
    theme::art_dir = ".";
    theme::apply(id);
}

void render(Image &image, Rect16 rect, ui::Paint paint, const void *model, Options o) {
    options = o;
    target = &image;
    ui::render(rect, paint, model, sink);
    theme::release(); // comme Screens::Draw sur l'imprimante
    options = {};
    target = nullptr;
}

void page(const char *name, const Draw &draw, const std::vector<Rect16> &directs) {
    for (const theme::Id t : themes) {
        use_theme(t);
        check_image(std::string(theme_name(t)) + "/page-" + name, paint_draw, &draw, true, &directs);
    }
    use_theme(theme::Id::classic);
}

void page_in(theme::Id id, const char *name, const std::function<Draw()> &make) {
    use_theme(id);
    const Draw draw = make();
    const std::vector<Rect16> no_directs;
    check_image(std::string(theme_name(id)) + "/page-" + name, paint_draw, &draw, true, &no_directs);
    use_theme(theme::Id::classic);
}

void only_changes(const Draw &before, const Draw &after, std::initializer_list<Rect16> where) {
    for (const theme::Id t : themes) {
        use_theme(t);
        Image a, b;
        render(a, style::screen_rect, paint_draw, &before);
        render(b, style::screen_rect, paint_draw, &after);
        std::vector<int> changed(where.size(), 0);
        int outside = 0;
        for (int y = 0; y < a.h; ++y) {
            for (int x = 0; x < a.w; ++x) {
                if (a.at(x, y) == b.at(x, y)) {
                    continue;
                }
                bool in = false;
                size_t i = 0;
                for (const Rect16 r : where) {
                    if (r.Contain(point_i16_t { int16_t(x), int16_t(y) })) {
                        ++changed[i];
                        in = true;
                    }
                    ++i;
                }
                outside += !in;
            }
        }
        INFO(theme_name(t));
        CHECK(outside == 0);
        for (const int n : changed) {
            CHECK(n > 0);
        }
    }
    use_theme(theme::Id::classic);
}

// ---- Planche ----

namespace {
    constexpr int sheet_margin = 8, cell_gap = 12, label_h = 18;

    struct SheetCtx {
        const std::vector<std::pair<std::string, Rect16>> *labels;
        const std::vector<std::pair<Planche::Cell, Rect16>> *cells;
        ui::Ground ground;
        bool with_cells;
    };

    void paint_sheet(ui::Canvas &c, const void *m) {
        const SheetCtx &s = *static_cast<const SheetCtx *>(m);
        c.background(s.ground);
        labels = true;
        for (const auto &[text, r] : *s.labels) {
            c.fill(r, style::veil, 200);
            c.text(r, ui::raw(text.c_str()), style::font_body, style::text_soft);
        }
        labels = false;
        if (s.with_cells) {
            for (const auto &[draw, r] : *s.cells) {
                draw(c, r);
            }
        }
    }
} // namespace

Planche::Planche(std::string name)
    : name(std::move(name))
    , x(sheet_margin)
    , y(sheet_margin)
    , row_h(0) {}

void Planche::cell(std::string label, int w, int h, Cell draw) {
    const int label_w = int(ui::glyphs(std::span<const char>(label.data(), label.size()))) * style::char_w(style::font_body);
    const int span_w = std::max(w, label_w);
    if (x + span_w > style::screen_w - sheet_margin && x > sheet_margin) {
        x = sheet_margin;
        y += row_h + cell_gap;
        row_h = 0;
    }
    if (y + label_h + h > style::screen_h - sheet_margin && y > sheet_margin) {
        ++sheet;
        x = y = sheet_margin;
        row_h = 0;
    }
    items.push_back({ std::move(label), Rect16(x, y + label_h, uint16_t(w), uint16_t(h)), std::move(draw), sheet });
    x += span_w + cell_gap;
    row_h = std::max(row_h, label_h + h);
}

Planche::~Planche() {
    for (const theme::Id t : themes) {
        use_theme(t);
        for (const ui::Ground ground : { ui::Ground::page, ui::Ground::illustration }) {
            for (int s = 0; s <= sheet; ++s) {
                std::vector<std::pair<std::string, Rect16>> sheet_labels;
                std::vector<std::pair<Cell, Rect16>> sheet_cells;
                for (const Item &i : items) {
                    if (i.sheet == s) {
                        const int w = int(ui::glyphs(std::span<const char>(i.label.data(), i.label.size()))) * style::char_w(style::font_body);
                        sheet_labels.emplace_back(i.label, Rect16(i.rect.Left(), i.rect.Top() - label_h, uint16_t(w), uint16_t(label_h - 2)));
                        sheet_cells.emplace_back(i.draw, i.rect);
                    }
                }
                std::string file = std::string(theme_name(t)) + "/" + name + (ground == ui::Ground::page ? "-page" : "-illustration");
                if (sheet) {
                    file += "-" + std::to_string(s + 1);
                }
                SheetCtx ctx { &sheet_labels, &sheet_cells, ground, true };
                const Image full = check_image(file, paint_sheet, &ctx, false);

                // 4. Une case ne peint pas hors de son rectangle agrandi de 2 px (anneau du focus)
                ctx.with_cells = false;
                Image bare;
                render(bare, style::screen_rect, paint_sheet, &ctx);
                for (int py = 0; py < full.h; ++py) {
                    for (int px = 0; px < full.w; ++px) {
                        const bool in_cell = std::any_of(sheet_cells.begin(), sheet_cells.end(), [&](const auto &c) {
                            return style::with_ring(c.second).Contain(point_i16_t { int16_t(px), int16_t(py) });
                        });
                        if (!in_cell && full.at(px, py) != bare.at(px, py)) {
                            INFO(file << " : un point peint hors des cases en (" << px << ", " << py << ")");
                            CHECK(false);
                            py = full.h;
                            break;
                        }
                    }
                }
            }
        }
    }
    use_theme(theme::Id::classic);
}

} // namespace banc

// ---- Liaisons du moteur pour l'hôte (canvas_od3d.hpp) ----

namespace od3d::ui {

const font_data::Font &font(style::FontRole role) {
    switch (role) {
    case style::FontRole::title:
        return font_data::bold_11x19_latin_and_accents;
    case style::FontRole::value:
        return font_data::bold_13x22_latin_and_accents;
    case style::FontRole::hero:
        return font_data::bold_30x53_digits;
    default:
        return font_data::regular_9x16_latin_and_accents;
    }
}

size_t read_resource(uint32_t offset, std::span<std::byte> out) {
    static FILE *f = fopen(OD3D_BANC_QOI, "rb");
    if (!f || fseek(f, long(offset), SEEK_SET) != 0) {
        return 0;
    }
    return fread(out.data(), 1, out.size(), f);
}

namespace {
    /// Le .po français du dépôt (msgid → msgstr), lu une fois : les planches sont en français, comme l'imprimante de
    /// l'utilisateur ; sans le fichier, l'anglais (repli du plan, §5.1)
    const std::unordered_map<std::string, std::string> &french() {
        static const std::unordered_map<std::string, std::string> table = [] {
            std::unordered_map<std::string, std::string> t;
            std::ifstream f(OD3D_BANC_PO); // absolu : __FILE__ est relatif en CI (-ffile-prefix-map), et use_theme change de dossier
            std::string line, *into = nullptr, id, str;
            const auto unquote = [](const std::string &s) {
                std::string out;
                for (size_t i = s.find('"') + 1; i + 1 < s.size(); ++i) {
                    if (s[i] == '\\' && i + 2 < s.size()) {
                        ++i;
                        out += s[i] == 'n' ? '\n' : s[i];
                    } else {
                        out += s[i];
                    }
                }
                return out;
            };
            const auto flush = [&] {
                if (!id.empty() && !str.empty()) {
                    t.emplace(id, str);
                }
                id.clear();
                str.clear();
            };
            while (std::getline(f, line)) {
                if (line.rfind("msgid \"", 0) == 0) {
                    flush();
                    into = &(id = unquote(line));
                } else if (line.rfind("msgstr \"", 0) == 0) {
                    into = &(str = unquote(line));
                } else if (line.rfind('"', 0) == 0 && into) {
                    *into += unquote(line);
                } else {
                    into = nullptr;
                }
            }
            flush();
            return t;
        }();
        return table;
    }
} // namespace

string_view_utf8 translate(const char *msgid) {
    const auto &t = french();
    const auto it = t.find(msgid);
    if (banc::long_texts) { // vérification 7
        static std::unordered_map<const char *, std::string> kept;
        return string_view_utf8::MakeRAM(kept.try_emplace(msgid, banc::lengthen(it == t.end() ? msgid : it->second)).first->second.c_str());
    }
    return it == t.end() ? string_view_utf8::MakeCPUFLASH(msgid) : string_view_utf8::MakeRAM(it->second.c_str());
}

void *frame_alloc(size_t bytes) {
    return banc::options.heap_full || bytes > banc::options.frame_max ? nullptr : malloc(bytes);
}

} // namespace od3d::ui

// Le .po introuvable, le banc retombait sans rien dire sur l'anglais : la CI rendait ses images en anglais, le Mac en
// français, et les deux bancs ne se comparaient plus (T134)
TEST_CASE("od3d banc: the pages are in French (the .po of the repository is read)") {
    std::array<char, 32> s {};
    od3d::ui::translate("Settings").copyToRAM(s.data(), s.size());
    CHECK(std::string(s.data()) == "R\xC3\xA9glages");
}
