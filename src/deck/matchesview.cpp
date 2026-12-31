#include "djing/deck/matchesview.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSqlQuery>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "control/controlobject.h"
#include "control/controlproxy.h"
#include "library/library.h"
#include "library/trackcollection.h"
#include "library/trackcollectionmanager.h"
#include "mixer/basetrackplayer.h"
#include "mixer/deck.h"
#include "mixer/playermanager.h"
#include "moc_matchesview.cpp"
#include "track/keyutils.h"
#include "track/track.h"
#include "util/dnd.h"
#include "util/duration.h"

namespace {

constexpr int kDecks = 4;
constexpr int kMaxRows = 200;
constexpr int kTrackRole = Qt::UserRole;
constexpr int kLocationRole = Qt::UserRole + 1;
constexpr int kScoreRole = Qt::UserRole + 2;
const char* const kLetters[kDecks] = {"A", "B", "C", "D"};

enum Column { ScoreColumn,
    TitleColumn,
    ArtistColumn,
    BpmColumn,
    KeyColumn,
    TimeColumn,
    ReasonColumn };

/// Ora del quadrante Camelot (1-12) e lettera (vero = B, maggiore).
struct Camelot {
    int hour = 0;
    bool major = false;
};

Camelot camelot(int key) {
    using namespace mixxx::track::io::key;
    if (key <= INVALID || key > 24) {
        return {};
    }
    const QString text = KeyUtils::keyToString(
            static_cast<ChromaticKey>(key), KeyUtils::KeyNotation::Lancelot);
    return {text.chopped(1).toInt(), text.endsWith(QChar('B'))};
}

QString text(const char* utf8) {
    return QString::fromUtf8(utf8);
}

class ScoreDelegate final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* pPainter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const int score = index.data(kScoreRole).toInt();
        const QColor color = score >= 80 ? QColor(0xa6, 0xe3, 0x4b)
                : score >= 55           ? QColor(0xff, 0xab, 0x2e)
                                        : QColor(0x7a, 0x81, 0x8d);
        pPainter->save();
        if (option.state.testFlag(QStyle::State_Selected)) {
            pPainter->fillRect(option.rect, QColor(0x27, 0x4e, 0x86));
        }
        pPainter->setRenderHint(QPainter::Antialiasing);
        pPainter->setPen(Qt::NoPen);
        pPainter->setBrush(color);
        const QRectF tag(option.rect.left() + 4, option.rect.center().y() - 8, 32, 17);
        pPainter->drawRoundedRect(tag, 4, 4);
        QFont font = option.font;
        font.setBold(true);
        pPainter->setFont(font);
        pPainter->setPen(QColor(0x0b, 0x0c, 0x0e));
        pPainter->drawText(tag, Qt::AlignCenter, QString::number(score));
        pPainter->restore();
    }
};

/// Elenco da cui i brani si trascinano su un deck, come dalla libreria.
class MatchesList final : public QTreeWidget {
  public:
    using QTreeWidget::QTreeWidget;

  protected:
    void startDrag(Qt::DropActions) override {
        if (const QTreeWidgetItem* pItem = currentItem()) {
            DragAndDropHelper::dragTrackLocations(
                    {pItem->data(0, kLocationRole).toString()}, this, QStringLiteral("library"));
        }
    }
};

} // namespace

