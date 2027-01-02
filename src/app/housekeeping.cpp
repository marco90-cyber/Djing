#include "djing/app/housekeeping.h"

#include <QApplication>
#include <QDate>
#include <QDesktopServices>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPushButton>
#include <QSqlQuery>
#include <QTimer>
#include <QVersionNumber>
#include <algorithm>
#include <cmath>

#ifdef __WINDOWS__
#include <Windows.h>
#endif

#include "control/controlobject.h"
#include "control/controlpushbutton.h"
#include "djing/app/keyboardsheet.h"
#include "djing/app/version.h"
#include "moc_housekeeping.cpp"
#include "util/logger.h"

namespace {

const mixxx::Logger kLogger("Djing");
const QString kGroup = QStringLiteral("[Djing]");
const QString kLibrary = QStringLiteral("mixxxdb.sqlite");
const QString kFolder = QStringLiteral("copie-libreria");
constexpr int kCopies = 5;
constexpr int kUpdateMillis = 15000;
// 0 = automatica, decisa all'avvio in base allo schermo
constexpr double kScales[] = {0, 1.0, 1.1, 1.2, 1.35, 1.5};
constexpr int kScaleCount = static_cast<int>(sizeof(kScales) / sizeof(kScales[0]));

const ConfigKey kScaleKey(QStringLiteral("[Config]"), QStringLiteral("ScaleFactor"));

QFileInfoList copies(const QString& settingsPath) {
    return QDir(QDir(settingsPath).filePath(kFolder))
            .entryInfoList({QStringLiteral("libreria-*.sqlite")}, QDir::Files, QDir::Name | QDir::Reversed);
}

void tuneProcess() {
#ifdef __WINDOWS__
    // la musica passa davanti agli altri programmi, e Windows 11 non la mette a risparmio
    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
#ifdef PROCESS_POWER_THROTTLING_CURRENT_VERSION
    PROCESS_POWER_THROTTLING_STATE state{};
    state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    state.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
#ifdef PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
    state.ControlMask |= PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
#endif
    state.StateMask = 0;
    // Mixxx si compila per Windows più vecchi, che non hanno questa funzione: si cerca all'avvio
    using SetInformation = BOOL(WINAPI*)(HANDLE, int, LPVOID, DWORD);
    const HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    const auto setInformation = kernel
            ? reinterpret_cast<SetInformation>(reinterpret_cast<void*>(
                      GetProcAddress(kernel, "SetProcessInformation")))
            : nullptr;
    constexpr int kPowerThrottling = 4; // ProcessPowerThrottling
    if (!setInformation) {
        return;
    }
    if (!setInformation(GetCurrentProcess(), kPowerThrottling, &state, sizeof(state))) {
        // Windows 10 non conosce la seconda voce: si riprova con la prima sola
        state.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
        setInformation(GetCurrentProcess(), kPowerThrottling, &state, sizeof(state));
    }
#endif
#endif
}

} // namespace

