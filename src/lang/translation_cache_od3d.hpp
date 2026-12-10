/// OneDrop3D (T112) : places des traductions déjà trouvées, gardées en RAM.
///
/// Chaque _() cherchait son texte dans le .mo de la flash externe : 6 à 7 lectures au hasard par la table de hachage du
/// fichier. Ici, l'adresse du texte anglais donne directement la position de sa traduction dans le fichier.
/// - Une seule langue à la fois : la table appartient au fournisseur qui l'a remplie ; une autre langue la vide.
/// - Rouvrir le fichier (il a pu changer) vide la table : translation_provider_FILE.cpp.
/// - La clé est l'adresse entière du texte, comparée en entier : deux textes dans la même place se chassent, jamais
///   l'un ne rend la traduction de l'autre.
/// - Seuls les textes de la flash interne sont gardés : un texte en RAM peut changer sous la même adresse.
/// En-tête seul, sans dépendance : les tests de Prusa (tests/unit/lang) compilent aussi le fournisseur.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace od3d::translation_cache {

/// Flash interne du STM32F4 (2 Mo) : un texte qui ne change jamais sous son adresse
constexpr bool in_internal_flash(uintptr_t address) { return address - 0x08000000u < 0x00200000u; }

inline bool cacheable([[maybe_unused]] const char *key) {
#if defined(__arm__)
    return in_internal_flash(uintptr_t(key));
#elif defined(OD3D_TRANSLATION_CACHE_ON_HOST)
    return true; // test du cache : des textes littéraux seulement
#else
    return false; // les tests de Prusa traduisent depuis des tampons réutilisés
#endif
}

struct Table {
    static constexpr size_t size = 64;
    struct Entry {
        const char *key = nullptr;
        int32_t offset = 0; ///< position de la traduction dans le fichier ; 0 : pas de traduction (le texte anglais)
    };

    const void *owner = nullptr; ///< le fournisseur (la langue) dont viennent les places
    Entry entries[size] {};

    static size_t slot(const char *key) {
        static_assert(size == 64, "6 bits de poids fort");
        return uint32_t(uint32_t(uintptr_t(key) >> 2) * 2654435761u) >> 26;
    }

    /// Rien si la table est à une autre langue ou si la place tient une autre clé
    std::optional<int32_t> find(const void *who, const char *key) const {
        const Entry &e = entries[slot(key)];
        return who == owner && e.key == key ? std::optional<int32_t>(e.offset) : std::nullopt;
    }

    void put(const void *who, const char *key, int32_t offset) {
        if (who != owner) {
            clear();
            owner = who;
        }
        entries[slot(key)] = { key, offset };
    }

    void clear() { *this = Table {}; }
};
#ifdef __arm__
static_assert(sizeof(Table) == 516);
#endif

inline Table table;

/// Recherches en cours (8 bits bas) et nombre de recherches commencées (au-dessus), en un seul mot
inline std::atomic<uint32_t> lookups;

/// Une recherche de traduction. Le FILE du .mo est partagé et le fil de Marlin traduit aussi (pa_od3d.cpp) : une
/// recherche qui en croise une autre a pu lire au mauvais endroit. Elle ne lit ni n'écrit la table.
/// shortcut: la lecture du texte traduit par un autre fil (copyToRAM, hors de GetText) n'est pas vue ; la vraie
/// correction, si une place fausse apparaît, est de ne traduire que dans le fil de l'interface.
class Lookup {
public:
    Lookup()
        : seen(lookups.fetch_add(0x101) + 0x101) {}
    ~Lookup() { lookups.fetch_sub(1); }
    Lookup(const Lookup &) = delete;
    Lookup &operator=(const Lookup &) = delete;

    /// Place connue de la traduction de key (0 : pas de traduction) ; rien : à chercher dans le fichier
    std::optional<int32_t> recall(const void *who, const char *key) const {
        return alone() && cacheable(key) ? table.find(who, key) : std::nullopt;
    }

    /// Range la place trouvée, si aucune autre recherche n'a commencé depuis le début de celle-ci
    void remember(const void *who, const char *key, int32_t offset) const {
        if (alone() && lookups.load() == seen && cacheable(key)) {
            table.put(who, key, offset);
        }
    }

private:
    bool alone() const { return (seen & 0xff) == 1; }
    const uint32_t seen; ///< lookups juste après l'entrée de cette recherche
};

} // namespace od3d::translation_cache
