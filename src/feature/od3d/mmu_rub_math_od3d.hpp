/// @file
/// OneDrop3D (T188) : test de frottement du MMU sans lecture de l'imprimante (testé dans tests/unit/feature/od3d) : la
/// conduite du test (suivi des phases, classement d'un cycle, décision avant chaque cycle, appuis) et l'analyse
/// (PLAN_2026-12-16_mmu-frottement.md §4 ; relecture : audit-2026-12-16/RELECTURE_T188.md).
///
/// Un cycle = le test de chargement de Prusa (M1704, à froid) : le MMU pousse le filament jusqu'aux engrenages de
/// l'extrudeur, puis le ramène. La phase du MMU est relue à chaque tour de idle() (±0,2 s).
#pragma once

#include "mmu_speed_od3d.hpp"
#include "sort_od3d.hpp"
#include "../../../lib/Prusa-Firmware-MMU/src/logic/error_codes.h" // comme src/mmu2/mmu2_error_converter.cpp

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace od3d::mmu_rub {

/// Phase du MMU, dite en mots simples à l'écran. Les trois premières sont chronométrées
enum class Phase : uint8_t {
    selector, ///< P5 FeedingToFinda : trajet du sélecteur, galet serré, avance jusqu'au FINDA
    extruder, ///< P28 FeedingToFSensor : avance lente jusqu'au capteur de l'extrudeur ; elle s'allonge quand le filament
              ///< a glissé pendant l'avance rapide dans le tube (comme mmu_speed::slip_ms)
    unload, ///< P3 UnloadingToFinda : retour vers le MMU
    tube, ///< P6 FeedingToBondtech : avance rapide dans le tube (longueur fixe : pas chronométrée)
    other, ///< le reste : galet, recul, mouvements de l'extrudeur, attente
};
inline constexpr uint8_t timed = 3; ///< phases chronométrées : selector, extruder, unload
inline constexpr uint8_t phases = 5;
inline constexpr uint8_t columns = timed + 1; ///< temps d'un cycle : les phases chronométrées, puis le cycle entier

/// B1 : le 1er cycle n'est pas chronométré (le sélecteur part d'où il était), il en faut 5 autres pour juger
inline constexpr uint8_t min_cycles = 6;
inline constexpr uint8_t judged_from = 5; ///< cycles chronométrés pour un verdict de glissement
inline constexpr uint8_t max_cycles = 100;
inline constexpr uint8_t default_cycles = 25;
inline constexpr uint8_t max_marks = 32; ///< « J'entends frotter » gardés avec leur phase (tous les appuis sont comptés)
/// M6 : un appui va à la phase active 700 ms avant lui (temps de réaction et retard de la progression du MMU)
inline constexpr uint32_t mark_lookback_ms = 700;

/// Cycle irrégulier dans une phase : son temps dépasse la médiane de la phase de plus que ce seuil [ms].
/// shortcut: seuils tirés de N4 (avance lente : slip_ms, 20 mm à 20 mm/s) et du bruit de lecture (±0,2 s par bout pour
/// les deux autres), pas de séries réelles ; à revoir avec les premiers tests sur la machine
inline constexpr std::array<uint16_t, timed> irregular_ms { 600, uint16_t(mmu_speed::slip_ms), 600 };

// ---- Conduite du test ----

/// L'écran d'erreur du MMU, vu pendant un cycle : son erreur touche-t-elle le trajet du filament à la vitesse de la
/// poulie (M1 : FINDA ou capteur au retour, capteur de l'extrudeur, poulie, chargement dans l'extrudeur), ou autre chose
/// (FINDA au chargement, à 20 mm/s ; sélecteur, galet, communication)
enum class ErrorSeen : uint8_t { none, load, other };

/// N2 : le type de l'erreur de l'écran ouvert, lu sur le code courant du MMU. RUNNING : le MMU n'a pas d'erreur, elle
/// vient de l'imprimante (communication : PROTOCOL_ERROR, MMU_NOT_RESPONDING) : autre, sans conseil de vitesse. OK : le T
/// est fini et l'imprimante a posé LOAD_TO_EXTRUDER_FAILED (le filament n'entre pas dans l'extrudeur) : trajet
constexpr ErrorSeen error_of(::ErrorCode mmu) {
    switch (mmu) {
    case ::ErrorCode::OK:
    case ::ErrorCode::LOAD_TO_EXTRUDER_FAILED:
    case ::ErrorCode::FINDA_DIDNT_SWITCH_OFF:
    case ::ErrorCode::FSENSOR_DIDNT_SWITCH_ON:
    case ::ErrorCode::FSENSOR_DIDNT_SWITCH_OFF:
    case ::ErrorCode::STALLED_PULLEY:
    case ::ErrorCode::MOVE_PULLEY_FAILED:
        return ErrorSeen::load;
    default:
        return ErrorSeen::other;
    }
}

/// Suivi d'un cycle, fil de Marlin : sample() à chaque tour de idle(), avec la phase du MMU et l'écran d'erreur s'il est
/// ouvert. La phase en cours et son début passent d'un cycle à l'autre ; temps, entrées en P5 et écran repartent de zéro
class Tracker {
public:
    /// Début d'un cycle à now
    void begin(uint32_t now) {
        ms_ = {};
        entries_ = now_ == Phase::selector;
        seen_ = ErrorSeen::none;
        from_ = now;
    }

    void sample(Phase phase, ErrorSeen error, uint32_t now) {
        if (error != ErrorSeen::none && seen_ != ErrorSeen::load) {
            seen_ = error; // une erreur du trajet du filament reste la plus parlante
        }
        if (phase == now_) {
            return;
        }
        count(now);
        before_ = now_;
        now_ = phase;
        since_ = now;
        if (phase == Phase::selector && entries_ < UINT8_MAX) {
            ++entries_;
        }
    }

    /// Fin du cycle à now : le temps de la phase en cours est compté
    void end(uint32_t now) {
        count(now);
    }

    Phase phase() const { return now_; }
    /// M6 : la phase active mark_lookback_ms avant now (la phase d'avant si la dernière a commencé depuis)
    Phase phase_at(uint32_t now) const {
        return now - since_ < mark_lookback_ms ? before_ : now_;
    }
    const std::array<uint32_t, timed> &ms() const { return ms_; }
    /// Entrées en P5 : plus d'une, le chargement a été repris (par le MMU seul, ou par l'imprimante)
    uint8_t selector_entries() const { return entries_; }
    ErrorSeen error() const { return seen_; }

private:
    void count(uint32_t now) {
        if (const uint8_t p = uint8_t(now_); p < timed) {
            ms_[p] += now - from_;
        }
        from_ = now;
    }

    Phase now_ = Phase::other;
    Phase before_ = Phase::other;
    uint32_t since_ = 0; ///< début de la phase en cours
    uint32_t from_ = 0; ///< début de son temps compté dans ce cycle
    std::array<uint32_t, timed> ms_ {};
    uint8_t entries_ = 0;
    ErrorSeen seen_ = ErrorSeen::none;
};

/// Un cycle fini, classé (relecture B1, B2, C1, M3)
struct CycleEnd {
    bool error = false; ///< écran d'erreur vu, ou coupure de courant : le test s'arrête
    bool load_error = false; ///< ... sur le trajet du filament
    uint8_t retries = 0; ///< reprises du chargement, comptées même si le cycle finit en erreur
    bool keep = false; ///< temps gardés : ni erreur, ni reprise, pas le 1er cycle
};

/// reports_changed : le compteur d'erreurs du MMU (ErrorReports) a bougé ; load_fails_changed : mmu2_load_fails a
/// bougé. Sans écran d'erreur, l'un ou l'autre est une reprise cachée (le MMU appuie seul sur « Réessayer »)
inline CycleEnd classify(const Tracker &t, bool draining, bool reports_changed, bool load_fails_changed, bool first) {
    const bool screen = t.error() != ErrorSeen::none;
    const uint8_t entries = t.selector_entries();
    CycleEnd e {
        .error = screen || draining,
        .load_error = t.error() == ErrorSeen::load,
        .retries = uint8_t(entries > 1 ? entries - 1 : (!screen && (reports_changed || load_fails_changed)) ? 1 : 0),
    };
    e.keep = !e.error && !e.retries && !first;
    return e;
}

/// Ce que fait la boucle avant chaque cycle, et après le dernier
enum class Next : uint8_t {
    cycle,
    done, ///< tous les cycles faits
    stopped, ///< arrêt demandé, ou coupure de courant
    not_back, ///< le filament n'est pas revenu au MMU (capteur de l'extrudeur ou FINDA)
    refused, ///< un autre refus en route (impression, MMU, capteur)
};

/// C2 : après un cycle, le filament revenu au MMU se vérifie d'abord (sens sûr : « rangé dans le MMU » n'est dit qu'après
/// l'avoir vu) ; MMU ou capteur illisibles, il ne peut pas l'être : arrêt aussi (après le dernier cycle, le test complet
/// garde son verdict : Measurement::interrupted, N5). Puis la fin, l'arrêt demandé, et une impression en attente (entre
/// deux cycles seulement). check : mmu_speed::refusal() après un cycle ; au départ (done = 0), les refus sont déjà traités
constexpr Next next(uint8_t done, uint8_t cycles, bool stop, mmu_speed::Result check) {
    using R = mmu_speed::Result;
    if (done && (check == R::refused_extruder || check == R::refused_selector)) {
        return Next::not_back;
    }
    if (done && (check == R::refused_mmu || check == R::refused_sensor)) {
        return Next::refused;
    }
    if (done >= cycles) {
        return Next::done;
    }
    if (stop) {
        return Next::stopped;
    }
    return done && check != R::none ? Next::refused : Next::cycle;
}

/// « J'entends frotter » : le cycle (1 à max_cycles) et la phase active un peu avant l'appui
struct Mark {
    uint8_t cycle = 0;
    Phase phase = Phase::other;
};

/// M4 : tous les appuis sont comptés (le compteur répond à chaque appui), les max_marks premiers gardés avec leur phase
struct Marks {
    uint16_t presses = 0;
    uint8_t kept = 0;
    std::array<Mark, max_marks> list {};

    constexpr void add(Mark m) {
        if (presses < UINT16_MAX) {
            ++presses;
        }
        if (kept < max_marks) {
            list[kept++] = m;
        }
    }
    constexpr std::span<const Mark> span() const { return { list.data(), kept }; }
};

/// M7 : durée d'un test [min], d'après la durée d'un cycle mesurée par N4 à la vitesse en service, sinon 31 s
constexpr uint16_t minutes(uint8_t cycles, const mmu_speed::Saved &s) {
    const uint32_t ds = s.cycle_ds ? s.cycle_ds : s.prusa_ds ? s.prusa_ds : 310;
    return uint16_t((cycles * ds + 300) / 600);
}

// ---- Analyse ----

/// Temps d'un cycle [ms] : chaque phase chronométrée, puis le cycle entier ([timed])
using Times = std::array<uint16_t, columns>;

struct PhaseStats {
    uint16_t min = 0, median = 0, max = 0; ///< [ms]
    uint8_t irregular = 0; ///< cycles au-dessus de la médiane + irregular_ms
};

/// Un seul verdict, le premier qui s'applique dans cet ordre
enum class Verdict : uint8_t {
    error, ///< une erreur du MMU ou de l'imprimante : le test s'est arrêté
    slip_load, ///< à l'aller : entrée dans le sélecteur ou arrivée à l'extrudeur irrégulière
    slip_unload, ///< au retour vers le MMU, irrégulier
    retries, ///< des reprises cachées du chargement
    /// cycles réguliers entre eux. shortcut: un glissement de plus de la moitié des cycles monte la médiane et passe
    /// inaperçu ; une borne fixe (P28 en secondes, ou la position de la poulie au capteur, lue par F41) viendra avec les
    /// premières séries
    regular,
    too_few, ///< moins de judged_from cycles chronométrés et rien d'autre : pas de quoi juger
};

struct Report {
    std::array<PhaseStats, columns> stats {}; ///< [timed] : le cycle entier, sans seuil (jamais irrégulier)
    uint8_t measured = 0; ///< cycles dans les statistiques
    Verdict verdict = Verdict::too_few;
    bool advise_prusa_speed = false; ///< M1 : plus vite que Prusa, et P28, P3, une reprise ou une erreur du trajet
    std::array<uint8_t, phases> marks {}; ///< « J'entends frotter » gardés, par phase
    Phase most_marked = Phase::selector; ///< la phase la plus citée (la première en cas d'égalité) ; sans objet sans marque
};

/// Minimum, médiane (moyenne des deux du milieu pour un nombre pair), maximum de v (trié ici), et les temps au-dessus de
/// la médiane + threshold
inline PhaseStats stats_of(std::span<uint16_t> v, uint16_t threshold) {
    PhaseStats s;
    if (v.empty()) {
        return s;
    }
    insertion_sort(v);
    const size_t n = v.size();
    s.min = v.front();
    s.max = v.back();
    s.median = n % 2 ? v[n / 2] : uint16_t((uint32_t(v[n / 2 - 1]) + v[n / 2]) / 2);
    s.irregular = uint8_t(std::ranges::count_if(v, [&](uint16_t t) { return uint32_t(t) > uint32_t(s.median) + threshold; }));
    return s;
}

/// cycles : temps des cycles gardés (CycleEnd::keep). load_error : le test s'est arrêté sur une erreur du trajet du
/// filament. speed : vitesse de la poulie en service [mm/s]
inline Report analyse(std::span<const Times> cycles, uint8_t errors, uint8_t retries, std::span<const Mark> marks, uint8_t speed, bool load_error) {
    Report r;
    r.measured = uint8_t(std::min<size_t>(cycles.size(), max_cycles));
    std::array<uint16_t, max_cycles> v;
    for (uint8_t p = 0; p < columns; ++p) {
        for (uint8_t i = 0; i < r.measured; ++i) {
            v[i] = cycles[i][p];
        }
        r.stats[p] = stats_of(std::span(v.data(), r.measured), p < timed ? irregular_ms[p] : uint16_t(UINT16_MAX));
    }
    const bool judged = r.measured >= judged_from; // pas de verdict de glissement en dessous
    const auto irregular = [&](Phase p) { return judged && r.stats[uint8_t(p)].irregular; };
    r.verdict = errors                                             ? Verdict::error
        : irregular(Phase::selector) || irregular(Phase::extruder) ? Verdict::slip_load
        : irregular(Phase::unload)                                 ? Verdict::slip_unload
        : retries                                                  ? Verdict::retries
        : judged                                                   ? Verdict::regular
                                                                   : Verdict::too_few;
    // M1 : P5 avance toujours à 20 mm/s, quelle que soit la vitesse de la poulie ; une erreur de communication non plus
    r.advise_prusa_speed = speed > mmu_speed::prusa_speed
        && (irregular(Phase::extruder) || irregular(Phase::unload) || retries || (errors && load_error));
    for (const Mark &m : marks) {
        ++r.marks[std::min<uint8_t>(uint8_t(m.phase), phases - 1)];
    }
    r.most_marked = Phase(std::ranges::max_element(r.marks) - r.marks.begin());
    return r;
}

} // namespace od3d::mmu_rub
