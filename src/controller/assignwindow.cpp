#include "djing/controller/assignwindow.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QToolTip>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "control/controlobject.h"
#include "control/controlpushbutton.h"
#include "controllers/controllerlearningeventfilter.h"
#include "djing/controller/controllerwatch.h"
#include "moc_assignwindow.cpp"
#include "widget/whotcuebutton.h"
#include "widget/wpushbutton.h"

namespace djing {

namespace {

QPixmap dropper(int size) {
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(size / 24.0, size / 24.0);
    // la punta è in basso a sinistra
    for (const auto& [color, width] : {std::pair(QColor(0x0b, 0x0c, 0x0e), 7.0), std::pair(QColor(Qt::white), 3.6)}) {
        painter.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(QPointF(4, 20), QPointF(13, 11));
    }
    painter.setPen(QPen(QColor(0x0b, 0x0c, 0x0e), 9, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(16.5, 7.5), QPointF(18.5, 5.5));
    painter.setPen(QPen(QColor(0x3d, 0x8b, 0xfd), 6, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(16.5, 7.5), QPointF(18.5, 5.5));
    painter.setPen(QPen(QColor(0x3d, 0x8b, 0xfd), 2.4, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(11.5, 7.5), QPointF(16.5, 12.5));
    return pixmap;
}

/// Cornice sopra il comando che si sta per prendere.
class Frame : public QWidget {
  public:
    explicit Frame(QWidget* pParent)
            : QWidget(pParent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(0x3d, 0x8b, 0xfd), 2));
        painter.setBrush(QColor(0x3d, 0x8b, 0xfd, 60));
        painter.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 5, 5);
    }
};

bool isKnobControl(const ConfigKey& control) {
    auto* pControl = ControlObject::getControl(control, ControlFlag::AllowMissingOrInvalid);
    return pControl && !qobject_cast<ControlPushButton*>(pControl) &&
            ControlObject::exists(ConfigKey(control.group, control.item + QStringLiteral("_set_default")));
}

} // namespace

QString controlName(const ConfigKey& control, const QString& text) {
    ConfigKey plain = control;
    const bool reset = plain.item.endsWith(QLatin1String("_set_default"));
    if (reset) {
        plain.item.chop(12);
    }
    QString name = sourceName(plain);
    if (name.isEmpty() && (plain.item == QLatin1String("meta") || plain.item == QLatin1String("mix"))) {
        name = QStringLiteral("Quanto effetto");
    }
    if (name.isEmpty()) {
        name = text.trimmed().isEmpty() ? plain.item : QString(text).replace(QChar('\n'), QChar(' ')).trimmed();
    }
    return reset ? name + QStringLiteral(", al centro") : name;
}

// ----------------------------------------------------------------- contagocce

ScreenPicker::ScreenPicker(ControllerLearningEventFilter* pControls, QWidget* pOwner)
        : QObject(pOwner),
          m_pControls(pControls),
          m_pOwner(pOwner) {
}

ScreenPicker::~ScreenPicker() {
    stop();
}

void ScreenPicker::start() {
    if (m_active) {
        return;
    }
    m_active = true;
    QApplication::setOverrideCursor(QCursor(dropper(32), 4, 28));
    qApp->installEventFilter(this);
}

void ScreenPicker::stop() {
    if (!m_active) {
        return;
    }
    m_active = false;
    qApp->removeEventFilter(this);
    QApplication::restoreOverrideCursor();
    delete m_pFrame;
    QToolTip::hideText();
    emit stopped();
}

QWidget* ScreenPicker::find(
        const QPoint& position, Qt::MouseButton button, ConfigKey* pControl) const {
    for (QWidget* pWidget = QApplication::widgetAt(position); pWidget; pWidget = pWidget->parentWidget()) {
        const ConfigKey control = m_pControls->djingControl(pWidget, button);
        if (control.isValid()) {
            *pControl = control;
            return pWidget;
        }
        if (pWidget->isWindow()) {
            break;
        }
    }
    return nullptr;
}

void ScreenPicker::highlight(QWidget* pWidget, const QString& text) {
    if (!pWidget) {
        delete m_pFrame;
        QToolTip::hideText();
        return;
    }
    QWidget* pWindow = pWidget->window();
    if (!m_pFrame || m_pFrame->parentWidget() != pWindow) {
        delete m_pFrame;
        m_pFrame = new Frame(pWindow);
    }
    m_pFrame->setGeometry(QRect(pWidget->mapTo(pWindow, QPoint(0, 0)), pWidget->size()).adjusted(-2, -2, 2, 2));
    m_pFrame->raise();
    m_pFrame->show();
    QToolTip::showText(QCursor::pos(), text, pWidget);
}

bool ScreenPicker::eventFilter(QObject* pObject, QEvent* pEvent) {
    const auto type = pEvent->type();
    if (type == QEvent::KeyPress && static_cast<QKeyEvent*>(pEvent)->key() == Qt::Key_Escape) {
        stop();
        return true;
    }
    auto* pWidget = qobject_cast<QWidget*>(pObject);
    if (!pWidget || pWidget->window() == m_pOwner) {
        return false; // la finestra dei tasti continua a funzionare
    }
    switch (type) {
    case QEvent::MouseMove: {
        ConfigKey control;
        QWidget* pTarget = find(static_cast<QMouseEvent*>(pEvent)->globalPosition().toPoint(), Qt::LeftButton, &control);
        const auto* pButton = qobject_cast<WPushButton*>(pTarget);
        const int deck = deckOf(control);
        QString text = controlName(control, pButton ? pButton->djingText() : QString());
        if (deck > 0) {
            text += QStringLiteral(", deck ") + QChar('A' + deck - 1);
        }
        highlight(pTarget, text);
        return true;
    }
    case QEvent::MouseButtonPress: {
        auto* pMouse = static_cast<QMouseEvent*>(pEvent);
        ConfigKey control;
        QWidget* pTarget = find(pMouse->globalPosition().toPoint(), pMouse->button(), &control);
        if (!pTarget) {
            return true;
        }
        const auto* pButton = qobject_cast<WPushButton*>(pTarget);
        const QString text = pButton ? pButton->djingText() : QString();
        // il rilascio va ancora fermato: si smette dopo
        QMetaObject::invokeMethod(this, [this, control, text] {
            emit picked(control, text);
        }, Qt::QueuedConnection);
        return true;
    }
    case QEvent::MouseButtonRelease:
        QMetaObject::invokeMethod(this, &ScreenPicker::stop, Qt::QueuedConnection);
        return true;
    case QEvent::MouseButtonDblClick:
    case QEvent::ContextMenu:
    case QEvent::Wheel:
    case QEvent::ToolTip:
        return true;
    default:
        return false;
    }
}

// ------------------------------------------------------------------- finestra

namespace {

const QString kAirPlusName = QStringLiteral("DJControl AIR+");
const QColor kChanged(0x7f, 0xb2, 0xff);
const QColor kSoft(0xa3, 0xa9, 0xb4);

QString plainText(QString text) {
    return text.toLower().normalized(QString::NormalizationForm_D).remove(QRegularExpression(QStringLiteral("\\p{Mn}")));
}

/// Vero se il testo contiene tutte le parole cercate.
bool matches(const QString& text, const QString& search) {
    const QString where = plainText(text);
    const QStringList words = plainText(search).split(QChar(' '), Qt::SkipEmptyParts);
    return std::all_of(words.cbegin(), words.cend(), [&where](const QString& word) {
        return where.contains(word);
    });
}

const Action* usualAction(const QString& name, bool light) {
    for (const Action& action : light ? lightSources() : actions()) {
        if (action.name == name) {
            return &action;
        }
    }
    return nullptr;
}

} // namespace

AssignWindow::AssignWindow(ControllerLearningEventFilter* pControls, QWidget* pParent)
        : QDialog(pParent, Qt::Tool | Qt::WindowTitleHint | Qt::WindowCloseButtonHint),
          m_pPicker(new ScreenPicker(pControls, this)),
          m_device(kAirPlusName),
          m_pDeviceName(new QLabel(this)),
          m_pMapping(new QComboBox(this)),
          m_pSaveAs(new QPushButton(QStringLiteral("Salva con nome"), this)),
          m_pDelete(new QPushButton(QStringLiteral("Elimina"), this)),
          m_pKind(new QComboBox(this)),
          m_pKeySearch(new QLineEdit(this)),
          m_pKeys(new QTreeWidget(this)),
          m_pName(new QLabel(this)),
          m_pSide(new QComboBox(this)),
          m_pVariants(new QButtonGroup(this)),
          m_pNow(new QLabel(this)),
          m_pSearch(new QLineEdit(this)),
          m_pActions(new QTreeWidget(this)),
          m_pPick(new QPushButton(QIcon(dropper(48)), QStringLiteral("Prendi dallo schermo"), this)),
          m_pRestore(new QPushButton(QStringLiteral("Com'era"), this)),
          m_pNothing(new QPushButton(QStringLiteral("Nessuna azione"), this)),
          m_pBlink(new QCheckBox(QStringLiteral("Lampeggia"), this)),
          m_pActivity(new QLabel(this)),
          m_pSilent(new QCheckBox(QStringLiteral("Scegli senza suonare"), this)),
          m_pAir(new QCheckBox(QStringLiteral("Sensore AIR acceso"), this)) {
    setWindowTitle(QStringLiteral("Tasti del controller"));
    m_pDeviceName->setStyleSheet(QStringLiteral("font-size: 17px; font-weight: bold;"));
    m_pName->setStyleSheet(QStringLiteral("font-size: 17px; font-weight: bold;"));
    m_pNow->setWordWrap(true);
    m_pActivity->setObjectName(QStringLiteral("djingHint"));
    m_pMapping->setMinimumWidth(190);
    m_pKeySearch->setPlaceholderText(QStringLiteral("Cerca un tasto o un'azione"));
    m_pKeySearch->setClearButtonEnabled(true);
    m_pSearch->setPlaceholderText(QStringLiteral("Cerca un'azione, per esempio loop"));
    m_pSearch->setClearButtonEnabled(true);
    m_pSilent->setToolTip(QStringLiteral("Premendo i tasti si selezionano qui, ma Djing non reagisce"));
    for (QPushButton* pButton : {m_pSaveAs, m_pDelete, m_pPick, m_pRestore, m_pNothing}) {
        pButton->setAutoDefault(false);
    }

    m_pKeys->setColumnCount(4);
    m_pKeys->setHeaderLabels({QStringLiteral("Tasto"), QStringLiteral("Azione"), QStringLiteral("Con Shift"), QStringLiteral("Tenuto premuto")});
    m_pKeys->setRootIsDecorated(false);
    m_pKeys->setUniformRowHeights(true);
    m_pKeys->setAlternatingRowColors(true);
    m_pKeys->setSelectionBehavior(QAbstractItemView::SelectItems);
    m_pKeys->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_pKeys->header()->setStretchLastSection(false);
    m_pKeys->header()->setSectionResizeMode(QHeaderView::Stretch);
    m_pKeys->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_pActions->setHeaderHidden(true);
    m_pActions->setUniformRowHeights(true);
    for (QTreeWidget* pTree : {m_pKeys, m_pActions}) {
        pTree->setStyleSheet(QStringLiteral(
                "QTreeWidget { background: #15171b; alternate-background-color: #191b20; color: #eef0f3;"
                " border: 1px solid #25282e; outline: 0; }"
                "QTreeWidget::item { height: 21px; } QTreeWidget::item:selected { background: #274e86; color: #ffffff; }"));
    }
    m_pSide->addItems({QStringLiteral("I due lati"), QStringLiteral("Solo sinistro"), QStringLiteral("Solo destro")});

    auto* pVariants = new QHBoxLayout();
    const std::pair<const char*, int> variants[] = {{"Normale", Plain}, {"Con Shift", Shift}, {"Tenuto premuto", Hold}};
    for (const auto& [name, id] : variants) {
        auto* pRadio = new QRadioButton(QString::fromLatin1(name), this);
        m_pVariants->addButton(pRadio, id);
        pVariants->addWidget(pRadio);
    }
    pVariants->addWidget(m_pBlink);
    pVariants->addStretch();
    m_pVariants->button(Plain)->setChecked(true);

    auto* pTop = new QHBoxLayout();
    pTop->addWidget(m_pDeviceName);
    pTop->addStretch();
    pTop->addWidget(new QLabel(QStringLiteral("Mappatura"), this));
    pTop->addWidget(m_pMapping);
    pTop->addWidget(m_pSaveAs);
    pTop->addWidget(m_pDelete);

    auto* pLeft = new QVBoxLayout();
    pLeft->addWidget(m_pKeys, 1);
    m_pKind->addItems({QStringLiteral("Tutto"), QStringLiteral("Tasti"), QStringLiteral("Manopole"), QStringLiteral("Luci")});
    auto* pFilter = new QHBoxLayout();
    pFilter->addWidget(m_pKind);
    pFilter->addWidget(m_pKeySearch, 1);
    pLeft->addLayout(pFilter);

    auto* pNameRow = new QHBoxLayout();
    pNameRow->addWidget(m_pName, 1);
    pNameRow->addWidget(m_pSide);
    auto* pButtons = new QHBoxLayout();
    pButtons->addWidget(m_pPick);
    pButtons->addWidget(m_pNothing);
    pButtons->addWidget(m_pRestore);
    auto* pRight = new QVBoxLayout();
    pRight->setSpacing(8);
    pRight->addLayout(pNameRow);
    pRight->addLayout(pVariants);
    pRight->addWidget(m_pNow);
    pRight->addWidget(m_pSearch);
    pRight->addWidget(m_pActions, 1);
    pRight->addLayout(pButtons);

    auto* pBottom = new QHBoxLayout();
    pBottom->addWidget(m_pActivity, 1);
    pBottom->addWidget(m_pAir);
    pBottom->addWidget(m_pSilent);

    auto* pColumns = new QHBoxLayout();
    pColumns->setSpacing(12);
    pColumns->addLayout(pLeft, 3);
    pColumns->addLayout(pRight, 2);
    auto* pLayout = new QVBoxLayout(this);
    pLayout->setSpacing(9);
    pLayout->addLayout(pTop);
    pLayout->addLayout(pColumns, 1);
    pLayout->addLayout(pBottom);
    resize(1060, 580);

    auto* pStore = KeyAssignments::instance();
    connect(pStore, &KeyAssignments::pressed, this, [this](const QString& device, const QString& key, const QString& name) {
        if (device != m_device) {
            setConnected(device);
        }
        selectPressed(PhysicalKey::fromString(key), name);
    });
    connect(pStore, &KeyAssignments::changed, this, [this] {
        updateMappings();
        updateRows();
        updateDetails();
    });
    connect(m_pMapping, &QComboBox::activated, this, [this](int index) {
        m_message.clear();
        KeyAssignments::instance()->setActive(m_pMapping->itemText(index));
    });
    connect(m_pSaveAs, &QPushButton::clicked, this, [this] {
        auto* pStore = KeyAssignments::instance();
        const QString name = QInputDialog::getText(this,
                QStringLiteral("Salva con nome"),
                QStringLiteral("Nome della mappatura"))
                                     .trimmed();
        if (name.isEmpty()) {
            return;
        }
        if (pStore->mappings().contains(name)) {
            QMessageBox::information(this, QStringLiteral("Salva con nome"), QStringLiteral("Questo nome c'è già. Scegline un altro."));
            return;
        }
        pStore->saveAs(name);
    });
    connect(m_pDelete, &QPushButton::clicked, this, [this] {
        const QString name = m_pMapping->currentText();
        if (QMessageBox::question(this, QStringLiteral("Elimina"), QStringLiteral("Elimino la mappatura \"%1\"?").arg(name)) == QMessageBox::Yes) {
            KeyAssignments::instance()->removeMapping(name);
        }
    });
    connect(m_pKeySearch, &QLineEdit::textChanged, this, &AssignWindow::filterRows);
    connect(m_pKind, &QComboBox::currentIndexChanged, this, &AssignWindow::filterRows);
    connect(m_pKeys, &QTreeWidget::currentItemChanged, this, [this] {
        m_message.clear();
        updateDetails();
    });
    connect(m_pKeys, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem*, int column) {
        // si tocca direttamente la colonna che si vuole cambiare
        if (auto* pButton = m_pVariants->button(column == 2 ? Shift : column == 3 ? Hold : Plain); pButton->isEnabled()) {
            pButton->setChecked(true);
        }
        m_message.clear();
        updateDetails();
    });
    connect(m_pVariants, &QButtonGroup::idClicked, this, [this] {
        m_message.clear();
        updateDetails();
    });
    connect(m_pSide, &QComboBox::activated, this, [this] {
        updateRows();
        updateDetails();
    });
    connect(m_pSearch, &QLineEdit::textChanged, this, [this] {
        const QString search = m_pSearch->text();
        for (int i = 0; i < m_pActions->topLevelItemCount(); ++i) {
            QTreeWidgetItem* pGroup = m_pActions->topLevelItem(i);
            bool any = false;
            for (int j = 0; j < pGroup->childCount(); ++j) {
                QTreeWidgetItem* pItem = pGroup->child(j);
                const bool found = matches(pGroup->text(0) + QChar(' ') + pItem->text(0), search);
                pItem->setHidden(!found);
                any = any || found;
            }
            pGroup->setHidden(!any);
            pGroup->setExpanded(any && !search.trimmed().isEmpty());
        }
    });
    connect(m_pActions, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* pItem) {
        if (!pItem->parent()) {
            pItem->setExpanded(!pItem->isExpanded());
            return;
        }
        assign(ConfigKey(pItem->data(0, Qt::UserRole).toString(), pItem->data(0, Qt::UserRole + 1).toString()),
                pItem->text(0),
                pItem->data(0, Qt::UserRole + 2).toDouble());
    });
    connect(m_pPicker, &ScreenPicker::picked, this, [this](const ConfigKey& control, const QString& text) {
        assign(control, text, 0);
    });
    connect(m_pPicker, &ScreenPicker::stopped, this, [this] {
        delete m_pBanner;
        if (m_picking) {
            show();
            m_picking = false;
            activateWindow();
        }
    });
    connect(m_pPick, &QPushButton::clicked, this, &AssignWindow::pickFromScreen);
    connect(m_pRestore, &QPushButton::clicked, this, &AssignWindow::restore);
    connect(m_pNothing, &QPushButton::clicked, this, [this] {
        const ControlRow* pRow = row();
        if (pRow && pRow->light) {
            assign(ConfigKey(QStringLiteral("[Djing]"), QStringLiteral("light_off")), QString(), 0);
        } else {
            assign(ConfigKey(QStringLiteral("[Djing]"), QStringLiteral("nothing")), QString(), 0);
        }
    });
    connect(m_pBlink, &QCheckBox::clicked, this, &AssignWindow::setLight);
    connect(m_pSilent, &QCheckBox::toggled, this, [](bool silent) {
        KeyAssignments::instance()->setSilent(silent);
    });
    connect(m_pAir, &QCheckBox::clicked, this, [] {
        const ConfigKey air(QStringLiteral("[Djing]"), QStringLiteral("controller_air"));
        ControlObject::set(air, 1);
        ControlObject::set(air, 0);
    });
}

