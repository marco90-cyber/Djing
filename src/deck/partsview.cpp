#include "djing/deck/partsview.h"

#include <QContextMenuEvent>
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QHelpEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSaveFile>
#include <QScopeGuard>
#include <QToolTip>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>

#include "control/controlobject.h"
#include "control/controlpushbutton.h"
#include "djing/deck/stemstore.h"
#include "mixer/basetrackplayer.h"
#include "mixer/deck.h"
#include "mixer/playermanager.h"
#include "moc_partsview.cpp"
#include "sources/audiosourcestereoproxy.h"
#include "sources/soundsourceproxy.h"
#include "track/beats.h"
#include "track/cue.h"
#include "track/track.h"

#ifdef __WINDOWS__
#include <Windows.h>
#endif

namespace {

constexpr int kDecks = 4;
constexpr int kLevelsPerSecond = 40;
constexpr int kBands = 3;
constexpr int kHotcues = 8;
constexpr double kMaxMinutes = 30;
constexpr SINT kChunkFrames = 32768;

djing::PartsManager* s_pInstance = nullptr;

/// Filtro a stato variabile a 12 dB per ottava, un canale.
class Filter {
  public:
    Filter(double frequency, double sampleRate, double q) {
        const double g = std::tan(M_PI * std::min(frequency / sampleRate, 0.45));
        m_k = 1 / q;
        m_a1 = 1 / (1 + g * (g + m_k));
        m_a2 = g * m_a1;
        m_a3 = g * m_a2;
    }
    void process(double in, double* pLow, double* pHigh) {
        const double v3 = in - m_z2;
        const double v1 = m_a1 * m_z1 + m_a2 * v3;
        const double v2 = m_z2 + m_a2 * m_z1 + m_a3 * v3;
        m_z1 = 2 * v1 - m_z1;
        m_z2 = 2 * v2 - m_z2;
        *pLow = v2;
        *pHigh = in - m_k * v1 - v2;
    }

  private:
    double m_k, m_a1, m_a2, m_a3;
    double m_z1 = 0;
    double m_z2 = 0;
};

unsigned char toByte(double power) {
    const double decibel = 10 * std::log10(power + 1e-12);
    return static_cast<unsigned char>(std::clamp(std::lround((decibel + 80) * 3), 0L, 255L));
}

double fromByte(unsigned char value) {
    return std::pow(10.0, (value / 3.0 - 80) / 20);
}

/// Legge tutto il brano e ne tiene solo i livelli: bassi, tutto, acuti.
QByteArray measureLevels(TrackPointer pTrack) {
    // il disco e il processore servono prima ai brani che suonano
#ifdef __WINDOWS__
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
    const auto restore = qScopeGuard([] {
        SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_END);
    });
#else
    QThread::currentThread()->setPriority(QThread::LowPriority);
#endif
    mixxx::AudioSource::OpenParams params;
    params.setChannelCount(mixxx::audio::ChannelCount::stereo());
    auto pSource = SoundSourceProxy(pTrack).openAudioSource(params);
    if (!pSource) {
        return {};
    }
    if (pSource->getSignalInfo().getChannelCount() != mixxx::audio::ChannelCount::stereo()) {
        pSource = mixxx::AudioSourceStereoProxy::create(pSource, kChunkFrames);
    }
    const double sampleRate = pSource->getSignalInfo().getSampleRate();
    const mixxx::IndexRange range = pSource->frameIndexRange();
    if (sampleRate <= 0 || range.length() > kMaxMinutes * 60 * sampleRate) {
        return {};
    }
    // due filtri in fila per i bassi: la voce e gli accordi non devono sembrare una cassa
    Filter low1(120, sampleRate, 0.541);
    Filter low2(120, sampleRate, 1.307);
    Filter high(4000, sampleRate, 0.707);
    QByteArray levels;
    double power[kBands] = {};
    SINT counted = 0;
    qint64 step = 1;
    double unused = 0;
    mixxx::SampleBuffer buffer(kChunkFrames * 2);
    for (SINT start = range.start(); start < range.end(); start += kChunkFrames) {
        const auto wanted = mixxx::IndexRange::between(
                start, std::min(start + kChunkFrames, range.end()));
        buffer.clear();
        pSource->readSampleFrames(mixxx::WritableSampleFrames(wanted,
                mixxx::SampleBuffer::WritableSlice(buffer.data(), wanted.length() * 2)));
        for (SINT i = 0; i < wanted.length(); ++i) {
            const double in = (buffer[2 * i] + buffer[2 * i + 1]) * 0.5;
            double bass = 0;
            double treble = 0;
            low1.process(in, &bass, &unused);
            low2.process(bass, &bass, &unused);
            high.process(in, &unused, &treble);
            power[0] += bass * bass;
            power[1] += in * in;
            power[2] += treble * treble;
            ++counted;
            const double done = static_cast<double>(start - range.start() + i + 1);
            if (done >= step * sampleRate / kLevelsPerSecond) {
                for (double& p : power) {
                    levels.append(static_cast<char>(toByte(p / counted)));
                    p = 0;
                }
                counted = 0;
                ++step;
            }
        }
    }
    return levels;
}

