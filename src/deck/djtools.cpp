#include "djing/deck/djtools.h"

#include "djing/deck/stemstore.h"
#include "djing/effects/djingbeateffects.h"
#include "djing/effects/djingeffects.h"

#include <QDateTime>
#include <QDir>
#include <QFutureWatcher>
#include <QRegularExpression>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>
#include <functional>

#include "control/controlobject.h"
#include "control/controlpotmeter.h"
#include "control/controlproxy.h"
#include "control/controlpushbutton.h"
#include "effects/backends/effectmanifest.h"
#include "effects/chains/quickeffectchain.h"
#include "effects/effectchain.h"
#include "effects/effectslot.h"
#include "effects/presets/effectchainpreset.h"
#include "effects/presets/effectchainpresetmanager.h"
#include "effects/presets/effectpreset.h"
#include "effects/effectsmanager.h"
#include "mixer/basetrackplayer.h"
#include "mixer/deck.h"
#include "mixer/playermanager.h"
#include "mixer/sampler.h"
#include "moc_djtools.cpp"
#include "track/beats.h"
#include "track/track.h"

namespace {
constexpr int kDecks = 4;
constexpr int kSlices = 8;
constexpr int kSamplers = 8;
constexpr int kPhraseBeats = 16;
// il primo è il filtro da solo; gli altri li crea tools/apply.py
constexpr const char* kFilterEffects[] = {"", "Filtro Eco", "Filtro Riverbero", "Filtro Flanger", "Filtro Crush"};
constexpr int kTickMillis = 10;
constexpr double kNudgeSeconds = 0.01;
constexpr int kNudgeHoldMillis = 350; // tenuto premuto da fermo, poi ripete
constexpr int kNudgeRepeatMillis = 40;
constexpr double kPhraseAhead = 0.08;
constexpr double kMaxClipSeconds = 60;
constexpr double kSpinBackSeconds = 0.9;
constexpr double kBrakeSeconds = 1.2;
constexpr std::array<int, 8> kNotes = {-5, -3, -2, 0, 2, 3, 5, 7};
const QString kGroup = QStringLiteral("[Djing]");

/// Posizione del deck in campioni per canale, o non valida.
mixxx::audio::FramePos position(const QString& group) {
    const double samples = ControlObject::get(ConfigKey(group, QStringLiteral("track_samples")));
    if (samples <= 0) {
        return mixxx::audio::kInvalidFramePos;
    }
    return mixxx::audio::FramePos::fromEngineSamplePos(
            samples * ControlObject::get(ConfigKey(group, QStringLiteral("playposition"))));
}
} // namespace