namespace djing {

double automaticScale() {
#ifdef __WINDOWS__
    // prima che Qt parta Windows risponde già con le misure divise per il suo ingrandimento
    const double width = GetSystemMetrics(SM_CXSCREEN);
    const double height = GetSystemMetrics(SM_CYSCREEN);
#else
    const double width = qEnvironmentVariableIntValue("DJING_SCREEN_WIDTH");
    const double height = qEnvironmentVariableIntValue("DJING_SCREEN_HEIGHT");
#endif
    const double scale = std::floor(std::min(width / 1600, height / 900) * 20 + 1e-6) / 20;
    return scale >= 1.1 ? std::min(scale, 2.0) : 1;
}

void backupLibrary(const QSqlDatabase& database, const QString& settingsPath) {
    const QDir folder(QDir(settingsPath).filePath(kFolder));
    const QString file = folder.filePath(QStringLiteral("libreria-%1.sqlite")
                                                 .arg(QDate::currentDate().toString(Qt::ISODate)));
    if (QFile::exists(file) || !QDir().mkpath(folder.path())) {
        return;
    }
    QSqlQuery query(database);
    query.prepare(QStringLiteral("VACUUM INTO ?"));
    query.addBindValue(QDir::toNativeSeparators(file));
    if (!query.exec()) {
        kLogger.warning() << "Copia della libreria non riuscita";
        QFile::remove(file);
        return;
    }
    const QFileInfoList all = copies(settingsPath);
    for (int i = kCopies; i < all.size(); ++i) {
        QFile::remove(all[i].absoluteFilePath());
    }
}

bool restoreLibrary(const QString& settingsPath) {
    const QFileInfoList all = copies(settingsPath);
    const QString library = QDir(settingsPath).filePath(kLibrary);
    if (all.isEmpty() || !QFile::exists(library)) {
        return false;
    }
    const QDate day = QDate::fromString(all.first().completeBaseName().mid(9), Qt::ISODate);
    QMessageBox box(QMessageBox::Warning,
            QStringLiteral("Djing"),
            QStringLiteral("La libreria è rovinata e non si apre. Rimetto la copia del %1? "
                           "Quella rovinata la tengo da parte.")
                    .arg(QLocale().toString(day, QLocale::ShortFormat)));
    auto* pYes = box.addButton(QStringLiteral("Rimetti la copia"), QMessageBox::AcceptRole);
    box.addButton(QStringLiteral("Chiudi"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() != pYes) {
        return false;
    }
    const QString aside = library + QStringLiteral(".rovinata");
    QFile::remove(aside);
    return QFile::rename(library, aside) && QFile::copy(all.first().absoluteFilePath(), library);
}

Housekeeping::Housekeeping(UserSettingsPointer pConfig, QObject* pParent)
        : QObject(pParent),
          m_pConfig(pConfig),
          m_pNetwork(new QNetworkAccessManager(this)),
          m_pUpdate(std::make_unique<ControlObject>(ConfigKey(kGroup, QStringLiteral("update")))),
          m_pDownload(std::make_unique<ControlPushButton>(
                  ConfigKey(kGroup, QStringLiteral("update_download")))),
          m_pUpdateCheck(std::make_unique<ControlPushButton>(
                  ConfigKey(kGroup, QStringLiteral("update_check")), true, 1)),
          m_pScale(std::make_unique<ControlPushButton>(ConfigKey(kGroup, QStringLiteral("scale")))),
          m_pKeyboard(std::make_unique<ControlPushButton>(
                  ConfigKey(kGroup, QStringLiteral("keyboard")))) {
    tuneProcess();
    m_pUpdateCheck->setButtonMode(mixxx::control::ButtonMode::Toggle);

    m_pScale->setBehavior(mixxx::control::ButtonMode::Toggle, kScaleCount);
    const double scale = m_pConfig->getValueString(kScaleKey).toDouble();
    int current = 0;
    for (int i = 1; i < kScaleCount && scale > 0; ++i) {
        if (current == 0 || std::abs(kScales[i] - scale) < std::abs(kScales[current] - scale)) {
            current = i;
        }
    }
    m_pScale->set(current);
    connect(m_pScale.get(), &ControlObject::valueChanged, this, [this](double value) {
        const int index = std::clamp(static_cast<int>(value), 0, kScaleCount - 1);
        if (index == 0) {
            m_pConfig->remove(kScaleKey);
        } else {
            m_pConfig->setValue(kScaleKey, kScales[index]);
        }
    });
    connect(m_pKeyboard.get(), &ControlObject::valueChanged, this, [](double value) {
        if (value > 0) {
            QTimer::singleShot(0, qApp, [] { showKeyboardSheet(); });
        }
    });
    connect(m_pDownload.get(), &ControlObject::valueChanged, this, [this](double value) {
        if (value > 0 && m_url.isValid()) {
            QDesktopServices::openUrl(m_url);
        }
    });
    QTimer::singleShot(kUpdateMillis, this, [this] { checkUpdate(); });
}

Housekeeping::~Housekeeping() = default;

void Housekeeping::checkUpdate() {
    if (!m_pUpdateCheck->toBool()) {
        return;
    }
    QNetworkRequest request(QUrl(QStringLiteral(
            "https://api.github.com/repos/marco90-cyber/Djing/releases/latest")));
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Djing/" DJING_VERSION));
    request.setTransferTimeout(15000);
    QNetworkReply* pReply = m_pNetwork->get(request);
    connect(pReply, &QNetworkReply::finished, this, [this, pReply] {
        pReply->deleteLater();
        if (pReply->error() != QNetworkReply::NoError) {
            return; // senza Internet non si dice niente
        }
        const QJsonObject release = QJsonDocument::fromJson(pReply->readAll()).object();
        const auto latest = QVersionNumber::fromString(release[QStringLiteral("tag_name")].toString().mid(1));
        if (latest <= QVersionNumber::fromString(QStringLiteral(DJING_VERSION))) {
            return;
        }
        for (const QJsonValue& value : release[QStringLiteral("assets")].toArray()) {
            const QUrl url(value.toObject()[QStringLiteral("browser_download_url")].toString());
            if (url.scheme() == QLatin1String("https") && url.host() == QLatin1String("github.com") &&
                    url.path().startsWith(QLatin1String("/marco90-cyber/Djing/")) &&
                    url.path().endsWith(QLatin1String(".msi"))) {
                m_url = url;
                m_pUpdate->set(1);
                return;
            }
        }
    });
}

} // namespace djing
