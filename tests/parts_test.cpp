// Prova findParts su due brani inventati con parti note.
// g++ -std=c++20 -Isrc tests/parts_test.cpp src/deck/trackparts.cpp && ./a.out
// (con src/djing che punta a src)
#include <cstdio>
#include <cstdlib>
#include <string>

#include "djing/deck/trackparts.h"

using djing::PartKind;

namespace {
struct Plan {
    int bars;
    PartKind kind;
    float bass, total, treble, trebleEnd;
};

void check(const std::string& name, int lead, const std::vector<Plan>& plan) {
    std::vector<djing::PartLevels> beats(lead, {0.2f, 0.2f, 0.1f});
    std::vector<int> starts;
    for (const Plan& p : plan) {
        starts.push_back(static_cast<int>(beats.size()));
        const int count = p.bars * 4;
        for (int i = 0; i < count; ++i) {
            const float wobble = 1 + 0.05f * static_cast<float>(i % 4 == 0) - 0.03f * static_cast<float>(i % 3 == 0);
            const float treble = p.treble + (p.trebleEnd - p.treble) * i / count;
            beats.push_back({p.bass * wobble, p.total * wobble, treble * wobble});
        }
    }
    const auto parts = djing::findParts(beats);
    bool ok = parts.size() == plan.size();
    for (size_t i = 0; ok && i < plan.size(); ++i) {
        ok = parts[i].kind == plan[i].kind && (i == 0 || std::abs(parts[i].beat - starts[i]) <= 4);
    }
    std::printf("%s: %s\n", name.c_str(), ok ? "ok" : "SBAGLIATO");
    if (!ok) {
        for (const auto& p : parts) {
            std::printf("  %d +%d tipo %d\n", p.beat, p.beats, static_cast<int>(p.kind));
        }
        std::exit(1);
    }
}
} // namespace

int main() {
    using enum PartKind;
    check("house", 0, {{16, Intro, .5f, .35f, .1f, .1f}, {32, Verse, .9f, .8f, .6f, .6f}, {16, Break, .02f, .3f, .1f, .1f},
                              {8, Build, .02f, .4f, .3f, .9f}, {32, Drop, 1, 1, 1, 1}, {8, Break, .02f, .3f, .1f, .1f},
                              {8, Build, .02f, .4f, .3f, .9f}, {32, Drop, 1, 1, 1, 1}, {16, Outro, .45f, .35f, .2f, .2f}});
    check("fuori griglia di 3", 3, {{8, Intro, .1f, .3f, .3f, .3f}, {24, Verse, .9f, .85f, .7f, .7f}, {8, Break, .05f, .3f, .2f, .2f},
                                            {24, Drop, 1, 1, 1, 1}, {8, Outro, .1f, .3f, .3f, .3f}});
}
