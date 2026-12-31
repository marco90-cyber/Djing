#include "djing/effects/djingeffects.h"

#include <algorithm>
#include <cmath>

#include "effects/backends/effectmanifest.h"
#include "engine/effects/engineeffectparameter.h"
#include "util/math.h"
#include "util/sample.h"

namespace {

using Scaler = EffectManifestParameter::ValueScaler;
using Units = EffectManifestParameter::UnitsHint;

constexpr double kSecondsWithoutTempo = 0.5; // una battuta a 120 BPM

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

EffectManifestParameterPointer parameter(const EffectManifestPointer& pManifest,
        const char* id,
        const char* name,
        const char* description,
        Scaler scaler,
        Units units,
        double min,
        double value,
        double max) {
    EffectManifestParameterPointer p = pManifest->addParameter();
    p->setId(QString::fromUtf8(id));
    p->setName(QString::fromUtf8(name));
    p->setShortName(QString::fromUtf8(name));
    p->setDescription(QString::fromUtf8(description));
    p->setValueScaler(scaler);
    p->setUnitsHint(units);
    p->setRange(min, value, max);
    return p;
}

double beatFrames(const GroupFeatureState& features, const mixxx::EngineParameters& engine) {
    const double seconds = features.beat_length.has_value() && features.beat_length->seconds > 0
            ? features.beat_length->seconds
            : kSecondsWithoutTempo;
    return seconds * engine.sampleRate();
}

} // namespace

// ------------------------------------------------------------------- Echo Out

EchoOutState::EchoOutState(const mixxx::EngineParameters& engineParameters)
        : EffectState(engineParameters),
          m_buffer(kMaxSeconds * engineParameters.sampleRate() *
                  engineParameters.channelCount()) {
    restart();
}

void EchoOutState::restart() {
    m_length = 0;
    m_position = 0;
    m_repeat = 0;
    m_lowpass[0] = 0;
    m_lowpass[1] = 0;
}

QString EchoOutEffect::getId() {
    return QStringLiteral("org.djing.effects.echoout");
}

EffectManifestPointer EchoOutEffect::getManifest() {
    auto pManifest = manifest(getId(),
            "Echo Out",
            "Cattura le ultime battute e le ripete sfumando. Ideale per uscire da un brano.");
    parameter(pManifest,
            "beats",
            "Battute",
            "Lunghezza del pezzo che si ripete, da 1/4 a 4 battute",
            Scaler::Linear,
            Units::Beats,
            0.25,
            1.0,
            4.0)
            ->setDefaultLinkType(EffectManifestParameter::LinkType::Linked);
    pManifest->setMetaknobDefault(0.2);
    parameter(pManifest,
            "repeats",
            "Ripetizioni",
            "Quante volte si ripete prima di sparire",
            Scaler::Integral,
            Units::Unknown,
            1,
            8,
            32);
    parameter(pManifest,
            "filter",
            "Filtro",
            "Quanto si chiudono le ripetizioni, togliendo gli alti",
            Scaler::Linear,
            Units::Unknown,
            0.0,
            0.5,
            1.0);
    parameter(pManifest,
            "volume",
            "Volume",
            "Volume delle ripetizioni",
            Scaler::Linear,
            Units::Unknown,
            0.0,
            1.0,
            1.0);
    parameter(pManifest,
            "mute",
            "Muto",
            "Il brano tace quando partono le ripetizioni",
            Scaler::Toggle,
            Units::Unknown,
            0,
            1,
            1);
    parameter(pManifest,
            "stop",
            "Ferma il brano",
            "Finite le ripetizioni il deck si ferma",
            Scaler::Toggle,
            Units::Unknown,
            0,
            1,
            1);
    return pManifest;
}

void EchoOutEffect::loadEngineEffectParameters(
        const QMap<QString, EngineEffectParameterPointer>& parameters) {
    m_pBeats = parameters.value(QStringLiteral("beats"));
    m_pRepeats = parameters.value(QStringLiteral("repeats"));
    m_pFilter = parameters.value(QStringLiteral("filter"));
    m_pVolume = parameters.value(QStringLiteral("volume"));
    m_pMute = parameters.value(QStringLiteral("mute"));
}

