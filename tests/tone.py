"""Crea un brano di prova: cassa, basso e accordo a 120 BPM per 30 secondi."""
import array
import math
import random
import sys
import wave

RATE = 44100


def samples(seconds):
    rnd = random.Random(1)
    out = array.array("f")
    for i in range(int(seconds * RATE)):
        t = i / RATE
        beat = t % 0.5
        kick = 0.6 * math.sin(2 * math.pi * (45 * beat + 6 * (1 - math.exp(-beat * 28)))) * math.exp(-beat * 8)
        hat = 0.12 * rnd.uniform(-1, 1) * math.exp(-((t + 0.25) % 0.5) * 35)
        bass = 0.2 * math.sin(2 * math.pi * 55 * t)
        chord = 0.06 * sum(math.sin(2 * math.pi * f * t) for f in (220, 277, 330))
        for side in (1.1, 0.9):
            out.append(max(-1, min(1, (kick + hat + bass + chord * side) * 0.8)))
    return out


def song():
    """Lo stesso suono, ma con intro, break, salita e drop: 48 misure a 120 BPM."""
    rnd = random.Random(2)
    out = array.array("f")
    for part, bars in (("intro", 8), ("groove", 8), ("break", 8), ("salita", 8), ("drop", 12), ("finale", 4)):
        count = bars * 2 * RATE
        for i in range(count):
            t = i / RATE
            beat = t % 0.5
            kick = 0.6 * math.sin(2 * math.pi * (45 * beat + 6 * (1 - math.exp(-beat * 28)))) * math.exp(-beat * 8)
            hat = 0.12 * rnd.uniform(-1, 1) * math.exp(-((t + 0.25) % 0.5) * 35)
            bass = 0.3 * math.sin(2 * math.pi * 55 * t)
            chord = 0.06 * sum(math.sin(2 * math.pi * f * t) for f in (220, 277, 330))
            value = {"intro": hat + chord * 0.4, "groove": kick + hat + bass, "break": chord,
                     "salita": chord + 0.25 * rnd.uniform(-1, 1) * i / count,
                     "drop": kick + hat * 2 + bass + chord * 1.5, "finale": hat + chord * 0.3}[part]
            value = max(-1, min(1, value * 0.8))
            out.append(value)
            out.append(value)
    return out


if __name__ == "__main__":
    with wave.open(sys.argv[1], "wb") as f:
        f.setnchannels(2)
        f.setsampwidth(2)
        f.setframerate(RATE)
        f.writeframes(array.array("h", (int(v * 32767) for v in song())).tobytes())