int deckOf(const QString& group) {
    return std::clamp(group.mid(8, 1).toInt() - 1, 0, kDecks - 1);
}

double sampleRateOf(const TrackPointer& pTrack) {
    return static_cast<double>(pTrack->getSampleRate());
}

} // namespace

namespace djing {

QString partName(PartKind kind) {
    switch (kind) {
    case PartKind::Intro:
        return QStringLiteral("Intro");
    case PartKind::Build:
        return QStringLiteral("Salita");
    case PartKind::Drop:
        return QStringLiteral("Drop");
    case PartKind::Break:
        return QStringLiteral("Break");
    case PartKind::Verse:
        return QStringLiteral("Groove");
    case PartKind::Outro:
        return QStringLiteral("Finale");
    case PartKind::None:
        break;
    }
    return {};
}

QColor partColor(PartKind kind) {
    switch (kind) {
    case PartKind::Intro:
        return QColor(0x8c, 0x95, 0xa4);
    case PartKind::Build:
        return QColor(0xff, 0xab, 0x2e);
    case PartKind::Drop:
        return QColor(0xff, 0x62, 0x50);
    case PartKind::Break:
        return QColor(0x4b, 0x93, 0xff);
    case PartKind::Verse:
        return QColor(0x45, 0xd6, 0xb5);
    case PartKind::Outro:
        return QColor(0xb1, 0x8c, 0xe8);
    case PartKind::None:
        break;
    }
    return QColor(0x3a, 0x3e, 0x47);
}

// ------------------------------------------------------------------ gestore

PartsManager* PartsManager::instance() {
    return s_pInstance;
}

PartsManager::PartsManager(
        UserSettingsPointer pConfig, PlayerManager* pPlayerManager, QObject* pParent)
        : QObject(pParent),
          m_pConfig(pConfig),
          m_pPlayerManager(pPlayerManager),
          m_decks(kDecks) {
    s_pInstance = this;
    m_pool.setMaxThreadCount(1);
    QDir(m_pConfig->getSettingsPath()).mkpath(QStringLiteral("parti"));
    for (int deck = 0; deck < kDecks; ++deck) {
        auto pReady = std::make_unique<ControlObject>(ConfigKey(
                QStringLiteral("[Channel%1]").arg(deck + 1), QStringLiteral("parts_ready")));
        pReady->setReadOnly();
        m_controls.push_back(std::move(pReady));
    }
    for (int deck = 0; deck < kDecks; ++deck) {
        auto pHere = std::make_unique<ControlPushButton>(ConfigKey(
                QStringLiteral("[Channel%1]").arg(deck + 1), QStringLiteral("bar_here")));
        connect(pHere.get(), &ControlObject::valueChanged, this, [this, deck](double value) {
            if (value > 0) {
                barHere(deck);
            }
        });
        m_controls.push_back(std::move(pHere));
    }
    connect(m_pPlayerManager, &PlayerManager::numberOfDecksChanged, this, [this] { addDecks(); });
    addDecks();
}

PartsManager::~PartsManager() {
    s_pInstance = nullptr;
    m_pool.clear();
    m_pool.waitForDone();
}

void PartsManager::addDecks() {
    for (int i = 0; i < std::min(kDecks, m_pPlayerManager->numberOfDecks()); ++i) {
        if (m_decks[i].pPlayer) {
            continue;
        }
        m_decks[i].pPlayer = m_pPlayerManager->getDeck(i);
        connect(m_decks[i].pPlayer, &BaseTrackPlayer::newTrackLoaded, this, [this, i] { trackChanged(i); });
        connect(m_decks[i].pPlayer, &BaseTrackPlayer::playerEmpty, this, [this, i] { trackChanged(i); });
        trackChanged(i);
    }
}

QString PartsManager::file(const TrackPointer& pTrack, const char* suffix) const {
    const QString key = stems::trackKey(pTrack->getLocation());
    return key.isEmpty() ? QString()
                         : QDir(m_pConfig->getSettingsPath())
                                   .filePath(QStringLiteral("parti/%1.%2").arg(key, QLatin1String(suffix)));
}

void PartsManager::trackChanged(int deck) {
    Deck& d = m_decks[deck];
    disconnect(d.beats);
    d.pTrack = d.pPlayer->getLoadedTrack();
    if (d.pTrack) {
        // la griglia può arrivare dopo, a fine analisi, o essere corretta a mano
        d.beats = connect(
                d.pTrack.get(), &Track::beatsUpdated, this, [this, deck] { update(deck); }, Qt::QueuedConnection);
        const QString location = d.pTrack->getLocation();
        if (!m_levels.contains(location)) {
            QFile saved(file(d.pTrack, "livelli"));
            if (saved.open(QIODevice::ReadOnly)) {
                m_levels.insert(location, qUncompress(saved.readAll()));
            }
        }
        if (m_levels.value(location).isEmpty() && !m_running.contains(location)) {
            m_running.insert(location);
            const TrackPointer pTrack = d.pTrack;
            auto* pWatcher = new QFutureWatcher<QByteArray>(this);
            connect(pWatcher, &QFutureWatcher<QByteArray>::finished, this, [this, pWatcher, pTrack, location] {
                const QByteArray levels = pWatcher->result();
                pWatcher->deleteLater();
                m_running.remove(location);
                m_levels.insert(location, levels);
                if (!levels.isEmpty()) {
                    QSaveFile target(file(pTrack, "livelli"));
                    if (target.open(QIODevice::WriteOnly)) {
                        target.write(qCompress(levels));
                        target.commit();
                    }
                }
                for (int i = 0; i < kDecks; ++i) {
                    if (m_decks[i].pTrack == pTrack) {
                        update(i);
                    }
                }
            });
            // con un altro deck che suona si aspetta: prima si carica e si analizza il brano
            bool playing = false;
            for (int i = 1; i <= kDecks; ++i) {
                playing = playing ||
                        ControlObject::toBool(ConfigKey(
                                QStringLiteral("[Channel%1]").arg(i), QStringLiteral("play")));
            }
            QTimer::singleShot(playing ? 5000 : 0, pWatcher, [this, pWatcher, pTrack] {
                pWatcher->setFuture(QtConcurrent::run(&m_pool, measureLevels, pTrack));
            });
        }
    }
    update(deck);
}

void PartsManager::update(int deck) {
    Deck& d = m_decks[deck];
    d.parts.clear();
    if (d.pTrack) {
        QFile saved(file(d.pTrack, "json"));
        if (saved.open(QIODevice::ReadOnly)) {
            const QJsonArray list = QJsonDocument::fromJson(saved.readAll()).array();
            for (const QJsonValue& value : list) {
                const QJsonArray part = value.toArray();
                const int kind = std::clamp(part.at(2).toInt(), 1, 6);
                d.parts.push_back({part.at(0).toDouble(), part.at(1).toDouble(), static_cast<PartKind>(kind)});
            }
        } else {
            d.parts = compute(d.pTrack, m_levels.value(d.pTrack->getLocation()));
        }
    }
    updateBar(deck);
    m_controls[deck]->forceSet(d.parts.size() > 1 ? 1 : 0);
    emit changed(deck);
}

void PartsManager::updateBar(int deck) {
    const Deck& d = m_decks[deck];
    const double sampleRate = d.pTrack ? sampleRateOf(d.pTrack) : 0;
    if (sampleRate <= 0) {
        return;
    }
    double start = -1;
    QFile chosen(file(d.pTrack, "uno"));
    if (chosen.open(QIODevice::ReadOnly)) {
        start = chosen.readAll().toDouble();
    } else if (d.parts.size() > 1) {
        // il drop cade sempre sul primo quarto di una frase
        const auto drop = std::find_if(d.parts.begin() + 1, d.parts.end(), [](const TrackPart& part) {
            return part.kind == PartKind::Drop;
        });
        start = drop == d.parts.end() ? d.parts[1].start : drop->start;
    }
    d.pTrack->setDjingBar(start >= 0 ? mixxx::audio::FramePos(start * sampleRate) : mixxx::audio::kInvalidFramePos);
}

void PartsManager::barHere(int deck) {
    const Deck& d = m_decks[deck];
    const mixxx::BeatsPointer pBeats = d.pTrack ? d.pTrack->getBeats() : nullptr;
    if (!pBeats) {
        return;
    }
    const double sampleRate = sampleRateOf(d.pTrack);
    const auto beat = pBeats->findClosestBeat(mixxx::audio::FramePos(std::max(0.0, seconds(deck)) * sampleRate));
    QSaveFile target(file(d.pTrack, "uno"));
    if (beat.isValid() && target.open(QIODevice::WriteOnly)) {
        target.write(QByteArray::number(beat.value() / sampleRate, 'f', 6));
        target.commit();
        updateBar(deck);
    }
}

std::vector<TrackPart> PartsManager::compute(const TrackPointer& pTrack, const Levels& levels) const {
    const mixxx::BeatsPointer pBeats = pTrack->getBeats();
    const double sampleRate = sampleRateOf(pTrack);
    const int count = static_cast<int>(levels.size() / kBands);
    if (!pBeats || sampleRate <= 0 || count == 0) {
        return {};
    }
    std::vector<double> times;
    auto beat = pBeats->firstBeat();
    const double length = static_cast<double>(count) / kLevelsPerSecond;
    while (beat.isValid() && beat.value() / sampleRate < length) {
        const double time = beat.value() / sampleRate;
        if (!times.empty() && time <= times.back()) {
            break;
        }
        times.push_back(time);
        beat = pBeats->findNBeatsFromPosition(beat, 1);
    }
    if (times.size() < 2) {
        return {};
    }
    std::vector<PartLevels> values;
    for (size_t i = 0; i + 1 < times.size(); ++i) {
        const int from = std::min(count - 1, static_cast<int>(times[i] * kLevelsPerSecond));
        const int to = std::clamp(static_cast<int>(times[i + 1] * kLevelsPerSecond), from + 1, count);
        PartLevels level{};
        for (int band = 0; band < kBands; ++band) {
            double power = 0;
            for (int j = from; j < to; ++j) {
                const double v = fromByte(static_cast<unsigned char>(levels[j * kBands + band]));
                power += v * v;
            }
            level[band] = static_cast<float>(std::sqrt(power / (to - from)));
        }
        values.push_back(level);
    }
    std::vector<TrackPart> parts;
    for (const PartSpan& span : findParts(values)) {
        parts.push_back({times[span.beat], times[span.beat + span.beats], span.kind});
    }
    if (!parts.empty()) {
        parts.front().start = 0;
        parts.back().end = std::max(parts.back().end, length);
    }
    return parts;
}

TrackPointer PartsManager::track(int deck) const {
    return m_decks[deck].pTrack;
}

double PartsManager::duration(int deck) const {
    const TrackPointer pTrack = track(deck);
    return pTrack ? pTrack->getDuration() : 0;
}

double PartsManager::seconds(int deck) const {
    return duration(deck) *
            ControlObject::get(ConfigKey(QStringLiteral("[Channel%1]").arg(deck + 1),
                    QStringLiteral("playposition")));
}

int PartsManager::nextPart(int deck, PartKind* pKind) const {
    const Deck& d = m_decks[deck];
    const mixxx::BeatsPointer pBeats = d.pTrack ? d.pTrack->getBeats() : nullptr;
    if (!pBeats || d.parts.size() < 2) {
        return -1;
    }
    const double now = seconds(deck);
    for (const TrackPart& part : d.parts) {
        if (part.start <= now + 0.02) {
            continue;
        }
        *pKind = part.kind;
        const double sampleRate = sampleRateOf(d.pTrack);
        const auto from = mixxx::audio::FramePos(std::max(0.0, now) * sampleRate);
        // si contano le battute ancora da sentire, compresa quella in corso
        const auto to = mixxx::audio::FramePos((part.start - 0.02) * sampleRate);
        return pBeats->numBeatsInRange(from, to) + 1;
    }
    return -1;
}

void PartsManager::jumpTo(int deck, int part) {
    const double length = duration(deck);
    if (part < 0 || part >= static_cast<int>(m_decks[deck].parts.size()) || length <= 0) {
        return;
    }
    ControlObject::set(ConfigKey(QStringLiteral("[Channel%1]").arg(deck + 1), QStringLiteral("playposition")),
            m_decks[deck].parts[part].start / length);
}

void PartsManager::rename(int deck, int part, PartKind kind) {
    if (part >= 0 && part < static_cast<int>(m_decks[deck].parts.size())) {
        m_decks[deck].parts[part].kind = kind;
        save(deck);
    }
}

void PartsManager::joinPrevious(int deck, int part) {
    auto& parts = m_decks[deck].parts;
    if (part > 0 && part < static_cast<int>(parts.size())) {
        parts[part - 1].end = parts[part].end;
        parts.erase(parts.begin() + part);
        save(deck);
    }
}

void PartsManager::save(int deck) {
    const Deck& d = m_decks[deck];
    QJsonArray list;
    for (const TrackPart& part : d.parts) {
        list.append(QJsonArray{part.start, part.end, static_cast<int>(part.kind)});
    }
    QSaveFile target(file(d.pTrack, "json"));
    if (target.open(QIODevice::WriteOnly)) {
        target.write(QJsonDocument(list).toJson(QJsonDocument::Compact));
        target.commit();
    }
    const TrackPointer pTrack = d.pTrack;
    for (int i = 0; i < kDecks; ++i) {
        if (m_decks[i].pTrack == pTrack) {
            update(i);
        }
    }
}

void PartsManager::reset(int deck) {
    const TrackPointer pTrack = m_decks[deck].pTrack;
    if (!pTrack) {
        return;
    }
    QFile::remove(file(pTrack, "json"));
    for (int i = 0; i < kDecks; ++i) {
        if (m_decks[i].pTrack == pTrack) {
            update(i);
        }
    }
}

void PartsManager::addCues(int deck) {
    const Deck& d = m_decks[deck];
    if (!d.pTrack) {
        return;
    }
    const double sampleRate = sampleRateOf(d.pTrack);
    int slot = 0;
    for (const TrackPart& part : d.parts) {
        if (part.start <= 0) {
            continue; // l'inizio del brano non serve
        }
        const mixxx::audio::FramePos position(std::round(part.start * sampleRate));
        const auto cues = d.pTrack->getCuePoints();
        const bool present = std::any_of(cues.cbegin(), cues.cend(), [&](const CuePointer& pCue) {
            return pCue->getType() == mixxx::CueType::HotCue && pCue->getPosition().isValid() &&
                    std::abs(pCue->getPosition() - position) < sampleRate * 0.05;
        });
        if (present) {
            continue;
        }
        while (slot < kHotcues && d.pTrack->findHotcueByIndex(slot)) {
            ++slot; // i cue già messi non si toccano
        }
        if (slot == kHotcues) {
            return;
        }
        const QColor color = partColor(part.kind);
        const CuePointer pCue = d.pTrack->createAndAddCue(mixxx::CueType::HotCue,
                slot,
                position,
                mixxx::audio::kInvalidFramePos,
                mixxx::RgbColor(color.rgb() & 0xffffff));
        pCue->setLabel(partName(part.kind));
    }
}

// ----------------------------------------------------------------- striscia

PartsView::PartsView(QWidget* pParent, const QString& group)
        : QWidget(pParent),
          WBaseWidget(this),
          m_deck(deckOf(group)) {
    setCursor(Qt::PointingHandCursor);
    connect(PartsManager::instance(), &PartsManager::changed, this, [this](int deck) {
        if (deck == m_deck) {
            QWidget::update();
        }
    });
    // la parte in corso resta accesa
    connect(&m_timer, &QTimer::timeout, this, [this] {
        if (isVisible()) {
            QWidget::update();
        }
    });
    m_timer.start(200);
}

QRectF PartsView::rectOf(const TrackPart& part) const {
    const double length = std::max(0.001, PartsManager::instance()->duration(m_deck));
    const double left = std::clamp(part.start / length, 0.0, 1.0) * width();
    const double right = std::clamp(part.end / length, 0.0, 1.0) * width();
    return QRectF(left, 0, std::max(1.0, right - left - 1), height());
}

int PartsView::partAt(const QPoint& point) const {
    const auto& parts = PartsManager::instance()->parts(m_deck);
    for (int i = static_cast<int>(parts.size()) - 1; i >= 0; --i) {
        if (point.x() >= rectOf(parts[i]).left()) {
            return i;
        }
    }
    return -1;
}

void PartsView::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const auto& parts = PartsManager::instance()->parts(m_deck);
    if (parts.empty()) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0x1c, 0x1f, 0x24));
        painter.drawRoundedRect(rect(), 3, 3);
        return;
    }
    const double now = PartsManager::instance()->seconds(m_deck);
    QFont font = painter.font();
    font.setPixelSize(10);
    font.setBold(true);
    painter.setFont(font);
    const QFontMetricsF metrics(font);
    for (const TrackPart& part : parts) {
        const QRectF area = rectOf(part);
        const bool current = now >= part.start && now < part.end;
        QColor color = partColor(part.kind);
        painter.setPen(Qt::NoPen);
        painter.setBrush(current ? color : color.darker(now >= part.end ? 320 : 190));
        painter.drawRoundedRect(area, 3, 3);
        const QString name = partName(part.kind).toUpper();
        if (metrics.horizontalAdvance(name) + 6 <= area.width()) {
            painter.setPen(current ? QColor(0x0b, 0x0c, 0x0e) : QColor(0xee, 0xf0, 0xf3));
            painter.drawText(area, Qt::AlignCenter, name);
        }
    }
}