void EchoOutEffect::processChannel(EchoOutState* pState,
        const CSAMPLE* pInput,
        CSAMPLE* pOutput,
        const mixxx::EngineParameters& engineParameters,
        const EffectEnableState enableState,
        const GroupFeatureState& groupFeatures) {
    const SINT channels = engineParameters.channelCount();
    const SINT samples = engineParameters.samplesPerBuffer();
    const double sampleRate = engineParameters.sampleRate();

    if (enableState == EffectEnableState::Enabling) {
        pState->restart();
    }
    if (pState->m_length == 0) {
        // la lunghezza si decide all'inizio: cambiare la manopola a metà non rompe il ritmo
        const double beats = std::clamp(roundToFraction(m_pBeats->value(), 4), 0.25, 4.0);
        const auto frames = static_cast<SINT>(
                std::llround(beats * beatFrames(groupFeatures, engineParameters)));
        const SINT maxFrames = pState->m_buffer.size() / channels;
        pState->m_length = std::clamp(frames, static_cast<SINT>(64), maxFrames) * channels;
    }

    const int repeats = std::max(1, static_cast<int>(std::lround(m_pRepeats->value())));
    const double filter = m_pFilter->value();
    const auto volume = static_cast<CSAMPLE_GAIN>(m_pVolume->value());
    const bool mute = m_pMute->toBool();
    // attacco e coda di 4 ms: niente schiocchi nel punto in cui il pezzo ricomincia
    const SINT fade = std::min(static_cast<SINT>(sampleRate * 0.004) * channels,
            pState->m_length / 4);

    CSAMPLE_GAIN repeatGain = 0;
    double lowpass = 1;
    const auto updateRepeat = [&]() {
        const double done = static_cast<double>(pState->m_repeat - 1) / repeats;
        repeatGain = done >= 1
                ? 0
                : volume * static_cast<CSAMPLE_GAIN>(std::pow(1.0 - done, 1.4));
        const double cutoff = 18000.0 * std::pow(150.0 / 18000.0, filter * std::min(1.0, done));
        lowpass = filter > 0.01 ? 1.0 - std::exp(-2.0 * M_PI * cutoff / sampleRate) : 1.0;
    };
    if (pState->m_repeat > 0) {
        updateRepeat();
    }

    for (SINT i = 0; i < samples; i += channels) {
        if (pState->m_position >= pState->m_length) {
            pState->m_position = 0;
            // oltre l'ultima ripetizione resta il silenzio (o il brano, senza Muto)
            pState->m_repeat = std::min(pState->m_repeat + 1, repeats + 1);
            updateRepeat();
        }
        if (pState->m_repeat == 0) {
            for (SINT c = 0; c < channels; ++c) {
                pState->m_buffer[pState->m_position + c] = pInput[i + c];
                pOutput[i + c] = pInput[i + c];
            }
        } else {
            CSAMPLE_GAIN edge = 1;
            if (pState->m_position < fade) {
                edge = static_cast<CSAMPLE_GAIN>(pState->m_position) / fade;
            } else if (pState->m_position > pState->m_length - fade) {
                edge = static_cast<CSAMPLE_GAIN>(pState->m_length - pState->m_position) / fade;
            }
            // il brano scompare in modo morbido durante l'attacco della prima ripetizione
            CSAMPLE_GAIN dry = mute ? 0 : 1;
            if (mute && pState->m_repeat == 1 && pState->m_position < fade) {
                dry = 1 - edge;
            }
            for (SINT c = 0; c < channels; ++c) {
                double& low = pState->m_lowpass[c % 2];
                low += lowpass * (pState->m_buffer[pState->m_position + c] * edge - low);
                pOutput[i + c] = static_cast<CSAMPLE>(low) * repeatGain + pInput[i + c] * dry;
            }
        }
        pState->m_position += channels;
    }

    if (enableState == EffectEnableState::Disabling) {
        SampleUtil::linearCrossfadeBuffersOut(pOutput, pInput, samples, channels);
        pState->restart();
    }
}

// ------------------------------------------------------------ Filtro a tempo

namespace {
constexpr double kOpenLow = 20000.0;
constexpr double kClosedLow = 60.0;
constexpr double kOpenHigh = 20.0;
constexpr double kClosedHigh = 9000.0;
} // namespace

TimedFilterState::TimedFilterState(const mixxx::EngineParameters& engineParameters)
        : EffectState(engineParameters),
          m_buffer(engineParameters.samplesPerBuffer()),
          m_pLow(std::make_unique<EngineFilterBiquad1Low>(
                  engineParameters.sampleRate(), kOpenLow, 0.707, true)),
          m_pHigh(std::make_unique<EngineFilterBiquad1High>(
                  engineParameters.sampleRate(), kOpenHigh, 0.707, true)),
          m_progress(0),
          m_gain(1) {
}

