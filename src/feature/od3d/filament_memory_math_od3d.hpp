/// @file
/// OneDrop3D (F43) : filament chargé jusqu'à la buse retenu après un redémarrage ou un flash, sans lecture de
/// l'imprimante (testé dans tests/unit/feature/od3d).
///
/// Prusa oublie l'emplacement chargé à chaque démarrage du MMU (MMU2::Start : extruder = MMU2_NO_TOOL) ; il ne le
/// réapprend qu'en fin de changement d'outil (ToolChangeCommon). Le MMU, lui, le garde dans son EEPROM (et suppose le
/// filament dans la buse), mais ne le rapporte pas : son sélecteur répond 0xff tant qu'il n'a pas refait son origine,
/// ce qu'il ne fait pas avec un filament dedans. On garde donc notre propre enregistrement.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>

namespace od3d::filament_memory {

inline constexpr uint8_t slots = 5; ///< MMU3
inline constexpr uint8_t no_slot = 0xff;
inline constexpr uint8_t selector_unknown = 0xff; ///< sélecteur pas encore à l'origine (filament dedans au démarrage)
inline constexpr uint32_t settle_ms = 3000; ///< après la connexion du MMU : registres relus plusieurs fois (100 ms)

/// Ce qui est gardé (config_store, « OD3D Loaded Filament »). Taille fixe : pour changer la structure, créer un nouvel
/// élément (nouveau nom), sans réutiliser ce nom.
struct Record {
    uint32_t time = 0; ///< date du chargement [s depuis 1970], 0 si l'heure n'était pas connue
    uint8_t slot = no_slot; ///< emplacement chargé jusqu'à la buse, no_slot : aucun
    std::array<char, 11> material {}; ///< nom de la matière de l'emplacement au chargement (« PLA »)

