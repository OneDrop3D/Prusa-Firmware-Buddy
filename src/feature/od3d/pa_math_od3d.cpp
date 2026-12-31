/// @file
/// Méthode inspirée de PrusaPATuner (CNC Kitchen, AGPL-3.0), réimplémentée d'après sa description : aucun code repris.
#include "pa_math_od3d.hpp"
#include "sort_od3d.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>

namespace od3d::pa {

using force::Trace;

Profile profile(const Params &p) {
    return {
        .v_lo = pattern::speed_for_flow(p.bead, p.slow_flow),
        .v_hi = pattern::speed_for_flow(p.bead, p.fast_flow),
        .slow_s = p.slow_s,
        .fast_s = p.fast_s,
    };
}

float line_length(const Params &p) {
    const Profile prof = profile(p);
    return prof.v_lo * p.slow_s * float(p.cycles + 1) + prof.v_hi * p.fast_s * float(p.cycles);
}

bool is_valid(const Params &p) {
    const auto in = [](float v, float lo, float hi) { return std::isfinite(v) && v >= lo && v <= hi; };
    if (!pattern::is_valid(p.bead) || !in(p.slow_flow, 0.3f, 10.f) || !in(p.fast_flow, 2.f, 40.f) || p.fast_flow < 2.f * p.slow_flow
        || !in(p.slow_s, 0.4f, 3.f) || !in(p.fast_s, 0.1f, 1.f) || p.cycles < 2 || p.cycles > 8) {
        return false;
    }
    return profile(p).v_hi <= max_line_speed && line_length(p) <= max_line_length && block_duration_s(p) <= max_block_s;
}

float block_duration_s(const Params &p) {
    return p.slow_s + float(p.cycles) * (p.fast_s + p.slow_s);
}

float median(std::span<float> v) {
    if (v.empty()) {
        return NAN;
    }
    insertion_sort(v);
    const size_t n = v.size();
    return n % 2 ? v[n / 2] : 0.5f * (v[n / 2 - 1] + v[n / 2]);
}

namespace {

    constexpr size_t max_cycles = 8;

    /// Indice borné, depuis un indice de base et un décalage en points (arrondi)
    long offset(size_t base, float points) {
        return long(base) + std::lround(points);
    }

    struct Cycle {
        size_t rise;
        size_t fall;
    };