QString TimedFilterEffect::getId() {
    return QStringLiteral("org.djing.effects.timedfilter");
}

EffectManifestPointer TimedFilterEffect::getManifest() {
    auto pManifest = manifest(getId(),
            "Filtro a tempo",
            "Il filtro si chiude da solo nel numero di battute scelto. Spegni l'effetto per riaprirlo.");
    parameter(pManifest,
            "beats",
            "Durata",
            "In quante battute si chiude",
            Scaler::Integral,
            Units::Beats,
            1,
            8,
            64);
    parameter(pManifest,
            "amount",
            "Fin dove",
            "Quanto si chiude alla fine",
            Scaler::Linear,
            Units::Unknown,
            0.1,
            0.8,
            1.0)
            ->setDefaultLinkType(EffectManifestParameter::LinkType::Linked);
    pManifest->setMetaknobDefault(0.7 / 0.9);
    parameter(pManifest,
            "resonance",
            "Risonanza",
            "Quanto si sente il fischio del filtro",
            Scaler::Linear,
            Units::Unknown,
            0.707,
            1.2,
            4.0);
    parameter(pManifest,
            "up",
            "Verso l'alto",
            "Spento toglie gli alti, acceso toglie i bassi",
            Scaler::Toggle,
            Units::Unknown,
            0,
            0,
            1);
    parameter(pManifest,
            "mute",
            "Muto alla fine",
            "Quando il filtro è chiuso il brano tace",
            Scaler::Toggle,
            Units::Unknown,
            0,
            0,
            1);
    parameter(pManifest,
            "stop",
            "Ferma il brano",
            "Quando il filtro è chiuso il deck si ferma",
            Scaler::Toggle,
            Units::Unknown,
            0,
            0,
            1);
    return pManifest;
}

void TimedFilterEffect::loadEngineEffectParameters(
        const QMap<QString, EngineEffectParameterPointer>& parameters) {
    m_pBeats = parameters.value(QStringLiteral("beats"));
    m_pAmount = parameters.value(QStringLiteral("amount"));
    m_pResonance = parameters.value(QStringLiteral("resonance"));
    m_pUp = parameters.value(QStringLiteral("up"));
    m_pMuteAtEnd = parameters.value(QStringLiteral("mute"));
}

void TimedFilterEffect::processChannel(TimedFilterState* pState,
        const CSAMPLE* pInput,
        CSAMPLE* pOutput,
        const mixxx::EngineParameters& engineParameters,
        const EffectEnableState enableState,
        const GroupFeatureState& groupFeatures) {
    const SINT samples = engineParameters.samplesPerBuffer();

    if (enableState == EffectEnableState::Enabling) {
        pState->m_progress = 0;
        pState->m_gain = 1;
        pState->m_pLow->pauseFilter();
        pState->m_pHigh->pauseFilter();
    }

    const double duration = std::max(1.0, std::round(m_pBeats->value())) *
            beatFrames(groupFeatures, engineParameters);
    pState->m_progress = std::min(1.0,
            pState->m_progress + engineParameters.framesPerBuffer() / duration);

    const double closing = pState->m_progress * m_pAmount->value();
    const double q = m_pResonance->value();
    if (m_pUp->toBool()) {
        pState->m_pHigh->setFrequencyCorners(engineParameters.sampleRate(),
                kOpenHigh * std::pow(kClosedHigh / kOpenHigh, closing),
                q);
        pState->m_pHigh->process(pInput, pOutput, samples);
        pState->m_pLow->pauseFilter();
    } else {
        pState->m_pLow->setFrequencyCorners(engineParameters.sampleRate(),
                kOpenLow * std::pow(kClosedLow / kOpenLow, closing),
                q);
        pState->m_pLow->process(pInput, pOutput, samples);
        pState->m_pHigh->pauseFilter();
    }

    const CSAMPLE_GAIN gain = m_pMuteAtEnd->toBool() && pState->m_progress >= 1.0 ? 0 : 1;
    if (gain != 1 || pState->m_gain != 1) {
        SampleUtil::applyRampingGain(pOutput, pState->m_gain, gain, samples);
    }
    pState->m_gain = gain;

    if (enableState == EffectEnableState::Disabling) {
        SampleUtil::linearCrossfadeBuffersOut(
                pOutput, pInput, samples, engineParameters.channelCount());
        pState->m_progress = 0;
        pState->m_gain = 1;
    }
}