namespace djing {

MatchesView::Score MatchesView::score(
        int key, double bpm, int otherKey, double otherBpm, bool played) {
    QStringList reasons;
    double keyScore = 0.5;
    const Camelot a = camelot(key);
    const Camelot b = camelot(otherKey);
    if (a.hour && b.hour) {
        const int step = ((b.hour - a.hour) % 12 + 12) % 12; // giri in avanti sul quadrante
        const bool same = a.major == b.major;
        if (step == 0 && same) {
            keyScore = 1;
            reasons << text("stessa tonalità");
        } else if (step == 0) {
            keyScore = 0.9;
            reasons << (b.major ? text("stessa famiglia, più luminoso") : text("stessa famiglia, più scuro"));
        } else if (same && (step == 1 || step == 11)) {
            keyScore = 0.88;
            reasons << (step == 1 ? text("tonalità vicina, sale") : text("tonalità vicina, scende"));
        } else if (same && (step == 2 || step == 7)) {
            keyScore = 0.55;
            reasons << text("tonalità che dà energia");
        } else if (!same && (step == 1 || step == 11)) {
            keyScore = 0.5;
            reasons << text("tonalità quasi vicina");
        } else {
            keyScore = 0.08;
            reasons << text("tonalità che stona");
        }
    } else {
        reasons << text("tonalità non analizzata");
    }

    double tempoScore = 0.3;
    if (bpm > 0 && otherBpm > 0) {
        double best = 1e9;
        double factor = 1;
        for (const double f : {1.0, 2.0, 0.5}) {
            const double difference = bpm / (otherBpm * f) - 1; // quanto va cambiata la velocità
            if (std::abs(difference) < std::abs(best)) {
                best = difference;
                factor = f;
            }
        }
        tempoScore = std::max(0.0, 1 - std::pow(std::abs(best) / 0.08, 1.3));
        if (factor != 1) {
            tempoScore *= 0.8;
            reasons << (factor == 2 ? text("va a tempo doppio") : text("va a metà tempo"));
        }
        if (std::abs(best) < 0.0005) {
            reasons << text("stessi BPM");
        } else {
            reasons << QStringLiteral("velocità %1%2%")
                               .arg(best > 0 ? QStringLiteral("+") : text("−"))
                               .arg(QLocale().toString(std::abs(best) * 100, 'f', 1));
        }
    } else {
        reasons << text("BPM non analizzati");
    }

    double total = 55 * keyScore + 45 * tempoScore;
    if (played) {
        total *= 0.7;
        reasons << text("già suonato stasera");
    }
    return {static_cast<int>(std::lround(total)), reasons.join(QStringLiteral(", "))};
}

MatchesView::MatchesView(QWidget* pParent, Library* pLibrary, PlayerManager* pPlayerManager)
        : QWidget(pParent),
          WBaseWidget(this),
          m_pLibrary(pLibrary),
          m_pPlayerManager(pPlayerManager),
          m_pTitle(new QLabel(this)),
          m_pHidePlayed(new QCheckBox(text("Nascondi quelli già suonati"), this)),
          m_pList(new MatchesList(this)),
          m_pDelay(new QTimer(this)) {
    m_pTitle->setObjectName(QStringLiteral("MatchesTitle"));
    auto* pClose = new QPushButton(text("Torna alla libreria"), this);
    auto* pTop = new QHBoxLayout();
    pTop->addWidget(m_pTitle, 1);
    pTop->addWidget(m_pHidePlayed);
    pTop->addSpacing(12);
    pTop->addWidget(pClose);
    auto* pLayout = new QVBoxLayout(this);
    pLayout->setContentsMargins(0, 0, 0, 0);
    pLayout->setSpacing(4);
    pLayout->addLayout(pTop);
    pLayout->addWidget(m_pList);

    m_pList->setHeaderLabels({text("Punti"), text("Titolo"), text("Artista"), text("BPM"), text("Tonalità"), text("Durata"), text("Perché")});
    m_pList->setRootIsDecorated(false);
    m_pList->setUniformRowHeights(true);
    m_pList->setAllColumnsShowFocus(true);
    m_pList->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_pList->setContextMenuPolicy(Qt::CustomContextMenu);
    m_pList->setDragEnabled(true);
    m_pList->setItemDelegateForColumn(ScoreColumn, new ScoreDelegate(m_pList));
    m_pList->header()->setStretchLastSection(true);
    const int widths[] = {48, 260, 170, 60, 64, 60, 300};
    for (int column = 0; column < 7; ++column) {
        m_pList->setColumnWidth(column, widths[column]);
    }

    connect(pClose, &QPushButton::clicked, this, [this] { m_pDeck->set(0); });
    connect(m_pHidePlayed, &QCheckBox::toggled, this, [this] { refresh(); });
    connect(m_pList, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* pItem) {
        loadInto(pItem, freeDeck());
    });
    connect(m_pList, &QWidget::customContextMenuRequested, this, [this](const QPoint& point) {
        QTreeWidgetItem* pItem = m_pList->itemAt(point);
        if (!pItem) {
            return;
        }
        QMenu menu(this);
        for (int deck = 0; deck < std::min(kDecks, m_pPlayerManager->numberOfDecks()); ++deck) {
            menu.addAction(QStringLiteral("Carica nel deck %1").arg(QLatin1String(kLetters[deck])),
                    this,
                    [this, pItem, deck] { loadInto(pItem, deck); });
        }
        menu.exec(m_pList->viewport()->mapToGlobal(point));
    });

    // si aggiorna da solo quando cambia il brano, la velocità o la tonalità del deck
    m_pDelay->setSingleShot(true);
    m_pDelay->setInterval(250);
    connect(m_pDelay, &QTimer::timeout, this, [this] { refresh(); });
    m_pDeck = std::make_unique<ControlProxy>(QStringLiteral("[Djing]"), QStringLiteral("matches"), this);
    m_pDeck->connectValueChanged(this, [this](double) { refresh(); });
    for (int deck = 1; deck <= kDecks; ++deck) {
        for (const char* name : {"key", "bpm", "track_loaded"}) {
            const ConfigKey key(QStringLiteral("[Channel%1]").arg(deck), QString::fromLatin1(name));
            if (!ControlObject::exists(key)) {
                continue;
            }
            auto pValue = std::make_unique<ControlProxy>(key, this);
            pValue->connectValueChanged(this, [this, deck](double) {
                if (static_cast<int>(m_pDeck->get()) == deck) {
                    m_pDelay->start();
                }
            });
            m_values.push_back(std::move(pValue));
        }
    }
    refresh();
}