void PartsView::mousePressEvent(QMouseEvent* pEvent) {
    if (pEvent->button() == Qt::LeftButton) {
        PartsManager::instance()->jumpTo(m_deck, partAt(pEvent->pos()));
    }
    pEvent->accept();
}

void PartsView::contextMenuEvent(QContextMenuEvent* pEvent) {
    pEvent->accept();
    PartsManager* pManager = PartsManager::instance();
    const int part = partAt(pEvent->pos());
    if (part < 0) {
        return;
    }
    const TrackPointer pTrack = pManager->track(m_deck);
    const PartKind now = pManager->parts(m_deck)[part].kind;
    QMenu menu(this);
    const auto same = [this, pManager, pTrack] {
        return pManager->track(m_deck) == pTrack; // il brano può cambiare a menu aperto
    };
    for (const PartKind kind : {PartKind::Intro, PartKind::Verse, PartKind::Build, PartKind::Drop, PartKind::Break, PartKind::Outro}) {
        QPixmap icon(12, 12);
        icon.fill(partColor(kind));
        QAction* pAction = menu.addAction(icon, partName(kind), this, [this, pManager, same, part, kind] {
            if (same()) {
                pManager->rename(m_deck, part, kind);
            }
        });
        pAction->setCheckable(true);
        pAction->setChecked(kind == now);
    }
    menu.addSeparator();
    if (part > 0) {
        menu.addAction(QStringLiteral("Unisci alla parte prima"), this, [this, pManager, same, part] {
            if (same()) {
                pManager->joinPrevious(m_deck, part);
            }
        });
    }
    menu.addAction(QStringLiteral("Metti un cue su ogni parte"), this, [this, pManager, same] {
        if (same()) {
            pManager->addCues(m_deck);
        }
    });
    menu.addAction(QStringLiteral("Torna a quelle trovate da Djing"), this, [this, pManager, same] {
        if (same()) {
            pManager->reset(m_deck);
        }
    });
    menu.exec(pEvent->globalPos());
}