AssignWindow::~AssignWindow() {
    if (auto* pStore = KeyAssignments::instance()) {
        pStore->setListening(false);
        pStore->setSilent(false);
    }
}

void AssignWindow::setConnected(const QString& controllerName) {
    const QString device = controllerName.isEmpty() ? m_device : KeyAssignments::deviceKey(controllerName);
    if (device != m_device || m_rows.empty()) {
        m_device = device;
        buildRows();
    }
}

void AssignWindow::showEvent(QShowEvent* pEvent) {
    QDialog::showEvent(pEvent);
    if (m_picking) {
        return; // torna dal contagocce
    }
    if (m_rows.empty()) {
        buildRows();
    }
    m_pDeviceName->setText(m_device);
    m_message.clear();
    m_pActivity->setText(QStringLiteral("Premi un tasto sul controller: si seleziona da solo."));
    m_pAir->setChecked(ControlObject::get(ConfigKey(QStringLiteral("[Djing]"), QStringLiteral("controller_air_on"))) > 0);
    m_pAir->setVisible(isAirPlus(m_device));
    updateMappings();
    updateRows();
    updateDetails();
    KeyAssignments::instance()->setSilent(m_pSilent->isChecked());
    KeyAssignments::instance()->setListening(true);
}

void AssignWindow::hideEvent(QHideEvent* pEvent) {
    if (!m_picking) {
        m_pPicker->stop();
        if (auto* pStore = KeyAssignments::instance()) {
            pStore->setListening(false);
            pStore->setSilent(false);
        }
    }
    QDialog::hideEvent(pEvent);
}

