/// @file
/// OneDrop3D (F1, interface G) : textes adaptés à la police de l'imprimante (SPEC_G.md §1.2, §5).
/// Fonctions pures, sur des tampons UTF-8, testées dans tests/unit/feature/od3d.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace od3d::text {

/// Coupe s à n caractères affichés, « ... » compris (« … » n'est pas dans la police)
inline void ellipsize(char *s, size_t n) {
    size_t chars = 0;
    char *cut = nullptr;
    for (char *p = s; *p; ++p) {
        if ((*p & 0xC0) == 0x80) {
            continue; // suite d'un caractère sur plusieurs octets
        }
        if (chars + 3 == n) {
            cut = p;
        }
        if (++chars > n) {
            if (cut) {
                strcpy(cut, "...");
            } else {
                *s = '\0'; // n < 3 : rien ne tient
            }
            return;
        }
    }
}

/// Nom affiché d'un fichier dans out (size octets), coupé à n caractères. strip_extension : l'extension du nom entier est
/// retirée (PAGES-1 : pas le « . » de « 0.2mm » d'un nom déjà coupé au tampon). Trop long pour out : coupé entre deux
/// caractères, et « ... » le dit (PAGES-2)
inline void file_name(const char *name, bool strip_extension, char *out, size_t size, size_t n) {
    const char *ext = strip_extension ? strrchr(name, '.') : nullptr;
    size_t len = ext && ext != name ? size_t(ext - name) : strlen(name);
    const bool cut = len > size - 1;
    if (cut) {
        len = size - 1;
        while (len && (name[len] & 0xC0) == 0x80) {
            --len; // name[len], le 1er octet laissé, est la suite d'un caractère : celui-ci part en entier
        }
    }
    memcpy(out, name, len);
    out[len] = '\0';
    size_t chars = 0;
    for (const char *p = out; *p; ++p) {
        chars += (*p & 0xC0) != 0x80;
    }
    if (cut && chars && chars - 1 < n) {
        n = chars - 1; // tout tient, mais le nom continue : « ... » à la place du dernier caractère
    }
    ellipsize(out, n < size - 1 ? n : size - 1);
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
        { "IP", "IP" },
        { "LAN", "LAN" },
        { "NFC", "NFC" },
        { "LED", "LED" },
        { "WI-FI", "Wi-Fi" },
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
/// columns_used : ses caractères (plus que columns : un mot plus long qu'une ligne)
struct Line {
    size_t begin = 0, end = 0, next = 0;
    size_t columns_used = 0;
};

/// L'espace s[i] tient ce qui l'entoure, comme une espace insécable (les .po n'en ont pas) : avant « : ; ! ? », et entre
/// un nombre et son unité, un mot de 4 octets au plus qui commence par une lettre, « % » ou « ° » (« 60 g. », « 9 mm »)
constexpr bool glued_space(std::string_view s, size_t i) {
    if (i + 1 >= s.size()) {
        return false;
    }
    const char n = s[i + 1];
    if (n == ':' || n == ';' || n == '!' || n == '?') {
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
/// coupée à la dernière espace pour tenir en columns caractères (UTF-8 : les octets de suite ne comptent pas), sauf une
/// espace qui tient ce qui l'entoure (glued_space) ; un '\n' la finit ; un mot plus long qu'une ligne y reste entier
/// (l'appelant le finit par « ... »)
constexpr Line next_line(std::string_view s, size_t from, size_t columns) {
    Line l { from, s.size(), s.size(), 0 };
    size_t chars = 0, space = std::string_view::npos, chars_at_space = 0;
    for (size_t i = from; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '\n') {
            return { from, i, i + 1, chars };
        }
        if ((static_cast<unsigned char>(c) & 0xC0) == 0x80) {
            continue;
        }
        if (c == ' ' && !glued_space(s, i)) {
            if (chars >= columns) {
                return { from, i, i + 1, chars }; // la ligne est pleine juste avant cette espace
            }
            space = i;
            chars_at_space = chars;
        } else if (chars >= columns && space != std::string_view::npos) {
            return { from, space, space + 1, chars_at_space };
        }
        ++chars;
    }
    l.columns_used = chars;
    return l;
}

/// Remplace dans s (terminé par '\0') les espaces où finissent ses lignes (next_line) par sep ('\n', ou '\0' pour des
/// lignes posées l'une après l'autre) ; au-delà de max_lines, la dernière ligne garde la suite. Rend le nombre de lignes
inline uint8_t wrap(char *s, size_t columns, uint8_t max_lines = UINT8_MAX, char sep = '\n') {
    const std::string_view all(s);
    uint8_t lines = 0;
    for (size_t at = 0; at < all.size() || lines == 0;) {
        const Line l = next_line(all, at, columns);
        ++lines;
        if (l.next >= all.size() || lines == max_lines) {
            break;
        }
        s[l.end] = all[l.end] == ' ' ? sep : s[l.end]; // une ligne finie par '\n' le garde
        at = l.next;
    }
    return lines;
}

} // namespace od3d::text
