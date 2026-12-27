/// @file
/// OneDrop3D : le contrôle des marges (doc/od3d/STYLE.md § 2, « Les espaces »), sur chaque page du banc (banc::page).
///
/// Il mesure ce qui est peint, pas ce que le code croit : les surfaces (carte, tuile, bouton, feuille, ligne) et l'encre de
/// chaque texte, de chaque icône et de chaque bobine, redessinés seuls. En hauteur, l'encre d'un texte va du haut des
/// capitales au bas des lettres sans queue : ni accent ni queue ne comptent. Un défaut est une ligne de
/// <page>.marges.txt : écart au minimum, page, carte {x, y, l, h}, ce qu'elle porte, bord, points mesurés. Tout le banc, le
/// pire d'abord : sort -n classique/*.marges.txt
#include "banc.hpp"

#include <gui/od3d/layout_od3d.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace banc {

namespace {

    // Le minimum strict (en hauteur, la règle demande 8 dans une carte)
    constexpr int min_side = 12; ///< encre → bord gauche ou droit de sa carte
    constexpr int min_centred = 8; ///< la même : contenu au milieu (bouton), petite carte (puce, bobine), page
    constexpr int small_w = 120, small_h = 40; ///< une petite carte : plus étroite ou plus basse
    constexpr int min_edge = 6; ///< encre d'un texte → haut ou bas de sa carte
    constexpr int min_nested = 4; ///< icône, bobine → haut ou bas ; bouton ou vignette dans une carte, sauf bord à bord
    constexpr int min_beside = 4; ///< entre deux encres d'une même ligne
    constexpr int max_shift = 1; ///< vide au-dessus − vide au-dessous d'un bloc de texte
    constexpr int one_group = 60; ///< plus haute, une carte porte plusieurs groupes : son texte n'a pas à être au milieu
    constexpr int stroke_max = 9; ///< un trait plus long est un filet, une grille
    constexpr int tile_w = 160; ///< une tuile d'icône et son texte : un long titre va jusqu'à min_edge du bord droit (ui::tile_text)

    using Kind = ui::Drawn::Kind;

    /// Bords, exclusifs à droite et en bas
    struct Box {
        int l = INT16_MAX, t = INT16_MAX, r = 0, b = 0;
        Box() = default;
        explicit Box(Rect16 k)
            : l(k.Left())
            , t(k.Top())
            , r(k.Left() + k.Width())
            , b(k.Top() + k.Height()) {}
        bool empty() const { return r <= l || b <= t; }
        bool contains(const Box &o) const { return l <= o.l && t <= o.t && r >= o.r && b >= o.b; }
        void add(const Box &o) { *this = o.empty() ? *this : join(o); }
        Box join(const Box &o) const {
            Box k;
            k.l = std::min(l, o.l), k.t = std::min(t, o.t), k.r = std::max(r, o.r), k.b = std::max(b, o.b);
            return k;
        }
    };

    struct Mark {
        Kind kind;
        Rect16 rect;
        Box ink; ///< une surface : tout son rectangle
        bool cut; ///< pas entière à l'écran (sous une feuille, dernière ligne d'une liste)
        std::string text;
        bool stroke = false; ///< une icône tracée au trait (les chevrons de « Déplacer »)
        std::optional<Rect16> middle {}; ///< un texte posé au milieu de ce rectangle
        int card = -1; ///< la surface qui la porte ; -1 : la page

        /// Une surface qui porte autre chose ; plus petite (interrupteur, pastille, barre), c'est une marque sur sa carte
        bool is_card() const { return kind == Kind::surface && rect.Width() >= 20 && rect.Height() >= 20; }
        /// Un bouton, un puits, une vignette : ses textes ont leurs propres marges (pas une tuile d'icône ni un moyeu)
        bool is_body() const { return is_card() && rect.Width() > style::h_chrome; }
        /// Ses bords vus de o, à sa hauteur : une bobine est ronde, le vide de ses coins n'est pas de l'encre
        int round(const Box &o) const {
            const int d = ink.r - ink.l, off = std::max({ 0, 2 * o.t - ink.t - ink.b, ink.t + ink.b - 2 * o.b });
            return kind == Kind::spool ? (d - int(std::sqrt(std::max(0, d * d - off * off)))) / 2 : 0;
        }
        int left_beside(const Box &o) const { return ink.l + round(o); }
        int right_beside(const Box &o) const { return ink.r - round(o); }
        std::string name() const {
            return kind == Kind::text ? "« " + text + " »" : kind == Kind::icon ? "icône"
                : kind == Kind::spool                                           ? "bobine ou anneau"
                                                                                : "surface de " + std::to_string(rect.Width()) + " × " + std::to_string(rect.Height());
        }
    };
    std::vector<Mark> marks;