    bool operator==(const Record &) const = default;
};
static_assert(sizeof(Record) == 16);

/// Ce qui est vu au démarrage du MMU
struct BootView {
    Record stored;
    bool material_matches = false; ///< l'emplacement a toujours la matière enregistrée
    bool finda = false; ///< FINDA : filament dans le sélecteur
    bool extruder = false; ///< capteur de l'extrudeur : filament présent (sûr)
    uint8_t selector = selector_unknown; ///< emplacement du sélecteur rapporté par le MMU
    bool mmu_busy = false; ///< commande en cours ou erreur du MMU
    uint32_t active_ms = 0; ///< depuis la connexion du MMU
};

enum class Boot : uint8_t {
    wait, ///< pas encore : registres pas relus, MMU occupé ou en erreur
    restore, ///< filament retrouvé : Prusa le croit chargé, comme après un changement d'outil réussi
    forget, ///< comportement de Prusa (rien de chargé), l'enregistrement s'efface
};

/// Restaurer seulement si les deux capteurs voient du filament, si le MMU ne contredit pas l'emplacement et si la
/// matière n'a pas changé ; jamais avant que les registres du MMU soient relus (FINDA vaut 0 avant la 1re lecture)
constexpr Boot boot_decision(const BootView &v) {
    if (v.stored.slot >= slots) {
        return Boot::forget;
    }
    if (v.mmu_busy || v.active_ms < settle_ms) {
        return Boot::wait;
    }
    const bool selector_agrees = v.selector == v.stored.slot || v.selector == selector_unknown;
    return v.finda && v.extruder && selector_agrees && v.material_matches ? Boot::restore : Boot::forget;
}

/// Emplacement que Prusa croit chargé (MMU2::get_current_tool), seulement si aucun changement d'outil n'est resté
/// inachevé (MMU2::get_tool_change_tool) ; no_slot sinon. Un arrêt de l'impression pendant ToolChangeCommon laisse
/// l'ancien emplacement dans get_current_tool() alors que le MMU finit de charger le nouveau : Prusa ne s'en servait
/// plus, il déchargeait tout à l'arrêt (retour du 25/11 : « PETG chargé » alors que ce n'était pas le dernier filament)
constexpr uint8_t certain_slot(uint8_t prusa_slot, uint8_t changing_slot) {
    return prusa_slot < slots && (changing_slot >= slots || changing_slot == prusa_slot) ? prusa_slot : no_slot;
}

/// Emplacement dans la buse : celui que Prusa croit chargé, seulement si FINDA et le capteur de l'extrudeur voient du
/// filament (jamais « chargé » quand les capteurs ne sont pas d'accord)
constexpr std::optional<uint8_t> confirmed_slot(uint8_t prusa_slot, bool finda, bool extruder) {
    return prusa_slot < slots && finda && extruder ? std::optional<uint8_t>(prusa_slot) : std::nullopt;
}

/// Capteur de filament de la tête : unknown s'il est coupé, pas calibré ou en panne
enum class Sensor : uint8_t {
    unknown,
    has,
    none,
};

/// Ce que l'imprimante sait du filament dans la buse
struct NozzleView {
    bool mmu_configured = false; ///< MMU activé dans les réglages
    bool mmu_active = false; ///< il répond (MMU2::xState::Active)
    uint8_t prusa_slot = no_slot; ///< outil de Prusa (VirtualToolIndex::currently_selected), no_slot : aucun
    uint8_t changing_slot = no_slot; ///< changement d'outil commencé (MMU2::get_tool_change_tool), no_slot : aucun
    bool finda = false;
    Sensor extruder = Sensor::unknown;
};

/// Emplacement dans la buse, jamais supposé (retour du 23/11 : PA imprimé sans filament). MMU actif : celui de Prusa
/// s'il est sûr (certain_slot) et si FINDA et la tête voient du filament. MMU activé qui ne répond pas (à flasher,
/// M709 S2, erreur de communication) : aucun, Prusa rend alors l'outil 0 sans rien savoir. Sans MMU : l'outil unique,
/// sauf si la tête voit sûrement qu'il n'y a rien (capteur coupé : comme Prusa, on le croit chargé)
constexpr std::optional<uint8_t> nozzle_slot(const NozzleView &v) {
    if (v.mmu_active) {
        return confirmed_slot(certain_slot(v.prusa_slot, v.changing_slot), v.finda, v.extruder == Sensor::has);
    }
    if (v.mmu_configured || v.prusa_slot >= slots || v.extruder == Sensor::none) {
        return std::nullopt;
    }
    return v.prusa_slot;
}

/// Extrudeur vide, sans aucun doute : le MMU répond, Prusa n'y croit rien de chargé ni en route, et ni FINDA ni la tête ne
/// voient de filament (capteur de la tête coupé ou en panne : on ne sait pas). Le premier T n'a alors rien à décharger ni à
/// reprendre (start_load : load) : il peut partir avant la température d'impression (M2030)
constexpr bool surely_empty(const NozzleView &v) {
    return v.mmu_active && v.prusa_slot >= slots && v.changing_slot >= slots && !v.finda && v.extruder == Sensor::none;
}

/// Emplacement dont la matière donne la température d'un déchargement : celui de la buse (loaded, nozzle_slot), sinon
/// celui du sélecteur du MMU. Aucun si les deux se contredisent, si aucun n'est connu, ou si la matière de l'emplacement
/// ne l'est pas (has_material) : elle est alors demandée, jamais devinée (un PETG sorti à 215 °C bourre)
template <class HasMaterial>
constexpr std::optional<uint8_t> unload_slot(std::optional<uint8_t> loaded, uint8_t selector, HasMaterial &&has_material) {
    if (loaded && selector < slots && *loaded != selector) {
        return std::nullopt;
    }
    const uint8_t slot = loaded.value_or(selector);
    return slot < slots && has_material(slot) ? std::optional<uint8_t>(slot) : std::nullopt;
}

/// Ni rechargement ni purge : l'emplacement demandé est déjà dans la buse, avec la même matière
constexpr bool skip_reload(uint8_t requested, std::optional<uint8_t> loaded, bool same_material) {
    return loaded == requested && same_material;
}

/// Pendant une impression, l'emplacement n'est écrit qu'une fois chargé depuis ce temps : une coupure de courant ne
/// l'oublie plus (sans lui, ni fin de bobine, ni relais, ni poids jusqu'à la fin d'une reprise sans T). EEPROM : aucune
/// écriture quand les changements d'outil se suivent à moins d'une minute ; sinon deux par changement (l'emplacement
/// effacé au changement, le nouveau écrit une minute après), 16 octets chacune
inline constexpr uint32_t print_settle_ms = 60'000;

/// Emplacement à garder maintenant. Pendant une commande du MMU : aucun (une coupure à ce moment ne doit rien faire
/// restaurer). Sinon : celui que Prusa croit chargé, s'il est sûr (l'appelant passe certain_slot) ; pendant une impression,
/// seulement s'il n'a pas changé depuis print_settle_ms (steady_ms). nullopt : rien à écrire
constexpr std::optional<uint8_t> slot_to_keep(bool command_in_progress, bool printing, uint8_t prusa_slot, uint32_t steady_ms) {
    if (command_in_progress) {
        return no_slot;
    }
    if (printing && (prusa_slot >= slots || steady_ms < print_settle_ms)) {
        return std::nullopt;
    }
    return prusa_slot < slots ? prusa_slot : no_slot;
}

/// Enregistrement pour slot et sa matière ; la date de stored est gardée si rien ne change
constexpr Record make_record(const Record &stored, uint8_t slot, const char *material, uint32_t now) {
    Record r;
    r.slot = slot < slots ? slot : no_slot;
    for (size_t i = 0; r.slot != no_slot && material && material[i] && i + 1 < r.material.size(); ++i) {
        r.material[i] = material[i];
    }
    const bool same = r.slot == stored.slot && r.material == stored.material;
    r.time = same ? stored.time : (r.slot == no_slot ? 0 : now);
    return r;
}

/// Enregistrement à écrire pour l'emplacement keep (slot_to_keep), nullopt s'il ne change pas. Matière et date restent
/// celles du chargement : une matière modifiée ensuite sur l'emplacement chargé (le filament dans la buse, lui, n'a pas
/// changé) ne suit plus, et fait oublier le filament au démarrage suivant (boot_decision, material_matches)
constexpr std::optional<Record> record_update(const Record &stored, uint8_t keep, const char *material, uint32_t now) {
    const uint8_t slot = keep < slots ? keep : no_slot;
    if (slot == stored.slot) {
        return std::nullopt;
    }
    return make_record(stored, slot, material, now);
}

/// Premier T d'une impression partie du début du fichier (MMU2::tool_change, F43) : que faire du filament gardé
enum class StartLoad : uint8_t {
    keep, ///< le même, sûr et vu par les deux capteurs : reculé de start_load_mm, rien n'est rechargé
    unload_first, ///< un autre, ou un filament dont Prusa n'est pas sûr : déchargé avec ramming, puis le T de Prusa
    load, ///< rien dans la buse : le T de Prusa
};

/// requested : emplacement du T ; prusa_slot, changing_slot : comme certain_slot ; finda, extruder : les capteurs
constexpr StartLoad start_load(uint8_t requested, uint8_t prusa_slot, uint8_t changing_slot, bool finda, bool extruder) {
    if (confirmed_slot(certain_slot(prusa_slot, changing_slot), finda, extruder) == requested) {
        return StartLoad::keep;
    }
    // Filament inconnu vu par un capteur : à décharger, comme Prusa le faisait à l'arrêt (sinon le MMU attend en vain
    // que l'extrudeur le relâche, ou le croit déjà là si c'est le même emplacement)
    return prusa_slot < slots || finda || extruder ? StartLoad::unload_first : StartLoad::load;
}

/// Purge du départ raccourcie, filament gardé (retour du 26/11) : E5 + 3 × E4 de la ligne du profil de la CORE One sans
/// MMU, après le désamorçage (sans trajet, gardé tel quel)
/// shortcut: valeur du profil de PrusaSlicer ; à lire dans le G-code si un autre trancheur ou profil la change
inline constexpr float short_purge_mm = 17.f;

/// Suite du premier T qui garde le filament, devant le plateau (Y < 0) :
/// - « load to the nozzle » du G-code, premier mouvement de E seul : il remet exactement ce que le T a reculé, quelle que
///   soit sa longueur dans le fichier (PURGE-12 : parking_pos_retraction + extra_loading_move − 15 du profil : 17 mm avec
///   −52, 5 avec −64 ; il manquait alors 12 mm à la purge). Jamais plus : rien de plus ne sort en l'air ;
/// - puis les tracés de la purge, raccourcis à short_purge_mm ; le désamorçage et les rétractions, tels quels.
struct StartPurge {
    float owed = 0; ///< recul du T pas encore remis [mm]
    float left = -1; ///< ce qu'il reste à extruder de la purge raccourcie [mm] ; < 0 : fini, plus rien n'est changé

