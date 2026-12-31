#include "djing/controller/keyassign.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <cmath>

#include "control/controlobject.h"
#include "control/controlproxy.h"
#include "controllers/midi/midicontroller.h"
#include "djing/controller/controllerwatch.h"
#include "moc_keyassign.cpp"

namespace djing {

namespace {

KeyAssignments* s_pInstance = nullptr;

// Hercules DJControl AIR+: tasti dei due lati, Shift, e cosa non si può cambiare
constexpr int kSideNotes[2] = {0x01, 0x1C}; // 26 tasti per lato, nello stesso ordine
constexpr int kSideNoteCount = 0x1B;
constexpr int kPads[2] = {0x44, 0x4C};
constexpr int kPadCount = 8;
constexpr int kShiftNotes[2] = {0x14, 0x2F};
constexpr int kJogTouch[2] = {0x1B, 0x36};
constexpr int kKnobPairs[][2] = {{0x02, 0x09}, {0x04, 0x0A}, {0x05, 0x0B}, {0x06, 0x0C}, {0x07, 0x0D}, {0x08, 0x0E}};
constexpr int kAirSensor = 0x0F;
constexpr int kFirstWheel = 0x66; // jog e Browse girano senza fine

int shiftSide(int note) {
    return note == kShiftNotes[0] ? 0 : note == kShiftNotes[1] ? 1 : -1;
}

bool isAirKnob(int number) {
    return number >= 0x01 && number <= 0x0F;
}

/// Il comando che dice se la luce del tasto va accesa.
ConfigKey lightFor(const ConfigKey& control) {
    static const QHash<QString, QString> kLights = {
            {QStringLiteral("play"), QStringLiteral("play_indicator")},
            {QStringLiteral("cue_default"), QStringLiteral("cue_indicator")},
            {QStringLiteral("beatsync_tempo"), QStringLiteral("bpm_matched")},
            {QStringLiteral("beatloop_activate"), QStringLiteral("loop_enabled")},
            {QStringLiteral("reloop_toggle"), QStringLiteral("loop_enabled")}};
    static const QRegularExpression kHotcue(QStringLiteral("^(hotcue_\\d+)_activate$"));
    static const QRegularExpression kLoop(QStringLiteral("^(beatloop_[\\d.]+)_toggle$"));
    ConfigKey light = control;
    if (const QString item = kLights.value(control.item); !item.isEmpty()) {
        light.item = item;
    } else if (const auto hotcue = kHotcue.match(control.item); hotcue.hasMatch()) {
        light.item = hotcue.captured(1) + QStringLiteral("_status");
    } else if (const auto loop = kLoop.match(control.item); loop.hasMatch()) {
        light.item = loop.captured(1) + QStringLiteral("_enabled");
    }
    return ControlObject::exists(light) ? light : control;
}

} // namespace

// --------------------------------------------------------------------- tasti

QString PhysicalKey::toString() const {
    return QStringLiteral("%1:%2%3").arg(status).arg(number).arg(shift ? QStringLiteral(":shift") : QString());
}

PhysicalKey PhysicalKey::fromString(const QString& text) {
    const QStringList parts = text.split(QChar(':'));
    if (parts.size() < 2) {
        return {};
    }
    return {parts[0].toInt(), parts[1].toInt(), parts.size() > 2};
}

int keySide(const PhysicalKey& key) {
    if (key.isKnob()) {
        for (const auto& pair : kKnobPairs) {
            for (int side = 0; side < 2; ++side) {
                if (key.number == pair[side]) {
                    return side;
                }
            }
        }
        return -1;
    }
    for (int side = 0; side < 2; ++side) {
        if ((key.number >= kSideNotes[side] && key.number < kSideNotes[side] + kSideNoteCount) ||
                (key.number >= kPads[side] && key.number < kPads[side] + kPadCount)) {
            return side;
        }
    }
    return -1;
}

PhysicalKey mirrored(const PhysicalKey& key) {
    const int side = keySide(key);
    if (side < 0) {
        return {};
    }
    PhysicalKey other = key;
    if (key.isKnob()) {
        for (const auto& pair : kKnobPairs) {
            if (key.number == pair[side]) {
                other.number = pair[1 - side];
            }
        }
    } else {
        const bool pad = key.number >= kPads[0];
        const auto& starts = pad ? kPads : kSideNotes;
        other.number = key.number - starts[side] + starts[1 - side];
    }
    return other;
}

namespace {
// [Channel1], [Channel1_Stem2], [EqualizerRack1_[Channel1]_Effect1], [EffectRack1_EffectUnit1]
const QRegularExpression kDeckInGroup(QStringLiteral("(Channel|EffectUnit)(\\d+)"));
// [Djing],pad_cue1 e simili
const QRegularExpression kDeckInItem(QStringLiteral("^(pad_[a-z]+|fx_params)(\\d)$"));
const QRegularExpression kDeckInRouting(QStringLiteral("^group_\\[Channel(\\d+)"));
} // namespace

int deckOf(const ConfigKey& control) {
    if (const auto match = kDeckInGroup.match(control.group); match.hasMatch()) {
        return match.captured(2).toInt();
    }
    if (const auto match = kDeckInItem.match(control.item); match.hasMatch()) {
        return match.captured(2).toInt();
    }
    return 0;
}

ConfigKey onDeck(const ConfigKey& control, int from, int to) {
    ConfigKey result = control;
    const auto replace = [from, to](QString& text, const QString& word) {
        const QRegularExpression number(word + QString::number(from) + QStringLiteral("(?!\\d)"));
        text.replace(number, word + QString::number(to));
    };
    replace(result.group, QStringLiteral("Channel"));
    replace(result.group, QStringLiteral("EffectUnit"));
    replace(result.item, QStringLiteral("Channel"));
    if (const auto match = kDeckInItem.match(control.item);
            match.hasMatch() && match.captured(2).toInt() == from) {
        result.item = match.captured(1) + QString::number(to);
    }
    return result;
}

// ------------------------------------------------------------- assegnazioni

KeyAssignments* KeyAssignments::instance() {
    return s_pInstance;
}

KeyAssignments::KeyAssignments(const QString& file, QObject* pParent)
        : QObject(pParent),
          m_file(file) {
    s_pInstance = this;
    QFile saved(m_file);
    if (!saved.open(QIODevice::ReadOnly)) {
        return;
    }
    const QJsonObject devices = QJsonDocument::fromJson(saved.readAll()).object();
    for (auto device = devices.begin(); device != devices.end(); ++device) {
        const QJsonObject keys = device.value().toObject();
        for (auto key = keys.begin(); key != keys.end(); ++key) {
            const QJsonObject value = key.value().toObject();
            KeyAction action;
            action.control = ConfigKey(value.value(QStringLiteral("gruppo")).toString(),
                    value.value(QStringLiteral("comando")).toString());
            action.name = value.value(QStringLiteral("nome")).toString();
            action.physical = value.value(QStringLiteral("tasto")).toString();
            action.followDeck = value.value(QStringLiteral("segue_il_deck")).toBool();
            if (action.control.isValid() && PhysicalKey::fromString(key.key()).isValid()) {
                m_devices[device.key()].insert(key.key(), action);
            }
        }
    }
}

KeyAssignments::~KeyAssignments() {
    s_pInstance = nullptr;
}

QString KeyAssignments::deviceKey(const QString& controllerName) {
    // Windows mette davanti un numero quando si cambia porta USB: "2- DJControl AIR+"
    static const QRegularExpression kPort(QStringLiteral("^\\d+\\s*-\\s*"));
    return QString(controllerName).remove(kPort).trimmed();
}

QHash<QString, KeyAction> KeyAssignments::all(const QString& device) const {
    const QMutexLocker lock(&m_mutex);
    return m_devices.value(device);
}

void KeyAssignments::set(const QString& device, const PhysicalKey& key, const KeyAction& action) {
    {
        const QMutexLocker lock(&m_mutex);
        m_devices[device].insert(key.toString(), action);
        save();
    }
    emit changed();
}

void KeyAssignments::remove(const QString& device, const PhysicalKey& key) {
    {
        const QMutexLocker lock(&m_mutex);
        m_devices[device].remove(key.toString());
        save();
    }
    emit changed();
}

void KeyAssignments::clear(const QString& device) {
    {
        const QMutexLocker lock(&m_mutex);
        m_devices.remove(device);
        save();
    }
    emit changed();
}

void KeyAssignments::setLearning(bool learning) {
    m_learning = learning;
}

void KeyAssignments::save() {
    QJsonObject devices;
    for (auto device = m_devices.cbegin(); device != m_devices.cend(); ++device) {
        QJsonObject keys;
        for (auto key = device->cbegin(); key != device->cend(); ++key) {
            keys.insert(key.key(),
                    QJsonObject{{QStringLiteral("tasto"), key->physical},
                            {QStringLiteral("nome"), key->name},
                            {QStringLiteral("gruppo"), key->control.group},
                            {QStringLiteral("comando"), key->control.item},
                            {QStringLiteral("segue_il_deck"), key->followDeck}});
        }
        devices.insert(device.key(), keys);
    }
    QSaveFile file(m_file);
    if (!file.open(QIODevice::WriteOnly) ||
            file.write(QJsonDocument(devices).toJson()) < 0 || !file.commit()) {
        qWarning() << "Djing: non riesco a salvare i tasti in" << m_file;
    }
}

// -------------------------------------------------------- dentro il controller

KeyLayer::KeyLayer(MidiController* pController, const QHash<int, QString>& names)
        : m_pController(pController),
          m_device(KeyAssignments::deviceKey(pController->getName())),
          m_names(names),
          m_airPlus(isAirPlus(pController->getName())) {
    for (int side = 0; side < 2; ++side) {
        // la mappatura scrive qui quando un lato passa da A a C o da B a D
        auto pDeck = std::make_unique<ControlProxy>(QStringLiteral("[Djing]"),
                QStringLiteral("controller_deck%1").arg(side + 1),
                nullptr,
                ControlFlag::AllowMissingOrInvalid);
        pDeck->connectValueChanged(this, [this] {
            m_knobs.clear();
            lights();
        });
        m_decks.push_back(std::move(pDeck));
    }
    if (auto* pStore = KeyAssignments::instance()) {
        connect(pStore, &KeyAssignments::changed, this, &KeyLayer::reload, Qt::QueuedConnection);
    }
    reload();
}

KeyLayer::~KeyLayer() {
    const QSet<int> lit = m_lit;
    m_lights.clear();
    for (const int number : lit) {
        m_pController->djingSend(0x90, static_cast<unsigned char>(number), 0);
    }
}

void KeyLayer::reload() {
    const auto* pStore = KeyAssignments::instance();
    m_actions = pStore ? pStore->all(m_device) : QHash<QString, KeyAction>();
    m_knobs.clear();
    lights();
}

ConfigKey KeyLayer::target(const KeyAction& action, int side) const {
    if (!action.followDeck || side < 0) {
        return action.control;
    }
    const int current = static_cast<int>(m_decks[side]->get());
    const ConfigKey moved = current > 0
            ? onDeck(action.control, side + 1, current)
            : action.control;
    return ControlObject::exists(moved) ? moved : action.control;
}

void KeyLayer::light(int number, bool on) {
    if (on) {
        m_lit.insert(number);
    } else {
        m_lit.remove(number);
    }
    m_pController->djingSend(0x90, static_cast<unsigned char>(number), on ? 0x7F : 0x00);
}

void KeyLayer::lights() {
    m_lights.clear();
    QSet<int> owned;
    for (auto it = m_actions.cbegin(); it != m_actions.cend(); ++it) {
        const PhysicalKey key = PhysicalKey::fromString(it.key());
        if (key.isKnob() || key.shift) {
            continue;
        }
        owned.insert(key.number);
        auto pLight = std::make_unique<ControlProxy>(
                lightFor(target(it.value(), m_airPlus ? keySide(key) : -1)),
                nullptr,
                ControlFlag::AllowMissingOrInvalid);
        const int number = key.number;
        pLight->connectValueChanged(this, [this, number](double value) {
            light(number, value > 0);
        });
        light(number, pLight->get() > 0);
        m_lights.push_back(std::move(pLight));
    }
    // i tasti tornati com'erano riprendono la luce che voleva la mappatura
    for (const int number : std::as_const(m_ownedLights)) {
        if (!owned.contains(number)) {
            m_lit.remove(number);
            m_pController->djingSend(0x90,
                    static_cast<unsigned char>(number),
                    m_scriptLights.value(number, 0));
        }
    }
    m_ownedLights = owned;
}

bool KeyLayer::holdsLight(unsigned char status, unsigned char number, unsigned char value) {
    if (status != 0x90) {
        return false;
    }
    m_scriptLights.insert(number, value);
    return m_ownedLights.contains(number);
}

bool KeyLayer::receive(unsigned char status, unsigned char number, unsigned char value) {
    const int kind = status & 0xF0;
    if (kind != 0x80 && kind != 0x90 && kind != 0xB0) {
        return false;
    }
    auto* pStore = KeyAssignments::instance();
    if (!pStore) {
        return false;
    }
    if (kind != 0xB0) {
        const bool down = kind == 0x90 && value > 0;
        const int note = 0x90 | (status & 0x0F);
        if (m_airPlus) {
            if (const int side = shiftSide(number); side >= 0) {
                m_shift = down ? m_shift | (1 << side) : m_shift & ~(1 << side);
                return false; // Shift resta sempre Shift
            }
        }
        PhysicalKey key{note, number, m_shift != 0};
        if (down && pStore->isLearning()) {
            const bool jog = m_airPlus && (number == kJogTouch[0] || number == kJogTouch[1]);
            m_held.insert(note << 8 | number, ConfigKey());
            emit pStore->pressed(m_device, key.toString(), m_names.value(note << 8 | number), !jog);
            return true;
        }
        return press(key, down);
    }

    int base = number;
    const bool fine = number >= 0x20 && number < 0x40 && (!m_airPlus || isAirKnob(number - 0x20));
    if (fine) {
        base = number - 0x20;
    }
    PhysicalKey key{status, base, m_shift != 0};
    if (pStore->isLearning()) {
        const bool wheel = m_airPlus && base >= kFirstWheel;
        // una manopola ferma può tremare di un passo: si sceglie solo quella che si muove davvero
        Knob& knob = m_knobs[key.toString()];
        if (!fine) {
            if (knob.coarse < 0) {
                knob.coarse = value;
            }
            if (wheel || std::abs(knob.coarse - value) >= 3) {
                knob.coarse = value;
                emit pStore->pressed(m_device, key.toString(), m_names.value(status << 8 | base), !wheel);
            }
        }
        return true;
    }
    if (!m_actions.contains(key.toString())) {
        key.shift = false; // con Shift premuto una manopola fa quello che fa sempre
        if (!m_actions.contains(key.toString())) {
            return false;
        }
    }
    Knob& knob = m_knobs[key.toString()];
    if (fine) {
        if (knob.coarse < 0) {
            return true;
        }
        knob.fine = true;
        return turn(key, base, (knob.coarse * 128 + value) / 16383.0);
    }
    knob.coarse = value;
    return knob.fine || turn(key, base, value / 127.0);
}

bool KeyLayer::press(const PhysicalKey& key, bool down) {
    const int id = key.status << 8 | key.number;
    if (!down) {
        const auto held = m_held.find(id);
        if (held == m_held.end()) {
            return false;
        }
        const ConfigKey control = *held;
        m_held.erase(held);
        if (auto* pControl = control.isValid() ? ControlObject::getControl(control) : nullptr) {
            pControl->setValueFromMidi(MidiOpCode::NoteOff, 0);
        }
        return true;
    }
    const auto action = m_actions.constFind(key.toString());
    if (action == m_actions.constEnd()) {
        return false;
    }
    const ConfigKey control = target(*action, m_airPlus ? keySide(key) : -1);
    m_held.insert(id, control);
    if (auto* pControl = ControlObject::getControl(control, ControlFlag::AllowMissingOrInvalid)) {
        pControl->setValueFromMidi(MidiOpCode::NoteOn, 127);
    }
    return true;
}

bool KeyLayer::turn(const PhysicalKey& key, int number, double position) {
    const KeyAction action = m_actions.value(key.toString());
    auto* pControl = ControlObject::getControl(
            target(action, m_airPlus ? keySide(key) : -1), ControlFlag::AllowMissingOrInvalid);
    if (!pControl) {
        return true;
    }
    Knob& knob = m_knobs[key.toString()];
    const double current = pControl->getParameter();
    if (knob.sent >= 0 && std::abs(current - knob.sent) > 0.02) {
        knob.caught = false; // qualcun altro ha mosso il comando
    }
    if (!knob.caught) {
        // niente salti: si riparte quando la manopola passa dal valore sullo schermo.
        // Il sensore AIR non ha una posizione da raggiungere
        knob.caught = (m_airPlus && number == kAirSensor) || std::abs(position - current) < 0.03 ||
                (knob.last >= 0 && (knob.last - current) * (position - current) <= 0);
    }
    knob.last = position;
    if (knob.caught) {
        pControl->setParameterFrom(position);
        knob.sent = pControl->getParameter();
    }
    return true;
}

} // namespace djing