namespace djing {

const std::vector<DjTools::Option>& DjTools::options() {
    static const std::vector<Option> kOptions = {
            {"auto_bpm", "Quando carico un brano, copia i BPM dell'altro deck se sono vicini"},
            {"auto_key", "Quando carico un brano, accordalo se basta un semitono"},
            {"auto_cue", "Quando carico un brano, passa la cuffia su quel deck"},
            {"auto_fx", "Quando carico un brano, spegni l'effetto di quel deck"},
            {"smart_play", "Quando premo Play, parti a tempo con l'altro deck se i BPM sono uguali"},
            {"fader_start", "Fai partire il deck quando alzo il volume da zero"}};
    return kOptions;
}

DjTools::DjTools(UserSettingsPointer pConfig,
        PlayerManager* pPlayerManager,
        EffectsManager* pEffectsManager,
        QObject* pParent)
        : QObject(pParent),
          m_pConfig(pConfig),
          m_pPlayerManager(pPlayerManager),
          m_pEffectsManager(pEffectsManager),
          m_pResonanceOn(std::make_unique<ControlPushButton>(
                  ConfigKey(kGroup, QStringLiteral("filter_resonance_on")), true)),
          m_pResonance(std::make_unique<ControlPotmeter>(
                  ConfigKey(kGroup, QStringLiteral("filter_resonance")), 0, 1, false, true, false, true, 0.4)) {
    m_pResonanceOn->setButtonMode(mixxx::control::ButtonMode::Toggle);
    const auto resonance = [this] {
        for (const auto& pDeck : m_decks) {
            applyResonance(*pDeck);
        }
    };
    connect(m_pResonanceOn.get(), &ControlObject::valueChanged, this, resonance);
    connect(m_pResonance.get(), &ControlObject::valueChanged, this, resonance);
    for (int i = 0; i < kDecks; ++i) {
        auto pDeck = std::make_unique<Deck>();
        Deck& deck = *pDeck;
        deck.number = i + 1;
        deck.group = QStringLiteral("[Channel%1]").arg(i + 1);
        deck.pSlice = std::make_unique<ControlObject>(
                ConfigKey(deck.group, QStringLiteral("slice_now")));
        deck.pSlice->setReadOnly();
        for (int pad = 0; pad < kSlices; ++pad) {
            button(deck, QStringLiteral("slice_%1").arg(pad + 1), [this, &deck, pad](bool pressed) {
                slice(deck, pad, pressed);
            });
            button(deck, QStringLiteral("note_%1").arg(pad + 1), [this, &deck, pad](bool pressed) {
                if (pressed) {
                    playNote(deck, kNotes[pad]);
                }
            });
        }
        button(deck, QStringLiteral("nudge_back"), [this, &deck](bool pressed) {
            nudge(deck, -1, pressed);
        });
        button(deck, QStringLiteral("nudge_forward"), [this, &deck](bool pressed) {
            nudge(deck, 1, pressed);
        });
        button(deck, QStringLiteral("spinback"), [this, &deck](bool pressed) {
            if (pressed) {
                startSpin(deck, Spin::Back, kSpinBackSeconds, 10);
            }
        });
        button(deck, QStringLiteral("brake"), [this, &deck](bool pressed) {
            if (pressed) {
                startSpin(deck, Spin::Brake, kBrakeSeconds, 1);
            }
        });
        button(deck, QStringLiteral("capture"), [this, &deck](bool pressed) {
            if (pressed) {
                capture(deck);
            }
        });
        deck.pPhrase = std::make_unique<ControlPushButton>(
                ConfigKey(deck.group, QStringLiteral("play_on_phrase")));
        deck.pPhrase->setButtonMode(mixxx::control::ButtonMode::Toggle);
        button(deck, QStringLiteral("phrase_toggle"), [&deck](bool pressed) {
            if (!pressed) { // al rilascio: il tasto Play sparisce appena agisce
                deck.pPhrase->set(deck.pPhrase->toBool() ? 0 : 1);
            }
        });

        deck.pEffectFull = std::make_unique<ControlObject>(
                ConfigKey(kGroup, QStringLiteral("fx_full%1").arg(i + 1)));
        deck.pEffectFull->setReadOnly();

        // la manopola Filtro cambia effetto a ogni tocco: filtro da solo, o insieme a un altro
        deck.pFilterEffect = std::make_unique<ControlPushButton>(
                ConfigKey(deck.group, QStringLiteral("filter_fx")));
        deck.pFilterEffect->setBehavior(mixxx::control::ButtonMode::Toggle, static_cast<int>(std::size(kFilterEffects)));
        connect(deck.pFilterEffect.get(), &ControlObject::valueChanged, this, [this, &deck](double index) {
            loadFilterEffect(deck, static_cast<int>(index));
        });

        // 3 manopole dell'equalizzatore: voce, strumenti, ritmo. Al centro = originale
        deck.pStemEq = std::make_unique<ControlPushButton>(
                ConfigKey(deck.group, QStringLiteral("stem_eq")));
        deck.pStemEq->setButtonMode(mixxx::control::ButtonMode::Toggle);
        connect(deck.pStemEq.get(), &ControlObject::valueChanged, this, [this, &deck](double on) {
            if (on <= 0) {
                for (const auto& pKnob : deck.stemKnobs) {
                    pKnob->set(1);
                }
            }
            applyStemEq(deck);
        });
        const char* const names[3] = {"stem_vocal", "stem_music", "stem_beat"};
        for (int k = 0; k < 3; ++k) {
            deck.stemKnobs[k] = std::make_unique<ControlPotmeter>(
                    ConfigKey(deck.group, QString::fromLatin1(names[k])), 0, 2, false, true, false, false, 1.0);
            deck.stemKnobs[k]->set(1);
            connect(deck.stemKnobs[k].get(), &ControlObject::valueChanged, this, [this, &deck](double) {
                applyStemEq(deck);
            });
        }
        m_decks.push_back(std::move(pDeck));
    }
    for (int sampler = 1; sampler <= kSamplers; ++sampler) {
        auto pPad = std::make_unique<ControlPushButton>(
                ConfigKey(kGroup, QStringLiteral("sample_%1").arg(sampler)));
        connect(pPad.get(), &ControlObject::valueChanged, this, [this, sampler](double v) {
            if (v > 0) {
                playSample(sampler);
            }
        });
        m_samplePads.push_back(std::move(pPad));
        auto pChange = std::make_unique<ControlPushButton>(
                ConfigKey(kGroup, QStringLiteral("sample_%1_change").arg(sampler)));
        connect(pChange.get(), &ControlObject::valueChanged, this, [this, sampler](double v) {
            if (v > 0) {
                changeSample(sampler);
            }
        });
        m_samplePads.push_back(std::move(pChange));
    }
    connect(m_pPlayerManager, &PlayerManager::numberOfDecksChanged, this, [this] { addDecks(); });
    addDecks();

    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        for (const auto& pDeck : m_decks) {
            if (pDeck->pPlayer) {
                updateSpin(*pDeck);
                if (pDeck->nudgeStep != 0 && pDeck->nudgeTime.elapsed() >= pDeck->nudgeWait) {
                    pDeck->nudgeWait = kNudgeRepeatMillis;
                    pDeck->nudgeTime.start();
                    moveBy(*pDeck, pDeck->nudgeStep * kNudgeSeconds);
                }
                updateEffect(*pDeck);
                updatePhrase(*pDeck);
                updateSlice(*pDeck);
                if (pDeck->pStemEq->toBool() && value(*pDeck, "stems_state") != 3) {
                    pDeck->pStemEq->set(0); // senza stem le manopole tornano all'equalizzatore
                    for (const auto& pKnob : pDeck->stemKnobs) {
                        pKnob->set(1);
                    }
                }
            }
        }
    });
    m_timer.start(kTickMillis);
}