    int8_t to_q6(float v) {
        if (!std::isfinite(v)) {
            return 0;
        }
        return int8_t(std::clamp(std::lround(v * 64.f), -127L, 127L));
    }

} // namespace

// Jamais incorporée à la mesure d'une ligne : son cadre (~1,3 Ko) ne vit que le temps de l'analyse, pas pendant les
// attentes de la ligne (idle(), au fond de la pile de Marlin : débordement en 8.0.2.24)
[[gnu::noinline]] BlockResult analyse_block(Trace t, float dt, const Profile &p, Waveform *wave) {
    BlockResult out;
    if (t.size() < 16 || !(dt > 0) || !(p.v_hi > p.v_lo) || !(p.slow_s > 0) || !(p.fast_s > 0)) {
        return out;
    }
    const long n = long(t.size());
    const float n_slow = p.slow_s / dt; // points d'un palier lent

    // 1. Fronts de vitesse, puis créneaux : une montée suivie d'une descente, d'une durée proche du palier rapide
    std::array<force::Edge, 2 * max_cycles + 6> edges;
    const uint8_t min_run = uint8_t(std::clamp(std::lround(0.02f / dt), 2L, 20L));
    const size_t n_edges = force::find_edges(t, dt, 0.5f * (p.v_lo + p.v_hi), min_run, edges);
    std::array<Cycle, max_cycles> cycles;
    size_t n_cycles = 0;
    for (size_t e = 0; e + 1 < n_edges && n_cycles < max_cycles; ++e) {
        if (!edges[e].rising || edges[e + 1].rising) {
            continue;
        }
        const float fast = float(edges[e + 1].index - edges[e].index) * dt;
        if (fast >= 0.5f * p.fast_s && fast <= 2.f * p.fast_s) {
            cycles[n_cycles++] = { edges[e].index, edges[e + 1].index };
        }
    }

    // 2. Niveaux de chaque créneau : palier lent avant la montée et avant la montée suivante (dérive lente retirée par
    // une droite entre les deux), fin du palier rapide
    struct Level {
        float b0, c0, b1, c1; // ligne de base : (c0, b0) — (c1, b1)
        float amplitude;
        float noise;
        bool ok;
        float base(float k) const { return b0 + (b1 - b0) * (k - c0) / (c1 - c0); }
    };
    std::array<Level, max_cycles> levels {};
    std::array<float, max_cycles> amplitudes;
    std::array<float, max_cycles> noises;
    size_t n_levels = 0;
    for (size_t c = 0; c < n_cycles; ++c) {
        Level &l = levels[c];
        const Cycle &cy = cycles[c];
        const long pre0 = offset(cy.rise, -0.35f * n_slow), pre1 = offset(cy.rise, -0.05f * n_slow);
        // Après la descente : le tronçon lent dure slow_s, puis vient la montée suivante (ou la fin de la ligne)
        const long post0 = offset(cy.fall, 0.65f * n_slow), post1 = offset(cy.fall, 0.95f * n_slow);
        const long hi0 = offset(cy.fall, -0.35f * float(cy.fall - cy.rise)), hi1 = offset(cy.fall, -0.03f * float(cy.fall - cy.rise));
        if (pre0 < 0 || post1 > n || hi1 <= hi0) {
            continue;
        }
        l.b0 = force::mean_force(t, pre0, pre1);
        l.c0 = 0.5f * float(pre0 + pre1 - 1);
        l.b1 = force::mean_force(t, post0, post1);
        l.c1 = 0.5f * float(post0 + post1 - 1);
        const float h = force::mean_force(t, hi0, hi1);
        l.amplitude = h - l.base(0.5f * float(hi0 + hi1 - 1));
        l.noise = force::noise_force(t, pre0, pre1);
        l.ok = std::isfinite(l.amplitude) && std::isfinite(l.b0) && std::isfinite(l.b1);
        if (l.ok) {
            amplitudes[n_levels] = l.amplitude;
            noises[n_levels] = std::isfinite(l.noise) ? l.noise : 0.f;
            ++n_levels;
        }
    }
    if (n_levels == 0) {
        return out;
    }
    const float amplitude = median(std::span(amplitudes.data(), n_levels));
    if (!(std::fabs(amplitude) > 1e-3f)) {
        return out;
    }

    // 3. Aires, coût, dépassements, avec la force et la commande normalisées (0 : palier lent, 1 : palier rapide)
    const auto command = [&](long k) { return (force::speed_at(t, size_t(k), dt) - p.v_lo) / (p.v_hi - p.v_lo); };
    const auto response = [&](const Level &l, long k) { return (force::force_at(t, size_t(k)) - l.base(float(k))) / amplitude; };

    std::array<float, max_cycles> lags, rises, falls, costs, overs, unders;
    size_t used = 0;
    if (wave) {
        static constexpr Waveform empty_wave {};
        *wave = empty_wave; // copie : pas de temporaire sur la pile de Marlin
    }
    std::array<float, Waveform::points> wave_force {}, wave_command {};
    const float wave_step = (0.1f + p.fast_s + 0.45f * p.slow_s) / float(Waveform::points);

    for (size_t c = 0; c < n_cycles; ++c) {
        const Level &l = levels[c];
        if (!l.ok) {
            continue;
        }
        const Cycle &cy = cycles[c];
        // Montée : de 0,1 tronçon lent avant le front jusqu'au début de la fin du tronçon rapide (la force y est
        // établie) ; descente : de là jusqu'à la moitié du tronçon lent. Couper au front de descente compterait le
        // début de la décélération (avant le front) avec le signe de la montée.
        const long r0 = std::max(0L, offset(cy.rise, -0.1f * n_slow));
        const long f0 = offset(cy.fall, -0.35f * float(cy.fall - cy.rise));
        const long f1 = std::min(n, offset(cy.fall, 0.45f * n_slow));
        float area_rise = 0, area_fall = 0, cost = 0, peak = -1e9f, dip = 1e9f;
        for (long k = r0; k < f0; ++k) {
            const float d = command(k) - response(l, k);
            area_rise += d;
            cost += d * d;
            if (k >= long(cy.rise)) {
                peak = std::max(peak, response(l, k));
            }
        }
        for (long k = f0; k < f1; ++k) {
            const float r = response(l, k);
            const float d = r - command(k);
            area_fall += d;
            cost += d * d;
            if (k >= long(cy.fall)) {
                dip = std::min(dip, r);
            }
        }
        lags[used] = 0.5f * (area_rise + area_fall) * dt;
        rises[used] = area_rise * dt;
        falls[used] = area_fall * dt;
        costs[used] = cost * dt;
        overs[used] = std::max(0.f, peak - 1.f);
        unders[used] = std::max(0.f, -dip);
        ++used;

        if (wave) {
            for (size_t j = 0; j < Waveform::points; ++j) {
                const long k = offset(cy.rise, (float(j) * wave_step - 0.1f) / dt);
                if (k >= 0 && k < n) {
                    wave_force[j] += response(l, k);
                    wave_command[j] += command(k);
                }
            }
        }
    }
    if (used == 0) {
        return out;
    }

    out.cycles = uint8_t(used);
    out.lag_s = median(std::span(lags.data(), used));
    out.rise_s = median(std::span(rises.data(), used));
    out.fall_s = median(std::span(falls.data(), used));
    out.cost = median(std::span(costs.data(), used));
    out.overshoot = median(std::span(overs.data(), used));
    out.undershoot = median(std::span(unders.data(), used));
    out.amplitude_g = amplitude;
    out.noise = median(std::span(noises.data(), n_levels)) / std::fabs(amplitude);
    if (wave) {
        wave->step_s = wave_step;
        wave->pre_s = 0.1f;
        for (size_t j = 0; j < Waveform::points; ++j) {
            wave->force[j] = to_q6(wave_force[j] / float(used));
            wave->command[j] = to_q6(wave_command[j] / float(used));
        }
    }
    return out;
}

[[gnu::noinline]] void ModelFit::add(Trace t, std::span<const int16_t> e, float dt, const Profile &p, float e_per_mm) {
    const long n = long(std::min(t.size(), e.size()));
    if (n < 64 || !(dt > 0.f) || !(p.v_hi > p.v_lo) || !(e_per_mm > 0.f)) {
        return;
    }
    std::array<force::Edge, 2 * max_cycles + 6> edges;
    const size_t n_edges = force::find_edges(t.first(size_t(n)), dt, 0.5f * (p.v_lo + p.v_hi), uint8_t(std::clamp(std::lround(0.02f / dt), 2L, 20L)), edges);
    // Fenêtre de ±0,1 s autour d'un front, avec de quoi décaler du plus grand délai ; jamais deux fenêtres l'une sur l'autre
    constexpr long max_half = 20;
    const long lead = long(std::ceil(delay_step * float(delays - 1) / dt)) + 1;
    const long half = std::min({ max_half, std::lround(0.1f / dt), (std::lround(std::min(p.fast_s, p.slow_s) / dt) - lead - 1) / 2 });
    constexpr long max_lead = 12;
    if (half < 6 || lead > max_lead) {
        return;
    }
    auto &grid = sse[lines % groups];
    bool any = false;
    for (size_t it = 0; it < taus; ++it) {
        const float gain = 1.f - std::exp(-dt / (tau_step * float(it + 1)));
        struct Sums {
            float pp = 0, pg = 0, gg = 0, pf = 0, gf = 0, ff = 0;
        };
        std::array<Sums, delays> sums {};
        std::array<float, 2 * max_half + 1 + max_lead> flow, deposit; ///< fenêtre du front en cours
        float pressure = 0.f;
        size_t next = 0;
        for (long i = 1; i + 1 < n && next < n_edges; ++i) {
            const float inflow = float(e[size_t(i + 1)] - e[size_t(i - 1)]) * force::e_unit_mm / (2.f * dt);
            pressure += gain * (inflow - pressure);
            const long first = long(edges[next].index) - half - lead, end = long(edges[next].index) + half;
            if (i < first) {
                continue;
            }
            if (first < 1 || end >= n - 1) { // front trop près d'un bout de la trace
                ++next;
                continue;
            }
            const float v = force::speed_at(t, size_t(i), dt);
            flow[size_t(i - first)] = pressure;
            deposit[size_t(i - first)] = v > 2.f ? std::clamp(pressure / (e_per_mm * v), 0.f, 3.f) - 1.f : 0.f;
            if (i < end) {
                continue;
            }
            // Fenêtre pleine : chaque délai, base (a + b·t) propre au front retirée des trois séries
            const float count = float(2 * half + 1);
            float xx = 0.f;
            for (long x = -half; x <= half; ++x) {
                xx += float(x * x);
            }
            for (size_t id = 0; id < delays; ++id) {
                const float shift = delay_step * float(id) / dt;
                const long whole = long(shift);
                const float part = shift - float(whole);
                const auto at = [&](long x, float(&r)[3]) {
                    const size_t j = size_t(x + half + lead - whole);
                    r[0] = flow[j] * (1.f - part) + flow[j - 1] * part;
                    r[1] = deposit[j] * (1.f - part) + deposit[j - 1] * part;
                    r[2] = force::force_g(t[size_t(long(edges[next].index) + x)]);
                };
                float mean[3] {}, slope[3] {};
                for (long x = -half; x <= half; ++x) {
                    float r[3];
                    at(x, r);
                    for (size_t q = 0; q < 3; ++q) {
                        mean[q] += r[q] / count;
                        slope[q] += float(x) * r[q] / xx;
                    }
                }
                Sums &s = sums[id];
                for (long x = -half; x <= half; ++x) {
                    float r[3];
                    at(x, r);
                    for (size_t q = 0; q < 3; ++q) {
                        r[q] -= mean[q] + slope[q] * float(x);
                    }
                    s.pp += r[0] * r[0];
                    s.pg += r[0] * r[1];
                    s.gg += r[1] * r[1];
                    s.pf += r[0] * r[2];
                    s.gf += r[1] * r[2];
                    s.ff += r[2] * r[2];
                }
            }
            any = true;
            ++next;
        }
        for (size_t id = 0; id < delays; ++id) {
            const Sums &s = sums[id];
            const float gg = s.gg * 1.001f + 1e-6f, det = s.pp * gg - s.pg * s.pg;
            float left = s.ff;
            if (det > 1e-9f) {
                left -= ((s.pf * gg - s.gf * s.pg) * s.pf + (s.pp * s.gf - s.pg * s.pf) * s.gf) / det;
            }
            grid[it * delays + id] += std::max(left, 0.f);
        }
    }
    if (any) {
        ++lines;
    }
}

ModelFit::Result ModelFit::result() const {
    Result r;
    if (lines < min_lines) {
        return r;
    }
    struct Best {
        float tau, delay;
        bool inside;
    };
    // skip : groupe laissé de côté (groups : aucun)
    const auto best = [this](size_t skip) {
        const auto sum = [&](size_t i) {
            float s = 0.f;
            for (size_t g = 0; g < groups; ++g) {
                s += g == skip ? 0.f : sse[g][i];
            }
            return s;
        };
        size_t at = 0;
        float low = INFINITY;
        for (size_t i = 0; i < taus * delays; ++i) {
            if (const float s = sum(i); s < low) {
                low = s;
                at = i;
            }
        }
        const size_t it = at / delays, id = at % delays;
        const auto vertex = [low](float before, float after) {
            const float bend = before - 2.f * low + after;
            return bend > 0.f ? std::clamp(0.5f * (before - after) / bend, -0.5f, 0.5f) : 0.f;
        };
        const bool inside = it > 0 && it + 1 < taus;
        return Best {
            .tau = tau_step * (float(it + 1) + (inside ? vertex(sum(at - delays), sum(at + delays)) : 0.f)),
            .delay = delay_step * (float(id) + (id > 0 && id + 1 < delays ? vertex(sum(at - 1), sum(at + 1)) : 0.f)),
            .inside = inside,
        };
    };
    const Best all = best(groups);
    r.ok = all.inside;
    r.tau = all.tau;
    r.delay = all.delay;
    // Chaque groupe laissé de côté à son tour (jackknife) : lignes en désaccord, grande erreur
    const size_t used = std::min<size_t>(lines, groups);
    std::array<float, groups> without {};
    float mean = 0.f, spread = 0.f;
    for (size_t g = 0; g < used; ++g) {
        without[g] = best(g).tau;
        mean += without[g] / float(used);
    }
    for (size_t g = 0; g < used; ++g) {
        spread += (without[g] - mean) * (without[g] - mean);
    }
    r.error = std::sqrt(spread * float(used - 1) / float(used));
    return r;
}

LineFit fit_line(std::span<const float> xs, std::span<const float> ys) {
    LineFit f;
    const size_t n = std::min(xs.size(), ys.size());
    if (n < 2) {
        return f;
    }
    double sx = 0, sy = 0;
    for (size_t i = 0; i < n; ++i) {
        sx += double(xs[i]);
        sy += double(ys[i]);
    }
    const double mx = sx / double(n), my = sy / double(n);
    double sxx = 0, sxy = 0, syy = 0;
    for (size_t i = 0; i < n; ++i) {
        const double dx = double(xs[i]) - mx, dy = double(ys[i]) - my;
        sxx += dx * dx;
        sxy += dx * dy;
        syy += dy * dy;
    }
    if (sxx <= 0) {
        return f;
    }
    f.b = float(sxy / sxx);
    f.a = float(my - double(f.b) * mx);
    f.r2 = syy > 0 ? float((sxy * sxy) / (sxx * syy)) : 1.f;
    f.ok = true;
    return f;
}

float parabola_vertex(float x0, float y0, float x1, float y1, float x2, float y2) {
    // Différences divisées : y = y0 + d1·(x − x0) + d2·(x − x0)(x − x1)
    const float d01 = (y1 - y0) / (x1 - x0);
    const float d12 = (y2 - y1) / (x2 - x1);
    const float d2 = (d12 - d01) / (x2 - x0);
    if (!std::isfinite(d2) || std::fabs(d2) < 1e-12f) {
        return x1;
    }
    // Dérivée nulle : d01 + d2·(2x − x0 − x1) = 0
    return 0.5f * (x0 + x1) - d01 / (2.f * d2);
}

bool in_air(std::span<const SweepPoint> done, const Thresholds &th) {
    return done.size() >= air_lines && std::none_of(done.begin(), done.end(), [&th](const SweepPoint &p) {
        return p.r.valid() && std::fabs(p.r.amplitude_g) >= th.min_amplitude_g;
    });
}

// Jamais incorporée au balayage, pour la même raison (~0,7 Ko)
[[gnu::noinline]] static Choice choose_by_lag(std::span<const SweepPoint> sweep, float k_min, float k_max, float k_step, const Thresholds &th) {
    Choice c;
    constexpr size_t max_points = 32;
    std::array<float, max_points> ks, lags, rises, falls, cost_k, costs;
    size_t n = 0, weak = 0;
    for (const SweepPoint &s : sweep) {
        if (!s.r.valid()) {
            continue;
        }
        if (std::fabs(s.r.amplitude_g) < th.min_amplitude_g || s.r.noise > th.max_noise) {
            ++weak;
            continue;
        }
        if (n < max_points) {
            ks[n] = s.k;
            lags[n] = s.r.lag_s;
            rises[n] = s.r.rise_s;
            falls[n] = s.r.fall_s;
            ++n;
        }
    }
    if (n < 3) {
        c.fit = weak > 0 ? Fit::weak_signal : Fit::too_few_points;
        return c;
    }

    // Zéro de la droite lag(K), puis second ajustement sur les K proches de ce zéro (la réponse n'est linéaire que
    // près de l'optimum)
    LineFit f = fit_line(std::span(ks.data(), n), std::span(lags.data(), n));
    if (!f.ok || f.b > th.max_slope || f.b < th.min_slope) {
        c.fit = Fit::no_crossing;
        c.slope = f.b;
        return c;
    }
    float k_lag = -f.a / f.b;
    bool local = false;
    // 30/12 (« parfois, ce n'est pas le bon ») : le zéro se lisait entre les deux seules lignes qui l'encadrent, les autres ne
    // servaient à rien ; l'ondulation du plateau sous l'une d'elles déplaçait K d'autant. Toutes les lignes proches comptent.
    // Même droite pour la montée et la descente seules
    for (uint8_t pass = 0; pass < 3; ++pass) {
        std::array<float, max_points> lk, ll;
        size_t m = 0;
        const auto near_zero = [&](const std::array<float, max_points> &from) {
            m = 0;
            for (size_t i = 0; i < n; ++i) {
                if (std::fabs(ks[i] - k_lag) <= th.local_span) {
                    lk[m] = ks[i];
                    ll[m++] = from[i];
                }
            }
            return fit_line(std::span(lk.data(), m), std::span(ll.data(), m));
        };
        const auto plausible = [&](const LineFit &l) { return l.ok && l.b <= th.max_slope && l.b >= th.min_slope; };
        const LineFit l = near_zero(lags);
        if (m < 3 || !plausible(l)) {
            break;
        }
        f = l;
        local = true;
        // Dispersion des lignes autour de la droite, ramenée à son zéro
        float mean = 0, sxx = 0, residual = 0;
        for (size_t i = 0; i < m; ++i) {
            mean += lk[i] / float(m);
        }
        for (size_t i = 0; i < m; ++i) {
            sxx += (lk[i] - mean) * (lk[i] - mean);
            residual += (ll[i] - f.a - f.b * lk[i]) * (ll[i] - f.a - f.b * lk[i]);
        }
        const float zero = -f.a / f.b;
        c.error = std::sqrt(residual / float(m - 2) * (1.f / float(m) + (zero - mean) * (zero - mean) / sxx)) / -f.b
            * (1.f + 2.f / float(m - 2)); // peu de lignes : leur accord peut être un hasard (loi de Student, en gros)
        if (const LineFit r = near_zero(rises); plausible(r)) {
            c.k_rise = std::max(0.f, -r.a / r.b);
        }
        if (const LineFit d = near_zero(falls); plausible(d)) {
            c.k_fall = std::max(0.f, -d.a / d.b);
        }
        if (std::fabs(zero - k_lag) < 1e-4f) {
            k_lag = zero;
            break;
        }
        k_lag = zero;
    }

    // Moins de trois lignes proches : deux K voisins dont le retard change de signe, interpolés linéairement. Plus sûr que la
    // droite entière quand la réponse n'est plus linéaire loin de l'optimum (écrasement du cordon qui sature)
    if (!local) {
        std::array<float, max_points> sk, sl;
        std::copy_n(ks.begin(), n, sk.begin());
        std::copy_n(lags.begin(), n, sl.begin());
        for (size_t i = 1; i < n; ++i) {
            for (size_t j = i; j > 0 && sk[j] < sk[j - 1]; --j) {
                std::swap(sk[j], sk[j - 1]);
                std::swap(sl[j], sl[j - 1]);
            }
        }
        float bracket = NAN, distance = INFINITY;
        for (size_t i = 1; i < n; ++i) {
            const float dk = sk[i] - sk[i - 1];
            if (dk < 1e-6f || !(sl[i - 1] >= 0.f && sl[i] < 0.f)) {
                continue;
            }
            const float z = sk[i - 1] + sl[i - 1] * dk / (sl[i - 1] - sl[i]);
            if (std::fabs(z - k_lag) < distance) {
                distance = std::fabs(z - k_lag);
                bracket = z;
            }
        }
        if (std::isfinite(bracket) && distance <= th.local_span) {
            k_lag = bracket;
        }
    }

    // Contrôle croisé : minimum du coût, affiné par une parabole sur ses voisins
    size_t m = 0;
    for (const SweepPoint &s : sweep) {
        if (s.r.valid() && std::fabs(s.r.amplitude_g) >= th.min_amplitude_g && s.r.noise <= th.max_noise && m < max_points) {
            cost_k[m] = s.k;
            costs[m] = s.r.cost;
            ++m;
        }
    }
    // Tri par K (insertion : peu de points)
    for (size_t i = 1; i < m; ++i) {
        for (size_t j = i; j > 0 && cost_k[j] < cost_k[j - 1]; --j) {
            std::swap(cost_k[j], cost_k[j - 1]);
            std::swap(costs[j], costs[j - 1]);
        }
    }
    size_t best = 0;
    for (size_t i = 1; i < m; ++i) {
        if (costs[i] < costs[best]) {
            best = i;
        }
    }
    float k_cost = cost_k[best];
    if (best > 0 && best + 1 < m && cost_k[best - 1] < cost_k[best] && cost_k[best] < cost_k[best + 1]) {
        k_cost = std::clamp(parabola_vertex(cost_k[best - 1], costs[best - 1], cost_k[best], costs[best], cost_k[best + 1], costs[best + 1]), cost_k[best - 1], cost_k[best + 1]);
    }

    c.slope = f.b;
    c.k_lag = k_lag;
    c.k_cost = k_cost;
    c.used = uint8_t(n);
    c.k = std::max(0.f, k_lag);

    // Confiance : pente nette (ni plate, ni démesurée), droite bien ajustée, accord avec le minimum du coût. Sur une
    // ligne imprimée, l'écrasement du cordon s'ajoute à la pression : la pente dépasse −1 sans que la mesure soit moins
    // sûre.
    const float step = k_step > 0 ? k_step : 0.01f;
    float confidence = 100.f;
    confidence -= 80.f * std::max(0.f, 0.6f + f.b); // pente moins raide que −0,6
    confidence -= 8.f * std::max(0.f, -f.b - 5.f); // plus raide que −5
    confidence -= std::max(0.f, 0.95f - f.r2) * 100.f;
    confidence -= std::max(0.f, c.error / std::max(k_lag, 0.02f) - 0.05f) * 400.f; // 15 % d'erreur probable : « peu sûr »
    confidence -= std::max(0.f, std::fabs(k_lag - k_cost) / step - 1.f) * 20.f;
    if (k_lag < 0) {
        confidence -= 30.f;
    }
    // IMP-101 : un K presque nul, ou tiré au-delà des lignes imprimées, est extrapolé plutôt que mesuré : « peu sûr »,
    // jamais appliqué (le PA du trancheur reste)
    const auto [k_lo, k_hi] = std::minmax_element(ks.begin(), ks.begin() + n);
    if (k_lag < min_trusted_k || k_lag < *k_lo - step / 4.f || k_lag > *k_hi + step / 4.f) {
        confidence = std::min(confidence, float(apply_confidence - 1));
    }
    c.confidence = uint8_t(std::clamp(confidence, 0.f, 100.f));
    c.fit = (k_lag < k_min - step || k_lag > k_max + step) ? Fit::out_of_range : Fit::ok;
    return c;
}

Choice choose_k(std::span<const SweepPoint> sweep, float k_min, float k_max, float k_step, const Thresholds &th, const ModelFit *model) {
    Choice c = choose_by_lag(sweep, k_min, k_max, k_step, th);
    if (!model || c.fit == Fit::too_few_points || c.fit == Fit::weak_signal) {
        return c;
    }
    const ModelFit::Result m = model->result();
    if (!m.ok) {
        return c;
    }
    const float step = k_step > 0 ? k_step : 0.01f;
    const bool checked = c.fit == Fit::ok;
    float confidence = 100.f - std::max(0.f, m.error / std::max(m.tau, 0.02f) - 0.05f) * 400.f; // 15 % d'erreur probable : « peu sûr »
    if (checked) {
        // Contrôle croisé : le zéro du retard vaut τ + délai
        confidence -= std::max(0.f, std::fabs(c.k_lag - m.delay - m.tau) / step - 0.5f) * 40.f;
    }
    float lo = INFINITY, hi = -INFINITY;
    for (const SweepPoint &s : sweep) {
        lo = std::min(lo, s.k);
        hi = std::max(hi, s.k);
    }
    // IMP-101, comme choose_by_lag() ; sans contrôle croisé, jamais appliqué non plus
    if (!checked || m.tau < min_trusted_k || m.tau < lo - step || m.tau > hi + step / 4.f) {
        confidence = std::min(confidence, float(apply_confidence - 1));
    }
    c.fit = m.tau > k_max + step ? Fit::out_of_range : Fit::ok;
    c.k = m.tau;
    c.error = m.error;
    c.delay = m.delay;
    c.k_rise = std::max(c.k_rise - m.delay, 0.f);
    c.k_fall = std::max(c.k_fall - m.delay, 0.f);
    c.confidence = uint8_t(std::clamp(confidence, 0.f, 100.f));
    return c;
}

size_t sweep_values(float lo, float hi, float step, std::span<float> out) {
    size_t n = 0;
    if (!(step > 0) || !(hi >= lo)) {
        return 0;
    }
    for (int i = 0; n < out.size(); ++i) {
        const float k = lo + float(i) * step;
        if (k > hi + 1e-6f) {
            break;
        }
        out[n++] = k;
    }
    return n;
}

size_t refine_values(float center, float step, uint8_t count, float lo, float hi, std::span<float> out) {
    size_t n = 0;
    if (!(step > 0) || count == 0) {
        return 0;
    }
    // Les points restent dans [lo, hi] : la grille glisse si le centre est près d'un bord
    const float span = step * float(count - 1);
    float first = center - 0.5f * span;
    first = std::min(first, hi - span);
    first = std::max(first, lo);
    for (uint8_t i = 0; i < count && n < out.size(); ++i) {
        const float k = std::round((first + float(i) * step) * 1e4f) / 1e4f;
        if (k > hi + 1e-6f) {
            break;
        }
        if (n == 0 || k > out[n - 1] + 1e-6f) {
            out[n++] = k;
        }
    }
    return n;
}

void make_compact(Request &rq) {
    rq.compact = true;
    rq.refine = 0;
    rq.pitch = compact_pitch;
    rq.params.cycles = 2;
    rq.params.slow_s = 0.6f;
    rq.params.fast_s = 0.25f;
}

namespace {