    /// L'encre de ce que paint pose dans box : les points couverts au moins à moitié, les mêmes sur du noir et sur du blanc
    template <class Paint>
    Box ink_of(Rect16 box, Paint &&paint) {
        const int w = box.Width(), h = box.Height();
        std::vector<uint8_t> dark(size_t(w) * h * 3, 0), light(size_t(w) * h * 3, 255);
        ui::Frame frame(0);
        for (std::vector<uint8_t> *px : { &dark, &light }) {
            ui::Canvas c(box, px->data(), box, frame);
            paint(c);
        }
        Box ink;
        for (int i = 0; i < w * h; ++i) {
            if (light[size_t(i) * 3] - dark[size_t(i) * 3] < 128) {
                ink.add(Box(Rect16(box.Left() + i % w, box.Top() + i / w, 1, 1)));
            }
        }
        return ink;
    }

    Box text_ink(const ui::Drawn &d) {
        const auto drawn = [&d](Rect16 r, std::span<const char> s) {
            return ink_of(r, [&](ui::Canvas &c) { c.text(r, s, d.font, style::text_strong, Align_t::LeftTop()); });
        };
        Box ink = drawn(d.rect, d.text);
        if (std::any_of(d.text.begin(), d.text.end(), [](unsigned char c) { return std::isalnum(c); })) {
            const Box capital = drawn(Rect16(d.rect.Left(), d.rect.Top(), 2 * style::char_w(d.font), d.rect.Height()), std::string_view(d.font == style::font_hero ? "0" : "H"));
            ink.t = capital.t;
            ink.b = capital.b;
        }
        return ink;
    }

    void on_drawn(const ui::Drawn &d) {
        ui::test_drawn = nullptr; // l'encre se mesure par le même Canvas
        const bool line = d.rect.Width() <= 2 || d.rect.Height() <= 2;
        if (line && d.kind == Kind::surface && d.rect.Width() <= stroke_max && d.rect.Height() <= stroke_max) {
            // Des traits courts côte à côte : une seule icône
            const Box whole = !marks.empty() && marks.back().stroke ? marks.back().ink.join(Box(d.rect)) : Box();
            if (!whole.empty() && std::max(whole.r - whole.l, whole.b - whole.t) <= style::icon) {
                marks.back().ink = whole;
                marks.back().rect = Rect16(whole.l, whole.t, whole.r - whole.l, whole.b - whole.t);
            } else {
                marks.push_back({ .kind = Kind::icon, .rect = d.rect, .ink = Box(d.rect), .cut = !Box(d.clip).contains(Box(d.rect)), .text = {}, .stroke = true });
            }
            ui::test_drawn = on_drawn;
            return;
        }
        const bool focus_frame = d.kind == Kind::surface && !marks.empty() && d.rect == layout::inset(marks.back().rect, style::ring);
        const Box ink = line || focus_frame ? Box()
            : d.kind == Kind::text          ? text_ink(d)
            : d.kind == Kind::icon          ? ink_of(d.rect, [&](ui::Canvas &c) { c.icon(d.rect.TopLeft(), *d.icon); })
                                            : Box(d.rect);
        if (!ink.empty()) {
            marks.push_back({ .kind = d.kind, .rect = d.rect, .ink = ink, .cut = !Box(d.clip).contains(Box(d.rect)), .text = std::string(d.text.begin(), d.text.end()), .middle = d.middle });
        }
        ui::test_drawn = on_drawn;
    }

    /// La dernière surface peinte sous m (sous le milieu de son encre ; une surface : toute entière)
    int card_under(size_t i) {
        const Mark &m = marks[i];
        const Rect16 middle((m.ink.l + m.ink.r) / 2, (m.ink.t + m.ink.b) / 2, 1, 1);
        for (size_t k = i; k-- > 0;) {
            const Box c(marks[k].rect);
            if (marks[k].is_card() && (m.kind == Kind::surface ? c.contains(m.ink) && !m.ink.contains(c) : c.contains(Box(middle)))) {
                return int(k);
            }
        }
        return -1;
    }

