#pragma once

// Divide un brano in parti (intro, salita, drop, break, finale) guardando come cambiano
// bassi, volume e acuti da una battuta all'altra. Solo calcoli, niente Qt.
// Licenza: GPL-2.0-or-later

#include <array>
#include <vector>

namespace djing {

enum class PartKind { None = 0,
    Intro = 1,
    Build = 2,
    Drop = 3,
    Break = 4,
    Verse = 5,
    Outro = 6 };

/// Livelli (valore efficace, lineare) in un tratto: bassi sotto 120 Hz, tutto, acuti sopra 4 kHz.
using PartLevels = std::array<float, 3>;

struct PartSpan {
    int beat;  // prima battuta della parte
    int beats; // quante ne dura
    PartKind kind;
};

/// Un elemento per ogni battuta (quarto) del brano, dalla prima della griglia.
std::vector<PartSpan> findParts(const std::vector<PartLevels>& beats);

} // namespace djing