DjTools::~DjTools() = default;

/// Sposta un poco il brano: se suona rallenta o accelera finché si tiene premuto,
/// se è fermo va di 10 millesimi per volta.
void DjTools::nudge(Deck& deck, int direction, bool pressed) {
    if (!deck.pPlayer) {
        return;
    }
    deck.nudgeStep = 0;
    const char* const bend = direction > 0 ? "rate_temp_up" : "rate_temp_down";
    if (!pressed) {
        set(deck, bend, 0);
    } else if (value(deck, "play") > 0) {
        set(deck, bend, 1);
    } else {
        deck.nudgeStep = direction;
        deck.nudgeWait = kNudgeHoldMillis;
        deck.nudgeTime.start();
        moveBy(deck, direction * kNudgeSeconds);
    }
}

void DjTools::moveBy(Deck& deck, double seconds) {
    const double samples = value(deck, "track_samples");
    const double rate = value(deck, "track_samplerate");
    const auto now = position(deck.group);
    if (samples <= 0 || rate <= 0 || !now.isValid() || value(deck, "play") > 0) {
        deck.nudgeStep = 0;
        return;
    }
    set(deck, "playposition", std::clamp((now + seconds * rate).toEngineSamplePos() / samples, 0.0, 1.0));
}

ControlPushButton* DjTools::button(
        Deck& deck, const QString& name, std::function<void(bool)> action) {
    auto pButton = std::make_unique<ControlPushButton>(ConfigKey(deck.group, name));
    connect(pButton.get(), &ControlObject::valueChanged, this, [action](double v) {
        action(v > 0);
    });
    deck.buttons.push_back(std::move(pButton));
    return deck.buttons.back().get();
}

void DjTools::addDecks() {
    for (int i = 0; i < std::min(kDecks, m_pPlayerManager->numberOfDecks()); ++i) {
        Deck& deck = *m_decks[i];
        if (deck.pPlayer) {
            continue;
        }
        deck.pPlayer = m_pPlayerManager->getDeck(i);
        deck.pPlay = std::make_unique<ControlProxy>(deck.group, QStringLiteral("play"), this);
        deck.pPlay->connectValueChanged(this, [this, &deck](double v) {
            playChanged(deck, v > 0);
        });
        deck.pVolume = std::make_unique<ControlProxy>(deck.group, QStringLiteral("volume"), this);
        deck.lastVolume = deck.pVolume->get();
        deck.pVolume->connectValueChanged(this, [this, &deck](double v) {
            volumeChanged(deck, v);
        });
        connect(
                deck.pPlayer,
                &BaseTrackPlayer::newTrackLoaded,
                this,
                [this, &deck] { trackLoaded(deck); },
                Qt::QueuedConnection);
    }
}

