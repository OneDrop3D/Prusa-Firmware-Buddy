/// @file
/// OneDrop3D (19/12, demande de l'utilisateur) : mise à jour automatique du firmware, logique pure
/// (tests/unit/feature/od3d/update_test.cpp).
/// - Annonce (manifeste) : une ligne « OD3D-MAJ 1 <modèle> <build> <taille> <sha256> <version> », puis sa signature. Le
///   relais et le réseau ne sont pas sûrs : rien ne compte avant que la signature soit vérifiée (update_od3d.cpp).
/// - Vérification au démarrage, à la sortie de veille et toutes les 40 minutes.
/// - Installation seulement quand personne ne se sert de l'imprimante et que tout est froid : elle redémarre, ventilateurs
///   arrêtés. Une version n'est tentée seule qu'une fois : refusée au démarrage, elle redémarrerait l'imprimante sans fin.
///   Jamais seule sur une version d'essai (sans numéro), ni pour revenir sur une version quittée à la main.
#pragma once

#include <array>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string_view>

namespace od3d::update {

inline constexpr uint32_t period_ms = 40u * 60'000;
inline constexpr uint32_t retry_ms = 2u * 60'000; ///< après un échec du réseau ; pas plus souvent non plus à la sortie de veille
inline constexpr uint32_t quiet_ms = 10u * 60'000; ///< sans activité avant d'installer, imprimante réveillée
inline constexpr float cold_c = 44.f; ///< buse, barrière et plateau

struct Manifest {
    uint32_t build = 0;
    uint32_t size = 0;
    uint32_t release = 0; ///< « 57 » de 9.2.1.57
    std::array<uint8_t, 32> sha256 {};
    std::array<char, 16> version {}; ///< « 9.2.1.57 »
    std::string_view signed_text; ///< la première ligne, dans le texte lu
    std::string_view signature; ///< la seconde, en base64
};

/// @return rien : mal formé, ou pour un autre modèle
constexpr std::optional<Manifest> parse(std::string_view text, std::string_view model) {
    const size_t end = text.find('\n');
    if (end == text.npos) {
        return std::nullopt;
    }
    Manifest m;
    m.signed_text = text.substr(0, end);
    m.signature = text.substr(end + 1);
    m.signature = m.signature.substr(0, m.signature.find('\n'));

    std::string_view rest = m.signed_text;
    const auto field = [&rest] {
        const size_t space = rest.find(' ');
        const std::string_view f = rest.substr(0, space);
        rest = space == rest.npos ? std::string_view {} : rest.substr(space + 1);
        return f;
    };
    const auto number = [](std::string_view f, auto &out, int base) {
        const auto [p, error] = std::from_chars(f.data(), f.data() + f.size(), out, base);
        return error == std::errc {} && p == f.data() + f.size();
    };

    if (field() != "OD3D-MAJ" || field() != "1" || field() != model || !number(field(), m.build, 10) || !number(field(), m.size, 10)) {
        return std::nullopt;
    }
    const std::string_view sha = field();
    if (sha.size() != 64) {
        return std::nullopt;
    }
    for (size_t i = 0; i < m.sha256.size(); ++i) {
        if (!number(sha.substr(2 * i, 2), m.sha256[i], 16)) {
            return std::nullopt;
        }
    }
    const std::string_view version = field();
    if (version.empty() || version.size() >= m.version.size() || version.find_first_not_of("0123456789.") != version.npos || !rest.empty()) {
        return std::nullopt;
    }
    version.copy(m.version.data(), version.size());
    if (!number(version.substr(version.rfind('.') + 1), m.release, 10) || m.release == 0) {
        return std::nullopt;
    }
    // Un .bbf fait 5 Mo : en dehors de 1 à 16 Mo, l'annonce est fausse
    if (m.size < 1'000'000 || m.size > 16'000'000 || m.signature.empty()) {
        return std::nullopt;
    }
    return m;
}

/// Le numéro d'une version publiée dans son nom complet (« 9.2.1+18367.OD3D.56 » : 56) ; 0 : version d'essai, sans numéro
constexpr uint32_t release_of(std::string_view full) {
    constexpr std::string_view mark = "OD3D.";
    const size_t at = full.rfind(mark);
    uint32_t n = 0;
    if (at != full.npos) {
        const std::string_view digits = full.substr(at + mark.size());
        const auto [p, error] = std::from_chars(digits.data(), digits.data() + digits.size(), n);
        n = error == std::errc {} && p == digits.data() + digits.size() ? n : 0;
    }
    return n;
}

/// Le build est un nombre de commits : il ne range pas deux branches. Il ne sert que sur une version d'essai
constexpr bool newer(const Manifest &m, uint32_t own_release, uint32_t own_build) {
    return own_release ? m.release > own_release : m.build > own_build;
}

/// Quand chercher une version
class Schedule {
public:
    constexpr bool due(uint32_t now_ms, bool asleep) {
        const bool woke = was_asleep && !asleep;
        was_asleep = asleep;
        const uint32_t since = now_ms - last_ms;
        if (started && since < wait_ms && !(woke && since >= retry_ms)) {
            return false;
        }
        started = true;
        last_ms = now_ms;
        wait_ms = period_ms;
        return true;
    }

    /// La recherche a échoué (pas encore de réseau au démarrage, relais en panne) : trois nouveaux essais rapprochés
    constexpr void failed() {
        if (failures < max_retries) {
            ++failures;
            wait_ms = retry_ms;
        }
    }
    constexpr void succeeded() { failures = 0; }

private:
    static constexpr uint8_t max_retries = 3;
    uint32_t last_ms = 0;
    uint32_t wait_ms = period_ms;
    uint8_t failures = 0;
    bool started = false;
    bool was_asleep = false;
};

struct Printer {
    bool ready = false; ///< ni impression, ni opération, ni question, ni fichier en cours de réception
    bool asleep = false;
    bool door_open = false; ///< quelqu'un a peut-être les mains dedans
    uint32_t quiet_for_ms = 0; ///< depuis la dernière activité
    float nozzle_c = 0, heatbreak_c = 0, bed_c = 0;
};

constexpr bool is_cold(const Printer &p) {
    return p.nozzle_c < cold_c && p.heatbreak_c < cold_c && p.bed_c < cold_c; // illisible (NAN) : pas froid
}

/// Installer sans qu'on le demande ? @param tried la dernière version installée ou déjà tentée
constexpr bool may_install(const Printer &p, uint32_t release, uint32_t own_release, uint32_t tried) {
    return own_release && release > tried && p.ready && !p.door_open && is_cold(p) && (p.asleep || p.quiet_for_ms >= quiet_ms);
}

} // namespace od3d::update
