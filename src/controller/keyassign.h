#pragma once

// I tasti e le luci del controller scelti dal DJ. Stanno sopra lo script: un tasto cambiato fa
// quello che ha scelto lui, tutti gli altri restano come sono.
// Licenza: GPL-2.0-or-later

#include <QHash>
#include <QMap>
#include <QMutex>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <atomic>
#include <map>
#include <memory>
#include <vector>

#include "preferences/configobject.h"

class ControlObject;
class ControlProxy;
class MidiController;

namespace djing {

/// Un tasto, una manopola o una luce del controller. Con Shift, o tenuto premuto, è un tasto a sé.
struct PhysicalKey {
    static constexpr int kLight = 0x190; // fuori dai codici MIDI

    int status = 0; // 0x90 tasto, 0xB0 manopola (con il canale), kLight luce
    int number = 0;
    bool shift = false;
    bool hold = false;

    bool isKnob() const {
        return (status & 0x1F0) == 0xB0;
    }
    bool isLight() const {
        return status == kLight;
    }
    bool isValid() const {
        return status != 0;
    }
    QString toString() const;
    static PhysicalKey fromString(const QString& text);
    bool operator==(const PhysicalKey& other) const = default;
};

struct KeyAction {
    ConfigKey control;
    QString name;            // come si chiama sullo schermo
    QString physical;        // come si chiama il tasto sul controller
    bool followDeck = false; // vale per il deck comandato da quel lato, anche C o D
    double equals = 0;       // luci: accesa solo a questo valore, 0 = quando il comando è acceso
    bool blink = false;      // luci: lampeggia invece di restare fissa
    int holdMillis = 500;    // tenuto premuto: dopo quanto scatta
};

using KeyMap = QHash<QString, KeyAction>;

/// Il lato del controller a cui appartiene il tasto: 0 = A, 1 = B, -1 = nessuno.
int keySide(const PhysicalKey& key);
/// Lo stesso tasto sull'altro lato, se c'è.
PhysicalKey mirrored(const PhysicalKey& key);
/// Il numero del deck a cui si riferisce il comando, 0 se nessuno.
int deckOf(const ConfigKey& control);
/// Lo stesso comando su un altro deck.
ConfigKey onDeck(const ConfigKey& control, int from, int to);

/// Le mappature, salvate in tasti.json. Si può usare da ogni thread.
class KeyAssignments : public QObject {
    Q_OBJECT
  public:
    static KeyAssignments* instance();
    explicit KeyAssignments(const QString& file, QObject* pParent = nullptr);
    ~KeyAssignments() override;

    /// I tasti della mappatura attiva.
    KeyMap all(const QString& device) const;
    /// I tasti della mappatura pronta da cui è nata quella attiva.
    KeyMap base(const QString& device) const;
    void set(const QString& device, const QHash<PhysicalKey, KeyAction>& keys);
    void remove(const QString& device, const QList<PhysicalKey>& keys);

    QString active() const;
    void setActive(const QString& name);
    QStringList mappings() const; // prima quelle pronte, poi le sue
    /// Una mappatura pronta non si modifica: al primo cambio se ne fa una copia.
    bool isReady(const QString& name) const;
    void saveAs(const QString& name);
    void removeMapping(const QString& name);

    /// Con la finestra aperta, premere un tasto lo sceglie nell'elenco.
    void setListening(bool listening) {
        m_listening = listening;
    }
    bool isListening() const {
        return m_listening;
    }
    /// Vero se intanto i tasti non devono suonare.
    void setSilent(bool silent) {
        m_silent = silent;
    }
    bool isSilent() const {
        return m_silent;
    }

    static QString deviceKey(const QString& controllerName);

  signals:
    void changed();
    void pressed(const QString& device, const QString& key, const QString& name);

  private:
    using Devices = QHash<QString, KeyMap>;

    KeyMap current(const QString& device) const;
    Devices& editable(const QString& device);
    void save();

    const QString m_file;
    mutable QMutex m_mutex;
    QMap<QString, Devices> m_mappings; // le sue
    QMap<QString, QString> m_bases; // da quale mappatura pronta è partita ognuna
    QString m_active;
    std::atomic<bool> m_listening{false};
    std::atomic<bool> m_silent{false};
};

inline size_t qHash(const PhysicalKey& key, size_t seed = 0) {
    return ::qHash(key.status << 10 | key.number << 2 | (key.shift ? 2 : 0) | (key.hold ? 1 : 0), seed);
}

/// Vive dentro il controller aperto, nel suo thread, fra i tasti e lo script.
class KeyLayer : public QObject {
    Q_OBJECT
  public:
    KeyLayer(MidiController* pController, const QHash<int, QString>& names);
    ~KeyLayer() override;

    /// Vero se il messaggio è stato usato qui e lo script non lo deve vedere.
    /// Con Shift bloccato può cambiare il numero del tasto in quello della versione Shift.
    bool receive(unsigned char status, unsigned char& number, unsigned char value);
    /// Vero se la luce è stata scelta dal DJ: lo script non la tocca.
    bool holdsLight(unsigned char status, unsigned char number, unsigned char value);

  private:
    struct Knob {
        int coarse = -1;
        bool fine = false;
        bool caught = false; // la manopola ha raggiunto il valore sullo schermo
        double last = -1;
        double sent = -1;
    };
    struct Light {
        std::unique_ptr<ControlProxy> pControl;
        double equals = 0;
        bool blink = false;
        int state = 0; // 0 spenta, 1 accesa, 2 lampeggia
    };
    struct Held {
        ConfigKey control;             // comando premuto adesso
        ConfigKey tap;                 // da premere se si lascia prima del tempo
        std::unique_ptr<QTimer> pWait; // aspetta che il tasto sia tenuto premuto
    };

    void reload();
    void lights();
    void updateLight(int number);
    bool shiftKey(int side, bool down);
    bool press(const PhysicalKey& key, bool down);
    bool turn(const PhysicalKey& key, double position);
    bool wheel(const PhysicalKey& key, int value);
    void send(const ConfigKey& control, bool down);
    ConfigKey target(const KeyAction& action, int side) const;
    void light(int number, bool on);

    MidiController* m_pController;
    const QString m_device;
    const QHash<int, QString> m_names; // stato << 8 | numero -> nome dalla mappatura
    const bool m_airPlus;
    KeyMap m_actions;
    std::map<int, Held> m_held; // tasti premuti e usati qui
    QHash<QString, Knob> m_knobs;
    QHash<int, unsigned char> m_scriptLights; // cosa voleva accendere lo script
    std::map<int, Light> m_lights;
    std::vector<std::unique_ptr<ControlProxy>> m_decks;
    std::unique_ptr<ControlProxy> m_pAir;
    QTimer m_blink;
    bool m_blinkOn = false;
    int m_shift = 0; // un bit per lato: Shift premuto o bloccato
    int m_locked = 0;
    bool m_shiftUsed = false; // con Shift premuto si è toccato altro
    qint64 m_shiftTime = 0;
};

} // namespace djing