// ------------------------------------------------------------- elenco dei tasti

void AssignWindow::buildRows() {
    m_rows = isAirPlus(m_device) ? airPlusRows() : std::vector<ControlRow>();
    m_pDeviceName->setText(m_device);
    if (m_rows.empty()) {
        // un altro controller: i tasti già cambiati, gli altri si aggiungono premendoli
        const KeyMap keys = KeyAssignments::instance()->all(m_device);
        for (auto it = keys.cbegin(); it != keys.cend(); ++it) {
            const PhysicalKey key = PhysicalKey::fromString(it.key());
            if (!key.hold && !key.shift) {
                ControlRow row;
                row.name = it->physical;
                row.left = key;
                row.light = key.isLight();
                m_rows.push_back(row);
            }
        }
    }
    m_pKeys->clear();
    for (size_t i = 0; i < m_rows.size(); ++i) {
        auto* pItem = new QTreeWidgetItem(m_pKeys);
        pItem->setData(0, Qt::UserRole, static_cast<int>(i));
        pItem->setText(0, m_rows[i].name);
        QFont font = pItem->font(0);
        font.setBold(true);
        pItem->setFont(0, font);
    }
    updateRows();
    filterRows();
}

const ControlRow* AssignWindow::row() const {
    const auto* pItem = m_pKeys->currentItem();
    return pItem ? &m_rows[pItem->data(0, Qt::UserRole).toUInt()] : nullptr;
}

