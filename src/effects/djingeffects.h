#pragma once

// Effetti a tempo di Djing. Licenza: GPL-2.0-or-later

#include <QMap>
#include <memory>

#include "effects/backends/effectprocessor.h"
#include "engine/filters/enginefilterbiquad1.h"
#include "util/samplebuffer.h"

/// Cattura un pezzo del brano (in battute) e lo ripete sfumando.
/// Con "Muto" il brano tace appena partono le ripetizioni.
class EchoOutState final : public EffectState {
  public:
    explicit EchoOutState(const mixxx::EngineParameters& engineParameters);
    void restart();

    static constexpr int kMaxSeconds = 9;

    mixxx::SampleBuffer m_buffer;
    SINT m_length;   // campioni catturati per ripetizione (0 = da decidere)
    SINT m_position; // posizione nella cattura o nella ripetizione
    int m_repeat;    // 0 = sta catturando, poi numero della ripetizione
    double m_lowpass[2];
};

class EchoOutEffect final : public EffectProcessorImpl<EchoOutState> {
  public:
    static QString getId();
    static EffectManifestPointer getManifest();
    void loadEngineEffectParameters(
            const QMap<QString, EngineEffectParameterPointer>& parameters) override;
    void processChannel(EchoOutState* pState,
            const CSAMPLE* pInput,
            CSAMPLE* pOutput,
            const mixxx::EngineParameters& engineParameters,
            const EffectEnableState enableState,
            const GroupFeatureState& groupFeatures) override;

  private:
    EngineEffectParameterPointer m_pBeats;
    EngineEffectParameterPointer m_pRepeats;
    EngineEffectParameterPointer m_pFilter;
    EngineEffectParameterPointer m_pVolume;
    EngineEffectParameterPointer m_pMute;
};

/// Filtro che si chiude da solo in un numero di battute.
class TimedFilterState final : public EffectState {
  public:
    explicit TimedFilterState(const mixxx::EngineParameters& engineParameters);

    mixxx::SampleBuffer m_buffer;
    std::unique_ptr<EngineFilterBiquad1Low> m_pLow;
    std::unique_ptr<EngineFilterBiquad1High> m_pHigh;
    double m_progress; // 0 = aperto, 1 = chiuso
    CSAMPLE_GAIN m_gain;
};

class TimedFilterEffect final : public EffectProcessorImpl<TimedFilterState> {
  public:
    static QString getId();
    static EffectManifestPointer getManifest();
    void loadEngineEffectParameters(
            const QMap<QString, EngineEffectParameterPointer>& parameters) override;
    void processChannel(TimedFilterState* pState,
            const CSAMPLE* pInput,
            CSAMPLE* pOutput,
            const mixxx::EngineParameters& engineParameters,
            const EffectEnableState enableState,
            const GroupFeatureState& groupFeatures) override;

  private:
    EngineEffectParameterPointer m_pBeats;
    EngineEffectParameterPointer m_pAmount;
    EngineEffectParameterPointer m_pResonance;
    EngineEffectParameterPointer m_pUp;
    EngineEffectParameterPointer m_pMuteAtEnd;
};
