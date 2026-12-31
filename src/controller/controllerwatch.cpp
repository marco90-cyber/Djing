#include "djing/controller/controllerwatch.h"

#include <QApplication>
#include <QDir>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QUrl>
#include <algorithm>
#include <vector>

#include "control/controlobject.h"
#include "control/controlpushbutton.h"
#include "controllers/controller.h"
#include "controllers/controllermanager.h"
#include "djing/controller/assignwindow.h"
#include "djing/controller/keyassign.h"
#include "moc_controllerwatch.cpp"
#include "util/desktophelper.h"

#ifdef __WINDOWS__
#include <Windows.h>
// dopo Windows.h
#include <cfgmgr32.h>
#include <mmsystem.h>
#ifdef _MSC_VER
#pragma comment(lib, "cfgmgr32.lib")
#pragma comment(lib, "winmm.lib")
#endif
#endif

namespace djing {

namespace {

constexpr int kIntervalMillis = 2000;
[[maybe_unused]] constexpr int kSteadyChecks = 3; // un messaggio solo se il problema resta
const QString kGroup = QStringLiteral("[Djing]");
const QString kMapping = QStringLiteral("Hercules DJControl AIR Plus.midi.xml");
const QString kDriverPage = QStringLiteral("https://support.hercules.com/?p=936");

/// Le porte MIDI che Windows vede adesso. PortMidi le legge solo quando parte.
QString midiPorts() {
    QString ports;
#ifdef __WINDOWS__
    const UINT inputs = midiInGetNumDevs();
    for (UINT i = 0; i < inputs; ++i) {
        MIDIINCAPSW caps;
        if (midiInGetDevCapsW(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR) {
            ports += QStringLiteral("in ") + QString::fromWCharArray(caps.szPname) + QChar('\n');
        }
    }
    const UINT outputs = midiOutGetNumDevs();
    for (UINT i = 0; i < outputs; ++i) {
        MIDIOUTCAPSW caps;
        if (midiOutGetDevCapsW(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR) {
            ports += QStringLiteral("out ") + QString::fromWCharArray(caps.szPname) + QChar('\n');
        }
    }
#endif
    return ports;
}

/// Vero se un AIR+ è attaccato alla USB, anche senza driver.
bool isOnUsb() {
#ifdef __WINDOWS__
    constexpr ULONG kFlags = CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT;
    ULONG length = 0;
    if (CM_Get_Device_ID_List_SizeW(&length, L"USB", kFlags) != CR_SUCCESS || length == 0) {
        return false;
    }
    std::vector<wchar_t> list(length);
    if (CM_Get_Device_ID_ListW(L"USB", list.data(), length, kFlags) != CR_SUCCESS) {
        return false;
    }
    const QString ids = QString::fromWCharArray(list.data(), static_cast<qsizetype>(length)).toUpper();
    return ids.contains(QStringLiteral("VID_06F8&PID_B115")) ||
            ids.contains(QStringLiteral("VID_06F8&PID_B116"));
#else
    return false;
#endif
}

/// La finestra che insegna i tasti usa il controller: non glielo si toglie da sotto.
bool isLearning() {
    const QWidgetList widgets = QApplication::allWidgets();
    return std::any_of(widgets.cbegin(), widgets.cend(), [](const QWidget* pWidget) {
        return pWidget->inherits("DlgControllerLearning") && pWidget->isVisible();
    });
}

} // namespace

bool isAirPlus(const QString& name) {
    static const QRegularExpression kName(QStringLiteral("DJ\\s*C(ontrol)?\\s*AIR\\s*(\\+|plus)"),
            QRegularExpression::CaseInsensitiveOption);
    return kName.match(name).hasMatch();
}

void enableAirPlusOnce(const UserSettingsPointer& pConfig,
        const QString& name,
        const QString& deviceName,
        const QString& mappingsPath) {
    const ConfigKey done(kGroup, QStringLiteral("controller_auto_") + deviceName);
    if (!isAirPlus(name) || pConfig->getValue(done, 0)) {
        return;
    }
    pConfig->setValue(done, 1);
    const ConfigKey enabled(QStringLiteral("[Controller]"), deviceName);
    const ConfigKey mapping(QStringLiteral("[ControllerPreset]"), deviceName);
    if (pConfig->getValue(enabled, 0) && !pConfig->getValueString(mapping).isEmpty()) {
        return; // già scelto a mano
    }
    pConfig->set(mapping, QDir(mappingsPath).filePath(kMapping));
    pConfig->setValue(enabled, 1);
}

ControllerWatch::ControllerWatch(std::shared_ptr<ControllerManager> pManager,
        const QString& settingsPath,
        QObject* pParent)
        : QObject(pParent),
          m_pManager(std::move(pManager)),
          m_pState(std::make_unique<ControlObject>(
                  ConfigKey(kGroup, QStringLiteral("controller")))),
          m_pHelp(std::make_unique<ControlPushButton>(
                  ConfigKey(kGroup, QStringLiteral("controller_help")))),
          m_pKeys(std::make_unique<ControlPushButton>(
                  ConfigKey(kGroup, QStringLiteral("controller_keys")))),
          m_pVinyl(std::make_unique<ControlPushButton>(
                  ConfigKey(kGroup, QStringLiteral("vinyl")), true, 1)),
          m_pAssignments(std::make_unique<KeyAssignments>(
                  QDir(settingsPath).filePath(QStringLiteral("tasti.json")))) {
    m_pVinyl->setButtonMode(mixxx::control::ButtonMode::Toggle);
    for (int side = 0; side < 2; ++side) {
        m_decks[side] = std::make_unique<ControlObject>(ConfigKey(
                kGroup, QStringLiteral("controller_deck%1").arg(side + 1)));
        m_decks[side]->set(side + 1);
        for (const char* name : {"controller_switch%1", "controller_filter%1"}) {
            m_extra.push_back(std::make_unique<ControlPushButton>(
                    ConfigKey(kGroup, QString::fromLatin1(name).arg(side + 1))));
        }
        m_extra.push_back(std::make_unique<ControlObject>(
                ConfigKey(kGroup, QStringLiteral("controller_filter_on%1").arg(side + 1))));
    }
    m_extra.push_back(std::make_unique<ControlPushButton>(
            ConfigKey(kGroup, QStringLiteral("controller_air"))));
    m_extra.push_back(std::make_unique<ControlObject>(
            ConfigKey(kGroup, QStringLiteral("controller_air_on"))));
    connect(m_pKeys.get(), &ControlObject::valueChanged, this, [this](double value) {
        if (value > 0) {
            QTimer::singleShot(0, this, &ControllerWatch::showKeys);
        }
    });
    m_pState->setReadOnly();
    connect(m_pHelp.get(), &ControlObject::valueChanged, this, [this](double value) {
        if (value > 0) {
            // fuori dal clic: il messaggio non deve tenere premuto il tasto
            QTimer::singleShot(0, this, [this] {
                explain(m_state);
            });
        }
    });
    m_ports = m_lastPorts = midiPorts();
    m_timer.setInterval(kIntervalMillis);
    connect(&m_timer, &QTimer::timeout, this, &ControllerWatch::check);
    m_timer.start();
}

ControllerWatch::~ControllerWatch() {
    delete m_pWindow; // prima dell'elenco che usa
}

void ControllerWatch::check() {
    const QString ports = midiPorts();
    // le porte arrivano una alla volta: si cerca quando l'elenco è fermo
    const bool steady = ports == m_lastPorts;
    m_lastPorts = ports;
    if (steady && ports != m_ports && !isLearning()) {
        m_ports = ports;
        rescan();
        return;
    }

    const State now = state();
    m_sameState = now == m_state ? m_sameState + 1 : 0;
    m_state = now;
    m_pState->forceSet(now == State::Working ? 1 : now == State::Absent ? 0 : 2);
    if (m_sameState < kSteadyChecks) {
        return;
    }
    if (now == State::NoDriver && !m_noDriverShown) {
        m_noDriverShown = true;
        explain(now);
    } else if (now == State::Busy && !m_busyShown) {
        m_busyShown = true;
        explain(now);
    }
}

void ControllerWatch::rescan() {
    qInfo() << "Djing: porte MIDI cambiate, cerco i controller";
    // prima le preferenze lasciano i controller vecchi, poi il gestore li rifà nel suo thread
    emit m_pManager->djingReleaseControllers();
    QMetaObject::invokeMethod(m_pManager.get(), &ControllerManager::slotDjingRescan, Qt::QueuedConnection);
}

ControllerWatch::State ControllerWatch::state() const {
    const QList<Controller*> controllers = m_pManager->getControllers();
    for (const auto* pController : controllers) {
        if (!isAirPlus(pController->getName())) {
            continue;
        }
        if (pController->isOpen()) {
            return State::Working;
        }
        return m_pManager->djingIsEnabled(pController->getName()) ? State::Busy : State::Off;
    }
    return isOnUsb() ? State::NoDriver : State::Absent;
}

void ControllerWatch::showKeys() {
    if (!m_pWindow) {
        QWidget* pMain = nullptr;
        const QWidgetList windows = QApplication::topLevelWidgets();
        for (QWidget* pWidget : windows) {
            if (pWidget->inherits("QMainWindow")) {
                pMain = pWidget;
            }
        }
        m_pWindow = new AssignWindow(m_pManager->getControllerLearningEventFilter(), pMain);
    }
    const QList<Controller*> controllers = m_pManager->getControllers();
    for (const auto* pController : controllers) {
        if (pController->isOpen()) {
            m_pWindow->setConnected(pController->getName());
        }
    }
    m_pWindow->show();
    m_pWindow->raise();
    m_pWindow->activateWindow();
}

void ControllerWatch::explain(State state) {
    QString text;
    bool driver = false;
    switch (state) {
    case State::NoDriver:
        text = QStringLiteral(
                "L'AIR+ è collegato, ma a Windows manca il suo driver.\n\n"
                "Scarica dalla pagina Hercules il driver per Windows 10-11 e installalo. "
                "Poi scollega e ricollega l'AIR+: Djing lo riconosce da solo.");
        driver = true;
        break;
    case State::Busy:
        text = QStringLiteral(
                "Windows vede l'AIR+, ma Djing non riesce ad aprirlo.\n\n"
                "Chiudi gli altri programmi DJ (DJUCED, VirtualDJ, zokku), poi scollega e "
                "ricollega l'AIR+.");
        break;
    case State::Off:
        text = QStringLiteral(
                "L'AIR+ è spento nelle preferenze.\n\n"
                "Per accenderlo: Opzioni, Preferenze, Controller, DJControl AIR+, Attivato.");
        break;
    case State::Working:
    case State::Absent:
        return;
    }
    auto* pBox = new QMessageBox(QMessageBox::Information,
            QStringLiteral("AIR+"),
            text,
            QMessageBox::Ok,
            QApplication::activeWindow());
    pBox->setAttribute(Qt::WA_DeleteOnClose);
    if (driver) {
        auto* pButton = pBox->addButton(
                QStringLiteral("Apri la pagina Hercules"), QMessageBox::ActionRole);
        connect(pButton, &QPushButton::clicked, pBox, [] {
            mixxx::DesktopHelper::openUrl(QUrl(kDriverPage));
        });
    }
    pBox->open();
}

} // namespace djing
