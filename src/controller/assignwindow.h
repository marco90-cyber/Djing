#pragma once

// "Tasti del controller": premi un tasto, prendi il contagocce e tocchi un comando sullo schermo.
// Licenza: GPL-2.0-or-later

#include <QDialog>
#include <QPointer>

#include "djing/controller/keyassign.h"

class ControlPickerMenu;
class ControllerLearningEventFilter;
class QCheckBox;
class QLabel;
class QListWidget;
class QPushButton;

namespace djing {

/// Il contagocce: finché è attivo la finestra principale si guarda ma non si suona.
class ScreenPicker : public QObject {
    Q_OBJECT
  public:
    ScreenPicker(ControllerLearningEventFilter* pControls, QWidget* pOwner);
    ~ScreenPicker() override;

    void start();
    void stop();
    bool isActive() const {
        return m_active;
    }

    bool eventFilter(QObject* pObject, QEvent* pEvent) override;

  signals:
    void picked(const ConfigKey& control, const QString& text);
    void stopped();

  private:
    QWidget* find(const QPoint& position, Qt::MouseButton button, ConfigKey* pControl) const;
    void highlight(QWidget* pWidget, const QString& text);

    ControllerLearningEventFilter* m_pControls;
    QWidget* m_pOwner;
    QPointer<QWidget> m_pFrame;
    bool m_active = false;
};

class AssignWindow : public QDialog {
    Q_OBJECT
  public:
    AssignWindow(ControllerLearningEventFilter* pControls, QWidget* pParent);
    ~AssignWindow() override;

    void setConnected(const QString& controllerName);

  protected:
    void showEvent(QShowEvent* pEvent) override;
    void hideEvent(QHideEvent* pEvent) override;

  private:
    void choose(const PhysicalKey& key, const QString& name, bool assignable);
    void assign(ConfigKey control, const QString& text);
    void restore();
    void updateKey();
    void updateList();
    QString nameOf(const ConfigKey& control, const QString& text);

    ScreenPicker* m_pPicker;
    ControlPickerMenu* m_pMenu;
    QString m_device;
    PhysicalKey m_key;
    QString m_keyName;
    QString m_message;
    bool m_assignable = false;
    bool m_picking = false; // nascosta mentre si usa il contagocce

    QPointer<QLabel> m_pBanner; // cosa fare, scritto sulla finestra principale
    QLabel* m_pTitle;
    QLabel* m_pNow;
    QLabel* m_pMessage;
    QPushButton* m_pPick;
    QPushButton* m_pFromList;
    QPushButton* m_pRestore;
    QPushButton* m_pRestoreAll;
    QCheckBox* m_pBothSides;
    QListWidget* m_pList;
};

/// Nome leggibile di un comando; text è la scritta che ha sullo schermo.
QString controlName(const ConfigKey& control, const QString& text, const QString& fallback);

} // namespace djing