    struct Defect {
        int lack; ///< écart au minimum, négatif
        std::string line;
    };

    /// Sous le minimum, et voulu : le début du nom des pages, un bout de la ligne du défaut, pourquoi
    constexpr struct {
        std::string_view page, part, why;
    } wanted[] = {
        { "accueil-image", "surface de 176 × 97", "l'image du fichier dans sa case : sa taille est dans la clé des caches" },
        { "accueil-indx-8", "bobine ou anneau\thaut\t3", "8 têtes sur deux rangées de 27 points : l'anneau de la tête active" },
        { "liste-6-lignes", "Climat de la chambre", "38 points par ligne : à 42, une liste de 6 lignes défilerait pour une seule" },
        { "liste-6-lignes", "Recettes par matière", "la même ligne" },
        { "prechauffage", ", 38}", "38 points par ligne : à 42, une liste de 7 lignes défilerait pour une seule" },
        { "themes-", "surface de 20 × 20", "la coche du thème en place, sur le coin de son image" },
        { "themes-", "\t«  »\tcentre", "la même coche" },
        { "stylo-", "surface de 103 × 145", "la feuille A5 est à l'échelle du plateau : elle s'arrête presque à son bord" },
        { "stylo-r5-", "surface de 105 × 150", "la même feuille sur le grand schéma" },
        { "deplacer", "« Retrakce »", "tchèque, le mot le plus long des sept langues : 7 points au lieu de 8" },
        { "avant-stylo-8", "« 3 · Feutre b... »", "le nom d'un stylo vient du fichier : 8 stylos sur deux colonnes" },
        { "avant-stylo", "{20, 73, 62, 34}", "le dessin du stylo, à la place de l'image du fichier" },
        { "mise-a-jour", "« 9.2.1.59 »\tà côté du milieu", "1 point : un dernier chiffre compte toujours le même vide (ui::blank)" },
        { "modele", "{68, 119, 78, 79}", "la machine dessinée : ses pièces derrière la vitre" },
        { "modele-gen2", "{68, 119, 78, 79}", "la machine dessinée : ses pièces derrière la vitre" },
        { "modele-gen2-sans-aeration", "{68, 119, 78, 79}", "la machine dessinée : ses pièces derrière la vitre" },
        { "accueil", "icône\tdroite\t5", "« bientôt vide », dans le coin : la bobine et son nom restent au milieu" },
        { "atelier", "icône\tdroite\t5", "le même triangle" },
        { "choix-bobine", "icône\tdroite\t5", "le même" },
        { "theme-accueil", "icône\tdroite\t5", "le même" },
        { "imprimer-images-en-attente", "« Clip cable / 0.2 mm »", "le nom ne bouge pas quand la durée arrive sur la 2e ligne" },
    };

    /// La maquette du 11/12 (page_demo_od3d) et les essais : pas des écrans de l'imprimante
    bool is_mockup(std::string_view page) {
        return std::isdigit(static_cast<unsigned char>(page[0])) || page.starts_with("essai") || page.starts_with("ecartes");
    }