AssignWindow::Variant AssignWindow::variant() const {
    return static_cast<Variant>(m_pVariants->checkedId());
}

PhysicalKey AssignWindow::keyOf(const ControlRow& row, int side, Variant variant) const {
    PhysicalKey key = variant == Shift ? (side ? row.shiftRight : row.shiftLeft) : (side ? row.right : row.left);
    if (variant == Hold && (key.isKnob() || key.isLight())) {
        return {};
    }
    if (variant == Plain && row.fixed) {
        return {};
    }
    key.hold = variant == Hold && key.isValid();
    return key;
}

QString AssignWindow::describe(const ControlRow& row, Variant variant, const KeyMap& keys, bool* pChanged) const {
    QStringList names;
    bool changed = false;
    const QString usual = variant == Plain ? row.usual : variant == Shift ? row.usualShift : QString();
    for (int side = 0; side < 2; ++side) {
        const PhysicalKey key = keyOf(row, side, variant);
        if (!key.isValid() || (m_pSide->currentIndex() == Left && side == 1) || (m_pSide->currentIndex() == Right && side == 0)) {
            continue;
        }
        const auto action = keys.constFind(key.toString());
        QString name = usual;
        if (action != keys.cend()) {
            name = action->name;
            changed = true;
        } else if (row.light) {
            // senza una scelta sua la luce segue il tasto
            PhysicalKey button = key;
            button.status = 0x90;
            if (const auto followed = keys.constFind(button.toString()); followed != keys.cend()) {
                name = followed->name;
            }
        }
        names.append(name);
    }
    if (names.isEmpty() && variant == Plain) {
        names.append(row.usual);
    }
    if (pChanged) {
        *pChanged = changed;
    }
    names.removeDuplicates();
    return names.join(QStringLiteral(" | "));
}

