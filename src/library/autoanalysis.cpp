#include "djing/library/autoanalysis.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSqlQuery>
#include <QThread>
#include <algorithm>

#include "control/controlobject.h"
#include "control/controlpushbutton.h"
#include "library/library.h"
#include "library/trackcollectionmanager.h"
#include "moc_autoanalysis.cpp"
#include "util/db/dbconnectionpooled.h"
#include "util/logger.h"

namespace {

const mixxx::Logger kLogger("DjingAnalisi");
const QString kGroup = QStringLiteral("[Djing]");
constexpr int kDecks = 4;
constexpr int kCheckMillis = 2000;
constexpr int kFirstMillis = 20000;      // all'avvio prima si lascia lavorare il DJ
constexpr int kQuietMillis = 15000;      // pausa dopo l'ultimo brano suonato
constexpr int kSearchMillis = 60 * 1000; // ogni quanto si cercano brani nuovi
constexpr int kBatch = 40;

} // namespace

namespace djing {

AutoAnalysis::AutoAnalysis(UserSettingsPointer pConfig, Library* pLibrary, QObject* pParent)
        : QObject(pParent),
          m_pConfig(pConfig),
          m_pLibrary(pLibrary),
          m_pEnabled(std::make_unique<ControlPushButton>(
                  ConfigKey(kGroup, QStringLiteral("auto_analysis")), true, 1)),
          m_pLeft(std::make_unique<ControlObject>(
                  ConfigKey(kGroup, QStringLiteral("analysis_left")))),
          m_pScheduler(TrackAnalysisScheduler::NullPointer()) {
    m_pEnabled->setButtonMode(mixxx::control::ButtonMode::Toggle);
    loadTried();
    m_quiet.start();
    auto* const pTracks = m_pLibrary->trackCollectionManager();
    connect(pTracks, &TrackCollectionManager::libraryScanStarted, this, [this] { m_scanning = true; });
    connect(pTracks, &TrackCollectionManager::libraryScanFinished, this, [this] {
        m_scanning = false;
        m_search.invalidate(); // ci possono essere brani nuovi
    });
    connect(&m_timer, &QTimer::timeout, this, [this] { check(); });
    QTimer::singleShot(kFirstMillis, this, [this] { m_timer.start(kCheckMillis); });
}

AutoAnalysis::~AutoAnalysis() {
    if (m_pScheduler) {
        m_pScheduler->stop();
        m_pScheduler.reset();
    }
    saveTried();
}

QString AutoAnalysis::triedFile() const {
    return QDir(m_pConfig->getSettingsPath()).filePath(QStringLiteral("analisi.json"));
}

void AutoAnalysis::loadTried() {
    QFile file(triedFile());
    if (file.open(QIODevice::ReadOnly)) {
        for (const QJsonValue& value : QJsonDocument::fromJson(file.readAll()).array()) {
            m_tried.insert(value.toInt());
        }
    }
}

void AutoAnalysis::saveTried() const {
    QJsonArray list;
    for (const int id : m_tried) {
        list.append(id);
    }
    QSaveFile file(triedFile());
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(list).toJson(QJsonDocument::Compact));
        file.commit();
    }
}

void AutoAnalysis::check() {
    for (int deck = 1; deck <= kDecks; ++deck) {
        if (ControlObject::toBool(ConfigKey(
                    QStringLiteral("[Channel%1]").arg(deck), QStringLiteral("play")))) {
            m_quiet.restart();
            break;
        }
    }
    const bool work = m_pEnabled->toBool() && m_quiet.elapsed() >= kQuietMillis && !m_scanning;
    if (m_pScheduler) {
        // si ferma e riprende dallo stesso punto: mentre suoni il PC è tutto per la musica
        if (work != m_running) {
            m_running = work;
            work ? m_pScheduler->resume() : m_pScheduler->suspend();
        }
        showLeft();
        return;
    }
    if (!work) {
        showLeft();
        return;
    }
    if (m_queue.empty() && (!m_search.isValid() || m_search.elapsed() >= kSearchMillis)) {
        search();
    }
    if (!m_queue.empty()) {
        startBatch();
    }
    showLeft();
}

