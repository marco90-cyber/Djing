#include "djing/deck/trackparts.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace djing {

namespace {

constexpr int kBands = 3;
constexpr int kBar = 4;        // battute per misura
constexpr int kShortest = 2;   // misure: sotto è un riempimento, non una parte
constexpr int kShortestBuild = 4; // misure
constexpr double kSplit = 0.42; // quanto deve cambiare il suono per aprire una parte nuova

enum Band { Bass = 0,
    Total = 1,
    Treble = 2 };

using Levels = std::array<double, kBands>;

Levels mean(const std::vector<Levels>& values, int from, int to) {
    Levels sum{};
    from = std::max(0, from);
    to = std::min<int>(to, static_cast<int>(values.size()));
    for (int i = from; i < to; ++i) {
        for (int b = 0; b < kBands; ++b) {
            sum[b] += values[i][b];
        }
    }
    for (double& v : sum) {
        v /= std::max(1, to - from);
    }
    return sum;
}

double distance(const Levels& a, const Levels& b) {
    double sum = 0;
    for (int i = 0; i < kBands; ++i) {
        sum += std::abs(a[i] - b[i]);
    }
    return sum;
}

struct Segment {
    int from; // misure
    int to;
    Levels level;
    PartKind kind = PartKind::Verse;
    int length() const {
        return to - from;
    }
};

/// Da dove si contano le misure: i cambi di suono cadono quasi sempre sul primo quarto.
int barPhase(const std::vector<Levels>& beats) {
    std::array<double, kBar> strength{};
    for (int i = kBar; i + kBar <= static_cast<int>(beats.size()); ++i) {
        const double change = distance(mean(beats, i - kBar, i), mean(beats, i, i + kBar));
        strength[i % kBar] += change * change * change;
    }
    return static_cast<int>(std::max_element(strength.begin(), strength.end()) - strength.begin());
}

/// Divisione migliore: ogni parte costa quanto è disomogenea, più un prezzo fisso.
std::vector<Segment> split(const std::vector<Levels>& bars) {
    const int n = static_cast<int>(bars.size());
    std::vector<Levels> sum(n + 1), squares(n + 1);
    for (int i = 0; i < n; ++i) {
        for (int b = 0; b < kBands; ++b) {
            sum[i + 1][b] = sum[i][b] + bars[i][b];
            squares[i + 1][b] = squares[i][b] + bars[i][b] * bars[i][b];
        }
    }
    const auto spread = [&](int from, int to) {
        double cost = 0;
        for (int b = 0; b < kBands; ++b) {
            const double total = sum[to][b] - sum[from][b];
            cost += squares[to][b] - squares[from][b] - total * total / (to - from);
        }
        return cost;
    };
    std::vector<double> best(n + 1, std::numeric_limits<double>::infinity());
    std::vector<int> previous(n + 1, 0);
    best[0] = 0;
    for (int to = 1; to <= n; ++to) {
        for (int from = 0; from < to; ++from) {
            const int length = to - from;
            if (length < kShortest && n > kShortest && to != n) {
                continue;
            }
            // le parti da 4, 8 o 16 misure sono la norma: le altre devono convincere di più
            const double price = kSplit *
                    (length % 8 == 0 ? 0.75 : length % 4 == 0 ? 0.9
                                    : length % 2 == 0         ? 1.1
                                                              : 1.3);
            const double cost = best[from] + spread(from, to) + price;
            if (cost < best[to]) {
                best[to] = cost;
                previous[to] = from;
            }
        }
    }
    std::vector<Segment> segments;
    for (int to = n; to > 0; to = previous[to]) {
        segments.push_back({previous[to], to, mean(bars, previous[to], to)});
    }
    std::reverse(segments.begin(), segments.end());
    return segments;
}

} // namespace

