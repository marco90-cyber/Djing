#pragma once

// Pagina "Stem" delle impostazioni.
// Licenza: GPL-2.0-or-later

#include <QHash>

#include "preferences/dialog/dlgpreferencepage.h"
#include "preferences/usersettings.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QSpinBox;

namespace djing {

class DlgPrefStems : public DlgPreferencePage {
    Q_OBJECT
  public:
    DlgPrefStems(QWidget* pParent, UserSettingsPointer pConfig);

  public slots:
    void slotUpdate() override;
    void slotApply() override;
    void slotResetToDefaults() override;

  private:
    void updateUsage();

    UserSettingsPointer m_pConfig;
    QComboBox* m_pModel;
    QComboBox* m_pDevice;
    QCheckBox* m_pLoad;
    QCheckBox* m_pAuto;
    QSpinBox* m_pLimit;
    QLabel* m_pFolder;
    QLabel* m_pUsage;
    QLabel* m_pResult;
    QString m_folder;
};

/// Pagina "Automatismi": una casella per ogni aiuto di DjTools.
class DlgPrefHelpers : public DlgPreferencePage {
    Q_OBJECT
  public:
    DlgPrefHelpers(QWidget* pParent, UserSettingsPointer pConfig);

  public slots:
    void slotUpdate() override;
    void slotApply() override;
    void slotResetToDefaults() override;

  private:
    UserSettingsPointer m_pConfig;
    QHash<QString, QCheckBox*> m_boxes;
};

} // namespace djing
