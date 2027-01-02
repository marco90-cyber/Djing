#pragma once

// Le faccende di casa: copia della libreria, avviso di versione nuova, grandezza
// dell'interfaccia, priorità su Windows. Licenza: GPL-2.0-or-later

#include <QObject>
#include <QSqlDatabase>
#include <QUrl>
#include <memory>

#include "preferences/usersettings.h"

class ControlObject;
class ControlPushButton;
class QNetworkAccessManager;

namespace djing {

/// Grandezza adatta allo schermo quando non ne è stata scelta una: 1 fino a 1600x900.
double automaticScale();

/// Copia della libreria, una al giorno, le ultime cinque.
void backupLibrary(const QSqlDatabase& database, const QString& settingsPath);
/// La libreria non si apre: propone di rimettere l'ultima copia. Vero se è stata rimessa.
bool restoreLibrary(const QString& settingsPath);

class Housekeeping : public QObject {
    Q_OBJECT
  public:
    explicit Housekeeping(UserSettingsPointer pConfig, QObject* pParent = nullptr);
    ~Housekeeping() override;

  private:
    void checkUpdate();

    UserSettingsPointer m_pConfig;
    QNetworkAccessManager* m_pNetwork;
    std::unique_ptr<ControlObject> m_pUpdate;
    std::unique_ptr<ControlPushButton> m_pDownload;
    std::unique_ptr<ControlPushButton> m_pUpdateCheck;
    std::unique_ptr<ControlPushButton> m_pScale;
    std::unique_ptr<ControlPushButton> m_pKeyboard;
    QUrl m_url;
};

} // namespace djing
