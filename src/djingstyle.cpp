#include "djing/djingstyle.h"

#include <QApplication>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QDialog>
#include <QEvent>
#include <QHeaderView>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <QVBoxLayout>

#ifdef __WINDOWS__
#include <Windows.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#endif

namespace {

#ifdef __WINDOWS__
/// Barra del titolo scura per tutte le finestre, come il resto dell'app.
class DarkTitleBar final : public QObject {
  public:
    using QObject::QObject;
    bool eventFilter(QObject* pObject, QEvent* pEvent) override {
        if (pEvent->type() == QEvent::Show) {
            const auto* pWidget = qobject_cast<QWidget*>(pObject);
            if (pWidget && pWidget->isWindow() && pWidget->testAttribute(Qt::WA_WState_Created)) {
                const BOOL dark = TRUE;
                constexpr DWORD kImmersiveDarkMode = 20; // da Windows 10 20H1, prima non fa nulla
                DwmSetWindowAttribute(reinterpret_cast<HWND>(pWidget->internalWinId()),
                        kImmersiveDarkMode,
                        &dark,
                        sizeof(dark));
            }
        }
        return false;
    }
};
#endif

constexpr int kColorRole = Qt::UserRole + 101;
constexpr int kHintRole = Qt::UserRole + 102;
constexpr int kGroupRole = Qt::UserRole + 103;

const QColor kBackground(0x0f, 0x11, 0x14);
const QColor kPanel(0x15, 0x17, 0x1b);
const QColor kField(0x22, 0x25, 0x2b);
const QColor kLine(0x3a, 0x3e, 0x47);
const QColor kText(0xee, 0xf0, 0xf3);
const QColor kSoft(0xa3, 0xa9, 0xb4);
const QColor kAccent(0x3d, 0x8b, 0xfd);

struct Page {
    const char* icon;
    const char* title;
    const char* hint;
};

struct Group {
    const char* title;
    QColor color;
    QList<Page> pages;
};

const QList<Group>& groups() {
    static const QList<Group> kGroups = {
            {"SUONA",
                    QColor(0xff, 0x62, 0x50),
                    {{"ic_preferences_interface.svg", "Vista", "lingua e grandezza"},
                            {"ic_preferences_waveforms.svg", "Forme d'onda", "tipo, zoom, fluidità"},
                            {"ic_preferences_decks.svg", "Deck", "cue, tempo, caricamento"},
                            {"ic_preferences_crossfader.svg", "Mixer", "equalizzatore e crossfader"},
                            {"ic_preferences_effects.svg", "Effetti", "elenco e catene"},
                            {"ic_preferences_stems.svg", "Stem", "voce, batteria, basso, strumenti"},
                            {"ic_preferences_helpers.svg", "Automatismi", "cosa fa Djing da solo"},
                            {"ic_preferences_colors.svg", "Colori", "hot cue e brani"}}},
            {"MUSICA",
                    QColor(0x45, 0xd6, 0xb5),
                    {{"ic_preferences_library.svg", "Libreria", "cartelle e ricerca"},
                            {"ic_preferences_bpmdetect.svg", "BPM", "ricerca del tempo e griglia"},
                            {"ic_preferences_keydetect.svg", "Tonalità", "ricerca e formato"},
                            {"ic_preferences_replaygain.svg", "Volume automatico", "brani allo stesso livello"},
                            {"ic_preferences_modplug.svg", "Moduli", "file tracker"}}},
            {"ATTREZZATURA",
                    kAccent,
                    {{"ic_preferences_soundhardware.svg", "Audio", "scheda, uscite, ritardo"},
                            {"ic_preferences_controllers.svg", "Controller", "MIDI e assegnazione tasti"},
                            {"ic_preferences_vinyl.svg", "Vinile timecode", "giradischi veri"}}},
            {"IN PISTA",
                    QColor(0xa9, 0x8b, 0xff),
                    {{"ic_preferences_autodj.svg", "Automix", "mix automatico"},
                            {"ic_preferences_recording.svg", "Registrazione", "formato e qualità"},
                            {"ic_preferences_broadcast.svg", "Diretta", "radio su internet"}}},
    };
    return kGroups;
}

QString text(const char* utf8) {
    return QString::fromUtf8(utf8);
}

class PageDelegate final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem& option,
            const QModelIndex& index) const override {
        if (index.data(kGroupRole).toBool()) {
            return QSize(200, index.row() == 0 ? 26 : 34);
        }
        if (index.data(kColorRole).isValid()) {
            return QSize(230, 42);
        }
        return QStyledItemDelegate::sizeHint(option, index).expandedTo(QSize(0, 28));
    }

    void paint(QPainter* pPainter,
            const QStyleOptionViewItem& option,
            const QModelIndex& index) const override {
        const QVariant colorData = index.data(kColorRole);
        const QString title = index.data(Qt::DisplayRole).toString();
        pPainter->save();
        pPainter->setRenderHint(QPainter::Antialiasing);
        QRect rect = option.rect;
        QFont font = option.font;

        if (index.data(kGroupRole).toBool()) {
            const QColor color = colorData.value<QColor>();
            const int middle = rect.bottom() - 11;
            pPainter->setPen(Qt::NoPen);
            pPainter->setBrush(color);
            pPainter->drawEllipse(QPointF(rect.left() + 12, middle), 3.5, 3.5);
            font.setBold(true);
            pPainter->setFont(font);
            pPainter->setPen(color);
            pPainter->drawText(QRect(rect.left() + 24, middle - 11, rect.width() - 24, 22),
                    Qt::AlignVCenter | Qt::AlignLeft,
                    title);
            pPainter->restore();
            return;
        }

        const bool selected = option.state.testFlag(QStyle::State_Selected);
        if (selected || option.state.testFlag(QStyle::State_MouseOver)) {
            pPainter->setPen(Qt::NoPen);
            pPainter->setBrush(selected ? kField : QColor(0x1b, 0x1e, 0x23));
            pPainter->drawRoundedRect(rect.adjusted(4, 1, -4, -1), 8, 8);
        }

        const QIcon icon = index.data(Qt::DecorationRole).value<QIcon>();
        if (!colorData.isValid()) { // voce di un singolo controller
            const QRect iconRect(rect.left() + 8, rect.center().y() - 8, 16, 16);
            icon.paint(pPainter, iconRect);
            pPainter->setPen(kText);
            const QRect textRect = rect.adjusted(32, 0, -8, 0);
            pPainter->drawText(textRect,
                    Qt::AlignVCenter | Qt::AlignLeft,
                    pPainter->fontMetrics().elidedText(
                            title, Qt::ElideRight, textRect.width()));
            pPainter->restore();
            return;
        }

        const QColor color = colorData.value<QColor>();
        if (selected) {
            pPainter->setPen(Qt::NoPen);
            pPainter->setBrush(color);
            pPainter->drawRoundedRect(
                    QRectF(rect.left(), rect.center().y() - 9, 3, 18), 1.5, 1.5);
        }
        const QRect tile(rect.left() + 12, rect.center().y() - 13, 27, 27);
        QColor tint = color;
        tint.setAlpha(selected ? 255 : 60);
        pPainter->setPen(Qt::NoPen);
        pPainter->setBrush(tint);
        pPainter->drawRoundedRect(tile, 7, 7);

        // icona di un solo colore, leggibile sul suo riquadro
        const QSize iconSize(17, 17);
        const qreal ratio = pPainter->device()->devicePixelRatioF();
        QPixmap pixmap = icon.pixmap(iconSize, ratio);
        {
            QPainter iconPainter(&pixmap);
            iconPainter.setCompositionMode(QPainter::CompositionMode_SourceIn);
            iconPainter.fillRect(pixmap.rect(), selected ? kBackground : color);
        }
        pPainter->drawPixmap(tile.center().x() - 8, tile.center().y() - 8, pixmap);

        const QRect textRect(tile.right() + 11, rect.top(), rect.right() - tile.right() - 18, rect.height());
        font.setBold(true);
        pPainter->setFont(font);
        pPainter->setPen(kText);
        pPainter->drawText(textRect.adjusted(0, 4, 0, -rect.height() / 2 + 1),
                Qt::AlignVCenter | Qt::AlignLeft,
                title);
        font.setBold(false);
        if (font.pointSizeF() > 0) {
            font.setPointSizeF(font.pointSizeF() * 0.9);
        }
        pPainter->setFont(font);
        pPainter->setPen(kSoft);
        pPainter->drawText(textRect.adjusted(0, rect.height() / 2 - 2, 0, -4),
                Qt::AlignVCenter | Qt::AlignLeft,
                pPainter->fontMetrics().elidedText(index.data(kHintRole).toString(),
                        Qt::ElideRight,
                        textRect.width()));
        pPainter->restore();
    }
};

