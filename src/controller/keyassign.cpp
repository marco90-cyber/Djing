#include "djing/controller/keyassign.h"

#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <algorithm>
#include <cmath>

#include "control/controlobject.h"
#include "control/controlproxy.h"
#include "controllers/midi/midicontroller.h"
#include "djing/controller/catalog.h"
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
constexpr int kJogs[2] = {0x66, 0x67};
constexpr int kFxKeys = 8; // con Shift i tasti FX hanno un numero loro, più alto di 8
constexpr int kBeatLights[2] = {0x54, 0x58};
constexpr int kBlinkMillis = 260;
constexpr int kShiftTapMillis = 350; // Shift toccato da solo resta acceso
constexpr double kWheelStep = 0.004;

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
            {QStringLiteral("reloop_toggle"), QStringLiteral("loop_enabled")},
            {QStringLiteral("toggle_recording"), QStringLiteral("status")},
            {QStringLiteral("phrase_toggle"), QStringLiteral("play_on_phrase")},
            {QStringLiteral("slip_all"), QStringLiteral("slip_light")},
            {QStringLiteral("stem_eq_all"), QStringLiteral("stem_eq_light")},
            {QStringLiteral("controller_air"), QStringLiteral("controller_air_on")},
            {QStringLiteral("controller_filter1"), QStringLiteral("controller_filter_on1")},
            {QStringLiteral("controller_filter2"), QStringLiteral("controller_filter_on2")},
            {QStringLiteral("controller_switch1"), QStringLiteral("controller_cd1")},
            {QStringLiteral("controller_switch2"), QStringLiteral("controller_cd2")}};
    static const QRegularExpression kHotcue(QStringLiteral("^(hotcue_\\d+)_activate$"));
    static const QRegularExpression kLoop(QStringLiteral("^(beatloop_[\\d.]+)_toggle$"));
    static const QRegularExpression kPage(QStringLiteral("^(page_pad_\\d)$"));
    ConfigKey light = control;
    if (const QString item = kLights.value(control.item); !item.isEmpty()) {
        light.item = item;
    } else if (const auto hotcue = kHotcue.match(control.item); hotcue.hasMatch()) {
        light.item = hotcue.captured(1) + QStringLiteral("_status");
    } else if (const auto loop = kLoop.match(control.item); loop.hasMatch()) {
        light.item = loop.captured(1) + QStringLiteral("_enabled");
    } else if (const auto page = kPage.match(control.item); page.hasMatch()) {
        light.item = page.captured(1) + QStringLiteral("_light");
    }
    return ControlObject::exists(light) ? light : control;
}

} // namespace

// --------------------------------------------------------------------- tasti

QString PhysicalKey::toString() const {
    return QStringLiteral("%1:%2").arg(status).arg(number) +
            (shift ? QStringLiteral(":shift") : QString()) + (hold ? QStringLiteral(":premuto") : QString());
}

PhysicalKey PhysicalKey::fromString(const QString& text) {
    const QStringList parts = text.split(QChar(':'));
    if (parts.size() < 2) {
        return {};
    }
    return {parts[0].toInt(), parts[1].toInt(), parts.contains(QStringLiteral("shift")), parts.contains(QStringLiteral("premuto"))};
}

int keySide(const PhysicalKey& key) {
    if (key.isKnob()) {
        if (key.number == kJogs[0] || key.number == kJogs[1]) {
            return key.number - kJogs[0];
        }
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
                (key.number >= kPads[side] && key.number < kPads[side] + kPadCount) ||
                (key.isLight() && key.number >= kBeatLights[side] && key.number < kBeatLights[side] + 4)) {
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
        if (key.number == kJogs[side]) {
            other.number = kJogs[1 - side];
        }
        for (const auto& pair : kKnobPairs) {
            if (key.number == pair[side]) {
                other.number = pair[1 - side];
            }
        }
    } else {
        const auto& starts = key.number >= kBeatLights[0] ? kBeatLights
                : key.number >= kPads[0]                    ? kPads
                                                            : kSideNotes;
        other.number = key.number - starts[side] + starts[1 - side];
    }
    return other;
}