void AssignWindow::updateRows() {
    const KeyMap keys = KeyAssignments::instance()->all(m_device);
    for (int i = 0; i < m_pKeys->topLevelItemCount(); ++i) {
        QTreeWidgetItem* pItem = m_pKeys->topLevelItem(i);
        const ControlRow& one = m_rows[pItem->data(0, Qt::UserRole).toUInt()];
        for (const Variant each : {Plain, Shift, Hold}) {
            bool changed = false;
            const QString text = describe(one, each, keys, &changed);
            const int column = 1 + static_cast<int>(each);
            pItem->setText(column, text);
            pItem->setToolTip(column, text);
            pItem->setForeground(column, changed ? kChanged : kSoft);
        }
    }
}

void AssignWindow::filterRows() {
    const QString search = m_pKeySearch->text();
    const int wanted = m_pKind->currentIndex();
    QTreeWidgetItem* pFirst = nullptr;
    for (int i = 0; i < m_pKeys->topLevelItemCount(); ++i) {
        QTreeWidgetItem* pItem = m_pKeys->topLevelItem(i);
        const ControlRow& one = m_rows[pItem->data(0, Qt::UserRole).toUInt()];
        const int kind = one.light ? 3 : one.left.isKnob() ? 2 : 1;
        pItem->setHidden((wanted > 0 && wanted != kind) || !matches(pItem->text(0) + QChar(' ') + pItem->text(1) + QChar(' ') + pItem->text(2) + QChar(' ') + pItem->text(3), search));
        if (!pFirst && !pItem->isHidden()) {
            pFirst = pItem;
        }
    }
    // le luci hanno un'azione sola, le manopole non si tengono premute
    m_pKeys->setColumnHidden(2, wanted == 3);
    m_pKeys->setColumnHidden(3, wanted >= 2);
    if (pFirst && (!m_pKeys->currentItem() || m_pKeys->currentItem()->isHidden())) {
        m_pKeys->setCurrentItem(pFirst, 1);
        m_pKeys->scrollToItem(pFirst);
    }
}