double DjTools::value(const Deck& deck, const char* name) const {
    return ControlObject::get(ConfigKey(deck.group, QString::fromLatin1(name)));
}

void DjTools::set(const Deck& deck, const char* name, double v) const {
    ControlObject::set(ConfigKey(deck.group, QString::fromLatin1(name)), v);
}

void DjTools::trigger(const Deck& deck, const char* name) const {
    set(deck, name, 1);
    set(deck, name, 0);
}

bool DjTools::option(const char* key) const {
    return m_pConfig->getValue(ConfigKey(kGroup, QString::fromLatin1(key)), false);
}

const DjTools::Deck* DjTools::playingOther(const Deck& deck) const {
    for (const auto& pOther : m_decks) {
        if (pOther.get() != &deck && pOther->pPlayer && pOther->pPlay->toBool() &&
                value(*pOther, "bpm") > 0) {
            return pOther.get();
        }
    }
    return nullptr;
}

// ------------------------------------------------------------------- slicer

void DjTools::slice(Deck& deck, int pad, bool pressed) {
    if (!deck.pPlayer) {
        return;
    }
    if (!pressed) {
        if (deck.slicePad != pad) {
            return; // nel frattempo è stato premuto un altro pad
        }
        deck.slicePad = -1;
        if (value(deck, "loop_enabled") > 0) {
            trigger(deck, "reloop_toggle");
        }
        set(deck, "slip_enabled", 0); // torna dove sarebbe arrivato il brano
        return;
    }
    const TrackPointer pTrack = deck.pPlayer->getLoadedTrack();
    const mixxx::BeatsPointer pBeats = pTrack ? pTrack->getBeats() : nullptr;
    const auto now = position(deck.group);
    if (!pBeats || !now.isValid()) {
        return;
    }
    // la finestra segue il brano: 8 battute per volta, contate dall'inizio della griglia.
    // Durante una fetta il brano "vero" va avanti in slip, quindi si riparte dalla fetta attuale.
    const auto beat = pBeats->findPrevBeat(now);
    if (!beat.isValid()) {
        return;
    }
    const int count = beat >= pBeats->firstBeat()
            ? std::max(0, pBeats->numBeatsInRange(pBeats->firstBeat(), beat) - 1)
            : 0;
    const int current = count % kSlices;
    const auto start = pBeats->findNBeatsFromPosition(beat, pad - current);
    const auto end = pBeats->findNBeatsFromPosition(start, 1);
    if (!start.isValid() || !end.isValid() || start < mixxx::audio::kStartFramePos) {
        return;
    }
    const double samples = value(deck, "track_samples");
    if (end.toEngineSamplePos() > samples) {
        return;
    }
    deck.slicePad = pad;
    set(deck, "slip_enabled", 1);
    if (value(deck, "loop_enabled") > 0) {
        trigger(deck, "reloop_toggle");
    }
    // stessa posizione dentro la battuta: il ritmo non si sposta
    const double inside = now - beat;
    set(deck, "loop_start_position", start.toEngineSamplePos());
    set(deck, "loop_end_position", end.toEngineSamplePos());
    set(deck, "playposition", (start + inside).toEngineSamplePos() / samples);
    QTimer::singleShot(30, this, [this, &deck, pad] {
        if (deck.slicePad == pad && value(deck, "loop_enabled") <= 0) {
            trigger(deck, "reloop_toggle");
        }
    });
}

void DjTools::updateSlice(Deck& deck) {
    int now = 0;
    const TrackPointer pTrack = deck.pPlayer->getLoadedTrack();
    const mixxx::BeatsPointer pBeats = pTrack ? pTrack->getBeats() : nullptr;
    if (pBeats && deck.pPlay->toBool()) {
        const auto beat = pBeats->findPrevBeat(position(deck.group));
        if (beat.isValid() && beat >= pBeats->firstBeat()) {
            now = std::max(0, pBeats->numBeatsInRange(pBeats->firstBeat(), beat) - 1) % kSlices + 1;
        }
    }
    if (static_cast<int>(deck.pSlice->get()) != now) {
        deck.pSlice->forceSet(now);
    }
}

// ---------------------------------------------------------- note, giro, freno

void DjTools::playNote(Deck& deck, int semitones) {
    if (!deck.pPlayer || !deck.pPlayer->getLoadedTrack()) {
        return;
    }
    set(deck, "pitch_adjust", semitones);
    trigger(deck, value(deck, "hotcue_1_status") > 0 ? "hotcue_1_gotoandplay" : "cue_gotoandplay");
}

