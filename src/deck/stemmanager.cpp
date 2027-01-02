#include "djing/deck/stemmanager.h"

#include <QCoreApplication>
#include <QDir>
#include <QFutureWatcher>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QProcess>
#include <QStorageInfo>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>

#include "control/controlobject.h"
#include "control/controlpotmeter.h"
#include "control/controlproxy.h"
#include "control/controlpushbutton.h"
#include "mixer/basetrackplayer.h"
#include "mixer/deck.h"
#include "mixer/playermanager.h"
#include "sources/audiosourcestereoproxy.h"
#include "sources/soundsourceproxy.h"
#include "track/track.h"
#include "moc_stemmanager.cpp"
#include "util/logger.h"

namespace {

const mixxx::Logger kLogger("DjingStem");
constexpr int kDecks = 4;
constexpr double kMaxMinutes = 30;
constexpr qint64 kFreeSpace = 2LL * 1024 * 1024 * 1024;
constexpr SINT kChunkFrames = 32768;

struct Model {
    const char* file;
    const char* sha256;
    djing::stems::Quality quality;
};
const QString kModelUrl = QStringLiteral(
        "https://github.com/marco90-cyber/MLStems/releases/download/models-v1/");
constexpr Model kModels[] = {
        {"spleeter4_vocals.onnx", "db47148ab1c52709ce694893f532c91abfe3edc4d46238939570e036a22878ca", djing::stems::Fast},
        {"spleeter4_drums.onnx", "7ae4002e5633634674f74dc3356d5875b0da894d59ce0f60e844bb8f9cb8aa92", djing::stems::Fast},
        {"spleeter4_bass.onnx", "ba4c4949a27222492cca49859901a873b4b71461dc48c7c5a51f93d31eb11f55", djing::stems::Fast},
        {"spleeter4_other.onnx", "3cc59116cb7195946ab9596d8ca25984d09c0f8a70db8cf85d063132f97bc61d", djing::stems::Fast},
        {"htdemucs.onnx", "96642ae30dd64e1c464765973090c3ea380f49b850b5a1f2f7c63308f306155c", djing::stems::High}};

// batteria, basso, strumenti, voce: 1 = muto
constexpr int kPresetMutes[4][4] = {{0, 0, 0, 0}, {1, 1, 1, 0}, {0, 0, 0, 1}, {0, 1, 1, 1}};
const char* const kPresetNames[4] = {"stems_all", "stems_only_vocals", "stems_no_vocals", "stems_only_drums"};

// escursione della velocità, in percento: il tasto passa da una all'altra
constexpr int kRanges[] = {8, 16, 24, 32, 50, 100};

djing::StemManager* s_pInstance = nullptr;

QString temporaryInput() {
    return QDir(djing::stems::folder()).filePath(QStringLiteral("in-corso.f32"));
}

struct Exported {
    QString error;
    int sampleRate = 0;
};

/// Scrive il brano come lo sente Djing: così gli stem combaciano al campione.
Exported exportAudio(TrackPointer pTrack, const QString& target) {
    mixxx::AudioSource::OpenParams params;
    params.setChannelCount(mixxx::audio::ChannelCount::stereo());
    auto pSource = SoundSourceProxy(pTrack).openAudioSource(params);
    if (!pSource) {
        return {QStringLiteral("Il brano non si apre"), 0};
    }
    if (pSource->getSignalInfo().getChannelCount() != mixxx::audio::ChannelCount::stereo()) {
        pSource = mixxx::AudioSourceStereoProxy::create(pSource, kChunkFrames);
    }
    const int sampleRate = static_cast<int>(pSource->getSignalInfo().getSampleRate());
    const mixxx::IndexRange range = pSource->frameIndexRange();
    if (range.length() > static_cast<SINT>(kMaxMinutes * 60 * sampleRate)) {
        return {QStringLiteral("Brano troppo lungo, massimo 30 minuti"), 0};
    }
    QFile file(target);
    if (!file.open(QIODevice::WriteOnly)) {
        return {QStringLiteral("La cartella degli stem non è scrivibile"), 0};
    }
    mixxx::SampleBuffer buffer(kChunkFrames * 2);
    for (SINT start = range.start(); start < range.end(); start += kChunkFrames) {
        const auto wanted = mixxx::IndexRange::between(
                start, std::min(start + kChunkFrames, range.end()));
        buffer.clear();
        const auto read = pSource->readSampleFrames(mixxx::WritableSampleFrames(
                wanted, mixxx::SampleBuffer::WritableSlice(buffer.data(), wanted.length() * 2)));
        // un pezzo illeggibile resta silenzio, ma non sposta quello che viene dopo
        const SINT offset = read.frameIndexRange().empty()
                ? 0
                : (read.frameIndexRange().start() - wanted.start()) * 2;
        if (offset > 0) {
            std::move_backward(buffer.data(),
                    buffer.data() + wanted.length() * 2 - offset,
                    buffer.data() + wanted.length() * 2);
            std::fill(buffer.data(), buffer.data() + offset, 0.0f);
        }
        const qint64 bytes = static_cast<qint64>(wanted.length()) * 2 * sizeof(CSAMPLE);
        if (file.write(reinterpret_cast<const char*>(buffer.data()), bytes) != bytes) {
            return {QStringLiteral("Disco pieno"), 0};
        }
    }
    return {QString(), sampleRate};
}

} // namespace