    bool usable(const SweepPoint &p, const Thresholds &th) {
        return p.r.valid() && std::fabs(p.r.amplitude_g) >= th.min_amplitude_g && p.r.noise <= th.max_noise;
    }

    bool tested(std::span<const SweepPoint> done, float k) {
        return std::any_of(done.begin(), done.end(), [k](const SweepPoint &p) { return std::fabs(p.k - k) < 1e-5f; });
    }

    bool in_range(const Search &s, float k) {
        return k >= s.k_min - 1e-6f && k <= s.k_max + 1e-6f;
    }

    /// Sur la grille k_min + i·step, dans la plage, arrondi à 1e-4 (valeurs lisibles sur l'écran)
    float snap(const Search &s, float k) {
        const float last = std::floor((s.k_max - s.k_min) / s.step + 1e-3f);
        const float i = std::clamp(std::round((k - s.k_min) / s.step), 0.f, last);
        return std::round((s.k_min + i * s.step) * 1e4f) / 1e4f;
    }

    /// Balayage élargi : point de la grille pas encore imprimé le plus proche de center ; nullopt : grille faite
    std::optional<float> nearest_untested(std::span<const SweepPoint> done, const Search &s, float center) {
        std::optional<float> best;
        for (int i = 0;; ++i) {
            const float k = std::round((s.k_min + float(i) * s.step) * 1e4f) / 1e4f;
            if (!in_range(s, k)) {
                break;
            }
            if (!tested(done, k) && (!best || std::fabs(k - center) < std::fabs(*best - center))) {
                best = k;
            }
        }
        return best;
    }

