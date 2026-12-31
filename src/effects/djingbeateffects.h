#pragma once

// Altri effetti a tempo di Djing: Griglia, Pompa, Salita. Freno e Giro indietro qui hanno
// solo le regolazioni: muovono il deck vero (vedi deck/djtools), che alla fine si ferma.
// Licenza: GPL-2.0-or-later

#include <QMap>
#include <array>
#include <cstdint>

#include "effects/backends/effectprocessor.h"

/// Stato comune: dove siamo nelle battute, e quanto tempo è passato dall'accensione.
class BeatEffectState final : public EffectState {
  public:
    explicit BeatEffectState(const mixxx::EngineParameters& engineParameters);
    void restart();
    /// Rumore bianco fra -1 e 1, senza chiamate di sistema nel thread audio.
    float noise();

    double m_beat = 0; // battute dall'accensione, agganciate alla griglia del brano
    double m_time = 0; // battute dall'accensione, da zero
    double m_gain = 1;
    std::array<std::array<double, 2>, 4> m_filter{};

  private:
    std::uint32_t m_random = 0x1234567;
};

namespace djing {
/// Vero se l'effetto prende il posto del brano: niente suono pulito sotto.
bool replacesTrack(const QString& effectId);
/// Vero se l'effetto lo esegue il deck e l'audio passa com'è.
bool isDeckAction(const QString& effectId);
/// Volume di Echo e Riverbero da soli, pari a quello del brano.
float soloGain(const QString& effectId);
/// Accesi, gli effetti di Mixxx devono sentirsi subito: la manopola non parte da zero.
void tune(const EffectManifestPointer& pManifest);
} // namespace djing

class BeatEffect : public EffectProcessorImpl<BeatEffectState> {
  public:
    void loadEngineEffectParameters(
            const QMap<QString, EngineEffectParameterPointer>& parameters) override {
        m_parameters = parameters;
        m_pFirst = parameters.value(QStringLiteral("p1"));
        m_pSecond = parameters.value(QStringLiteral("p2"));
        m_pThird = parameters.value(QStringLiteral("p3"));
        m_pSwitch = parameters.value(QStringLiteral("s1"));
    }
    void processChannel(BeatEffectState* pState,
            const CSAMPLE* pInput,
            CSAMPLE* pOutput,
            const mixxx::EngineParameters& engineParameters,
            const EffectEnableState enableState,
            const GroupFeatureState& groupFeatures) final;

  protected:
    struct Block {
        SINT frames;
        SINT channels;
        double sampleRate;
        double beatStep; // battute per campione
    };
    virtual void render(BeatEffectState* pState,
            const CSAMPLE* pInput,
            CSAMPLE* pOutput,
            const Block& block) = 0;

    QMap<QString, EngineEffectParameterPointer> m_parameters;
    EngineEffectParameterPointer m_pFirst;
    EngineEffectParameterPointer m_pSecond;
    EngineEffectParameterPointer m_pThird;
    EngineEffectParameterPointer m_pSwitch;
};

#define DJING_BEAT_EFFECT(Name)                                                                  \
    class Name final : public BeatEffect {                                                       \
      public:                                                                                    \
        static QString getId();                                                                  \
        static EffectManifestPointer getManifest();                                              \
                                                                                                 \
      private:                                                                                   \
        void render(BeatEffectState*, const CSAMPLE*, CSAMPLE*, const Block&) override;          \
    }

DJING_BEAT_EFFECT(BrakeEffect);
DJING_BEAT_EFFECT(BackspinEffect);
DJING_BEAT_EFFECT(BeatGridEffect);
DJING_BEAT_EFFECT(PumpEffect);
DJING_BEAT_EFFECT(RiserEffect);

#undef DJING_BEAT_EFFECT