namespace djing {

StemManager* StemManager::instance() {
    return s_pInstance;
}

ConfigKey StemManager::key(const char* name) {
    return ConfigKey(QStringLiteral("[Djing]"), QString::fromLatin1(name));
}

StemManager::StemManager(UserSettingsPointer pConfig,
        PlayerManager* pPlayerManager,
        QObject* pParent)
        : QObject(pParent),
          m_pConfig(pConfig),
          m_pPlayerManager(pPlayerManager),
          m_pNetwork(new QNetworkAccessManager(this)) {
    s_pInstance = this;
    // lo stesso interruttore della pagina Stem, a portata di mano nelle Impostazioni
    m_pAuto = std::make_unique<ControlPushButton>(key("stems_auto"));
    m_pAuto->setButtonMode(mixxx::control::ButtonMode::Toggle);
    if (m_pConfig->getValue(key("defaults"), 0) < 4) {
        // stem automatici accesi per tutti, anche per chi aggiorna
        m_pConfig->setValue(key("stems_auto"), true);
        m_pConfig->setValue(key("stems_load"), true);
    }
    loadSettings();
    connect(m_pAuto.get(), &ControlObject::valueChanged, this, [this](double value) {
        m_pConfig->setValue(key("stems_auto"), value > 0);
    });
    // pannello dei brani adatti: 0 chiuso, altrimenti il numero del deck
    m_pMatches = std::make_unique<ControlObject>(ConfigKey(QStringLiteral("[Djing]"), QStringLiteral("matches")));
    connect(m_pMatches.get(), &ControlObject::valueChanged, this, [this] { showMatches(); });
    if (m_pConfig->getValue(key("defaults"), 0) < 2) {
        // battute che mancano al prossimo cue, scritte sulla forma d'onda
        m_pConfig->setValue(key("defaults"), 2);
        const QString waveform = QStringLiteral("[Waveform]");
        m_pConfig->setValue(ConfigKey(waveform, QStringLiteral("UntilMarkShowBeats")), true);
        m_pConfig->setValue(ConfigKey(waveform, QStringLiteral("UntilMarkAlign")), 2); // in basso: in alto ci sono i nomi dei cue
        m_pConfig->setValue(ConfigKey(waveform, QStringLiteral("UntilMarkTextPointSize")), 14);
    }
    if (m_pConfig->getValue(key("defaults"), 0) < 3) {
        // ogni deck tiene il suo effetto sulla manopola Filtro, anche dopo il riavvio
        m_pConfig->setValue(key("defaults"), 3);
        m_pConfig->setValue(ConfigKey(QStringLiteral("[Mixer Profile]"), QStringLiteral("SingleEQEffect")), 0);
    }
    if (m_pConfig->getValue(key("defaults"), 0) < 4) {
        m_pConfig->setValue(key("defaults"), 4);
    }
    for (int i = 0; i < kDecks; ++i) {
        auto pDeck = std::make_unique<Deck>();
        Deck& deck = *pDeck;
        deck.group = QStringLiteral("[Channel%1]").arg(i + 1);
        const auto control = [&deck](const char* name) {
            auto pControl = std::make_unique<ControlObject>(
                    ConfigKey(deck.group, QString::fromLatin1(name)));
            pControl->setReadOnly();
            return pControl;
        };
        deck.pState = control("stems_state");
        deck.pPhase = control("stems_phase");
        deck.pPercent = control("stems_percent");
        deck.pProgress = control("stems_progress");
        deck.pQuality = control("stems_quality");
        deck.pBeatState = control("beat_offset_state");
        deck.pBpmMatched = control("bpm_matched");
        deck.pBeatOffset = std::make_unique<ControlPotmeter>(
                ConfigKey(deck.group, QStringLiteral("beat_offset")), -0.5, 0.5);

        const auto button = [this, &deck](const char* name, auto action) {
            auto pButton = std::make_unique<ControlPushButton>(
                    ConfigKey(deck.group, QString::fromLatin1(name)));
            connect(
                    pButton.get(),
                    &ControlObject::valueChanged,
                    this,
                    [action](double value) {
                        // al rilascio: sono tasti che spariscono appena agiscono
                        if (value <= 0) {
                            action();
                        }
                    },
                    Qt::QueuedConnection);
            return pButton;
        };
        deck.pMake = button("stems_make", [this, &deck] { make(deck, false); });
        deck.pBetter = button("stems_better", [this, &deck] { make(deck, true); });
        deck.pMatching = std::make_unique<ControlPushButton>(
                ConfigKey(deck.group, QStringLiteral("find_matching")));
        deck.pMatching->connectValueChangeRequest(
                this,
                [this, i](double value) {
                    if (value > 0) {
                        m_pMatches->set(static_cast<int>(m_pMatches->get()) == i + 1 ? 0 : i + 1);
                        showMatches();
                    }
                },
                Qt::DirectConnection);
        deck.pRange = std::make_unique<ControlPushButton>(
                ConfigKey(deck.group, QStringLiteral("rate_range_step")));
        deck.pRange->setBehavior(mixxx::control::ButtonMode::Toggle, std::size(kRanges));
        connect(deck.pRange.get(), &ControlObject::valueChanged, this, [this, &deck](double step) {
            const int percent = kRanges[std::clamp(static_cast<int>(step), 0, 5)];
            if (deck.pRateRange) {
                deck.pRateRange->set(percent / 100.0);
            }
            m_pConfig->setValue(ConfigKey(deck.group, QStringLiteral("rate_range")), percent);
        });
        for (int preset = 0; preset < 4; ++preset) {
            // il tasto resta acceso finché i 4 muti corrispondono
            auto pButton = std::make_unique<ControlPushButton>(
                    ConfigKey(deck.group, QString::fromLatin1(kPresetNames[preset])));
            pButton->connectValueChangeRequest(
                    this,
                    [this, &deck, preset](double value) {
                        if (value > 0) {
                            applyPreset(deck, preset);
                        }
                    },
                    Qt::DirectConnection);
            deck.presets.push_back(std::move(pButton));
        }
        m_decks.push_back(std::move(pDeck));
    }
    // parametri degli effetti: una riga sola, dell'effetto scelto per ultimo
    for (int unit = 0; unit < 4; ++unit) {
        auto pPanel = std::make_unique<ControlPushButton>(ConfigKey(QStringLiteral("[Djing]"),
                QStringLiteral("fx_params%1").arg(unit + 1)));
        pPanel->setButtonMode(mixxx::control::ButtonMode::Toggle);
        connect(pPanel.get(), &ControlObject::valueChanged, this, [this, unit](double value) {
            for (int other = 0; value > 0 && other < 4; ++other) {
                if (other != unit) {
                    m_effectPanels[other]->set(0);
                }
            }
        });
        m_effectPanels.push_back(std::move(pPanel));
    }
    connect(m_pPlayerManager, &PlayerManager::numberOfDecksChanged, this, [this] { addDecks(); });
    addDecks();
    connect(&m_beatTimer, &QTimer::timeout, this, [this] { updateBeatOffsets(); });
    m_beatTimer.start(40);
}

StemManager::~StemManager() {
    s_pInstance = nullptr;
    m_queue.clear();
    cancelCurrent();
}

void StemManager::loadSettings() {
    stems::setFolder(m_pConfig->getValue(key("stems_folder"), defaultFolder()));
    stems::setUseOnLoad(m_pConfig->getValue(key("stems_load"), true));
    m_pAuto->set(m_pConfig->getValue(key("stems_auto"), true) ? 1 : 0);
    trim();
    QFile::remove(temporaryInput());
    for (const auto& pDeck : m_decks) {
        refresh(*pDeck);
    }
}

void StemManager::trim() {
    const qint64 limit = m_pConfig->getValue(key("stems_limit"), kDefaultLimit);
    if (limit <= 0) {
        return;
    }
    QStringList keep;
    for (const auto& pDeck : m_decks) {
        const TrackPointer pTrack = pDeck->pPlayer ? pDeck->pPlayer->getLoadedTrack() : nullptr;
        if (pTrack) {
            keep << pTrack->getDjingStemFile();
        }
    }
    const int removed = stems::trim(limit * 1024 * 1024 * 1024, keep);
    if (removed > 0) {
        kLogger.info() << "Spazio per gli stem finito, tolti i più vecchi:" << removed;
    }
}

QString StemManager::defaultFolder() const {
    return QDir(m_pConfig->getSettingsPath()).filePath(QStringLiteral("stems"));
}

QString StemManager::modelFolder() const {
    return QDir(m_pConfig->getSettingsPath()).filePath(QStringLiteral("stem-models"));
}

void StemManager::addDecks() {
    for (int i = 0; i < std::min(kDecks, m_pPlayerManager->numberOfDecks()); ++i) {
        Deck& deck = *m_decks[i];
        if (deck.pPlayer) {
            continue;
        }
        deck.pPlayer = m_pPlayerManager->getDeck(i);
        deck.pPlay = std::make_unique<ControlProxy>(deck.group, QStringLiteral("play"), this);
        deck.pBpm = std::make_unique<ControlProxy>(deck.group, QStringLiteral("bpm"), this);
        deck.pBeatDistance = std::make_unique<ControlProxy>(
                deck.group, QStringLiteral("beat_distance"), this);
        deck.pRateRange = std::make_unique<ControlProxy>(
                deck.group, QStringLiteral("rateRange"), this);
        const auto showRange = [&deck](double range) {
            const int percent = static_cast<int>(std::lround(range * 100));
            const auto it = std::min_element(std::begin(kRanges), std::end(kRanges), [percent](int a, int b) {
                return std::abs(a - percent) < std::abs(b - percent);
            });
            const QSignalBlocker blocker(deck.pRange.get());
            deck.pRange->set(static_cast<double>(it - std::begin(kRanges)));
        };
        deck.pRateRange->connectValueChanged(this, showRange);
        deck.pRateRange->set(m_pConfig->getValue(
                                     ConfigKey(deck.group, QStringLiteral("rate_range")),
                                     m_pConfig->getValue(
                                             ConfigKey(QStringLiteral("[Controls]"),
                                                     QStringLiteral("RateRangePercent")),
                                             kRanges[0])) /
                100.0);
        showRange(deck.pRateRange->get());
        for (int stem = 1; stem <= 4; ++stem) {
            auto pMute = std::make_unique<ControlProxy>(
                    QStringLiteral("[Channel%1_Stem%2]").arg(i + 1).arg(stem),
                    QStringLiteral("mute"),
                    this);
            pMute->connectValueChanged(
                    this, [this, &deck](double) { refreshPresets(deck); }, Qt::QueuedConnection);
            deck.mutes.push_back(std::move(pMute));
        }
        connect(deck.pPlayer, &BaseTrackPlayer::newTrackLoaded, this, [this, &deck] {
            deck.failed = false;
            refresh(deck);
            if (deck.found == stems::None && m_pConfig->getValue(key("stems_auto"), true)) {
                make(deck, false);
            }
        });
        connect(deck.pPlayer, &BaseTrackPlayer::playerEmpty, this, [this, &deck] {
            deck.failed = false;
            refresh(deck);
        });
        refresh(deck);
        refreshPresets(deck);
    }
}

// --------------------------------------------------------------------- deck

void StemManager::refresh(Deck& deck) {
    if (!deck.pPlayer) {
        return;
    }
    const TrackPointer pTrack = deck.pPlayer->getLoadedTrack();
    deck.location = pTrack ? pTrack->getLocation() : QString();
    deck.found = pTrack ? stems::find(deck.location) : stems::None;
    const QString used = pTrack ? pTrack->getDjingStemFile() : QString();

    State state = Empty;
    const bool queued = std::any_of(m_queue.cbegin(), m_queue.cend(), [&deck](const Job& job) {
        return job.location == deck.location;
    });
    const bool current = m_pJob && m_pJob->location == deck.location;
    if (!pTrack) {
        state = Empty;
    } else if (queued || current) {
        state = Working;
    } else if (deck.failed) {
        state = Failed;
    } else if (!used.isEmpty() && used == stems::targetFile(deck.location, deck.found)) {
        state = Loaded;
    } else if (deck.found != stems::None) {
        state = Ready;
    } else if (used.isEmpty() && pTrack->hasStem()) {
        state = Loaded; // file Stem originale
    }
    deck.pPhase->forceSet(current ? m_phase : Waiting);
    deck.pPercent->forceSet(current ? std::floor(m_progress * 100) : 0);
    deck.pProgress->forceSet(current ? m_progress : 0);
    deck.pQuality->forceSet(state == Loaded && deck.found == stems::Fast ? 1 : 0);
    deck.pState->forceSet(state);
}

void StemManager::refreshPresets(Deck& deck) {
    for (int preset = 0; preset < 4; ++preset) {
        bool match = true;
        for (int stem = 0; stem < 4; ++stem) {
            match = match && deck.mutes[stem]->toBool() == (kPresetMutes[preset][stem] == 1);
        }
        deck.presets[preset]->setAndConfirm(match ? 1 : 0);
    }
}

void StemManager::applyPreset(Deck& deck, int preset) {
    if (deck.mutes.empty()) {
        return;
    }
    // lo stesso tasto, toccato di nuovo, riporta tutto il brano
    const int wanted = deck.presets[preset]->toBool() ? 0 : preset;
    for (int stem = 0; stem < 4; ++stem) {
        deck.mutes[stem]->set(kPresetMutes[wanted][stem]);
    }
    refreshPresets(deck);
}

void StemManager::make(Deck& deck, bool better) {
    const TrackPointer pTrack = deck.pPlayer ? deck.pPlayer->getLoadedTrack() : TrackPointer();
    if (!pTrack) {
        return;
    }
    const auto state = static_cast<State>(static_cast<int>(deck.pState->get()));
    if (state == Working) {
        // un secondo tocco annulla
        const QString location = deck.location;
        std::erase_if(m_queue, [&location](const Job& job) { return job.location == location; });
        if (m_pJob && m_pJob->location == location) {
            cancelCurrent();
            startNext();
        }
        for (const auto& pDeck : m_decks) {
            refresh(*pDeck);
        }
        return;
    }
    if (state == Ready && !better) {
        load(deck);
        return;
    }
    if (state == Loaded && !better) {
        return;
    }
    const bool high = better ||
            m_pConfig->getValue(key("stems_model"), static_cast<int>(stems::Fast)) == stems::High;
    enqueue(pTrack, high ? stems::High : stems::Fast);
}

void StemManager::load(Deck& deck) {
    const TrackPointer pTrack = deck.pPlayer ? deck.pPlayer->getLoadedTrack() : TrackPointer();
    if (!pTrack) {
        return;
    }
    stems::attach(pTrack, true);
    // il brano continua a suonare: posizione, loop, cue e slip restano come sono
    deck.pPlayer->djingReload();
}

void StemManager::showMatches() {
    const auto open = static_cast<size_t>(m_pMatches->get());
    for (size_t i = 0; i < m_decks.size(); ++i) {
        m_decks[i]->pMatching->setAndConfirm(open == i + 1 ? 1 : 0);
    }
}

void StemManager::updateBeatOffsets() {
    for (const auto& pDeck : m_decks) {
        Deck& deck = *pDeck;
        if (!deck.pPlayer) {
            continue;
        }
        // riferimento: il primo altro deck che suona
        const Deck* pOther = nullptr;
        if (deck.pPlay->toBool() && deck.pBpm->get() > 0) {
            for (const auto& pCandidate : m_decks) {
                if (pCandidate != pDeck && pCandidate->pPlayer &&
                        pCandidate->pPlay->toBool() && pCandidate->pBpm->get() > 0) {
                    pOther = pCandidate.get();
                    break;
                }
            }
        }
        // il tasto SYNC resta acceso finché i BPM sono uguali a quelli di un altro deck
        const double bpm = deck.pBpm->get();
        const bool matched = bpm > 0 &&
                std::any_of(m_decks.cbegin(), m_decks.cend(), [&pDeck, bpm](const auto& pCandidate) {
                    if (pCandidate == pDeck || !pCandidate->pPlayer) {
                        return false;
                    }
                    const double other = pCandidate->pBpm->get();
                    return std::abs(bpm - other) < 0.05 || std::abs(bpm - other * 2) < 0.05 ||
                            std::abs(bpm * 2 - other) < 0.05;
                });
        deck.pBpmMatched->forceSet(matched ? 1 : 0);

        int state = 0; // 0 niente da confrontare, 1 a tempo, 2 in anticipo, 3 in ritardo
        double offset = 0;
        if (pOther) {
            offset = deck.pBeatDistance->get() - pOther->pBeatDistance->get();
            offset -= std::round(offset);
            state = std::abs(offset) < 0.03 ? 1 : (offset > 0 ? 2 : 3);
        }
        deck.pBeatOffset->set(offset);
        deck.pBeatState->forceSet(state);
    }
}

// --------------------------------------------------------------------- coda

void StemManager::enqueue(const TrackPointer& pTrack, stems::Quality quality) {
    const QString location = pTrack->getLocation();
    for (const auto& pDeck : m_decks) {
        if (pDeck->location == location) {
            pDeck->failed = false;
        }
    }
    m_queue.push_back(Job{pTrack, location, quality});
    if (!m_pJob) {
        startNext();
    }
    for (const auto& pDeck : m_decks) {
        refresh(*pDeck);
    }
}

void StemManager::startNext() {
    if (m_pJob || m_queue.empty()) {
        return;
    }
    m_pJob = std::make_unique<Job>(m_queue.front());
    m_queue.erase(m_queue.begin());
    ++m_jobId;
    m_elapsed.start();
    m_device.clear();
    m_helperError.clear();

    if (QStorageInfo(stems::folder()).bytesAvailable() < kFreeSpace) {
        finish(QStringLiteral("Servono almeno 2 GB liberi per salvare gli stem"));
        return;
    }
    QDir().mkpath(modelFolder());
    m_missingModels.clear();
    for (const Model& model : kModels) {
        const QString file = QString::fromLatin1(model.file);
        if (model.quality == m_pJob->quality &&
                !QFile::exists(QDir(modelFolder()).filePath(file))) {
            m_missingModels << file;
        }
    }
    m_modelCount = m_missingModels.size();
    nextModel();
}

void StemManager::setProgress(Phase phase, double value) {
    m_phase = phase;
    m_progress = std::clamp(value, 0.0, 1.0);
    for (const auto& pDeck : m_decks) {
        if (m_pJob && pDeck->location == m_pJob->location) {
            pDeck->pPhase->forceSet(phase);
            pDeck->pPercent->forceSet(std::floor(m_progress * 100));
            pDeck->pProgress->forceSet(m_progress);
        }
    }
}

void StemManager::nextModel() {
    if (m_missingModels.isEmpty()) {
        exportTrack();
        return;
    }
    const QString file = m_missingModels.first();
    m_download.setFileName(QDir(modelFolder()).filePath(file + QStringLiteral(".part")));
    if (!m_download.open(QIODevice::WriteOnly)) {
        finish(QStringLiteral("La cartella delle impostazioni non è scrivibile"));
        return;
    }
    m_downloadHash.reset();
    const int done = m_modelCount - m_missingModels.size();
    setProgress(Downloading, static_cast<double>(done) / m_modelCount);
    QNetworkRequest request(QUrl(kModelUrl + file));
    request.setTransferTimeout(30000);
    m_pReply = m_pNetwork->get(request);
    connect(m_pReply, &QNetworkReply::readyRead, this, [this] {
        const QByteArray data = m_pReply->readAll();
        m_downloadHash.addData(data);
        m_download.write(data);
    });
    connect(m_pReply,
            &QNetworkReply::downloadProgress,
            this,
            [this, done](qint64 received, qint64 total) {
                if (total > 0) {
                    setProgress(Downloading,
                            (done + static_cast<double>(received) / total) / m_modelCount);
                }
            });
    connect(m_pReply, &QNetworkReply::finished, this, [this] { downloadFinished(); });
}

void StemManager::downloadFinished() {
    QNetworkReply* pReply = m_pReply;
    m_pReply = nullptr;
    pReply->deleteLater();
    const QByteArray rest = pReply->readAll();
    m_downloadHash.addData(rest);
    m_download.write(rest);
    m_download.close();
    if (pReply->error() != QNetworkReply::NoError) {
        kLogger.warning() << "Modello non scaricato:" << pReply->errorString();
        m_download.remove();
        finish(QStringLiteral("Serve Internet la prima volta, per scaricare il modello"));
        return;
    }
    const QString file = m_missingModels.takeFirst();
    const Model* pModel = std::find_if(std::begin(kModels), std::end(kModels), [&file](const Model& m) {
        return file == QLatin1String(m.file);
    });
    if (m_downloadHash.result().toHex() != QByteArray(pModel->sha256)) {
        m_download.remove();
        finish(QStringLiteral("Il modello scaricato è rovinato, riprova"));
        return;
    }
    const QString target = QDir(modelFolder()).filePath(file);
    QFile::remove(target);
    m_download.rename(target);
    nextModel();
}

void StemManager::exportTrack() {
    setProgress(Computing, 0);
    const int id = m_jobId;
    auto* pWatcher = new QFutureWatcher<Exported>(this);
    connect(pWatcher, &QFutureWatcher<Exported>::finished, this, [this, pWatcher, id] {
        const Exported result = pWatcher->result();
        pWatcher->deleteLater();
        if (!m_pJob || id != m_jobId) {
            return; // annullato nel frattempo
        }
        if (!result.error.isEmpty()) {
            finish(result.error);
            return;
        }
        m_sampleRate = result.sampleRate;
        compute();
    });
    pWatcher->setFuture(QtConcurrent::run(exportAudio, m_pJob->pTrack, temporaryInput()));
}

void StemManager::compute() {
    const bool high = m_pJob->quality == stems::High;
    QString device = m_pConfig->getValue(key("stems_device"), QStringLiteral("auto"));
    if (device == QLatin1String("auto")) {
        // GPU e processore si confrontano una volta sola per modello
        device = m_pConfig->getValue(
                key(high ? "stems_best_high" : "stems_best_fast"), QStringLiteral("auto"));
    }
    m_pHelper = new QProcess(this);
    connect(m_pHelper, &QProcess::readyReadStandardOutput, this, [this] { readHelper(); });
    connect(m_pHelper, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            finish(QStringLiteral("Manca il programma djing-stems: reinstalla Djing"));
        }
    });
    connect(m_pHelper, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        readHelper();
        const bool ok = status == QProcess::NormalExit && code == 0;
        finish(ok ? QString()
                  : (m_helperError.isEmpty() ? QStringLiteral("Il calcolo si è interrotto") : m_helperError));
    });
    m_pHelper->start(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("djing-stems")),
            {QStringLiteral("--in"),
                    temporaryInput(),
                    QStringLiteral("--rate"),
                    QString::number(m_sampleRate),
                    QStringLiteral("--out"),
                    stems::targetFile(m_pJob->location, m_pJob->quality),
                    QStringLiteral("--models"),
                    modelFolder(),
                    QStringLiteral("--model"),
                    high ? QStringLiteral("htdemucs") : QStringLiteral("spleeter4"),
                    QStringLiteral("--device"),
                    device});
}

