#pragma once

// "Tasti del controller": a sinistra tutti i tasti e le luci con quello che fanno, a destra le
// azioni da scegliere. Premendo un tasto sul controller si seleziona da solo.
// Licenza: GPL-2.0-or-later

#include <QDialog>
#include <QPointer>

#include "djing/controller/catalog.h"
#include "djing/controller/keyassign.h"

class ControllerLearningEventFilter;
class QButtonGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace djing {

/// Il contagocce: finché è attivo la finestra principale si guarda ma non si suona.
class ScreenPicker : public QObject {
    Q_OBJECT
  public:
    ScreenPicker(ControllerLearningEventFilter* pControls, QWidget* pOwner);
    ~ScreenPicker() override;

    void start();
    void stop();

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
    enum Variant { Plain, Shift, Hold };
    enum Side { Both, Left, Right };

    Variant variant() const;
    const ControlRow* row() const;
    PhysicalKey keyOf(const ControlRow& row, int side, Variant variant) const;
    /// Cosa fa adesso un tasto, con parole.
    QString describe(const ControlRow& row, Variant variant, const KeyMap& keys, bool* pChanged = nullptr) const;

    void buildRows();
    void updateRows();
    void updateMappings();
    void updateDetails();
    void fillActions();
    void filterRows();
    void selectPressed(const PhysicalKey& key, const QString& name);
    void assign(ConfigKey control, const QString& text, double equals);
    void restore();
    void setLight(bool blink);
    void pickFromScreen();

    ScreenPicker* m_pPicker;
    QString m_device;
    std::vector<ControlRow> m_rows;
    QString m_message;
    bool m_picking = false; // nascosta mentre si usa il contagocce
    int m_listed = -1;      // quali azioni ci sono nell'elenco

    QPointer<QLabel> m_pBanner; // cosa fare, scritto sulla finestra principale
    QLabel* m_pDeviceName;
    QComboBox* m_pMapping;
    QPushButton* m_pSaveAs;
    QPushButton* m_pDelete;
    QComboBox* m_pKind; // tasti, manopole o luci
    QLineEdit* m_pKeySearch;
    QTreeWidget* m_pKeys;
    QLabel* m_pName;
    QComboBox* m_pSide;
    QButtonGroup* m_pVariants;
    QLabel* m_pNow;
    QLineEdit* m_pSearch;
    QTreeWidget* m_pActions;
    QPushButton* m_pPick;
    QPushButton* m_pRestore;
    QPushButton* m_pNothing;
    QCheckBox* m_pBlink;
    QLabel* m_pActivity;
    QCheckBox* m_pSilent;
    QCheckBox* m_pAir;
};

/// Nome leggibile di un comando; text è la scritta che ha sullo schermo.
QString controlName(const ConfigKey& control, const QString& text);

} // namespace djing
