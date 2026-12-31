#pragma once

// Il controller Hercules AIR+ parte da solo: si accende con la sua mappatura al primo
// collegamento, anche a Djing già aperto, e se qualcosa non va un messaggio dice cosa.
// Licenza: GPL-2.0-or-later

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <memory>
#include <vector>

#include "preferences/usersettings.h"

class ControlObject;
class ControlPushButton;
class ControllerManager;

namespace djing {

/// Vero per i nomi con cui Windows chiama l'AIR+ ("DJControl AIR+", "2- DJControl AIR+"...).
bool isAirPlus(const QString& name);

/// La prima volta che si vede l'AIR+ lo accende con la mappatura di Djing. Dopo, decide il DJ.
void enableAirPlusOnce(const UserSettingsPointer& pConfig,
        const QString& name,
        const QString& deviceName,
        const QString& mappingsPath);

class AssignWindow;
class KeyAssignments;

class ControllerWatch : public QObject {
    Q_OBJECT
  public:
    ControllerWatch(std::shared_ptr<ControllerManager> pManager,
            const QString& settingsPath,
            QObject* pParent = nullptr);
    ~ControllerWatch() override;

  private:
    enum class State {
        Absent,
        Working,
        NoDriver, // collegato alla USB, ma Windows non ha le sue porte MIDI
        Busy,     // lo tiene aperto un altro programma
        Off,      // spento nelle preferenze
    };

    void check();
    void rescan();
    State state() const;
    void explain(State state);
    void showKeys();

    std::shared_ptr<ControllerManager> m_pManager;
    std::unique_ptr<ControlObject> m_pState;
    std::unique_ptr<ControlPushButton> m_pHelp;
    std::unique_ptr<ControlPushButton> m_pKeys;
    std::unique_ptr<ControlPushButton> m_pVinyl; // jog: scratch o spinta. Serve prima della grafica
    std::unique_ptr<ControlObject> m_decks[2]; // deck comandato da ogni lato
    std::vector<std::unique_ptr<ControlObject>> m_extra; // le funzioni dello script, da dare ai tasti
    std::unique_ptr<KeyAssignments> m_pAssignments;
    QPointer<AssignWindow> m_pWindow;
    QTimer m_timer;
    QString m_ports;     // porte MIDI all'ultima ricerca
    QString m_lastPorts; // porte MIDI all'ultimo giro
    int m_sameState = 0;
    State m_state = State::Absent;
    bool m_noDriverShown = false;
    bool m_busyShown = false;
};

} // namespace djing