void StemManager::readHelper() {
    while (m_pHelper && m_pHelper->canReadLine()) {
        const QString line = QString::fromUtf8(m_pHelper->readLine()).trimmed();
        if (line.startsWith(QLatin1String("PROGRESS "))) {
            setProgress(Computing, line.mid(9).toDouble());
            continue;
        }
        kLogger.info() << line;
        if (line.startsWith(QLatin1String("DEVICE "))) {
            m_device = line.mid(7);
        } else if (line.startsWith(QLatin1String("BEST "))) {
            m_pConfig->setValue(
                    key(m_pJob->quality == stems::High ? "stems_best_high" : "stems_best_fast"),
                    line.mid(5));
        } else if (line.startsWith(QLatin1String("ERROR "))) {
            m_helperError = line.mid(6);
        }
    }
}

void StemManager::finish(const QString& error) {
    if (!m_pJob) {
        return;
    }
    if (m_pHelper) {
        m_pHelper->disconnect(this);
        m_pHelper->deleteLater();
        m_pHelper = nullptr;
    }
    QFile::remove(temporaryInput());
    const Job job = *m_pJob;
    m_pJob.reset();
    if (error.isEmpty()) {
        trim();
        const int seconds = static_cast<int>(m_elapsed.elapsed() / 1000);
        m_lastResult = QStringLiteral("Ultimo calcolo: %1 in %2 secondi, con %3")
                               .arg(job.pTrack->getTitle())
                               .arg(seconds)
                               .arg(m_device.startsWith(QLatin1String("GPU"))
                                               ? m_device.mid(4)
                                               : QStringLiteral("il processore"));
    } else {
        kLogger.warning() << "Stem non calcolati:" << error;
        m_lastResult = error;
    }
    emit resultChanged();
    for (const auto& pDeck : m_decks) {
        if (pDeck->location != job.location) {
            continue;
        }
        pDeck->failed = !error.isEmpty();
        refresh(*pDeck);
        // gli stem entrano da soli, anche mentre il brano suona. Con Automix acceso il deck
        // che suona non si tocca: Automix lo prenderebbe per un brano nuovo
        if (error.isEmpty() &&
                (!pDeck->pPlay->toBool() ||
                        ControlObject::get(ConfigKey(QStringLiteral("[AutoDJ]"), QStringLiteral("enabled"))) <= 0)) {
            load(*pDeck);
        }
    }
    QTimer::singleShot(0, this, [this] {
        startNext();
        for (const auto& pDeck : m_decks) {
            refresh(*pDeck);
        }
    });
}

void StemManager::cancelCurrent() {
    if (m_pReply) {
        m_pReply->disconnect(this);
        m_pReply->abort();
        m_pReply->deleteLater();
        m_pReply = nullptr;
        m_download.close();
        m_download.remove();
    }
    if (m_pHelper) {
        m_pHelper->disconnect(this);
        m_pHelper->kill();
        m_pHelper->waitForFinished(3000);
        delete m_pHelper;
        m_pHelper = nullptr;
        if (m_pJob) {
            QFile::remove(stems::targetFile(m_pJob->location, m_pJob->quality) + QStringLiteral(".part"));
        }
        QFile::remove(temporaryInput());
    }
    m_pJob.reset();
}

} // namespace djing