void AssignWindow::updateMappings() {
    const auto* pStore = KeyAssignments::instance();
    const QString active = pStore->active();
    m_pMapping->clear();
    m_pMapping->addItems(pStore->mappings());
    m_pMapping->setCurrentText(active);
    m_pDelete->setEnabled(!pStore->isReady(active));
}

void AssignWindow::selectPressed(const PhysicalKey& key, const QString& name) {
    const auto same = [&key](PhysicalKey other) {
        return other.isValid() && other.status == key.status && other.number == key.number;
    };
    for (int i = 0; i < static_cast<int>(m_rows.size()); ++i) {
        const ControlRow& one = m_rows[i];
        if (one.light) {
            continue;
        }
        const bool shifted = key.shift && (same(one.shiftLeft) || same(one.shiftRight));
        if (!shifted && !same(one.left) && !same(one.right)) {
            continue;
        }
        const int side = keySide(key);
        m_pActivity->setText(QStringLiteral("Ultimo tasto: %1%2%3")
                        .arg(shifted ? QStringLiteral("Shift + ") : QString(), one.name,
                                side < 0 ? QString() : side == 0 ? QStringLiteral(", lato sinistro") : QStringLiteral(", lato destro")));
        m_pKeySearch->clear();
        m_pKind->setCurrentIndex(0);
        m_pVariants->button(shifted ? Shift : Plain)->setChecked(true);
        QTreeWidgetItem* pItem = m_pKeys->topLevelItem(i);
        m_pKeys->setCurrentItem(pItem, shifted ? 2 : 1);
        m_pKeys->scrollToItem(pItem);
        updateDetails();
        return;
    }
    // non è nell'elenco: si aggiunge, così si può assegnare lo stesso
    ControlRow unknown;
    unknown.name = !name.isEmpty() ? name : key.isKnob() ? QStringLiteral("MANOPOLA %1").arg(key.number) : QStringLiteral("TASTO %1").arg(key.number);
    unknown.left = {key.status, key.number};
    unknown.shiftLeft = {key.status, key.number, true};
    m_rows.push_back(unknown);
    auto* pItem = new QTreeWidgetItem(m_pKeys);
    pItem->setData(0, Qt::UserRole, static_cast<int>(m_rows.size()) - 1);
    pItem->setText(0, unknown.name);
    m_pActivity->setText(QStringLiteral("Ultimo tasto: ") + unknown.name);
    updateRows();
    m_pKeys->setCurrentItem(pItem);
}

