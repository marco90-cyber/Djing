#pragma once

// "Adatti": i brani della libreria ordinati per quanto legano con quello in un deck.
// Licenza: GPL-2.0-or-later

#include <QTreeWidget>
#include <memory>
#include <vector>

#include "widget/wbasewidget.h"

class ControlProxy;
class Library;
class PlayerManager;
class QCheckBox;
class QLabel;

namespace djing {

class MatchesView : public QWidget, public WBaseWidget {
    Q_OBJECT
  public:
    MatchesView(QWidget* pParent, Library* pLibrary, PlayerManager* pPlayerManager);
    ~MatchesView() override;

    struct Score {
        int value;
        QString reason;
    };
    /// Punteggio da 0 a 100: 55 per la tonalità, 45 per il tempo.
    static Score score(int key, double bpm, int otherKey, double otherBpm, bool played);

  private:
    void refresh();
    void loadInto(QTreeWidgetItem* pItem, int deck);
    int freeDeck() const;

    Library* m_pLibrary;
    PlayerManager* m_pPlayerManager;
    std::unique_ptr<ControlProxy> m_pDeck;
    std::vector<std::unique_ptr<ControlProxy>> m_values;
    QLabel* m_pTitle;
    QCheckBox* m_pHidePlayed;
    QTreeWidget* m_pList;
    QTimer* m_pDelay;
};

} // namespace djing