    /// Étape adaptative : K de la ligne suivante, ou nullopt (fini, ou la montée ne sait plus : choose_k() tranche)
    [[gnu::noinline]] std::optional<float> climb(std::span<const SweepPoint> done, const Search &s, const Thresholds &th) {
        constexpr size_t max_points = 16;
        std::array<float, max_points> ks, lags, costs;
        size_t m = 0;
        for (const SweepPoint &p : done) {
            if (!usable(p, th) || m == max_points) {
                return std::nullopt; // ligne trop faible : le retard ne dit plus où aller
            }
            ks[m] = p.k;
            lags[m] = p.r.lag_s;
            costs[m] = p.r.cost;
            ++m;
        }
        for (size_t i = 1; i < m; ++i) { // tri par K (insertion : peu de points)
            for (size_t j = i; j > 0 && ks[j] < ks[j - 1]; --j) {
                std::swap(ks[j], ks[j - 1]);
                std::swap(lags[j], lags[j - 1]);
                std::swap(costs[j], costs[j - 1]);
            }
        }
        size_t changes = 0, lo = 0;
        for (size_t i = 1; i < m; ++i) {
            if ((lags[i] < 0.f) != (lags[i - 1] < 0.f)) {
                ++changes;
                lo = i - 1;
            }
        }
        if (changes == 0) {
            // Pas encore encadré : un pas de plus du côté du bon K (bord de la plage : fini)
            const float k = std::round((lags[0] >= 0.f ? ks[m - 1] + s.step : ks[0] - s.step) * 1e4f) / 1e4f;
            return in_range(s, k) && !tested(done, k) ? std::optional(k) : std::nullopt;
        }
        const size_t hi = lo + 1;
        if (changes > 1 || lags[lo] < 0.f) {
            return std::nullopt; // retard non monotone, ou qui monte avec K : bruit ou signal faux
        }
        // Confirmation : une ligne au-delà de la moins bonne des deux qui encadrent
        const bool low_worse = costs[lo] > costs[hi];
        if (low_worse ? lo == 0 : hi + 1 == m) {
            const float k = std::round((low_worse ? ks[lo] - s.step : ks[hi] + s.step) * 1e4f) / 1e4f;
            if (in_range(s, k) && !tested(done, k)) {
                return k;
            }
        }
        // Affinage : le demi-pas dans l'encadrement
        if (ks[hi] - ks[lo] > 0.75f * s.step) {
            const float mid = std::round(0.5f * (ks[lo] + ks[hi]) * 1e4f) / 1e4f;
            if (!tested(done, mid)) {
                return mid;
            }
        }
        return std::nullopt;
    }

} // namespace

// Jamais incorporée au balayage : climb() et choose_k() ne sont jamais sur la pile en même temps
[[gnu::noinline]] std::optional<float> next_k(std::span<const SweepPoint> done, const Search &s, const Thresholds &th, const ModelFit *model) {
    if (!(s.step > 0.f) || !(s.k_max >= s.k_min) || done.size() >= s.cap) {
        return std::nullopt;
    }
    if (done.empty()) {
        return snap(s, s.prior);
    }
    if (const auto k = climb(done, s, th)) {
        return k;
    }
    const Choice c = choose_k(done, s.k_min, s.k_max, s.step, th, model);
    if (c.fit == Fit::ok && needs_more_lines(c)) {
        // Lignes en désaccord : une de plus, tantôt en dessous, tantôt au-dessus du K trouvé
        for (const float side : { 0.5f, 0.75f }) {
            const float sign = done.size() % 2 ? -1.f : 1.f;
            const float k = std::round(std::clamp(c.k + sign * side * s.step, s.k_min, s.k_max) * 1e4f) / 1e4f;
            if (!tested(done, k)) {
                return k;
            }
        }
    }
    if (c.fit == Fit::ok && c.confidence >= s.min_confidence) {
        return std::nullopt;
    }
    // Pas assez sûr : balayage élargi autour du meilleur K connu
    const bool has_k = c.fit == Fit::ok || c.fit == Fit::out_of_range;
    return nearest_untested(done, s, has_k ? c.k : snap(s, s.prior));
}

float interpolate(std::span<const float> xs, std::span<const float> ys, float x) {
    const size_t n = std::min(xs.size(), ys.size());
    if (n == 0) {
        return NAN;
    }
    if (n == 1 || x <= xs[0]) {
        return ys[0];
    }
    if (x >= xs[n - 1]) {
        return ys[n - 1];
    }
    for (size_t i = 1; i < n; ++i) {
        if (x <= xs[i]) {
            const float w = (x - xs[i - 1]) / (xs[i] - xs[i - 1]);
            return ys[i - 1] + w * (ys[i] - ys[i - 1]);
        }
    }
    return ys[n - 1];
}

uint16_t k_to_e4(float k) {
    if (!std::isfinite(k) || k < 0) {
        return k_none;
    }
    return uint16_t(std::min(std::lround(k * 1e4f), long(k_none - 1)));
}

float k_from_e4(uint16_t e4) {
    return e4 == k_none ? NAN : float(e4) * 1e-4f;
}

AutoChoice auto_choice(AutoMode mode, uint8_t used, uint8_t settled, std::optional<uint8_t> first) {
    AutoChoice c;
    if (mode == AutoMode::off) {
        return c;
    }
    c.uncalibrated = uint8_t(used & ~settled);
    if (first && *first < 8 && c.uncalibrated == uint8_t(1u << *first)) {
        c.slot = first;
    }
    return c;
}

std::optional<pattern::Rect> auto_spot(const pattern::Rect &zone, const pattern::Rect &print, float w, float h, std::span<const float> xs,
    std::span<const float> ys, float grow_x, float grow_y, float clearance) {
    constexpr pattern::Rect purge_probe { 150.f, 0.f, 250.f, 20.f };
    const pattern::Rect kept = print.grown(clearance, clearance);
    const pattern::Rect kept_purge = purge_probe.grown(clearance, clearance);
    const pattern::Rect probed = print.grown(grow_x, grow_y);
    // Points palpés : xs × ys dans probed (comme Prusa, PrintArea::rect_t::contains : bornes comprises). Un point gêne
    // r à moins de clearance ; la condition se sépare en X et en Y : il suffit d'un x et d'un y qui gênent
    const auto near = [clearance](std::span<const float> vs, float lo, float hi, float a0, float a1) {
        return std::any_of(vs.begin(), vs.end(), [&](float v) { return v >= lo && v <= hi && v > a0 - clearance && v < a1 + clearance; });
    };
    const auto is_free = [&](const pattern::Rect &r) {
        return !pattern::overlaps(r, kept) && !pattern::overlaps(r, kept_purge)
            && !(near(xs, probed.x0, probed.x1, r.x0, r.x1) && near(ys, probed.y0, probed.y1, r.y0, r.y1));
    };
    if (!(w > 0.f) || !(h > 0.f) || w > zone.width() || h > zone.height()) {
        return std::nullopt;
    }
    for (float y = zone.y0; y + h <= zone.y1; y += 1.f) {
        for (const float x : { zone.x0, zone.x1 - w }) {
            if (const pattern::Rect r { x, y, x + w, y + h }; is_free(r)) {
                return r;
            }
        }
    }
    // Rien contre un bord (demande du 24/11) : la place la plus à l'avant, puis la plus à gauche. Une place libre
    // glissée vers la gauche s'arrête contre le bord droit d'un obstacle : seules ces abscisses sont à essayer
    // (arrondies au mm supérieur : pas de contact faux par l'arrondi des flottants)
    for (float y = zone.y0; y + h <= zone.y1; y += 1.f) {
        std::optional<pattern::Rect> best;
        const auto consider = [&](float edge) {
            const float x = std::ceil(edge);
            if (x >= zone.x0 && x + w <= zone.x1 && (!best || x < best->x0)) {
                if (const pattern::Rect r { x, y, x + w, y + h }; is_free(r)) {
                    best = r;
                }
            }
        };
        consider(kept.x1);
        consider(kept_purge.x1);
        for (const float x : xs) {
            consider(x + clearance);
        }
        if (best) {
            return best;
        }
    }
    return std::nullopt;
}

std::optional<pattern::Rect> auto_place(bool &along_y, const pattern::Rect &zone, const pattern::Rect &print, float w, float h,
    std::span<const float> xs, std::span<const float> ys, float grow_x, float grow_y, float clearance) {
    along_y = false;
    if (const auto r = auto_spot(zone, print, w, h, xs, ys, grow_x, grow_y, clearance)) {
        return r;
    }
    along_y = true;
    return auto_spot(zone, print, h, w, xs, ys, grow_x, grow_y, clearance);
}

namespace {