std::vector<PartSpan> findParts(const std::vector<PartLevels>& raw) {
    const int count = static_cast<int>(raw.size());
    if (count < 8 * kBar) {
        return {};
    }
    // ogni banda si misura rispetto ai propri momenti pieni; la radice avvicina all'orecchio
    std::vector<Levels> beats(count);
    for (int b = 0; b < kBands; ++b) {
        std::vector<float> sorted(count);
        for (int i = 0; i < count; ++i) {
            sorted[i] = raw[i][b];
        }
        std::sort(sorted.begin(), sorted.end());
        const double full = std::max(1e-5f, sorted[static_cast<size_t>(count * 0.9)]);
        for (int i = 0; i < count; ++i) {
            beats[i][b] = std::sqrt(std::min(1.3, raw[i][b] / full));
        }
    }
    const int phase = barPhase(beats);
    std::vector<Levels> bars;
    for (int i = phase; i + kBar <= count; i += kBar) {
        bars.push_back(mean(beats, i, i + kBar));
    }
    std::vector<Segment> parts = split(bars);

    const auto full = [](const Segment& s) {
        return s.level[Bass] > 0.72 && s.level[Total] > 0.72;
    };
    const auto rising = [&bars](const Segment& s) {
        const int quarter = std::max(1, s.length() / 4);
        const Levels start = mean(bars, s.from, s.from + quarter);
        const Levels end = mean(bars, s.to - quarter, s.to);
        return (end[Treble] - start[Treble]) + (end[Total] - start[Total]);
    };
    int n = static_cast<int>(parts.size());
    int firstFull = 0;
    while (firstFull < n && !full(parts[firstFull])) {
        ++firstFull;
    }
    int lastFull = n - 1;
    while (lastFull >= 0 && !full(parts[lastFull])) {
        --lastFull;
    }
    if (firstFull == n) {
        return {}; // niente bassi su cui orientarsi
    }
    for (int i = 0; i < n; ++i) {
        Segment& part = parts[i];
        if (i < firstFull) {
            part.kind = PartKind::Intro;
        } else if (i > lastFull) {
            part.kind = PartKind::Outro;
        } else if (!full(part)) {
            part.kind = PartKind::Break;
        } else if (i > 0 && !full(parts[i - 1]) &&
                part.level[Bass] - parts[i - 1].level[Bass] > 0.2) {
            part.kind = PartKind::Drop;
        } else {
            part.kind = PartKind::Verse;
        }
    }
    // tornano i bassi: quello che c'è appena prima, se cresce, è la salita
    for (size_t i = 1; i < parts.size(); ++i) {
        if (parts[i].kind != PartKind::Drop || parts[i - 1].length() < kShortestBuild ||
                parts[i - 1].level[Bass] > 0.5) { // con la cassa sotto è un intro, non una salita
            continue;
        }
        const Segment before = parts[i - 1];
        const double loud = before.level[Treble] + before.level[Total];
        if (i > 1 && !full(parts[i - 2])) {
            const Levels& earlier = parts[i - 2].level;
            if (loud > earlier[Treble] + earlier[Total] + 0.15 || rising(before) > 0.35) {
                parts[i - 1].kind = PartKind::Build;
            }
        } else if (before.length() >= 2 * kShortestBuild && rising(before) > 0.35) {
            // un break unico che cresce verso la fine: la seconda metà è la salita
            const int half = before.from + (before.length() / 2 + 2) / 4 * 4;
            parts[i - 1].to = half;
            parts[i - 1].level = mean(bars, before.from, half);
            parts.insert(parts.begin() + static_cast<std::ptrdiff_t>(i),
                    {half, before.to, mean(bars, half, before.to), PartKind::Build});
            ++i;
        }
    }
    n = static_cast<int>(parts.size());
    // dopo un intro da mixare i bassi entrano e basta: il drop è quello che arriva dopo un break
    for (int i = 1; i < n; ++i) {
        if (parts[i].kind == PartKind::Drop) {
            if (parts[i - 1].kind == PartKind::Intro &&
                    std::any_of(parts.begin() + i + 1, parts.end(), [](const Segment& later) {
                        return later.kind == PartKind::Drop;
                    })) {
                parts[i].kind = PartKind::Verse;
            }
            break;
        }
    }
    if (n > 1 && parts[0].kind == PartKind::Verse && parts[0].length() <= 32 &&
            distance(parts[0].level, parts[1].level) > 0.25 &&
            parts[0].level[Total] + parts[0].level[Treble] <
                    parts[1].level[Total] + parts[1].level[Treble]) {
        parts[0].kind = PartKind::Intro; // intro da mixare: cassa sola, poi entra il resto
    }
    if (n > 1 && parts[n - 1].kind == PartKind::Verse && parts[n - 1].length() <= 32 &&
            parts[n - 1].level[Total] + parts[n - 1].level[Treble] + 0.25 <
                    parts[n - 2].level[Total] + parts[n - 2].level[Treble]) {
        parts[n - 1].kind = PartKind::Outro;
    }

    // vicine con lo stesso nome diventano una sola; dopo un drop simile continua il drop
    std::vector<Segment> merged;
    for (const Segment& part : parts) {
        if (!merged.empty()) {
            Segment& last = merged.back();
            const bool same = last.kind == part.kind && part.kind != PartKind::Drop;
            const bool stillDrop = last.kind == PartKind::Drop && part.kind == PartKind::Verse &&
                    distance(last.level, part.level) < 0.22;
            if ((same && (part.kind != PartKind::Verse || distance(last.level, part.level) < 0.22)) ||
                    stillDrop) {
                last.to = part.to;
                last.level = mean(bars, last.from, last.to);
                continue;
            }
        }
        merged.push_back(part);
    }

    std::vector<PartSpan> result;
    for (const Segment& part : merged) {
        result.push_back({phase + part.from * kBar, part.length() * kBar, part.kind});
    }
    // le poche battute prima della prima misura e dopo l'ultima
    result.front().beats += result.front().beat;
    result.front().beat = 0;
    result.back().beats = count - result.back().beat;
    return result;
}

} // namespace djing