    /// E à extruder pour un mouvement qui en demande de ; xy : il bouge en X ou Y ; e_only : seulement E, même E0 ; y_to : Y
    /// d'arrivée. Le premier mouvement qui quitte la bande de purge la finit : l'impression commence
    constexpr float extrude(bool xy, bool e_only, float de, float y_to) {
        if (left < 0 || y_to >= 0) {
            *this = {};
            return de;
        }
        if (e_only && owed > 0) {
            return std::exchange(owed, 0.f);
        }
        if (!xy || de <= 0) {
            return de;
        }
        owed = 0; // la purge commence : plus de « load to the nozzle » à attendre
        const float part = std::min(de, left);
        left -= part;
        return part;
    }
};

/// Chauffe d'impression du G-code de départ (M104 S, M109 S avant le premier T ; 28/12). Prusa sortait l'autre filament avant
/// l'impression : la buse montait à 230 °C, coulait, redescendait à 170 pour palper, puis remontait. Le premier T le sort, après
/// le palpage :
/// - rien dans la buse : elle monte pendant que le MMU charge, le filament s'arrête avant la zone chaude ;
/// - un autre filament : elle prend d'abord la température de celui-là, un PETG sorti à 215 °C bourre ;
/// - le même : comme le fichier le demande.
struct StartHeat {
    static constexpr int16_t min_celsius = 175; ///< plus bas, ce n'est pas une température d'impression : palpage, attente