    /// Ajoute à out depuis n ; false si out est trop court
    [[gnu::format(printf, 3, 4)]] bool append(std::span<char> out, size_t &n, const char *format, ...) {
        if (n >= out.size()) {
            return false;
        }
        va_list args;
        va_start(args, format);
        const int w = vsnprintf(out.data() + n, out.size() - n, format, args);
        va_end(args);
        if (w < 0 || size_t(w) >= out.size() - n) {
            return false;
        }
        n += size_t(w);
        return true;
    }

    /// Avant tout chargement ou déchargement : origine si besoin (comme la session : G28 seulement si nécessaire, sans
    /// affinage), puis position de chargement de Prusa (G27 W2 : avant droite, buse au moins à Z_AXIS_LOAD_POS et
    /// Z_NOZZLE_PARK_RISE au-dessus de la dernière impression, jamais plus bas qu'avant). M701 ne se gare pas quand rien
    /// n'est chargé : sans cela, la purge tombait là où était la buse (8.0.2.25 : plateau tout en haut, sans origine).
    constexpr const char *park = "G28 O I\nG27 W2\n";

    bool load_line(std::span<char> out, size_t &n, uint8_t slot, const char *filament) {
        return append(out, n, "%sM701 S\"%s\" W2 P%u", park, filament, unsigned(slot));
    }

} // namespace

bool oneclick_sequence(std::span<char> out, const Request &rq, const char *filament, int bed) {
    size_t n = 0;
    // Le plateau chauffe pendant le chargement ; le motif est toujours dit (V), le réglage pourrait changer entre-temps
    bool ok = (bed <= 0 || append(out, n, "M140 S%d\n", bed)) && load_line(out, n, rq.slot, filament)
        && append(out, n, "\nM1994 P%u V%u", unsigned(rq.slot), unsigned(rq.compact));
    // Seuls les paramètres changés, pour une ligne courte
    Request d;
    if (rq.compact) {
        make_compact(d);
    }
    const auto real = [&](char c, float v, float def) {
        ok = ok && (v == def || append(out, n, " %c%.4f", c, double(v)));
    };
    const auto whole = [&](char c, int v, int def) {
        ok = ok && (v == def || append(out, n, " %c%d", c, v));
    };
    real('L', rq.k_min, d.k_min);
    real('H', rq.k_max, d.k_max);
    real('S', rq.k_step, d.k_step);
    whole('R', rq.refine, d.refine);
    real('B', rq.params.slow_flow, d.params.slow_flow);
    real('F', rq.params.fast_flow, d.params.fast_flow);
    real('U', rq.params.slow_s, d.params.slow_s);
    real('D', rq.params.fast_s, d.params.fast_s);
    real('W', rq.params.bead.width, d.params.bead.width);
    real('Z', rq.params.bead.height, d.params.bead.height);
    whole('C', rq.params.cycles, d.params.cycles);
    whole('T', rq.temperature, d.temperature);
    whole('Q', rq.bed_temperature, d.bed_temperature);
    real('X', rq.x, d.x);
    real('Y', rq.y, d.y);
    real('I', rq.pitch, d.pitch);
    whole('O', rq.csv, d.csv);
    return ok && append(out, n, " J1");
}

bool auto_step_sequence(std::span<char> out, uint8_t slot, const char *filament, std::optional<LoadPark> at, const char *tail) {
    size_t n = 0;
    const auto load = [&] {
        return at ? append(out, n, "G28 O I\nG27 X%.1f Y%.1f Z%.1f P1\nM701 S\"%s\" W2 P%u", double(at->x), double(at->y), double(at->z), filament, unsigned(slot))
                  : load_line(out, n, slot, filament);
    };
    return (!filament || (load() && append(out, n, "\n"))) && append(out, n, "M1994 P%u A1", unsigned(slot)) && (!*tail || append(out, n, "\n%s", tail));
}

} // namespace od3d::pa
