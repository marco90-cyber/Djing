#pragma once

// Calcolo degli stem dal deck: coda, scaricamento dei modelli, avanzamento e
// passaggio al brano a 4 parti senza perdere il punto in cui sta suonando.
// Licenza: GPL-2.0-or-later

#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QObject>
#include <QTimer>
#include <memory>
#include <vector>

#include "djing/deck/stemstore.h"
#include "preferences/usersettings.h"
#include "track/track_decl.h"

class BaseTrackPlayer;
class ControlObject;
class ControlPotmeter;
class ControlProxy;
class ControlPushButton;
class PlayerManager;
class QNetworkAccessManager;
class QNetworkReply;
class QProcess;

namespace djing {

class StemManager : public QObject {
    Q_OBJECT
  public:
    enum State { Empty = 0, // nessuno stem
        Working = 1,
        Ready = 2,  // calcolati, si caricano al prossimo tocco
        Loaded = 3, // in uso
        Failed = 4 };
    enum Phase { Waiting = 0,
        Downloading = 1,
        Computing = 2 };

    StemManager(UserSettingsPointer pConfig,
            PlayerManager* pPlayerManager,
            QObject* pParent = nullptr);
    ~StemManager() override;

    static StemManager* instance();

    /// Da richiamare dopo un cambio nella pagina delle impostazioni.
    void loadSettings();
    /// Spazio massimo per gli stem, in GB. 0 = senza limite.
    static constexpr int kDefaultLimit = 20;
    QString defaultFolder() const;
    QString lastResult() const {
        return m_lastResult;
    }
    static ConfigKey key(const char* name);

  signals:
    void resultChanged();

  private:
    struct Deck {
        QString group;
        BaseTrackPlayer* pPlayer = nullptr;
        std::unique_ptr<ControlObject> pState;
        std::unique_ptr<ControlObject> pPhase;
        std::unique_ptr<ControlObject> pPercent;
        std::unique_ptr<ControlObject> pProgress;
        std::unique_ptr<ControlObject> pQuality;
        std::unique_ptr<ControlPushButton> pMake;
        std::unique_ptr<ControlPushButton> pBetter;
        std::vector<std::unique_ptr<ControlPushButton>> presets;
        std::vector<std::unique_ptr<ControlProxy>> mutes;
        std::unique_ptr<ControlPushButton> pMatching;
        std::unique_ptr<ControlPushButton> pRange;
        std::unique_ptr<ControlProxy> pRateRange;
        std::unique_ptr<ControlPotmeter> pBeatOffset;
        std::unique_ptr<ControlObject> pBeatState;
        std::unique_ptr<ControlObject> pBpmMatched;
        std::unique_ptr<ControlProxy> pPlay;
        std::unique_ptr<ControlProxy> pBpm;
        std::unique_ptr<ControlProxy> pBeatDistance;
        QString location;
        stems::Quality found = stems::None;
        bool failed = false;
    };
    struct Job {
        TrackPointer pTrack;
        QString location;
        stems::Quality quality = stems::Fast;
    };

    void addDecks();
    void refresh(Deck& deck);
    void refreshPresets(Deck& deck);
    void applyPreset(Deck& deck, int preset);
    void make(Deck& deck, bool better);
    void load(Deck& deck);
    void showMatches();
    void updateBeatOffsets();

    void enqueue(const TrackPointer& pTrack, stems::Quality quality);
    void startNext();
    void nextModel();
    void downloadFinished();
    void exportTrack();
    void compute();
    void readHelper();
    void finish(const QString& error);
    void trim();
    void cancelCurrent();
    void setProgress(Phase phase, double value);
    QString modelFolder() const;

    UserSettingsPointer m_pConfig;
    PlayerManager* m_pPlayerManager;
    std::vector<std::unique_ptr<Deck>> m_decks;
    std::vector<std::unique_ptr<ControlPushButton>> m_effectPanels;
    std::unique_ptr<ControlObject> m_pMatches;
    std::unique_ptr<ControlPushButton> m_pAuto; // calcola gli stem dei brani nuovi al caricamento
    std::vector<Job> m_queue;
    std::unique_ptr<Job> m_pJob;
    int m_jobId = 0;
    Phase m_phase = Waiting;
    double m_progress = 0;
    QStringList m_missingModels;
    int m_modelCount = 0;
    QNetworkAccessManager* m_pNetwork = nullptr;
    QNetworkReply* m_pReply = nullptr;
    QFile m_download;
    QCryptographicHash m_downloadHash{QCryptographicHash::Sha256};
    QProcess* m_pHelper = nullptr;
    int m_sampleRate = 0;
    QString m_helperError;
    QString m_device;
    QString m_lastResult;
    QElapsedTimer m_elapsed;
    QTimer m_beatTimer;
};

} // namespace djing