void AutoAnalysis::showLeft() {
    const int left = m_pEnabled->toBool()
            ? static_cast<int>(m_queue.size()) + std::max(0, static_cast<int>(m_batch.size()) - m_batchDone)
            : 0;
    if (static_cast<int>(m_pLeft->get()) != left) {
        m_pLeft->set(left);
    }
}

void AutoAnalysis::search() {
    m_search.start();
    QSqlQuery query(mixxx::DbConnectionPooled(m_pLibrary->dbConnectionPool()));
    // prima gli ultimi aggiunti: sono quelli che servono per la prossima serata
    query.prepare(QStringLiteral(
            "SELECT library.id FROM library "
            "INNER JOIN track_locations ON library.location = track_locations.id "
            "WHERE library.mixxx_deleted = 0 AND track_locations.fs_deleted = 0 "
            "AND (library.bpm IS NULL OR library.bpm <= 0 OR library.key_id IS NULL OR library.key_id <= 0) "
            "ORDER BY library.datetime_added DESC, library.id DESC"));
    if (!query.exec()) {
        kLogger.warning() << "Ricerca dei brani non riuscita";
        return;
    }
    while (query.next()) {
        const int id = query.value(0).toInt();
        if (!m_tried.contains(id)) {
            m_queue.push_back(id);
        }
    }
    if (!m_queue.empty()) {
        kLogger.info() << "Brani da ascoltare:" << m_queue.size();
    }
}

void AutoAnalysis::startBatch() {
    QList<AnalyzerScheduledTrack> tracks;
    m_batch.clear();
    m_batchDone = 0;
    int missing = 0;
    while (!m_queue.empty() && m_batch.size() < kBatch && missing < kBatch) {
        const int id = m_queue.front();
        m_queue.pop_front();
        QSqlQuery query(mixxx::DbConnectionPooled(m_pLibrary->dbConnectionPool()));
        query.prepare(QStringLiteral(
                "SELECT track_locations.location FROM library "
                "INNER JOIN track_locations ON library.location = track_locations.id WHERE library.id = ?"));
        query.addBindValue(id);
        if (!query.exec() || !query.next() || !QFileInfo::exists(query.value(0).toString())) {
            ++missing; // disco staccato o file tolto: si riprova un'altra volta
            continue;
        }
        m_batch.append(id);
        tracks.append(AnalyzerScheduledTrack(TrackId(QVariant(id))));
    }
    if (tracks.isEmpty()) {
        m_queue.clear();
        return;
    }
    // metà dei processori, al massimo 4: il PC resta pronto
    const int threads = std::clamp(QThread::idealThreadCount() / 2, 1, 4);
    // niente forme d'onda: peserebbero centinaia di MB, si fanno quando il brano va nel deck
    m_pScheduler = m_pLibrary->createTrackAnalysisScheduler(threads,
            static_cast<AnalyzerModeFlags>(AnalyzerModeFlags::WithBeats | AnalyzerModeFlags::LowPriority));
    connect(m_pScheduler.get(),
            &TrackAnalysisScheduler::progress,
            this,
            [this](AnalyzerProgress, int current, int) {
                m_batchDone = std::max(0, current - 1);
                showLeft();
            });
    connect(
            m_pScheduler.get(),
            &TrackAnalysisScheduler::finished,
            this,
            [this] { batchFinished(); },
            Qt::QueuedConnection);
    m_pScheduler->scheduleTracks(tracks);
    m_running = true;
    m_pScheduler->resume();
}

void AutoAnalysis::batchFinished() {
    if (!m_pScheduler) {
        return;
    }
    m_pScheduler.reset();
    for (const int id : std::as_const(m_batch)) {
        m_tried.insert(id);
    }
    m_batch.clear();
    m_batchDone = 0;
    m_running = false;
    saveTried();
    showLeft();
}

} // namespace djing