void DjTools::startSpin(Deck& deck, Spin spin, double seconds, double strength) {
    if (!deck.pPlayer || !deck.pPlay->toBool() || deck.spin != Spin::None) {
        return;
    }
    deck.spin = spin;
    deck.spinSeconds = std::max(0.1, seconds);
    deck.spinCurve = spin == Spin::Brake ? strength : 1.7;
    deck.spinFrom = spin == Spin::Back ? -strength : value(deck, "rate_ratio");
    deck.spinTime.start();
    set(deck, "scratch2", deck.spinFrom);
    set(deck, "scratch2_enable", 1);
}

void DjTools::stopSpin(Deck& deck, bool stopTrack) {
    deck.spin = Spin::None;
    if (stopTrack) {
        set(deck, "scratch2", 0);
        deck.pPlay->set(0);
    }
    set(deck, "scratch2_enable", 0);
}

void DjTools::updateSpin(Deck& deck) {
    if (deck.spin == Spin::None) {
        return;
    }
    const double done = deck.spinTime.nsecsElapsed() / 1e9 / deck.spinSeconds;
    if (!deck.pPlay->toBool()) {
        stopSpin(deck, true);
    } else if (done >= 1) {
        stopSpin(deck, true);
    } else if (deck.spin == Spin::Back) {
        set(deck, "scratch2", deck.spinFrom * std::pow(1 - done, deck.spinCurve));
    } else {
        set(deck, "scratch2", deck.spinFrom * (1 - std::pow(done, deck.spinCurve)));
    }
}

// ------------------------------------------------------- effetto di ogni deck

double DjTools::effectValue(const Deck& deck, const char* name) const {
    return ControlObject::get(ConfigKey(
            QStringLiteral("[EffectRack1_EffectUnit%1_Effect1]").arg(deck.number), QString::fromLatin1(name)));
}

void DjTools::setEffect(Deck& deck, bool on) {
    ControlObject::set(ConfigKey(QStringLiteral("[EffectRack1_EffectUnit%1]").arg(deck.number),
                               QStringLiteral("group_%1_enable").arg(deck.group)),
            on ? 1 : 0);
    deck.effectOn = on;
}

void DjTools::loadFilterEffect(Deck& deck, int index) {
    const auto pChain = m_pEffectsManager->getQuickEffectChain(deck.group);
    if (!pChain || index < 0 || index >= static_cast<int>(std::size(kFilterEffects))) {
        return;
    }
    const QString name = QString::fromLatin1(kFilterEffects[index]);
    const auto presets = m_pEffectsManager->getChainPresetManager()->getQuickEffectPresetsSorted();
    for (const auto& pPreset : presets) {
        const auto effects = pPreset->effectPresets();
        const bool plainFilter = index == 0 && effects.size() > 0 && effects.first() &&
                effects.first()->id() == QLatin1String("org.mixxx.effects.filter") &&
                std::none_of(effects.begin() + 1, effects.end(), [](const auto& pEffect) {
                    return pEffect && !pEffect->isEmpty();
                });
        if (plainFilter || pPreset->name() == name) {
            // il giro della manopola resta dov'è
            const ConfigKey super(QStringLiteral("[QuickEffectRack1_%1]").arg(deck.group), QStringLiteral("super1"));
            const double position = ControlObject::get(super);
            pChain->loadChainPreset(pPreset);
            ControlObject::set(super, position);
            return;
        }
    }
}

void DjTools::applyResonance(Deck& deck) {
    const ConfigKey key(QStringLiteral("[QuickEffectRack1_%1_Effect1]").arg(deck.group),
            QStringLiteral("parameter2"));
    const double amount = m_pResonanceOn->toBool() ? m_pResonance->get() : 0;
    double want = 0;
    if (deck.filterId == QLatin1String("org.mixxx.effects.filter")) {
        constexpr double kFlat = 0.707106781; // nessun fischio
        constexpr double kMost = 4;
        want = kFlat * std::pow(kMost / kFlat, amount);
    } else if (deck.filterId == QLatin1String("org.mixxx.effects.moogladder4filter")) {
        want = 3.2 * amount; // a 4 suona da solo
    } else {
        return;
    }
    if (std::abs(ControlObject::get(key) - want) > 0.001) {
        ControlObject::set(key, want);
    }
}

