#pragma once

// Trova da sola BPM e tonalità dei brani che non li hanno ancora, quando nessun deck suona.
// Licenza: GPL-2.0-or-later

#include <QElapsedTimer>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <deque>
#include <memory>

#include "analyzer/trackanalysisscheduler.h"
#include "preferences/usersettings.h"

class ControlObject;
class ControlPushButton;
class Library;

namespace djing {

class AutoAnalysis : public QObject {
    Q_OBJECT
  public:
    AutoAnalysis(UserSettingsPointer pConfig, Library* pLibrary, QObject* pParent = nullptr);
    ~AutoAnalysis() override;

  private:
    void check();
    void search();
    void startBatch();
    void batchFinished();
    void showLeft();
    void loadTried();
    void saveTried() const;
    QString triedFile() const;

    UserSettingsPointer m_pConfig;
    Library* m_pLibrary;
    std::unique_ptr<ControlPushButton> m_pEnabled;
    std::unique_ptr<ControlObject> m_pLeft;
    TrackAnalysisScheduler::Pointer m_pScheduler;
    std::deque<int> m_queue;
    QList<int> m_batch;
    QSet<int> m_tried; // brani già ascoltati senza trovare BPM o tonalità
    int m_batchDone = 0;
    bool m_running = false;
    bool m_scanning = false;
    QElapsedTimer m_quiet;  // da quando nessun deck suona
    QElapsedTimer m_search; // dall'ultima ricerca
    QTimer m_timer;
};

} // namespace djing