namespace {
// [Channel1], [Channel1_Stem2], [EqualizerRack1_[Channel1]_Effect1], [EffectRack1_EffectUnit1]
const QRegularExpression kDeckInGroup(QStringLiteral("(Channel|EffectUnit)(\\d+)"));
// [Djing],pad_cue1 e simili
const QRegularExpression kDeckInItem(QStringLiteral("^(pad_[a-z]+|fx_params|fx_amount|fx_second|controller_switch|controller_filter|controller_filter_on|controller_cd)(\\d)$"));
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

// --------------------------------------------------------------- mappature

namespace {

QJsonObject toJson(const KeyMap& keys) {
    QJsonObject object;
    for (auto key = keys.cbegin(); key != keys.cend(); ++key) {
        QJsonObject value{{QStringLiteral("tasto"), key->physical},
                {QStringLiteral("nome"), key->name},
                {QStringLiteral("gruppo"), key->control.group},
                {QStringLiteral("comando"), key->control.item},
                {QStringLiteral("segue_il_deck"), key->followDeck}};
        if (key->equals > 0) {
            value.insert(QStringLiteral("valore"), key->equals);
        }
        if (key->blink) {
            value.insert(QStringLiteral("lampeggia"), true);
        }
        if (PhysicalKey::fromString(key.key()).hold) {
            value.insert(QStringLiteral("dopo_ms"), key->holdMillis);
        }
        object.insert(key.key(), value);
    }
    return object;
}

KeyMap fromJson(const QJsonObject& object) {
    KeyMap keys;
    for (auto key = object.begin(); key != object.end(); ++key) {
        const QJsonObject value = key.value().toObject();
        KeyAction action;
        action.control = ConfigKey(value.value(QStringLiteral("gruppo")).toString(),
                value.value(QStringLiteral("comando")).toString());
        action.name = value.value(QStringLiteral("nome")).toString();
        action.physical = value.value(QStringLiteral("tasto")).toString();
        action.followDeck = value.value(QStringLiteral("segue_il_deck")).toBool();
        action.equals = value.value(QStringLiteral("valore")).toDouble();
        action.blink = value.value(QStringLiteral("lampeggia")).toBool();
        action.holdMillis = value.value(QStringLiteral("dopo_ms")).toInt(500);
        if (action.control.isValid() && PhysicalKey::fromString(key.key()).isValid()) {
            keys.insert(key.key(), action);
        }
    }
    return keys;
}

const QString kOwnMapping = QStringLiteral("La mia mappatura");

} // namespace

KeyAssignments* KeyAssignments::instance() {
    return s_pInstance;
}

KeyAssignments::KeyAssignments(const QString& file, QObject* pParent)
        : QObject(pParent),
          m_file(file),
          m_active(readyMappings().constFirst()) {
    s_pInstance = this;
    QFile saved(m_file);
    if (!saved.open(QIODevice::ReadOnly)) {
        return;
    }
    const QJsonObject root = QJsonDocument::fromJson(saved.readAll()).object();
    const auto devices = [](const QJsonObject& object) {
        Devices result;
        for (auto device = object.begin(); device != object.end(); ++device) {
            result.insert(device.key(), fromJson(device.value().toObject()));
        }
        return result;
    };
    if (!root.contains(QStringLiteral("mappature"))) {
        // Djing 0.7.0: una mappatura sola, senza nome
        if (!root.isEmpty()) {
            m_mappings.insert(kOwnMapping, devices(root));
            m_bases.insert(kOwnMapping, QStringLiteral("Djing"));
        }
        return;
    }
    const QJsonObject mappings = root.value(QStringLiteral("mappature")).toObject();
    for (auto mapping = mappings.begin(); mapping != mappings.end(); ++mapping) {
        m_mappings.insert(mapping.key(), devices(mapping.value().toObject()));
    }
    const QJsonObject bases = root.value(QStringLiteral("basi")).toObject();
    for (auto base = bases.begin(); base != bases.end(); ++base) {
        m_bases.insert(base.key(), base.value().toString());
    }
    const QString active = root.value(QStringLiteral("attiva")).toString();
    if (m_mappings.contains(active) || readyMappings().contains(active)) {
        m_active = active;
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

KeyMap KeyAssignments::current(const QString& device) const {
    const auto own = m_mappings.constFind(m_active);
    if (own != m_mappings.constEnd()) {
        return own->value(device);
    }
    return isAirPlus(device) ? readyMapping(m_active) : KeyMap();
}

KeyMap KeyAssignments::all(const QString& device) const {
    const QMutexLocker lock(&m_mutex);
    return current(device);
}

KeyMap KeyAssignments::base(const QString& device) const {
    const QMutexLocker lock(&m_mutex);
    return isAirPlus(device) ? readyMapping(m_bases.value(m_active, m_active)) : KeyMap();
}

KeyAssignments::Devices& KeyAssignments::editable(const QString& device) {
    if (!m_mappings.contains(m_active)) {
        Devices copy;
        copy.insert(device, current(device));
        QString name = kOwnMapping;
        for (int number = 2; m_mappings.contains(name); ++number) {
            name = QStringLiteral("%1 %2").arg(kOwnMapping).arg(number);
        }
        m_mappings.insert(name, copy);
        m_bases.insert(name, m_active);
        m_active = name;
    }
    return m_mappings[m_active];
}

void KeyAssignments::set(const QString& device, const QHash<PhysicalKey, KeyAction>& keys) {
    {
        const QMutexLocker lock(&m_mutex);
        KeyMap& map = editable(device)[device];
        for (auto key = keys.cbegin(); key != keys.cend(); ++key) {
            map.insert(key.key().toString(), key.value());
        }
        save();
    }
    emit changed();
}

void KeyAssignments::remove(const QString& device, const QList<PhysicalKey>& keys) {
    {
        const QMutexLocker lock(&m_mutex);
        KeyMap& map = editable(device)[device];
        for (const PhysicalKey& key : keys) {
            map.remove(key.toString());
        }
        save();
    }
    emit changed();
}

QString KeyAssignments::active() const {
    const QMutexLocker lock(&m_mutex);
    return m_active;
}

void KeyAssignments::setActive(const QString& name) {
    {
        const QMutexLocker lock(&m_mutex);
        if (name == m_active || (!m_mappings.contains(name) && !readyMappings().contains(name))) {
            return;
        }
        m_active = name;
        save();
    }
    emit changed();
}

QStringList KeyAssignments::mappings() const {
    const QMutexLocker lock(&m_mutex);
    return readyMappings() + m_mappings.keys();
}

bool KeyAssignments::isReady(const QString& name) const {
    return readyMappings().contains(name);
}

void KeyAssignments::saveAs(const QString& name) {
    {
        const QMutexLocker lock(&m_mutex);
        if (name.isEmpty() || readyMappings().contains(name)) {
            return;
        }
        Devices copy = m_mappings.value(m_active);
        if (!m_mappings.contains(m_active)) {
            const QString device = QStringLiteral("DJControl AIR+");
            copy.insert(device, current(device));
        }
        m_mappings.insert(name, copy);
        m_bases.insert(name, m_bases.value(m_active, m_active));
        m_active = name;
        save();
    }
    emit changed();
}

void KeyAssignments::removeMapping(const QString& name) {
    {
        const QMutexLocker lock(&m_mutex);
        if (m_mappings.remove(name) == 0) {
            return;
        }
        m_bases.remove(name);
        if (m_active == name) {
            m_active = readyMappings().constFirst();
        }
        save();
    }
    emit changed();
}

void KeyAssignments::save() {
    QJsonObject mappings;
    for (auto mapping = m_mappings.cbegin(); mapping != m_mappings.cend(); ++mapping) {
        QJsonObject devices;
        for (auto device = mapping->cbegin(); device != mapping->cend(); ++device) {
            devices.insert(device.key(), toJson(device.value()));
        }
        mappings.insert(mapping.key(), devices);
    }
    QJsonObject bases;
    for (auto base = m_bases.cbegin(); base != m_bases.cend(); ++base) {
        bases.insert(base.key(), base.value());
    }
    const QJsonObject root{{QStringLiteral("attiva"), m_active},
            {QStringLiteral("basi"), bases},
            {QStringLiteral("mappature"), mappings}};
    QSaveFile file(m_file);
    if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(root).toJson()) < 0 || !file.commit()) {
        qWarning() << "Djing: non riesco a salvare i tasti in" << m_file;
    }
}

// -------------------------------------------------------- dentro il controller

KeyLayer::KeyLayer(MidiController* pController, const QHash<int, QString>& names)
        : m_pController(pController),
          m_device(KeyAssignments::deviceKey(pController->getName())),
          m_names(names),
          m_airPlus(isAirPlus(pController->getName())),
          m_pAir(std::make_unique<ControlProxy>(QStringLiteral("[Djing]"),
                  QStringLiteral("controller_air_on"),
                  nullptr,
                  ControlFlag::AllowMissingOrInvalid)) {
    for (int side = 0; side < 2; ++side) {
        // lo script scrive qui quando un lato passa da A a C o da B a D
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
    m_blink.setInterval(kBlinkMillis);
    connect(&m_blink, &QTimer::timeout, this, [this] {
        m_blinkOn = !m_blinkOn;
        for (const auto& [number, one] : m_lights) {
            if (one.state == 2) {
                light(number, m_blinkOn);
            }
        }
    });
    if (auto* pStore = KeyAssignments::instance()) {
        connect(pStore, &KeyAssignments::changed, this, &KeyLayer::reload, Qt::QueuedConnection);
    }
    reload();
}

KeyLayer::~KeyLayer() {
    for (const auto& [number, one] : m_lights) {
        light(number, false);
    }
    if (m_airPlus) {
        light(kShiftNotes[0], false);
        light(kShiftNotes[1], false);
    }
}

void KeyLayer::reload() {
    const auto* pStore = KeyAssignments::instance();
    m_actions = pStore ? pStore->all(m_device) : KeyMap();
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
    m_pController->djingSend(0x90, static_cast<unsigned char>(number), on ? 0x7F : 0x00);
}

void KeyLayer::updateLight(int number) {
    const auto found = m_lights.find(number);
    if (found == m_lights.end()) {
        return;
    }
    Light& one = found->second;
    const double value = one.pControl->get();
    // i comandi "_light" di Djing valgono 2 quando la luce deve lampeggiare
    const bool wantsBlink = value == 2 && one.pControl->getKey().item.endsWith(QLatin1String("_light"));
    const bool on = one.equals > 0 ? value == one.equals : value > 0;
    one.state = !on ? 0 : one.blink || wantsBlink ? 2 : 1;
    light(number, one.state == 1 || (one.state == 2 && m_blinkOn));
}

void KeyLayer::lights() {
    std::map<int, Light> old;
    old.swap(m_lights);
    // prima le luci scelte apposta, poi quelle dei tasti riassegnati
    for (const bool chosen : {true, false}) {
        for (auto it = m_actions.cbegin(); it != m_actions.cend(); ++it) {
            const PhysicalKey key = PhysicalKey::fromString(it.key());
            if (key.isLight() != chosen || key.isKnob() || key.shift || key.hold || m_lights.count(key.number)) {
                continue;
            }
            const ConfigKey control = target(it.value(), m_airPlus ? keySide(key) : -1);
            Light one;
            one.pControl = std::make_unique<ControlProxy>(
                    chosen && it->equals > 0 ? control : lightFor(control),
                    nullptr,
                    ControlFlag::AllowMissingOrInvalid);
            one.equals = it->equals;
            one.blink = it->blink;
            const int number = key.number;
            one.pControl->connectValueChanged(this, [this, number] {
                updateLight(number);
            });
            m_lights.emplace(number, std::move(one));
            updateLight(number);
        }
    }
    bool blinking = m_airPlus;
    for (const auto& [number, one] : m_lights) {
        blinking = true;
    }
    if (blinking) {
        m_blink.start();
    } else {
        m_blink.stop();
    }
    // le luci tornate com'erano riprendono quello che voleva lo script
    for (const auto& [number, one] : old) {
        if (!m_lights.count(number)) {
            m_pController->djingSend(0x90,
                    static_cast<unsigned char>(number),
                    m_scriptLights.value(number, 0));
        }
    }
}

bool KeyLayer::holdsLight(unsigned char status, unsigned char number, unsigned char value) {
    if (status != 0x90) {
        return false;
    }
    m_scriptLights.insert(number, value);
    return m_lights.count(number) > 0 || (m_airPlus && shiftSide(number) >= 0);
}

/// Shift vale finché è premuto. Toccato da solo resta acceso, e un altro tocco lo spegne.
bool KeyLayer::shiftKey(int side, bool down) {
    const int bit = 1 << side;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (down) {
        if (m_locked) {
            m_locked = 0;
            m_shiftUsed = true; // questo tocco serve a spegnerlo
        } else {
            m_shiftUsed = false;
        }
        m_shiftTime = now;
        m_shift |= bit;
        light(kShiftNotes[side], true);
        return false;
    }
    if (!m_shiftUsed && now - m_shiftTime < kShiftTapMillis) {
        m_locked = bit;
        light(kShiftNotes[side], true);
        return true; // per lo script Shift resta premuto
    }
    m_shift = 0;
    light(kShiftNotes[0], false);
    light(kShiftNotes[1], false);
    return false;
}

bool KeyLayer::receive(unsigned char status, unsigned char& number, unsigned char value) {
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
                if (down && m_locked && m_locked != 1 << side) {
                    m_locked = 0; // bloccato dall'altro lato: si spegne e basta
                    m_shift = 0;
                }
                return shiftKey(side, down);
            }
            if (down && number != kJogTouch[0] && number != kJogTouch[1]) {
                m_shiftUsed = true;
            }
            const int side = keySide({0x90, number});
            if (m_locked && side >= 0 && number >= kSideNotes[side] && number < kSideNotes[side] + kFxKeys) {
                number = static_cast<unsigned char>(number + kFxKeys);
            }
        }
        const PhysicalKey key{note, number, m_shift != 0};
        if (down && pStore->isListening()) {
            emit pStore->pressed(m_device, key.toString(), m_names.value(note << 8 | number));
            if (pStore->isSilent()) {
                m_held[note << 8 | number] = Held();
                return true;
            }
        }
        return press(key, down);
    }

    m_shiftUsed = m_shiftUsed || m_shift != 0; // Shift con una manopola o la jog non è un tocco da solo
    int base = number;
    const bool fine = number >= 0x20 && number < 0x40 && (!m_airPlus || isAirKnob(number - 0x20));
    if (fine) {
        base = number - 0x20;
    }
    const bool endless = m_airPlus && base >= kFirstWheel;
    PhysicalKey key{status, base, m_shift != 0};
    if (pStore->isListening() && !fine) {
        // una manopola ferma può tremare di un passo: si sceglie solo quella che si muove davvero
        static thread_local QHash<int, int> s_places;
        const int place = s_places.value(base, value);
        if (!s_places.contains(base)) {
            s_places.insert(base, value);
        }
        if (!endless && std::abs(place - value) >= 3) {
            s_places.insert(base, value);
            emit pStore->pressed(m_device, key.toString(), m_names.value(status << 8 | base));
        }
    }
    if (pStore->isListening() && pStore->isSilent()) {
        return true;
    }
    if (!m_actions.contains(key.toString())) {
        if (endless) {
            return false;
        }
        key.shift = false; // con Shift premuto una manopola fa quello che fa sempre
        if (!m_actions.contains(key.toString())) {
            return false;
        }
    }
    if (endless) {
        return wheel(key, value);
    }
    if (m_airPlus && base == kAirSensor && !m_pAir->toBool()) {
        return true; // sensore spento
    }
    Knob& knob = m_knobs[key.toString()];
    if (fine) {
        if (knob.coarse < 0) {
            return true;
        }
        knob.fine = true;
        return turn(key, (knob.coarse * 128 + value) / 16383.0);
    }
    knob.coarse = value;
    return knob.fine || turn(key, value / 127.0);
}