void DjTools::updateEffect(Deck& deck) {
    const auto pFilterChain = m_pEffectsManager->getQuickEffectChain(deck.group);
    const auto pFilterSlot = pFilterChain ? pFilterChain->getEffectSlot(0) : nullptr;
    const auto pFilter = pFilterSlot ? pFilterSlot->getManifest() : nullptr;
    // all'avvio Mixxx rimette i valori salvati dopo aver caricato l'effetto: si controlla sempre
    deck.filterId = pFilter ? pFilter->id() : QString();
    if (pFilterChain) {
        const QString preset = pFilterChain->presetName();
        const auto* const pFound = std::find_if(std::begin(kFilterEffects) + 1, std::end(kFilterEffects), [&preset](const char* name) {
            return preset == QLatin1String(name);
        });
        const int index = pFound == std::end(kFilterEffects) ? 0 : static_cast<int>(pFound - std::begin(kFilterEffects));
        if (static_cast<int>(deck.pFilterEffect->get()) != index) {
            deck.pFilterEffect->set(index);
        }
    }
    applyResonance(deck);

    const auto pChain = m_pEffectsManager->getStandardEffectChain(deck.number - 1);
    const auto pSlot = pChain ? pChain->getEffectSlot(0) : nullptr;
    const auto pManifest = pSlot ? pSlot->getManifest() : nullptr;
    const QString id = pManifest ? pManifest->id() : QString();
    if (id != deck.effectId) {
        deck.effectId = id;
        deck.pEffectFull->forceSet(!id.isEmpty() && replacesTrack(id) ? 1 : 0);
        if (deck.effectOn && isDeckAction(id)) {
            setEffect(deck, false); // scorrendo l'elenco non deve partire un freno da solo
        }
        if (deck.spin != Spin::None) {
            stopSpin(deck, false);
        }
        deck.effectBeats = 0;
    }
    const bool on = ControlObject::toBool(
            ConfigKey(QStringLiteral("[EffectRack1_EffectUnit%1]").arg(deck.number),
                    QStringLiteral("group_%1_enable").arg(deck.group)));
    const bool started = on && !deck.effectOn;
    const bool ended = !on && deck.effectOn;
    deck.effectOn = on;
    const double bpm = value(deck, "bpm");
    const double beatSeconds = bpm > 0 ? 60 / bpm : 0.5;
    const double passed = deck.effectTime.isValid() ? deck.effectTime.restart() / 1000.0 : 0;
    if (!deck.effectTime.isValid()) {
        deck.effectTime.start();
    }

    if (isDeckAction(id)) {
        if (started) {
            startSpin(deck,
                    id == BrakeEffect::getId() ? Spin::Brake : Spin::Back,
                    effectValue(deck, "parameter1") * beatSeconds,
                    effectValue(deck, "parameter2"));
        } else if (ended && deck.spin != Spin::None) {
            stopSpin(deck, false); // spento a metà: il brano riprende
        }
        if (on && deck.spin == Spin::None) {
            setEffect(deck, false);
        }
        return;
    }

    if (!on || !deck.pPlay->toBool()) {
        if (on && deck.effectBeats < 0) {
            setEffect(deck, false); // il brano si è fermato alla fine dell'effetto
        }
        deck.effectBeats = 0;
        return;
    }
    deck.effectBeats = started ? 0 : deck.effectBeats + passed / beatSeconds;
    double length = 0;
    if (id == EchoOutEffect::getId()) {
        if (effectValue(deck, "button_parameter1") > 0 && effectValue(deck, "button_parameter2") > 0) {
            const double beats = std::max(0.25, std::round(effectValue(deck, "parameter1") * 4) / 4);
            length = beats * (std::round(effectValue(deck, "parameter2")) + 1);
        }
    } else if (id == TimedFilterEffect::getId() && effectValue(deck, "button_parameter3") > 0) {
        length = std::round(effectValue(deck, "parameter1"));
    }
    if (length > 0 && deck.effectBeats >= length + 0.1) {
        deck.effectBeats = -1;
        deck.pPlay->set(0);
    }
}

// -------------------------------------------------------- partenza sulla frase