// ------------------------------------------------------------------- dettagli

void AssignWindow::updateDetails() {
    const ControlRow* pRow = row();
    if (!pRow) {
        return;
    }
    for (const Variant each : {Plain, Shift, Hold}) {
        const bool possible = keyOf(*pRow, 0, each).isValid();
        m_pVariants->button(each)->setEnabled(possible);
        m_pVariants->button(each)->setVisible(!pRow->light);
    }
    if (!m_pVariants->checkedButton()->isEnabled()) {
        m_pVariants->button(keyOf(*pRow, 0, Plain).isValid() ? Plain : Shift)->setChecked(true);
    }
    const Variant each = variant();
    const bool possible = keyOf(*pRow, 0, each).isValid();
    const KeyMap keys = KeyAssignments::instance()->all(m_device);
    bool changed = false;
    const QString now = describe(*pRow, each, keys, &changed);
    m_pName->setText(pRow->name);
    m_pSide->setEnabled(pRow->right.isValid());
    m_pNow->setText(!m_message.isEmpty() ? m_message
                    : !possible          ? QStringLiteral("Resta com'è: %1").arg(pRow->usual)
                                         : QStringLiteral("%1: <b>%2</b>").arg(pRow->light ? QStringLiteral("Mostra") : QStringLiteral("Adesso fa"),
                                                   now.isEmpty() ? QStringLiteral("niente") : now.toHtmlEscaped()));
    m_pBlink->setVisible(pRow->light);
    m_pBlink->setEnabled(changed);
    m_pBlink->setChecked(keys.value(keyOf(*pRow, m_pSide->currentIndex() == Right ? 1 : 0, Plain).toString()).blink);
    const KeyMap base = KeyAssignments::instance()->base(m_device);
    bool different = false;
    for (int side = 0; side < 2; ++side) {
        const QString key = keyOf(*pRow, side, each).toString();
        different = different || keys.contains(key) != base.contains(key) ||
                keys.value(key).control != base.value(key).control || keys.value(key).blink != base.value(key).blink;
    }
    m_pRestore->setEnabled(different);
    m_pPick->setEnabled(possible);
    m_pNothing->setEnabled(possible);
    m_pNothing->setText(pRow->light ? QStringLiteral("Spenta") : QStringLiteral("Nessuna azione"));
    m_pActions->setEnabled(possible);
    fillActions();
}

void AssignWindow::fillActions() {
    const ControlRow* pRow = row();
    const bool knob = pRow->left.isKnob();
    const int wanted = pRow->light ? 2 : knob ? 1 : 0;
    if (wanted == m_listed) {
        return;
    }
    m_listed = wanted;
    m_pSearch->clear();
    m_pActions->clear();
    QHash<QString, QTreeWidgetItem*> groups;
    for (const Action& action : pRow->light ? lightSources() : djing::actions()) {
        if (!pRow->light && action.knob != knob) {
            continue;
        }
        QTreeWidgetItem*& pGroup = groups[action.group];
        if (!pGroup) {
            pGroup = new QTreeWidgetItem(m_pActions, {action.group});
            QFont font = pGroup->font(0);
            font.setBold(true);
            pGroup->setFont(0, font);
        }
        auto* pItem = new QTreeWidgetItem(pGroup, {action.name});
        pItem->setData(0, Qt::UserRole, action.control.group);
        pItem->setData(0, Qt::UserRole + 1, action.control.item);
        pItem->setData(0, Qt::UserRole + 2, action.equals);
    }
    if (knob) {
        m_pActions->expandAll();
    }
    emit m_pSearch->textChanged(m_pSearch->text());
}

