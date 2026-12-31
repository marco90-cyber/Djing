#pragma once

// Separazione in 4 stem con ONNX Runtime. Portata in C++ dei motori di MLStems.
// Licenza: GPL-2.0-or-later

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