void KeyLayer::send(const ConfigKey& control, bool down) {
    if (!control.isValid()) {
        return;
    }
    if (auto* pControl = ControlObject::getControl(control, ControlFlag::AllowMissingOrInvalid)) {
        pControl->setValueFromMidi(down ? MidiOpCode::NoteOn : MidiOpCode::NoteOff, down ? 127 : 0);
    }
}

bool KeyLayer::press(const PhysicalKey& key, bool down) {
    const int id = key.status << 8 | key.number;
    if (!down) {
        const auto held = m_held.find(id);
        if (held == m_held.end()) {
            return false;
        }
        const Held last = std::move(held->second);
        m_held.erase(held);
        if (last.pWait && last.pWait->isActive()) {
            send(last.tap, true); // lasciato prima del tempo: è un tocco normale
            send(last.tap, false);
        } else {
            send(last.control, false);
        }
        return true;
    }
    const int side = m_airPlus ? keySide(key) : -1;
    const auto action = m_actions.constFind(key.toString());
    PhysicalKey longKey = key;
    longKey.hold = true;
    const auto longAction = m_actions.constFind(longKey.toString());
    if (longAction == m_actions.constEnd()) {
        if (action == m_actions.constEnd()) {
            return false;
        }
        Held& held = m_held[id];
        held = Held();
        held.control = target(*action, side);
        send(held.control, true);
        return true;
    }
    Held& held = m_held[id];
    held = Held();
    held.tap = action != m_actions.constEnd() ? target(*action, side) : ConfigKey();
    held.pWait = std::make_unique<QTimer>();
    held.pWait->setSingleShot(true);
    const ConfigKey control = target(*longAction, side);
    connect(held.pWait.get(), &QTimer::timeout, this, [this, id, control] {
        const auto found = m_held.find(id);
        if (found != m_held.end()) {
            found->second.control = control;
            send(control, true);
        }
    });
    held.pWait->start(longAction->holdMillis);
    return true;
}

bool KeyLayer::wheel(const PhysicalKey& key, int value) {
    const KeyAction action = m_actions.value(key.toString());
    if (auto* pControl = ControlObject::getControl(target(action, keySide(key)), ControlFlag::AllowMissingOrInvalid)) {
        const int steps = value < 0x40 ? value : value - 0x80;
        pControl->setParameterFrom(std::clamp(pControl->getParameter() + steps * kWheelStep, 0.0, 1.0));
    }
    return true;
}

bool KeyLayer::turn(const PhysicalKey& key, double position) {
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
        knob.caught = (m_airPlus && key.number == kAirSensor) || std::abs(position - current) < 0.03 ||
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