const char* const kStyleSheet = R"(
QDialog { background: #0f1114; }
QTreeWidget#contentsTreeWidget { background: #15171b; border: 0; border-radius: 10px; outline: 0; padding: 4px 0; }
QTreeWidget#contentsTreeWidget::branch { background: transparent; image: none; }
QScrollArea { border: 0; background: transparent; }
QGroupBox { background: #15171b; border: 1px solid #25282e; border-radius: 8px; margin-top: 24px; padding: 8px 6px 6px 6px; font-weight: bold; }
QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left; left: 4px; padding: 4px 2px; color: #eef0f3; }
QPushButton, QToolButton { background: #22252b; color: #eef0f3; border: 1px solid #3a3e47; border-radius: 6px; padding: 5px 12px; }
QPushButton:hover, QToolButton:hover { background: #2d3139; }
QPushButton:pressed, QToolButton:pressed { background: #3a3e47; }
QPushButton:disabled { color: #6d737e; border-color: #25282e; }
QPushButton:default { background: #3d8bfd; color: #0b0c0e; border-color: #3d8bfd; font-weight: bold; }
QPushButton:focus, QToolButton:focus, QComboBox:focus, QLineEdit:focus, QAbstractSpinBox:focus { border: 1px solid #3d8bfd; }
QComboBox, QLineEdit, QAbstractSpinBox { background: #22252b; color: #eef0f3; border: 1px solid #3a3e47; border-radius: 6px; padding: 4px 8px; min-height: 18px; }
QAbstractSpinBox::up-button, QAbstractSpinBox::down-button { background: #2d3139; border: 0; width: 18px; }
QAbstractSpinBox:disabled, QComboBox:disabled, QLineEdit:disabled { color: #6d737e; border-color: #25282e; }
QComboBox::drop-down { border: 0; width: 22px; }
QComboBox::down-arrow { image: url(:/images/djing/down.svg); width: 11px; height: 11px; }
QAbstractSpinBox::up-arrow { image: url(:/images/djing/up.svg); width: 9px; height: 9px; }
QAbstractSpinBox::down-arrow { image: url(:/images/djing/down.svg); width: 9px; height: 9px; }
QComboBox QAbstractItemView { background: #22252b; color: #eef0f3; border: 1px solid #3a3e47; selection-background-color: #274e86; }
QCheckBox::indicator, QRadioButton::indicator, QGroupBox::indicator, QAbstractItemView::indicator { width: 15px; height: 15px; background: #22252b; border: 1px solid #7a818d; border-radius: 4px; }
QRadioButton::indicator { border-radius: 8px; }
QCheckBox::indicator:checked, QGroupBox::indicator:checked, QAbstractItemView::indicator:checked { background: #3d8bfd; border-color: #3d8bfd; image: url(:/images/djing/check.svg); }
QRadioButton::indicator:checked { background: #eef0f3; border: 5px solid #3d8bfd; width: 7px; height: 7px; }
QCheckBox::indicator:disabled, QRadioButton::indicator:disabled { border-color: #3a3e47; }
QTabWidget::pane { border: 1px solid #25282e; border-radius: 8px; top: -1px; }
QTabBar::tab { background: transparent; color: #a3a9b4; padding: 6px 14px; border-bottom: 2px solid transparent; }
QTabBar::tab:selected { color: #ffffff; border-bottom: 2px solid #3d8bfd; }
QHeaderView::section { background: #15171b; color: #a3a9b4; border: 0; border-bottom: 1px solid #25282e; padding: 4px 6px; }
QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 0; }
QScrollBar::handle { background: #3a3e47; border-radius: 5px; min-height: 28px; min-width: 28px; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
QSplitter::handle { background: transparent; }
QLabel#djingGroup { font-weight: bold; }
QLabel#djingTitle { font-size: 21px; font-weight: bold; color: #eef0f3; }
QLabel#djingHint { color: #a3a9b4; }
)";

} // namespace

namespace djing {

void applyTheme(QApplication* pApp) {
    QPalette p;
    p.setColor(QPalette::Window, kBackground);
    p.setColor(QPalette::WindowText, kText);
    p.setColor(QPalette::Base, kPanel);
    p.setColor(QPalette::AlternateBase, QColor(0x1a, 0x1d, 0x22));
    p.setColor(QPalette::Text, kText);
    p.setColor(QPalette::PlaceholderText, kSoft);
    p.setColor(QPalette::Button, kField);
    p.setColor(QPalette::ButtonText, kText);
    p.setColor(QPalette::BrightText, QColor(0xff, 0x4b, 0x3a));
    p.setColor(QPalette::ToolTipBase, kField);
    p.setColor(QPalette::ToolTipText, kText);
    p.setColor(QPalette::Link, QColor(0x6f, 0xad, 0xff));
    p.setColor(QPalette::LinkVisited, QColor(0xb8, 0xa2, 0xff));
    p.setColor(QPalette::Highlight, kAccent);
    p.setColor(QPalette::HighlightedText, QColor(0x0b, 0x0c, 0x0e));
    p.setColor(QPalette::Light, kLine);
    p.setColor(QPalette::Midlight, QColor(0x2d, 0x31, 0x39));
    p.setColor(QPalette::Mid, QColor(0x25, 0x28, 0x2e));
    p.setColor(QPalette::Dark, QColor(0x0a, 0x0b, 0x0d));
    p.setColor(QPalette::Shadow, Qt::black);
    const QColor disabled(0x6d, 0x73, 0x7e);
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
        p.setColor(QPalette::Disabled, role, disabled);
    }
    p.setColor(QPalette::Disabled, QPalette::Highlight, kLine);
    pApp->setPalette(p);
#ifdef __WINDOWS__
    pApp->installEventFilter(new DarkTitleBar(pApp));
#endif
}

void stylePreferences(QDialog* pDialog,
        QTreeWidget* pTree,
        QVBoxLayout* pPageLayout,
        const QHash<QString, QTreeWidgetItem*>& items) {
    pDialog->setWindowTitle(QStringLiteral("Impostazioni"));
    pDialog->setStyleSheet(QString::fromLatin1(kStyleSheet));

    // Le voci si spostano, non si ricreano: le pagine restano collegate.
    {
        const QSignalBlocker blocker(pTree);
        for (const Group& group : groups()) {
            QList<QTreeWidgetItem*> pages;
            for (const Page& page : group.pages) {
                QTreeWidgetItem* pItem = items.value(QString::fromLatin1(page.icon));
                if (!pItem) {
                    continue; // pagina non compilata in questa versione
                }
                pTree->takeTopLevelItem(pTree->indexOfTopLevelItem(pItem));
                pItem->setText(0, text(page.title));
                pItem->setData(0, kHintRole, text(page.hint));
                pItem->setData(0, kColorRole, group.color);
                pages.append(pItem);
            }
            if (pages.isEmpty()) {
                continue;
            }
            auto* pHeader = new QTreeWidgetItem(pTree);
            pHeader->setText(0, text(group.title));
            pHeader->setData(0, kColorRole, group.color);
            pHeader->setData(0, kGroupRole, true);
            pHeader->setFlags(Qt::NoItemFlags);
            pTree->addTopLevelItems(pages);
        }
    }
    pTree->setItemDelegate(new PageDelegate(pTree));
    pTree->setRootIsDecorated(false);
    pTree->setIndentation(22);
    pTree->setMouseTracking(true);
    pTree->setMinimumWidth(236);
    pTree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    pTree->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);

    if (auto* pButtons = pDialog->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))) {
        const QList<QPair<QDialogButtonBox::StandardButton, const char*>> names = {
                {QDialogButtonBox::Ok, "&Salva"},
                {QDialogButtonBox::Apply, "A&pplica"},
                {QDialogButtonBox::Cancel, "&Annulla"},
                {QDialogButtonBox::Help, "Ai&uto"},
                {QDialogButtonBox::RestoreDefaults, "&Valori iniziali"}};
        for (const auto& name : names) {
            if (QPushButton* pButton = pButtons->button(name.first)) {
                pButton->setText(text(name.second));
                pButton->setIcon(QIcon());
            }
        }
    }

    // Titolo della pagina aperta
    auto* pGroup = new QLabel(pDialog);
    pGroup->setObjectName(QStringLiteral("djingGroup"));
    auto* pTitle = new QLabel(pDialog);
    pTitle->setObjectName(QStringLiteral("djingTitle"));
    auto* pHint = new QLabel(pDialog);
    pHint->setObjectName(QStringLiteral("djingHint"));
    pPageLayout->insertWidget(0, pGroup);
    pPageLayout->insertWidget(1, pTitle);
    pPageLayout->insertWidget(2, pHint);
    pPageLayout->setContentsMargins(12, 6, 4, 4);

    const auto updateHeader = [pGroup, pTitle, pHint](const QTreeWidgetItem* pItem) {
        if (!pItem) {
            return;
        }
        const QTreeWidgetItem* pPage = pItem->parent() ? pItem->parent() : pItem;
        const QColor color = pPage->data(0, kColorRole).value<QColor>();
        for (const Group& group : groups()) {
            if (group.color == color) {
                pGroup->setText(text(group.title));
            }
        }
        pGroup->setStyleSheet(QStringLiteral("color: %1;").arg(color.name()));
        pTitle->setText(pItem->text(0));
        pHint->setText(pPage->data(0, kHintRole).toString());
    };
    QObject::connect(pTree,
            &QTreeWidget::currentItemChanged,
            pDialog,
            [updateHeader](const QTreeWidgetItem* pCurrent) { updateHeader(pCurrent); });
    updateHeader(pTree->currentItem());
}

} // namespace djing
