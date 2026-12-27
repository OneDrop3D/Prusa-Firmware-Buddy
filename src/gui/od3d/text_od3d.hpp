/// @file
/// OneDrop3D (F1, interface G) : mesure et coupure des textes de nos écrans (SPEC_G.md §1.2, §5).
/// Fonctions pures, sur des tampons UTF-8, testées dans tests/unit/feature/od3d.
#pragma once

#include "font_od3d.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>

namespace od3d::text {

using style::FontRole;

/// Le caractère UTF-8 qui commence en s[i] ; i passe au suivant
constexpr uint32_t next_code(std::string_view s, size_t &i) {
    const uint8_t c = uint8_t(s[i++]);
    if (c < 0x80) {
        return c;
    }
    int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    uint32_t v = c & (0x3F >> extra);
    while (extra-- && i < s.size() && (uint8_t(s[i]) & 0xC0) == 0x80) {
        v = v << 6 | (uint8_t(s[i++]) & 0x3F);
    }
    return v;
}

/// Place dans les tables de f de la lettre qui commence en s[i] ; i passe à la suivante. En ligne : chaque texte est mesuré à
/// chaque bande de l'écran, presque toujours en lettres simples (17 ms de moins sur Réglages)
[[gnu::always_inline]] constexpr size_t next_glyph(const font::Widths &f, std::string_view s, size_t &i) {
    if (const uint8_t c = uint8_t(s[i]); f.ascii && c >= 0x20 && c < 0x7F) {
        ++i;
        return c - 0x20;
    }
    return font::index(f, next_code(s, i));
}

/// Le début de s, jusqu'au premier '\n' ou '\0', qui tient en max points
struct Fit {
    size_t bytes = 0; ///< à la fin d'un caractère
    int width = 0;
    bool whole = true; ///< toute la ligne tient
};
constexpr Fit fit(std::string_view s, int max, FontRole role = style::font_body) {
    const font::Widths f = font::widths(role);
    Fit out;
    for (size_t i = 0; i < s.size() && s[i] != '\n' && s[i] != '\0'; out.bytes = i) {
        const int w = f.advance[next_glyph(f, s, i)];
        if (out.width + w > max) {
            out.whole = false;
            break;
        }
        out.width += w;
    }
    return out;
}

/// LA mesure d'un texte : la largeur en points de la première ligne de s (jusqu'au premier '\n' ou '\0')
constexpr int width(std::string_view s, FontRole role = style::font_body) {
    return fit(s, INT16_MAX, role).width;
}

inline constexpr std::string_view dots = "..."; ///< « … » n'est pas dans la police

/// Coupe s (un tampon, '\0' compris) à max points, « ... » compris
inline void ellipsize(std::span<char> s, int max, FontRole role = style::font_body) {
    if (fit(s.data(), max, role).whole) {
        return;
    }
    const int room = max - width(dots, role);
    if (room < 0) {
        s[0] = '\0'; // rien ne tient
        return;
    }
    size_t cut = std::min(fit(s.data(), room, role).bytes, s.size() - dots.size() - 1); // « ... » peut être plus long que ce qu'il remplace
    while (cut && (uint8_t(s[cut]) & 0xC0) == 0x80) {
        --cut; // jamais au milieu d'une lettre accentuée
    }
    strcpy(&s[cut], dots.data());
}

/// Minuscule d'une lettre de Latin-1 ou de Latin étendu-A (é, č, ł…), sur 2 octets comme sa capitale
constexpr unsigned lower_latin(unsigned c) {
    if (c >= 0xC0 && c <= 0xDE && c != 0xD7) {
        return c + 0x20; // À–Þ (sauf ×)
    }
    // Latin étendu-A : la capitale puis sa minuscule, paires décalées par ĸ (U+0138) et ŉ (U+0149) ; İ (U+0130) à part
    const bool capital = (c >= 0x100 && c <= 0x137 && c % 2 == 0 && c != 0x130)
        || (c >= 0x139 && c <= 0x148 && c % 2 == 1)
        || (c >= 0x14A && c <= 0x177 && c % 2 == 0)
        || (c >= 0x179 && c <= 0x17E && c % 2 == 1);
    return capital ? c + 1 : c;
}

/// Un texte seul sur sa ligne commence par une majuscule : « blanc », qui finit « PLA blanc », devient « Blanc »
constexpr void capitalize(char *s) {
    if (*s >= 'a' && *s <= 'z') {
        *s = char(*s - 'a' + 'A');
    } else if (*s == '\xC3' || *s == '\xC4' || *s == '\xC5') { // « żółty », « červená » : la capitale est juste avant, ou 32 avant
        const unsigned c = (static_cast<unsigned char>(s[0]) & 0x1F) << 6 | (static_cast<unsigned char>(s[1]) & 0x3F);
        for (const unsigned up : { c - 1, c - 0x20 }) {
            if (lower_latin(up) == c) {
                s[0] = static_cast<char>(0xC0 | up >> 6);
                s[1] = static_cast<char>(0x80 | (up & 0x3F));
                return;
            }
        }
    }
}

/// Titres Prusa en capitales (« RÉGLAGES WI-FI ») → casse de la maquette G (« Réglages Wi-Fi »).
/// Un titre qui a déjà une minuscule est laissé tel quel ; quelques sigles et marques gardent leur casse.
/// nouns (allemand) : chaque mot garde sa capitale (« Sprache & Zeit »), sauf les petits mots et verbes de la liste.
inline void title_case(char *s, bool nouns = false) {
    for (const char *p = s; *p; ++p) {
        if (*p >= 'a' && *p <= 'z') {
            return;
        }
    }

    // Mot en capitales → forme affichée (même longueur)
    static constexpr const char *kept[][2] = {
        { "MMU", "MMU" },
        { "USB", "USB" },
        { "OK", "OK" },
        { "IP", "IP" },
        { "LAN", "LAN" },
        { "NFC", "NFC" },
        { "LED", "LED" },
        { "WI-FI", "Wi-Fi" },
        { "PRUSA", "Prusa" },
        { "OK", "OK" }, // les boutons des dialogues de Prusa (i_radio_button.cpp)
        { "FS", "FS" },
        { "CONNECT", "Connect" },
        { "PRUSALINK", "PrusaLink" },
        { "OPENPRINTTAG", "OpenPrintTag" },
        { "G-CODE", "G-code" },
        { "X", "X" }, // axes (« DÉPLACEMENT DE L'AXE Z », écrans Prusa à l'en-tête G)
        { "Y", "Y" },
        { "Z", "Z" },
        { "XY", "XY" },
    };
    // Allemand : en minuscules malgré la capitale de chaque mot (articles, prépositions, verbes des titres de Prusa)
    static constexpr const char *small_de[] = {
        "DER", "DIE", "DAS", "DES", "DEM", "DEN", "UND", "ODER", "VON", "VOM", "MIT", "FÜR", "IM", "IN", "AM", "AN",
        "AUF", "ZU", "ZUM", "ZUR", "AUS", "BEI", "NACH", "BEWEGEN", "WÄHLEN", "AUSWÄHLEN", "KALIBRIEREN", "ABBRECHEN",
        "WECHSELN",
    };

    bool first = true;
    for (char *word = s; *word;) {
        size_t len = 0;
        while (word[len] && word[len] != ' ') {
            ++len;
        }

        const char *as_is = nullptr;
        for (const auto &k : kept) {
            if (strlen(k[0]) == len && strncmp(word, k[0], len) == 0) {
                as_is = k[1];
            }
        }
        bool keep_first = first;
        if (nouns) {
            keep_first = true;
            for (const char *w : small_de) {
                if (strlen(w) == len && strncmp(word, w, len) == 0) {
                    keep_first = first;
                }
            }
        }
        if (as_is) {
            memcpy(word, as_is, len);
        } else {
            // La première lettre reste en capitale (si elle est accentuée, i = 1 tombe sur son second octet, que rien ne
            // modifie)
            for (size_t i = keep_first ? 1 : 0; i < len; ++i) {
                char &c = word[i];
                if (nouns && i > 0 && word[i - 1] == '-') {
                    continue; // « Z-Achse », « Erste-Schicht-Kalibrierung »
                }
                if (c >= 'A' && c <= 'Z') {
                    c = static_cast<char>(c - 'A' + 'a');
                } else if ((c == '\xC3' || c == '\xC4' || c == '\xC5') && i + 1 < len) {
                    // Lettre sur 2 octets : U+00C0–U+017F
                    const unsigned l = lower_latin((static_cast<unsigned char>(c) & 0x1F) << 6 | (static_cast<unsigned char>(word[i + 1]) & 0x3F));
                    c = static_cast<char>(0xC0 | l >> 6);
                    word[i + 1] = static_cast<char>(0x80 | (l & 0x3F));
                    ++i;
                }
            }
        }

        first = false;
        word += len;
        while (*word == ' ') {
            ++word;
        }
    }
}

/// Une ligne d'un paragraphe : s[begin, end) ; la suivante commence à next (après l'espace ou le '\n' qui la finit) ;
/// width : sa largeur (plus que la place : un mot plus long qu'une ligne)
struct Line {
    size_t begin = 0, end = 0, next = 0;
    int width = 0;
};

/// L'espace s[i] tient ce qui l'entoure, comme une espace insécable (les .po n'en ont pas) : avant « : ; ! ? », dans les
/// guillemets « … » (retour du 27/12 : « touchez « » finissait une ligne), et entre
/// un nombre et son unité, un mot de 4 octets au plus qui commence par une lettre, « % » ou « ° » (« 60 g. », « 9 mm »)
constexpr bool glued_space(std::string_view s, size_t i) {
    if (i + 1 >= s.size()) {
        return false;
    }
    const char n = s[i + 1];
    if (n == ':' || n == ';' || n == '!' || n == '?' || (i >= 2 && s.substr(i - 2, 2) == "\xC2\xAB") || s.substr(i + 1, 2) == "\xC2\xBB") {
        return true;
    }
    if (i == 0 || s[i - 1] < '0' || s[i - 1] > '9') {
        return false;
    }
    const bool letter = (n >= 'a' && n <= 'z') || (n >= 'A' && n <= 'Z') || n == '%' || static_cast<unsigned char>(n) == 0xC2; // 0xC2 : « ° », « µ »
    size_t end = i + 1;
    while (end < s.size() && s[end] != ' ' && s[end] != '\n' && s[end] != '.' && s[end] != ',' && s[end] != ')') {
        ++end;
    }
    return letter && end - (i + 1) <= 4;
}

/// LA coupure des paragraphes (ui::paragraph, ui::note, ui::sheet, ui::button, wrap) : la ligne de s qui commence à from,
/// coupée à la dernière espace pour tenir en max points, sauf une espace qui tient ce qui l'entoure (glued_space) ; un
/// '\n' la finit ; un mot plus long qu'une ligne y reste entier (l'appelant le finit par « ... »)
constexpr Line next_line(std::string_view s, size_t from, int max, FontRole role = style::font_body) {
    const font::Widths f = font::widths(role);
    size_t space = std::string_view::npos;
    int used = 0, used_at_space = 0;
    for (size_t i = from; i < s.size();) {
        const size_t at = i;
        if (s[at] == '\n') {
            return { from, at, at + 1, used };
        }
        const int w = f.advance[next_glyph(f, s, i)];
        if (s[at] == ' ' && !glued_space(s, at)) {
            if (used > max) {
                return { from, at, at + 1, used }; // un mot trop long, seul sur sa ligne
            }
            space = at;
            used_at_space = used;
        } else if (used + w > max && space != std::string_view::npos) {
            return { from, space, space + 1, used_at_space };
        }
        used += w;
    }
    return { from, s.size(), s.size(), used };
}

/// Remplace dans s (terminé par '\0') les espaces où finissent ses lignes (next_line) par sep ('\n', ou '\0' pour des
/// lignes posées l'une après l'autre) ; au-delà de max_lines, la dernière ligne garde la suite. Rend le nombre de lignes
inline uint8_t wrap(char *s, int max, uint8_t max_lines = UINT8_MAX, char sep = '\n', FontRole role = style::font_body) {
    const std::string_view all(s);
    uint8_t lines = 0;
    for (size_t at = 0; at < all.size() || lines == 0;) {
        const Line l = next_line(all, at, max, role);
        ++lines;
        if (l.next >= all.size() || lines == max_lines) {
            break;
        }
        s[l.end] = all[l.end] == ' ' ? sep : s[l.end]; // une ligne finie par '\n' le garde
        at = l.next;
    }
    return lines;
}

/// « Le verdict. Le geste. » : la suite passe à la ligne, l'espace devient '\n' (le verdict en titre ou en couleur). Une majuscule
/// après le point : pas une abréviation. Déjà coupé, ou une seule phrase : rien. Rend la place du '\n', ou nullptr
inline char *split_first_sentence(char *s) {
    char *const dot = strchr(s, '\n') ? nullptr : strstr(s, ". ");
    if (!dot || !((dot[2] >= 'A' && dot[2] <= 'Z') || uint8_t(dot[2]) >= 0x80)) {
        return nullptr;
    }
    dot[1] = '\n';
    return dot + 1;
}

/// La plus petite largeur qui coupe s en autant de lignes que max : elles ont des longueurs proches, au lieu d'un mot seul sur la
/// dernière (« Bobine 2 trop courte, » / « reste ~120 g »)
constexpr int balanced(std::string_view s, int max, FontRole role = style::font_body) {
    constexpr uint8_t too_narrow = UINT8_MAX;
    const auto lines = [s, role](int width) {
        uint8_t n = 0;
        for (size_t at = 0; at < s.size(); ++n) {
            const Line l = next_line(s, at, width, role);
            if (l.width > width) {
                return too_narrow; // un mot plus long que la ligne : seul, il tient toujours « en une ligne »
            }
            at = l.next;
        }
        return n;
    };
    constexpr int step = 4;
    for (const uint8_t n = lines(max); n != too_narrow && max > step && lines(max - step) == n;) {
        max -= step;
    }
    return max;
}

} // namespace od3d::text
