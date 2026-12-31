#pragma once

// Separazione in 4 stem con ONNX Runtime. Portata in C++ dei motori di MLStems.
// Licenza: GPL-2.0-or-later

#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

/// Ordine degli stem in uscita, lo stesso dei file Stem dei DJ.
enum Stem { Drums = 0, Bass, Other, Vocals, StemCount };

struct StemOptions {
    std::string model;     // "spleeter4" o "htdemucs"
    std::string modelDir;  // cartella con i file .onnx
    bool gpu = false;
    int threads = 2;
};

/// Falso per NaN e infinito. Si guardano i bit: con fast-math std::isfinite dice sempre sì.
inline bool isValid(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    return (bits & 0x7F800000u) != 0x7F800000u;
}

/// Riceve blocchi già pronti: 8 canali interlacciati (sinistra e destra di ogni stem).
using StemSink = std::function<void(const float* data, size_t frames)>;
using StemProgress = std::function<void(double)>;

/// Lancia std::exception se qualcosa va storto. Con `maxBlocks` > 0 si ferma prima
/// e restituisce i secondi spesi nell'ultimo blocco: serve a confrontare GPU e CPU.
double separateStems(const StemOptions& options,
        const std::vector<float>& stereo,
        const StemSink& sink,
        const StemProgress& progress,
        int maxBlocks = 0);