void DjTools::updatePhrase(Deck& deck) {
    if (!deck.pPhrase->toBool()) {
        return;
    }
    if (deck.pPlay->toBool() || !deck.pPlayer->getLoadedTrack()) {
        deck.pPhrase->set(0);
        return;
    }
    const Deck* pOther = playingOther(deck);
    const TrackPointer pTrack = pOther ? pOther->pPlayer->getLoadedTrack() : nullptr;
    const mixxx::BeatsPointer pBeats = pTrack ? pTrack->getBeats() : nullptr;
    const auto now = pOther ? position(pOther->group) : mixxx::audio::kInvalidFramePos;
    if (!pBeats || !now.isValid()) {
        deck.pPhrase->set(0); // niente da aspettare: parte subito
        deck.pPlay->set(1);
        return;
    }
    const auto next = pBeats->findNextBeat(now);
    const auto first = pBeats->firstBeat();
    if (!next.isValid()) {
        return;
    }
    const int index = next > first ? pBeats->numBeatsInRange(first, next) - 1 : 0;
    if (index % kPhraseBeats != 0) {
        return;
    }
    const double speed = value(*pOther, "rate_ratio") * value(*pOther, "track_samplerate");
    const double seconds = speed > 0 ? (next - now) / speed : 0;
    if (seconds > kPhraseAhead || deck.phraseSoon) {
        return; // la posizione arriva a scatti di un blocco audio: ci si prepara un po' prima
    }
    deck.phraseSoon = true;
    QTimer::singleShot(static_cast<int>(seconds * 1000), Qt::PreciseTimer, this, [this, &deck] {
        deck.phraseSoon = false;
        if (deck.pPhrase->toBool()) {
            deck.pPhrase->set(0);
            deck.pPlay->set(1);
            trigger(deck, "beatsync_phase");
        }
    });
}

// -------------------------------------------------------------- stem con l'EQ

void DjTools::applyStemEq(Deck& deck) {
    const auto gain = [&deck](int knob) {
        return std::min(1.0, deck.stemKnobs[knob]->get());
    };
    const std::array<double, 4> volumes = {gain(2), gain(2), gain(1), gain(0)};
    for (int stem = 0; stem < 4; ++stem) {
        const ConfigKey key(QStringLiteral("[Channel%1_Stem%2]").arg(deck.number).arg(stem + 1),
                QStringLiteral("volume"));
        if (ControlObject::exists(key)) {
            ControlObject::set(key, volumes[stem]);
        }
    }
}

// ---------------------------------------------------------------- campioni

void DjTools::playSample(int sampler) {
    const QString group = QStringLiteral("[Sampler%1]").arg(sampler);
    const auto key = [&group](const char* name) {
        return ConfigKey(group, QString::fromLatin1(name));
    };
    // un campione che gira in loop si ferma con un secondo tocco, gli altri ripartono
    if (ControlObject::toBool(key("play")) && ControlObject::toBool(key("repeat"))) {
        ControlObject::set(key("play"), 0);
        return;
    }
    ControlObject::set(key("cue_gotoandplay"), 1);
    ControlObject::set(key("cue_gotoandplay"), 0);
}

void DjTools::changeSample(int sampler) {
    const QString group = QStringLiteral("[Sampler%1]").arg(sampler);
    const bool full = ControlObject::toBool(ConfigKey(group, QStringLiteral("track_loaded")));
    if (full) {
        ControlObject::set(ConfigKey(group, QStringLiteral("play")), 0);
        ControlObject::set(ConfigKey(group, QStringLiteral("repeat")), 0);
    }
    const ConfigKey action(group, full ? QStringLiteral("eject") : QStringLiteral("LoadSelectedTrack"));
    ControlObject::set(action, 1);
    ControlObject::set(action, 0);
}