MatchesView::~MatchesView() = default;

void MatchesView::refresh() {
    m_pList->clear();
    const int deck = static_cast<int>(m_pDeck->get());
    if (deck < 1 || deck > m_pPlayerManager->numberOfDecks()) {
        return;
    }
    const QString group = QStringLiteral("[Channel%1]").arg(deck);
    const TrackPointer pTrack = m_pPlayerManager->getDeck(deck - 1)->getLoadedTrack();
    if (!pTrack) {
        m_pTitle->setText(QStringLiteral("Carica un brano nel deck %1 per vedere quelli adatti")
                        .arg(QLatin1String(kLetters[deck - 1])));
        return;
    }
    const int key = static_cast<int>(ControlObject::get(ConfigKey(group, QStringLiteral("key"))));
    const double bpm = ControlObject::get(ConfigKey(group, QStringLiteral("bpm")));
    m_pTitle->setText(QStringLiteral("Adatti dopo %1").arg(pTrack->getTitle()));

    struct Row {
        Score score;
        QStringList columns;
        int id;
        QString location;
    };
    std::vector<Row> rows;
    QSqlQuery query(m_pLibrary->trackCollectionManager()->internalCollection()->database());
    query.setForwardOnly(true);
    query.exec(QStringLiteral(
            "SELECT library.id, library.title, library.artist, library.bpm, library.key_id, "
            "library.duration, library.played, track_locations.location "
            "FROM library INNER JOIN track_locations ON library.location = track_locations.id "
            "WHERE library.mixxx_deleted = 0 AND track_locations.fs_deleted = 0 "
            "AND track_locations.directory NOT LIKE '%/djing-campioni'"));
    while (query.next()) {
        const QString location = query.value(7).toString();
        const bool played = query.value(6).toBool();
        if (location == pTrack->getLocation() || (played && m_pHidePlayed->isChecked())) {
            continue;
        }
        const double otherBpm = query.value(3).toDouble();
        const int otherKey = query.value(4).toInt();
        const QString keyText = camelot(otherKey).hour
                ? KeyUtils::keyToString(static_cast<mixxx::track::io::key::ChromaticKey>(otherKey))
                : QString();
        rows.push_back({score(key, bpm, otherKey, otherBpm, played),
                {QString(),
                        query.value(1).toString(),
                        query.value(2).toString(),
                        otherBpm > 0 ? QLocale().toString(otherBpm, 'f', 1) : QString(),
                        keyText,
                        mixxx::Duration::formatTime(query.value(5).toDouble()),
                        QString()},
                query.value(0).toInt(),
                location});
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        return a.score.value > b.score.value;
    });
    QList<QTreeWidgetItem*> items;
    for (size_t i = 0; i < std::min<size_t>(rows.size(), kMaxRows); ++i) {
        Row& row = rows[i];
        row.columns[ReasonColumn] = row.score.reason;
        auto* pItem = new QTreeWidgetItem(row.columns);
        pItem->setData(ScoreColumn, kScoreRole, row.score.value);
        pItem->setData(0, kTrackRole, row.id);
        pItem->setData(0, kLocationRole, row.location);
        pItem->setToolTip(ReasonColumn, row.score.reason);
        items.append(pItem);
    }
    m_pList->addTopLevelItems(items);
}

int MatchesView::freeDeck() const {
    const int current = static_cast<int>(m_pDeck->get()) - 1;
    const int decks = std::min(kDecks, m_pPlayerManager->numberOfDecks());
    // prima il deck accanto (A con B, C con D), poi il primo fermo
    std::vector<int> order = {current ^ 1};
    for (int deck = 0; deck < decks; ++deck) {
        order.push_back(deck);
    }
    for (const int deck : order) {
        if (deck != current && deck < decks &&
                !ControlObject::toBool(ConfigKey(
                        QStringLiteral("[Channel%1]").arg(deck + 1), QStringLiteral("play")))) {
            return deck;
        }
    }
    return -1;
}

void MatchesView::loadInto(QTreeWidgetItem* pItem, int deck) {
    if (!pItem || deck < 0) {
        return;
    }
    const TrackPointer pTrack = m_pLibrary->trackCollectionManager()->getTrackById(
            TrackId(pItem->data(0, kTrackRole)));
    if (pTrack) {
        m_pLibrary->slotLoadTrackToPlayer(pTrack,
                QStringLiteral("[Channel%1]").arg(deck + 1),
                mixxx::StemChannelSelection(),
                false);
    }
}

} // namespace djing
