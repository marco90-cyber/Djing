#pragma once

// Battute contate dal punto giusto: il primo quarto di una misura, trovato con le parti
// del brano o scelto dal DJ. Licenza: GPL-2.0-or-later

#include "audio/frame.h"
#include "track/beats.h"
#include "track/track.h"

namespace djing {

constexpr int kBeatsPerBar = 4;
constexpr int kBeatsPerPhrase = 16;

/// Da dove si contano le misure, o la prima battuta della griglia.
inline mixxx::audio::FramePos barStart(const Track& track, const mixxx::BeatsPointer& pBeats) {
    const auto start = track.getDjingBar();
    return start.isValid() ? start : pBeats->firstBeat();
}

/// Battute dal punto di partenza, negative prima. Un po' di tolleranza per gli arrotondamenti.
inline int beatsFromBar(const Track& track, const mixxx::BeatsPointer& pBeats, mixxx::audio::FramePos beat) {
    constexpr double kTolerance = 200;
    return pBeats->iteratorFrom(beat - kTolerance) -
            pBeats->iteratorFrom(barStart(track, pBeats) - kTolerance);
}

/// Resto sempre positivo.
inline int wrapped(int value, int length) {
    return ((value % length) + length) % length;
}

} // namespace djing
