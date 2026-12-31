#pragma once

// I tasti del controller riassegnati dal DJ. Stanno sopra la mappatura: un tasto cambiato fa
// quello che ha scelto lui, tutti gli altri restano come sono.
// Licenza: GPL-2.0-or-later

#include <QHash>
#include <QMutex>
#include <QObject>
#include <QSet>
#include <atomic>
#include <memory>
#include <vector>

#include "preferences/configobject.h"

class ControlObject;
class ControlProxy;
class MidiController;

namespace djing {

/// Un tasto o una manopola del controller. I tasti con Shift sono tasti a sé.
struct PhysicalKey {
    int status = 0; // 0x90 tasto, 0xB0 manopola o cursore (con il canale)
    int number = 0;
    bool shift = false;

    bool isKnob() const {
        return (status & 0xF0) == 0xB0;
    }
    bool isValid() const {
        return status != 0;
    }
    QString toString() const;
    static PhysicalKey fromString(const QString& text);
    bool operator==(const PhysicalKey& other) const {
        return status == other.status && number == other.number && shift == other.shift;
    }
};

struct KeyAction {
    ConfigKey control;
    QString name;            // come si chiama sullo schermo
    QString physical;        // come si chiama il tasto sul controller
    bool followDeck = false; // vale per il deck comandato da quel lato, anche C o D
};

/// Il lato del controller a cui appartiene il tasto: 0 = A, 1 = B, -1 = nessuno.
int keySide(const PhysicalKey& key);
/// Lo stesso tasto sull'altro lato, se c'è.
PhysicalKey mirrored(const PhysicalKey& key);
/// Il numero del deck a cui si riferisce il comando, 0 se nessuno.
int deckOf(const ConfigKey& control);
/// Lo stesso comando su un altro deck.
ConfigKey onDeck(const ConfigKey& control, int from, int to);

/// Tutte le assegnazioni, per controller, salvate in tasti.json. Si può usare da ogni thread.
class KeyAssignments : public QObject {
    Q_OBJECT
  public:
    static KeyAssignments* instance();
    explicit KeyAssignments(const QString& file, QObject* pParent = nullptr);
    ~KeyAssignments() override;

    QHash<QString, KeyAction> all(const QString& device) const;
    void set(const QString& device, const PhysicalKey& key, const KeyAction& action);
    void remove(const QString& device, const PhysicalKey& key);
    void clear(const QString& device);

    /// Con la finestra aperta i tasti si scelgono e non suonano.
    void setLearning(bool learning);
    bool isLearning() const {
        return m_learning;
    }

    static QString deviceKey(const QString& controllerName);

  signals:
    void changed();
    void pressed(const QString& device, const QString& key, const QString& name, bool assignable);

  private:
    void save();

    const QString m_file;
    mutable QMutex m_mutex;
    QHash<QString, QHash<QString, KeyAction>> m_devices;
    std::atomic<bool> m_learning{false};
};

/// Vive dentro il controller aperto, nel suo thread, fra i tasti e la mappatura.
class KeyLayer : public QObject {
    Q_OBJECT
  public:
    KeyLayer(MidiController* pController, const QHash<int, QString>& names);
    ~KeyLayer() override;

    /// Vero se il messaggio è stato usato qui e la mappatura non lo deve vedere.
    bool receive(unsigned char status, unsigned char number, unsigned char value);
    /// Vero se la luce appartiene a un tasto riassegnato: la mappatura non la tocca.
    bool holdsLight(unsigned char status, unsigned char number, unsigned char value);

  private:
    struct Knob {
        int coarse = -1;
        bool fine = false;
        bool caught = false; // la manopola ha raggiunto il valore sullo schermo
        double last = -1;
        double sent = -1;
    };

    void reload();
    void lights();
    bool press(const PhysicalKey& key, bool down);
    bool turn(const PhysicalKey& key, int number, double position);
    ConfigKey target(const KeyAction& action, int side) const;
    void light(int number, bool on);

    MidiController* m_pController;
    const QString m_device;
    const QHash<int, QString> m_names; // stato << 8 | numero -> nome dalla mappatura
    const bool m_airPlus;
    QHash<QString, KeyAction> m_actions;
    QHash<int, ConfigKey> m_held;    // tasti premuti e consumati qui
    QHash<QString, Knob> m_knobs;
    QHash<int, unsigned char> m_scriptLights; // cosa voleva accendere la mappatura
    std::vector<std::unique_ptr<ControlProxy>> m_lights;
    std::vector<std::unique_ptr<ControlProxy>> m_decks;
    QSet<int> m_lit;
    QSet<int> m_ownedLights; // luci dei tasti riassegnati
    int m_shift = 0; // un bit per lato
};

} // namespace djing