bool PartsView::event(QEvent* pEvent) {
    if (pEvent->type() == QEvent::ToolTip) {
        const auto* pHelp = static_cast<QHelpEvent*>(pEvent);
        const auto& parts = PartsManager::instance()->parts(m_deck);
        const int part = partAt(pHelp->pos());
        if (part >= 0) {
            const int start = static_cast<int>(parts[part].start);
            QToolTip::showText(pHelp->globalPos(),
                    QStringLiteral("%1, da %2:%3. Clic: vai lì. Tasto destro: correggi o metti i cue")
                            .arg(partName(parts[part].kind))
                            .arg(start / 60)
                            .arg(start % 60, 2, 10, QChar('0')),
                    this);
        }
        return true;
    }
    return QWidget::event(pEvent);
}

// ----------------------------------------------------------- conto alla rovescia

NextPartView::NextPartView(QWidget* pParent, const QString& group)
        : QWidget(pParent),
          WBaseWidget(this),
          m_deck(deckOf(group)) {
    connect(&m_timer, &QTimer::timeout, this, [this] {
        PartKind kind = PartKind::None;
        const int beats = PartsManager::instance()->nextPart(m_deck, &kind);
        if (beats != m_beats || kind != m_kind) {
            m_beats = beats;
            m_kind = kind;
            QWidget::update();
        }
    });
    m_timer.start(50);
}

void NextPartView::paintEvent(QPaintEvent*) {
    if (m_beats < 0) {
        return;
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor color = partColor(m_kind);
    const bool soon = m_beats <= 16;
    painter.setPen(Qt::NoPen);
    painter.setBrush(soon ? color : QColor(0x1c, 0x1f, 0x24));
    painter.drawRoundedRect(rect(), 4, 4);
    QFont font = painter.font();
    font.setPixelSize(11);
    font.setBold(true);
    painter.setFont(font);
    painter.setPen(soon ? QColor(0x0b, 0x0c, 0x0e) : color);
    painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("%1 %2").arg(partName(m_kind).toUpper()).arg(m_beats));
}

} // namespace djing