    std::vector<Defect> defects_of(const Draw &draw) {
        marks.clear();
        ui::test_drawn = on_drawn;
        Image image;
        render(image, style::screen_rect, [](ui::Canvas &c, const void *d) { (*static_cast<const Draw *>(d))(c); }, &draw, { .rows = style::screen_h }); // une seule bande : chaque dessin une fois
        ui::test_drawn = nullptr;
        for (size_t i = 0; i < marks.size(); ++i) {
            marks[i].card = card_under(i);
        }

        std::vector<Defect> out;
        std::string at = "page";
        const auto need = [&](const std::string &what, const char *edge, int points, int least) {
            if (points < least) {
                out.push_back({ points - least, at + "\t" + what + "\t" + edge + "\t" + std::to_string(points) });
            }
        };
        // Un texte trop long : put() pose son début, puis « ... » juste après lui
        for (size_t i = 1; i < marks.size(); ++i) {
            if (const Mark &head = marks[i - 1]; marks[i].text == text::dots && !marks[i].cut && head.kind == Kind::text && head.rect.Left() + head.rect.Width() == marks[i].rect.Left()) {
                out.push_back({ -99, "page\t« " + head.text + "... »\tcoupé" });
            }
        }
        for (const Mark &m : marks) {
            // Posé au milieu : autant de vide à gauche qu'à droite, à max_shift près (retour du 26/12 : le « 5 » dans sa bobine)
            if (const int shift = m.middle ? (m.ink.l - m.middle->Left()) - (m.middle->Left() + m.middle->Width() - m.ink.r) : 0; !m.cut && std::abs(shift) > max_shift) {
                out.push_back({ max_shift - std::abs(shift), "page\t" + m.name() + "\tà côté du milieu\t" + std::to_string(shift) });
            }
            if (m.card < 0 && m.kind == Kind::text && !m.cut) {
                need(m.name(), "gauche", m.ink.l, min_centred);
                need(m.name(), "droite", style::screen_w - m.ink.r, min_centred);
            }
        }
        for (size_t k = 0; k < marks.size(); ++k) {
            const Box c(marks[k].rect);
            const int height = c.b - c.t;
            std::vector<const Mark *> in;
            Box all, text;
            std::string words;
            for (const Mark &m : marks) {
                if (m.card == int(k) && !m.cut) {
                    in.push_back(&m);
                    all.add(m.is_body() || (m.kind == Kind::surface && (m.ink.t == c.t || m.ink.b == c.b)) ? Box() : m.ink); // ni un bouton, ni un repère collé au bord
                    text.add(m.kind == Kind::text ? m.ink : Box());
                    words += (words.empty() || m.text.empty() ? "" : " / ") + m.text;
                }
            }
            if (in.empty() || marks[k].cut || !marks[k].is_body()) {
                continue; // coupée ; ou une tuile d'icône, un moyeu : ce qu'elle porte est à son milieu
            }
            at = "{" + std::to_string(c.l) + ", " + std::to_string(c.t) + ", " + std::to_string(c.r - c.l) + ", " + std::to_string(height) + "}";
            const bool centred = std::abs((all.l - c.l) - (c.r - all.r)) <= 2;
            const bool tile = c.r - c.l <= tile_w && std::any_of(in.begin(), in.end(), [&c](const Mark *m) { return m->kind == Kind::surface && m->rect.Width() == style::icon_tile && m->ink.l - c.l == style::pad; });
            for (const Mark *m : in) {
                const bool wide = c.l == 0 && c.r == style::screen_w; // la barre d'onglets : son bord est celui de l'écran
                const bool drawing = m->stroke || (m->kind != Kind::text && c.r - c.l <= style::h_key); // un dessin au trait ; l'icône ou la bobine d'une touche
                const int side = m->is_body() || drawing ? min_nested : centred || wide || c.r - c.l < small_w || height < small_h ? min_centred
                                                                                                                                   : min_side;
                const int edge = m->kind == Kind::text ? min_edge : min_nested;
                const auto beside = [&](const char *name, int points, int least) {
                    if (points || m->kind != Kind::surface) { // une surface bord à bord : voulue
                        need(m->name(), name, points, least);
                    }
                };
                beside("gauche", m->ink.l - c.l, side);
                beside("droite", c.r - m->ink.r, tile && m->kind == Kind::text ? min_edge : side);
                beside("haut", m->ink.t - c.t, edge);
                beside("bas", c.b - m->ink.b, edge);
                for (const Mark *o : in) {
                    const int gap = o->left_beside(m->ink) - m->right_beside(o->ink);
                    if (m->kind != Kind::surface && o->kind != Kind::surface && o->ink.l > m->ink.l && gap > -min_centred && std::min(m->ink.b, o->ink.b) - std::max(m->ink.t, o->ink.t) > min_beside) {
                        need(m->name(), "voisin", gap, min_beside);
                    }
                }
            }
            // Le bloc de texte, avec l'icône ou la bobine posée au-dessus de lui, la barre dessous
            const bool stacked = text.empty() || std::any_of(in.begin(), in.end(), [&](const Mark *m) { return !m->is_body() && (m->ink.b <= text.t || m->ink.t >= text.b); });
            const Box &block = stacked ? all : text;
            const int shift = (block.t - c.t) - (c.b - block.b);
            if (height <= one_group && !block.empty() && std::abs(shift) > max_shift) {
                out.push_back({ max_shift - std::abs(shift), at + "\t« " + words + " »\tcentre\t" + std::to_string(shift) });
            }
        }
        std::stable_sort(out.begin(), out.end(), [](const Defect &a, const Defect &b) { return a.lack < b.lack; });
        return out;
    }

} // namespace

