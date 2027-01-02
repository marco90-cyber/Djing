#pragma once

// Le parti del brano sotto la forma d'onda intera, e il conto alla rovescia verso
// la prossima. L'ascolto si fa una volta per brano, le correzioni del DJ restano.
// Licenza: GPL-2.0-or-later

#include <QHash>
#include <QObject>
#include <QThreadPool>
#include <QTimer>
#include <memory>
#include <vector>

#include "djing/deck/trackparts.h"
#include "preferences/usersettings.h"
#include "track/track_decl.h"
#include "widget/wbasewidget.h"

class BaseTrackPlayer;
class ControlObject;
class PlayerManager;

namespace djing {

struct TrackPart {
    double start; // secondi dall'inizio del brano
    double end;
    PartKind kind;
};

QString partName(PartKind kind);
QColor partColor(PartKind kind);

class PartsManager : public QObject {
    Q_OBJECT
  public:
    PartsManager(UserSettingsPointer pConfig, PlayerManager* pPlayerManager, QObject* pParent = nullptr);
    ~PartsManager() override;

    static PartsManager* instance();

    const std::vector<TrackPart>& parts(int deck) const {
        return m_decks[deck].parts;
    }
    TrackPointer track(int deck) const;
    double duration(int deck) const;
    double seconds(int deck) const;
    /// Battute che mancano alla parte successiva, o -1.
    int nextPart(int deck, PartKind* pKind) const;

    void jumpTo(int deck, int part);
    void rename(int deck, int part, PartKind kind);
    void joinPrevious(int deck, int part);
    void addCues(int deck);
    void reset(int deck);

  signals:
    void changed(int deck);

  private:
    struct Deck {
        BaseTrackPlayer* pPlayer = nullptr;
        TrackPointer pTrack;
        std::vector<TrackPart> parts;
        QMetaObject::Connection beats;
    };
    /// Livelli del brano ogni 25 ms, un byte per banda.
    using Levels = QByteArray;

    void addDecks();
    void trackChanged(int deck);
    void update(int deck);
    std::vector<TrackPart> compute(const TrackPointer& pTrack, const Levels& levels) const;
    void save(int deck);
    QString file(const TrackPointer& pTrack, const char* suffix) const;
    /// Da dove si contano le misure: scelto dal DJ, o il primo drop.
    void updateBar(int deck);
    void barHere(int deck);

    UserSettingsPointer m_pConfig;
    PlayerManager* m_pPlayerManager;
    std::vector<Deck> m_decks;
    QHash<QString, Levels> m_levels; // per percorso
    QSet<QString> m_running;
    QThreadPool m_pool;
    std::vector<std::unique_ptr<ControlObject>> m_controls;
};

/// Striscia con tutte le parti: un clic salta all'inizio, il destro le corregge.
class PartsView : public QWidget, public WBaseWidget {
    Q_OBJECT
  public:
    PartsView(QWidget* pParent, const QString& group);

  protected:
    void paintEvent(QPaintEvent* pEvent) override;
    void mousePressEvent(QMouseEvent* pEvent) override;
    void contextMenuEvent(QContextMenuEvent* pEvent) override;
    bool event(QEvent* pEvent) override;

  private:
    int partAt(const QPoint& point) const;
    QRectF rectOf(const TrackPart& part) const;

    int m_deck;
    QTimer m_timer;
};

/// "DROP 24": nome e battute che mancano.
class NextPartView : public QWidget, public WBaseWidget {
    Q_OBJECT
  public:
    NextPartView(QWidget* pParent, const QString& group);

  protected:
    void paintEvent(QPaintEvent* pEvent) override;

  private:
    int m_deck;
    int m_beats = -1;
    PartKind m_kind = PartKind::None;
    QTimer m_timer;
};

} // namespace djing
