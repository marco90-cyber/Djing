#include "djing/effects/djingbeateffects.h"

#include <algorithm>
#include <cmath>

#include "effects/backends/effectmanifest.h"
#include "engine/effects/engineeffectparameter.h"
#include "util/math.h"
#include "util/sample.h"

namespace {

using Parameter = EffectManifestParameter;
using Scaler = Parameter::ValueScaler;
using Units = Parameter::UnitsHint;

constexpr double kSecondsWithoutTempo = 0.5;

EffectManifestPointer manifest(const QString& id, const char* name, const char* description) {
    EffectManifestPointer pManifest(new EffectManifest());
    pManifest->setAddDryToWet(false);
    pManifest->setEffectRampsFromDry(true);
    pManifest->setId(id);
    pManifest->setName(QString::fromUtf8(name));
    pManifest->setShortName(QString::fromUtf8(name));
    pManifest->setAuthor(QStringLiteral("Djing"));
    pManifest->setVersion(QStringLiteral("1.0"));
    pManifest->setDescription(QString::fromUtf8(description));
    return pManifest;
}

struct Knob {
    const char* id;
    const char* name;
    const char* description;
    Scaler scaler;
    Units units;
    double min;
    double value;
    double max;
};

/// Il primo parametro segue anche la manopola piccola dell'unità.
void add(const EffectManifestPointer& pManifest, const Knob& knob) {
    EffectManifestParameterPointer p = pManifest->addParameter();
    p->setId(QString::fromUtf8(knob.id));
    p->setName(QString::fromUtf8(knob.name));
    p->setShortName(QString::fromUtf8(knob.name));
    p->setDescription(QString::fromUtf8(knob.description));
    p->setValueScaler(knob.scaler);
    p->setUnitsHint(knob.units);
    p->setRange(knob.min, knob.value, knob.max);
    if (QLatin1String(knob.id) == QLatin1String("p1")) {
        p->setDefaultLinkType(Parameter::LinkType::Linked);
        pManifest->setMetaknobDefault((knob.value - knob.min) / (knob.max - knob.min));
    }
}

double smooth(double x) {
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

/// Filtro a stato variabile a 12 dB per ottava: restituisce la parte alta.
double highpass(std::array<double, 2>& z, double in, double g, double k) {
    const double a1 = 1 / (1 + g * (g + k));
    const double v3 = in - z[1];
    const double v1 = a1 * z[0] + g * a1 * v3;
    const double v2 = z[1] + g * a1 * z[0] + g * g * a1 * v3;
    z[0] = 2 * v1 - z[0];
    z[1] = 2 * v2 - z[1];
    return in - k * v1 - v2;
}

double coefficient(double frequency, double sampleRate) {
    return std::tan(M_PI * std::min(frequency, sampleRate * 0.45) / sampleRate);
}

} // namespace

BeatEffectState::BeatEffectState(const mixxx::EngineParameters& engineParameters)
        : EffectState(engineParameters) {
    restart();
}

void BeatEffectState::restart() {
    m_beat = 0;
    m_time = 0;
    m_gain = 1;
    m_filter = {};
}

float BeatEffectState::noise() {
    m_random ^= m_random << 13;
    m_random ^= m_random >> 17;
    m_random ^= m_random << 5;
    return static_cast<float>(static_cast<std::int32_t>(m_random)) / 2147483648.0f;
}

void BeatEffect::processChannel(BeatEffectState* pState,
        const CSAMPLE* pInput,
        CSAMPLE* pOutput,
        const mixxx::EngineParameters& engineParameters,
        const EffectEnableState enableState,
        const GroupFeatureState& groupFeatures) {
    const double seconds = groupFeatures.beat_length.has_value() &&
                    groupFeatures.beat_length->seconds > 0
            ? groupFeatures.beat_length->seconds
            : kSecondsWithoutTempo;
    const Block block{engineParameters.framesPerBuffer(),
            engineParameters.channelCount(),
            static_cast<double>(engineParameters.sampleRate()),
            1.0 / (seconds * engineParameters.sampleRate())};

    if (enableState == EffectEnableState::Enabling) {
        pState->restart();
    }
    if (groupFeatures.beat_fraction_buffer_end.has_value()) {
        // riallinea alla griglia del brano, contando le battute intere già passate
        const double start = *groupFeatures.beat_fraction_buffer_end - block.frames * block.beatStep;
        const double wanted = start - std::floor(start);
        double whole = std::floor(pState->m_beat);
        if (pState->m_time > 0) {
            whole = std::round(pState->m_beat - wanted);
        }
        pState->m_beat = std::max(0.0, whole + wanted);
    }

    render(pState, pInput, pOutput, block);
    pState->m_beat += block.frames * block.beatStep;
    pState->m_time += block.frames * block.beatStep;

    if (enableState == EffectEnableState::Disabling) {
        SampleUtil::linearCrossfadeBuffersOut(
                pOutput, pInput, engineParameters.samplesPerBuffer(), block.channels);
        pState->restart();
    }
}

// ---------------------------------------------------- Freno e Giro indietro

namespace djing {

bool replacesTrack(const QString& effectId) {
    return effectId != QLatin1String("org.mixxx.effects.echo") &&
            effectId != QLatin1String("org.mixxx.effects.reverb");
}

bool isDeckAction(const QString& effectId) {
    return effectId == QLatin1String("org.djing.effects.brake") ||
            effectId == QLatin1String("org.djing.effects.backspin");
}

float soloGain(const QString& effectId) {
    return effectId == QLatin1String("org.mixxx.effects.echo") ? 0.7f
            : effectId == QLatin1String("org.mixxx.effects.reverb") ? 0.8f
                                                                     : 1.0f;
}

void tune(const EffectManifestPointer& pManifest) {
    static const QHash<QString, double> kStart = {
            {QStringLiteral("flanger"), 0.75},
            {QStringLiteral("phaser"), 0.6},
            {QStringLiteral("tremolo"), 0.8},
            {QStringLiteral("autopan"), 0.6},
            {QStringLiteral("bitcrusher"), 0.6},
            {QStringLiteral("distortion"), 0.5},
            {QStringLiteral("whitenoise"), 0.4},
            {QStringLiteral("glitch"), 0.25}};
    const QString prefix = QStringLiteral("org.mixxx.effects.");
    const QString name = pManifest->id().startsWith(prefix)
            ? pManifest->id().mid(prefix.size())
            : QString();
    if (kStart.contains(name)) {
        pManifest->setMetaknobDefault(kStart.value(name));
    }
    for (const auto& pParameter : pManifest->parameters()) {
        if (name == QLatin1String("glitch") && pParameter->id() == QLatin1String("delay_time")) {
            pParameter->setDefaultLinkType(Parameter::LinkType::Linked);
        } else if (!name.isEmpty() && !replacesTrack(pManifest->id()) &&
                pParameter->id() == QLatin1String("send_amount")) {
            // quanto effetto lo decide la manopola del deck
            pParameter->setDefaultLinkType(Parameter::LinkType::None);
            pParameter->setRange(pParameter->getMinimum(), pParameter->getMaximum(), pParameter->getMaximum());
        }
    }
}

} // namespace djing

QString BrakeEffect::getId() {
    return QStringLiteral("org.djing.effects.brake");
}

EffectManifestPointer BrakeEffect::getManifest() {
    auto pManifest = manifest(getId(),
            "Freno",
            "Rallenta fino a fermare il brano, come spegnere un giradischi.");
    add(pManifest, {"p1", "Durata", "In quante battute si ferma", Scaler::Linear, Units::Beats, 0.5, 2, 8});
    add(pManifest, {"p2", "Curva", "Bassa: frena subito. Alta: frena alla fine", Scaler::Linear, Units::Unknown, 0.3, 1, 3});
    return pManifest;
}

void BrakeEffect::render(BeatEffectState*, const CSAMPLE* pInput, CSAMPLE* pOutput, const Block& block) {
    SampleUtil::copy(pOutput, pInput, block.frames * block.channels);
}

QString BackspinEffect::getId() {
    return QStringLiteral("org.djing.effects.backspin");
}

EffectManifestPointer BackspinEffect::getManifest() {
    auto pManifest = manifest(getId(),
            "Giro indietro",
            "Lancia il disco all'indietro e poi ferma il brano.");
    add(pManifest, {"p1", "Durata", "In quante battute si ferma", Scaler::Linear, Units::Beats, 0.5, 2, 8});
    add(pManifest, {"p2", "Spinta", "Quanto parte veloce", Scaler::Linear, Units::Unknown, 3, 10, 20});
    return pManifest;
}

void BackspinEffect::render(BeatEffectState*, const CSAMPLE* pInput, CSAMPLE* pOutput, const Block& block) {
    SampleUtil::copy(pOutput, pInput, block.frames * block.channels);
}

// ------------------------------------------------------------------- Griglia

QString BeatGridEffect::getId() {
    return QStringLiteral("org.djing.effects.beatgrid");
}

EffectManifestPointer BeatGridEffect::getManifest() {
    auto pManifest = manifest(getId(),
            "Griglia",
            "Accende e spegne il suono a tempo, seguendo un disegno di 8 passi.");
    add(pManifest, {"p1", "Disegno", "Uno degli 8 disegni ritmici", Scaler::Integral, Units::Unknown, 1, 1, 8});
    add(pManifest, {"p2", "Passi", "Passi per battuta: 2 lento, 4 normale, 8 veloce", Scaler::Integral, Units::Unknown, 1, 4, 8});
    add(pManifest, {"p3", "Forza", "Quanto si abbassa il suono nei vuoti", Scaler::Linear, Units::Unknown, 0, 1, 1});
    return pManifest;
}

void BeatGridEffect::render(BeatEffectState* pState,
        const CSAMPLE* pInput,
        CSAMPLE* pOutput,
        const Block& block) {
    static constexpr std::array<std::uint8_t, 8> kPatterns = {
            0b10101010, 0b11011011, 0b10010010, 0b11101110, 0b10110110, 0b11110000, 0b10001000, 0b11101010};
    const int pattern = std::clamp(static_cast<int>(std::lround(m_pFirst->value())), 1, 8) - 1;
    const double steps = std::max(1.0, std::round(m_pSecond->value()));
    const double closed = 1 - m_pThird->value();
    // 3 ms per aprire e chiudere: netto ma senza schiocchi
    const double ramp = 1 - std::exp(-1 / (0.0012 * block.sampleRate));
    for (SINT i = 0; i < block.frames; ++i) {
        const auto step = static_cast<int>(
                static_cast<std::int64_t>(std::floor((pState->m_beat + i * block.beatStep) * steps)) % 8);
        const bool open = (kPatterns[pattern] >> (7 - step)) & 1;
        pState->m_gain += ramp * ((open ? 1.0 : closed) - pState->m_gain);
        for (SINT c = 0; c < block.channels; ++c) {
            pOutput[i * block.channels + c] =
                    static_cast<CSAMPLE>(pInput[i * block.channels + c] * pState->m_gain);
        }
    }
}

// --------------------------------------------------------------------- Pompa

QString PumpEffect::getId() {
    return QStringLiteral("org.djing.effects.pump");
}

EffectManifestPointer PumpEffect::getManifest() {
    auto pManifest = manifest(getId(),
            "Pompa",
            "Il volume si abbassa su ogni battuta e risale, come nella musica house.");
    add(pManifest, {"p1", "Forza", "Quanto si abbassa", Scaler::Linear, Units::Unknown, 0, 0.8, 1});
    add(pManifest, {"p2", "Risalita", "Quanto ci mette a tornare su", Scaler::Linear, Units::Unknown, 0.15, 0.6, 1});
    add(pManifest, {"p3", "Colpi", "Quante volte per battuta", Scaler::Integral, Units::Unknown, 1, 1, 4});
    return pManifest;
}

void PumpEffect::render(BeatEffectState* pState,
        const CSAMPLE* pInput,
        CSAMPLE* pOutput,
        const Block& block) {
    const double depth = m_pFirst->value();
    const double release = m_pSecond->value();
    const double rate = std::max(1.0, std::round(m_pThird->value()));
    const double ramp = 1 - std::exp(-1 / (0.002 * block.sampleRate));
    for (SINT i = 0; i < block.frames; ++i) {
        const double position = (pState->m_beat + i * block.beatStep) * rate;
        const double phase = position - std::floor(position);
        const double target = 1 - depth * (1 - smooth(phase / release));
        pState->m_gain += ramp * (target - pState->m_gain);
        for (SINT c = 0; c < block.channels; ++c) {
            pOutput[i * block.channels + c] =
                    static_cast<CSAMPLE>(pInput[i * block.channels + c] * pState->m_gain);
        }
    }
}

// -------------------------------------------------------------------- Salita

QString RiserEffect::getId() {
    return QStringLiteral("org.djing.effects.riser");
}

EffectManifestPointer RiserEffect::getManifest() {
    auto pManifest = manifest(getId(),
            "Salita",
            "Toglie i bassi e fa crescere un soffio fino al colpo. Spegni l'effetto sul drop.");
    add(pManifest, {"p1", "Durata", "In quante battute sale", Scaler::Integral, Units::Beats, 2, 16, 64});
    add(pManifest, {"p2", "Soffio", "Volume del rumore che cresce", Scaler::Linear, Units::Unknown, 0, 0.35, 1});
    add(pManifest, {"p3", "Taglio", "Quanti bassi toglie alla fine", Scaler::Linear, Units::Unknown, 0, 0.6, 1});
    add(pManifest, {"s1", "Muto alla fine", "Un attimo di silenzio prima del drop", Scaler::Toggle, Units::Unknown, 0, 0, 1});
    return pManifest;
}

void RiserEffect::render(BeatEffectState* pState,
        const CSAMPLE* pInput,
        CSAMPLE* pOutput,
        const Block& block) {
    const double beats = std::max(1.0, std::round(m_pFirst->value()));
    const double volume = m_pSecond->value();
    const double cut = m_pThird->value();
    const bool mute = m_pSwitch->toBool();
    const double ramp = 1 - std::exp(-1 / (0.003 * block.sampleRate));
    const double done = std::min(1.0, (pState->m_time + block.frames * block.beatStep) / beats);
    const double music = coefficient(20 * std::pow(3500.0 / 20, cut * done), block.sampleRate);
    const double air = coefficient(300 * std::pow(9000.0 / 300, done), block.sampleRate);
    const double level = volume * 0.5 * std::pow(done, 1.6);
    const double target = mute && done >= 1 ? 0 : 1;
    for (SINT i = 0; i < block.frames; ++i) {
        pState->m_gain += ramp * (target - pState->m_gain);
        for (SINT c = 0; c < block.channels; ++c) {
            const double dry = highpass(pState->m_filter[c % 2], pInput[i * block.channels + c], music, 1.2);
            const double wind = highpass(pState->m_filter[2 + c % 2], pState->noise(), air, 0.5);
            pOutput[i * block.channels + c] =
                    static_cast<CSAMPLE>((dry + wind * level) * pState->m_gain);
        }
    }
}