    int16_t wanted = 0; ///< celle du fichier, que le premier T pose et attend ; 0 : rien d'attendu
    bool held = false; ///< la buse est à la température du filament à sortir

    struct Order {
        int16_t target;
        bool wait; ///< M109 : attendre ici
        constexpr bool operator==(const Order &) const = default;
    };

    /// load : ce que fera le premier T ; old : température du filament à sortir, 0 si elle n'est pas connue
    constexpr Order on_order(int16_t target, StartLoad load, int16_t old) {
        *this = {};
        if (target < min_celsius || load == StartLoad::keep || (load == StartLoad::unload_first && old <= 0)) {
            return { target, true };
        }
        wanted = target;
        held = load == StartLoad::unload_first;
        return { held ? old : target, false };
    }
};

/// Gardé par la coupure de courant (power_panic_storage.hpp) : sans lui, le premier T d'une reprise ne sortait pas l'autre filament
struct StartState {
    StartHeat heat;
    bool pending = false; ///< le premier T n'est pas passé
};

/// La bobine (matière de l'emplacement) convient à la matière du fichier, comme le contrôle de Prusa
/// (CompatibilityReport, VirtualToolCheck::filament_type) : même nom, ou matière absente du fichier (vide ou « --- »)
constexpr bool material_fits(std::string_view file_material, std::string_view spool_material) {
    return file_material.empty() || file_material == "---" || file_material == spool_material;
}

/// G-code mono-outil (préréglage d'imprimante sans MMU3 dans PrusaSlicer) : il n'a qu'un T0 et ne dit pas sur quel
/// emplacement l'imprimer ; Prusa prend l'emplacement 1 et compare sa bobine. On prend l'emplacement chargé dans la buse
/// (sûr, loaded_slot) si sa bobine convient, sinon le premier dont la bobine convient (le 1er d'abord, comme Prusa),
/// sinon le 1er, où la différence est signalée. fits(s) : la bobine de l'emplacement s convient (material_fits)
template <class Fits>
constexpr uint8_t single_tool_choice(std::optional<uint8_t> loaded, Fits &&fits) {
    if (loaded && *loaded < slots && fits(*loaded)) {
        return *loaded;
    }
    for (uint8_t s = 0; s < slots; ++s) {
        if (fits(s)) {
            return s;
        }
    }
    return 0;
}

} // namespace od3d::filament_memory