void check_margins(const std::string &name, const Draw &draw) {
    const std::string page = name.substr(name.find("page-") + 5);
    const bool strict = !is_mockup(page);
    std::ofstream f(std::string(OD3D_BANC_DIR) + "/" + name + ".marges.txt");
    for (const Defect &d : defects_of(draw)) {
        const auto *w = std::find_if(std::begin(wanted), std::end(wanted), [&](const auto &k) { return page.starts_with(k.page) && d.line.find(k.part) != std::string::npos; });
        const bool ok = w != std::end(wanted);
        f << d.lack << "\t" << page << "\t" << d.line << (ok ? "\tvoulu : " + std::string(w->why) : "") << "\n";
        if (strict && !ok) {
            INFO(page << " : " << d.line << " (il manque " << -d.lack << " points)");
            CHECK(d.lack >= 0);
        }
    }
}

TEST_CASE("od3d banc: margins are measured on what is painted") {
    const Rect16 card(20, 60, 100, 40);
    const auto on_card = [&card](void (*draw)(ui::Canvas &, Rect16)) {
        return Draw([card, draw](ui::Canvas &c) {
            c.background(ui::Ground::page);
            c.round(card, style::radius, style::surface);
            draw(c, card);
        });
    };
    const auto only = [](const std::vector<Defect> &found, const char *end) {
        INFO(found.size() << " défauts" << (found.empty() ? "" : ", d'abord : " + found[0].line));
        return found.size() == 1 && found[0].line.ends_with(end);
    };
    // Au milieu : rien à dire, accent et queue compris
    CHECK(defects_of(on_card([](ui::Canvas &c, Rect16 r) { c.text(r, ui::raw("É\xC3\xA7g"), style::font_body, style::text, Align_t::Center()); })).empty());
    // La ligne en haut du corps : ses capitales commencent 2 points plus bas, et son milieu est trop haut
    const auto high = defects_of(on_card([](ui::Canvas &c, Rect16 r) { c.text(r, ui::raw("Haut"), style::font_body, style::text, Align_t::CenterTop()); }));
    REQUIRE(high.size() == 2);
    CHECK(high[0].line.ends_with("centre\t-24"));
    CHECK(high[1].line.ends_with("haut\t2"));
    // Calée à 4 du bord d'une petite carte : 8 au moins ; le H commence un point après
    CHECK(only(defects_of(on_card([](ui::Canvas &c, Rect16 r) { c.text(Rect16(r.Left() + 4, r.Top() + 12, 40, 17), ui::raw("Hi"), style::font_body, style::text); })), "gauche\t5"));
    // Un dessin au trait et son libellé dessous : au milieu ensemble
    CHECK(defects_of(on_card([](ui::Canvas &c, Rect16 r) {
        for (const int16_t x : { -4, 4 }) {
            c.fill(Rect16(int16_t(r.Left() + r.Width() / 2 + x), r.Top() + 8, 1, 8), style::text);
        }
        c.text(Rect16(r.Left(), r.Top() + 18, r.Width(), 17), ui::raw("Hi"), style::font_body, style::text, Align_t::CenterTop());
    })).empty());
    // Chaque chiffre seul, un mot, un nombre : c'est l'encre qui est au milieu, pas les chasses. Ni encre ni lettre : pas de boucle
    CHECK(ui::blank(" ", style::font_body).after > 0);
    CHECK(ui::blank("", style::font_body).after == 0);
    for (const char *const s : { "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "Annuler", "Bobine 2", "~21 g" }) {
        static const char *shown;
        shown = s;
        INFO(s);
        CHECK(defects_of(on_card([](ui::Canvas &c, Rect16 r) { c.text(r, ui::raw(shown), style::font_body, style::text, Align_t::Center()); })).empty());
    }
    // Deux mots qui se touchent
    CHECK(only(defects_of(on_card([](ui::Canvas &c, Rect16 r) {
        const int16_t w = text::width("Hi");
        c.text(Rect16(int16_t(r.Left() + 40 - w), r.Top() + 12, w, 17), ui::raw("Hi"), style::font_body, style::text);
        c.text(Rect16(r.Left() + 41, r.Top() + 12, w, 17), ui::raw("Hi"), style::font_body, style::text);
    })),
        "voisin\t3"));
}

} // namespace banc