void DjTools::capture(Deck& deck) {
    const TrackPointer pTrack = deck.pPlayer ? deck.pPlayer->getLoadedTrack() : TrackPointer();
    if (!pTrack) {
        return;
    }
    int sampler = 0;
    for (int i = 1; i <= kSamplers && sampler == 0; ++i) {
        if (!ControlObject::toBool(ConfigKey(
                    QStringLiteral("[Sampler%1]").arg(i), QStringLiteral("track_loaded")))) {
            sampler = i;
        }
    }
    if (sampler == 0) {
        return; // tutti pieni: non si cancella niente di nascosto
    }
    // il loop acceso, altrimenti le ultime battute (quante dice la misura del loop)
    double start = value(deck, "loop_start_position") / 2;
    double end = value(deck, "loop_end_position") / 2;
    if (value(deck, "loop_enabled") <= 0) {
        const mixxx::BeatsPointer pBeats = pTrack->getBeats();
        const auto now = position(deck.group);
        if (!pBeats || !now.isValid()) {
            return;
        }
        const auto last = pBeats->findPrevBeat(now);
        const int beats = std::max(1, static_cast<int>(std::lround(value(deck, "beatloop_size"))));
        const auto first = last.isValid() ? pBeats->findNBeatsFromPosition(last, -beats)
                                          : mixxx::audio::kInvalidFramePos;
        if (!first.isValid() || first < mixxx::audio::kStartFramePos) {
            return;
        }
        start = first.value();
        end = last.value();
    }
    const double seconds = (end - start) / std::max(1.0, value(deck, "track_samplerate"));
    if (seconds <= 0.02 || seconds > kMaxClipSeconds) {
        return;
    }
    QDir folder(m_pConfig->getSettingsPath());
    folder.mkpath(QStringLiteral("djing-campioni"));
    QString title = pTrack->getTitle();
    static const QRegularExpression kUnsafe(QStringLiteral("[^\\w \\-]"),
            QRegularExpression::UseUnicodePropertiesOption);
    title.remove(kUnsafe);
    const QString file = folder.filePath(QStringLiteral("djing-campioni/%1 %2.wav")
                    .arg(title.trimmed().left(40),
                            QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd HHmmss"))));
    const double rate = value(deck, "rate_ratio");
    const QString group = QStringLiteral("[Sampler%1]").arg(sampler);
    auto* pWatcher = new QFutureWatcher<bool>(this);
    connect(pWatcher, &QFutureWatcher<bool>::finished, this, [this, pWatcher, file, sampler, group, rate] {
        const bool ok = pWatcher->result();
        pWatcher->deleteLater();
        Sampler* pSampler = m_pPlayerManager->getSampler(sampler - 1);
        if (!ok || !pSampler) {
            return;
        }
        connect(
                pSampler,
                &BaseTrackPlayer::newTrackLoaded,
                this,
                [group, rate] {
                    ControlObject::set(ConfigKey(group, QStringLiteral("repeat")), 1);
                    ControlObject::set(ConfigKey(group, QStringLiteral("rate_ratio")), rate);
                },
                static_cast<Qt::ConnectionType>(Qt::QueuedConnection | Qt::SingleShotConnection));
        m_pPlayerManager->slotLoadLocationToPlayer(file, group, false);
    });
    pWatcher->setFuture(QtConcurrent::run(stems::saveClip,
            pTrack,
            static_cast<SINT>(std::lround(start)),
            static_cast<SINT>(std::lround(end)),
            file));
}

// --------------------------------------------------------------- automatismi

void DjTools::trackLoaded(Deck& deck) {
    if (deck.spin != Spin::None) {
        stopSpin(deck, false);
    }
    deck.slicePad = -1;
    applyStemEq(deck);
    if (deck.pPlay->toBool()) {
        return; // stesso brano ricaricato con gli stem, o brano già partito
    }
    if (option("auto_fx")) {
        setEffect(deck, false);
    }
    if (option("auto_cue")) {
        for (const auto& pOther : m_decks) {
            if (pOther->pPlayer) {
                set(*pOther, "pfl", pOther.get() == &deck ? 1 : 0);
            }
        }
    }
    const Deck* pOther = playingOther(deck);
    if (!pOther) {
        return;
    }
    const double mine = value(deck, "file_bpm");
    const double other = value(*pOther, "bpm");
    if (option("auto_bpm") && mine > 0 && std::abs(mine / other - 1) < 0.1) {
        trigger(deck, "beatsync_tempo");
    }
    if (option("auto_key")) {
        const double before = value(deck, "pitch_adjust");
        trigger(deck, "sync_key");
        if (std::abs(value(deck, "pitch_adjust") - before) > 1.05) {
            set(deck, "pitch_adjust", before);
        }
    }
}

void DjTools::playChanged(Deck& deck, bool play) {
    if (!play || !option("smart_play")) {
        return;
    }
    const Deck* pOther = playingOther(deck);
    if (pOther && std::abs(value(deck, "bpm") - value(*pOther, "bpm")) < 0.05) {
        trigger(deck, "beatsync_phase");
    }
}

void DjTools::volumeChanged(Deck& deck, double volume) {
    const double last = deck.lastVolume;
    deck.lastVolume = volume;
    if (last <= 0.01 && volume > 0.01 && option("fader_start") && !deck.pPlay->toBool() &&
            deck.pPlayer->getLoadedTrack()) {
        deck.pPlay->set(1);
    }
}

} // namespace djing