void AssignWindow::assign(ConfigKey control, const QString& text, double equals) {
    const ControlRow* pRow = row();
    if (!pRow || !keyOf(*pRow, 0, variant()).isValid()) {
        return;
    }
    const bool nothing = control.item == QLatin1String("nothing");
    if (!pRow->light && !nothing) {
        const bool knob = isKnobControl(control);
        if (pRow->left.isKnob() && !knob) {
            m_message = QStringLiteral("Una manopola può muovere solo manopole e cursori.");
            updateDetails();
            return;
        }
        if (!pRow->left.isKnob() && knob) {
            control.item += QStringLiteral("_set_default"); // un tasto non gira: rimette al centro
        }
    }
    const int deck = deckOf(control);
    QHash<PhysicalKey, KeyAction> keys;
    const KeyMap current = KeyAssignments::instance()->all(m_device);
    for (int side = 0; side < 2; ++side) {
        const PhysicalKey key = keyOf(*pRow, side, variant());
        if (!key.isValid() || (pRow->right.isValid() && m_pSide->currentIndex() == (side ? Left : Right))) {
            continue;
        }
        const auto make = [&](const ConfigKey& what, double value, const QString& name) {
            KeyAction action;
            action.control = what;
            const int number = deckOf(what);
            if (pRow->right.isValid() && number > 0) {
                // ogni lato comanda il suo deck
                const ConfigKey own = onDeck(what, number, side + 1);
                if (ControlObject::exists(own)) {
                    action.control = own;
                    action.followDeck = true;
                }
            }
            action.name = name;
            action.physical = pRow->name;
            action.equals = value;
            return action;
        };
        QString name = pRow->light ? sourceName(control, equals, true) : controlName(control, text);
        if (name.isEmpty()) {
            name = controlName(control, text);
        }
        if (deck > 0 && !pRow->right.isValid()) {
            name += QStringLiteral(", deck ") + QChar('A' + deck - 1);
        }
        keys.insert(key, make(control, equals, name));
        if (key.hold) {
            // il tocco breve deve restare quello di prima, scritto per esteso
            PhysicalKey tap = key;
            tap.hold = false;
            const Action* pUsual = usualAction(pRow->usual, false);
            if (!current.contains(tap.toString()) && pUsual) {
                keys.insert(tap, make(pUsual->control, 0, pUsual->name));
            }
        }
    }
    m_message.clear();
    KeyAssignments::instance()->set(m_device, keys);
}

void AssignWindow::setLight(bool blink) {
    const ControlRow* pRow = row();
    if (!pRow || !pRow->light) {
        return;
    }
    const KeyMap current = KeyAssignments::instance()->all(m_device);
    QHash<PhysicalKey, KeyAction> keys;
    for (int side = 0; side < 2; ++side) {
        const PhysicalKey key = keyOf(*pRow, side, Plain);
        const auto action = current.constFind(key.toString());
        if (action == current.cend() || (pRow->right.isValid() && m_pSide->currentIndex() == (side ? Left : Right))) {
            continue;
        }
        KeyAction changed = *action;
        changed.blink = blink;
        static const QString kSuffix = QStringLiteral(", lampeggia");
        changed.name.remove(kSuffix);
        if (blink) {
            changed.name += kSuffix;
        }
        keys.insert(key, changed);
    }
    KeyAssignments::instance()->set(m_device, keys);
}

void AssignWindow::restore() {
    const ControlRow* pRow = row();
    if (!pRow) {
        return;
    }
    // com'era nella mappatura pronta da cui si è partiti
    auto* pStore = KeyAssignments::instance();
    const KeyMap base = pStore->base(m_device);
    QHash<PhysicalKey, KeyAction> original;
    QList<PhysicalKey> keys;
    for (int side = 0; side < 2; ++side) {
        const PhysicalKey key = keyOf(*pRow, side, variant());
        if (key.isValid() && !(pRow->right.isValid() && m_pSide->currentIndex() == (side ? Left : Right))) {
            if (base.contains(key.toString())) {
                original.insert(key, base.value(key.toString()));
            } else {
                keys.append(key);
            }
        }
    }
    m_message.clear();
    if (!original.isEmpty()) {
        pStore->set(m_device, original);
    }
    if (!keys.isEmpty()) {
        pStore->remove(m_device, keys);
    }
}

void AssignWindow::pickFromScreen() {
    // si toglie di mezzo: sotto ci sono i comandi da toccare
    m_picking = true;
    hide();
    if (QWidget* pMain = parentWidget()) {
        m_pBanner = new QLabel(QStringLiteral("%1: tocca il comando da copiare. Esc per annullare").arg(m_pName->text()), pMain);
        m_pBanner->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_pBanner->setStyleSheet(QStringLiteral(
                "background: #3d8bfd; color: #0b0c0e; font-size: 14px; font-weight: bold;"
                "border-radius: 6px; padding: 7px 14px;"));
        m_pBanner->adjustSize();
        m_pBanner->move((pMain->width() - m_pBanner->width()) / 2, 4);
        m_pBanner->show();
        m_pBanner->raise();
        pMain->activateWindow();
    }
    m_pPicker->start();
}

} // namespace djing
