#include "djing/controller/assignwindow.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QToolTip>
#include <QVBoxLayout>

#include "control/controlobject.h"
#include "control/controlpushbutton.h"
#include "controllers/controllerlearningeventfilter.h"
#include "controllers/controlpickermenu.h"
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

QString controlName(const ConfigKey& control, const QString& text, const QString& fallback) {
    static const QHash<QString, QString> kNames = {
            {QStringLiteral("play"), QStringLiteral("PLAY")},
            {QStringLiteral("phrase_toggle"), QStringLiteral("PLAY sulla frase")},
            {QStringLiteral("cue_default"), QStringLiteral("CUE")},
            {QStringLiteral("quantize"), QStringLiteral("SNAP")},
            {QStringLiteral("keylock"), QStringLiteral("KEY")},
            {QStringLiteral("pfl"), QStringLiteral("Cuffia")},
            {QStringLiteral("volume"), QStringLiteral("Volume")},
            {QStringLiteral("rate"), QStringLiteral("Velocità")},
            {QStringLiteral("rate_set_zero"), QStringLiteral("Velocità a zero")},
            {QStringLiteral("rate_range_step"), QStringLiteral("Escursione velocità")},
            {QStringLiteral("pregain"), QStringLiteral("Gain")},
            {QStringLiteral("super1"), QStringLiteral("Filtro")},
            {QStringLiteral("crossfader"), QStringLiteral("Crossfader")},
            {QStringLiteral("headMix"), QStringLiteral("Cuffia: mix")},
            {QStringLiteral("headGain"), QStringLiteral("Cuffia: volume")},
            {QStringLiteral("loop_halve"), QStringLiteral("Dimezza il loop")},
            {QStringLiteral("loop_double"), QStringLiteral("Raddoppia il loop")},
            {QStringLiteral("reloop_toggle"), QStringLiteral("Esci dal loop")},
            {QStringLiteral("beatjump_backward"), QStringLiteral("Salta indietro")},
            {QStringLiteral("beatjump_forward"), QStringLiteral("Salta avanti")},
            {QStringLiteral("prev_effect"), QStringLiteral("Effetto precedente")},
            {QStringLiteral("next_effect"), QStringLiteral("Effetto successivo")},
            {QStringLiteral("meta"), QStringLiteral("Quanto effetto")},
            {QStringLiteral("mix"), QStringLiteral("Quanto effetto")},
            {QStringLiteral("stem_vocal"), QStringLiteral("Voce")},
            {QStringLiteral("stem_music"), QStringLiteral("Strumenti")},
            {QStringLiteral("stem_beat"), QStringLiteral("Ritmo")},
            {QStringLiteral("filter_resonance"), QStringLiteral("Risonanza filtro")}};
    static const QStringList kBands = {QStringLiteral("Bassi"), QStringLiteral("Medi"), QStringLiteral("Alti")};
    static const std::vector<std::pair<QRegularExpression, QString>> kPatterns = [] {
        std::vector<std::pair<QRegularExpression, QString>> patterns;
        for (const auto& [pattern, name] : std::initializer_list<std::pair<const char*, const char*>>{
                     {"^hotcue_(\\d+)_activate$", "Cue %1"},
                     {"^hotcue_(\\d+)_clear$", "Cancella cue %1"},
                     {"^beatloop_([\\d.]+)_toggle$", "Loop %1"},
                     {"^beatlooproll_([\\d.]+)_activate$", "Roll %1"},
                     {"^beatjump_([\\d.]+)_forward$", "Salta +%1"},
                     {"^beatjump_([\\d.]+)_backward$", "Salta −%1"},
                     {"^slice_(\\d+)$", "Slicer %1"},
                     {"^sample_(\\d+)$", "Campione %1"},
                     {"^fx_params(\\d+)$", "Regolazioni effetto"}}) {
            patterns.emplace_back(QRegularExpression(QString::fromLatin1(pattern)), QString::fromUtf8(name));
        }
        return patterns;
    }();

    QString item = control.item;
    const bool reset = item.endsWith(QLatin1String("_set_default"));
    if (reset) {
        item.chop(12);
    }
    QString name = kNames.value(item);
    if (name.isEmpty() && control.group.startsWith(QLatin1String("[EqualizerRack1_"))) {
        static const QRegularExpression kBand(QStringLiteral("^(button_)?parameter([123])$"));
        if (const auto match = kBand.match(item); match.hasMatch()) {
            name = kBands.at(match.captured(2).toInt() - 1);
            if (!match.captured(1).isEmpty()) {
                name = QStringLiteral("Muto ") + name.toLower();
            }
        }
    }
    if (name.isEmpty() && item.startsWith(QLatin1String("group_")) && item.endsWith(QLatin1String("_enable"))) {
        name = item.contains(QLatin1String("_Stem"))
                ? QString(text).replace(QChar('\n'), QChar(' '))
                : QStringLiteral("Effetto acceso");
    }
    for (const auto& [pattern, format] : kPatterns) {
        if (!name.isEmpty()) {
            break;
        }
        if (const auto match = pattern.match(item); match.hasMatch()) {
            name = format.contains(QLatin1String("%1")) ? format.arg(match.captured(1)) : format;
        }
    }
    if (name.isEmpty()) {
        name = !text.trimmed().isEmpty() ? QString(text).replace(QChar('\n'), QChar(' ')).trimmed()
                : !fallback.isEmpty()    ? fallback
                                         : item;
    }
    if (reset) {
        name += QStringLiteral(", al centro");
    }
    return name;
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
        QString text = controlName(control, pButton ? pButton->djingText() : QString(), QString());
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

AssignWindow::AssignWindow(ControllerLearningEventFilter* pControls, QWidget* pParent)
        : QDialog(pParent, Qt::Tool | Qt::WindowTitleHint | Qt::WindowCloseButtonHint),
          m_pPicker(new ScreenPicker(pControls, this)),
          m_pMenu(nullptr),
          m_device(QStringLiteral("DJControl AIR+")),
          m_pTitle(new QLabel(this)),
          m_pNow(new QLabel(this)),
          m_pMessage(new QLabel(this)),
          m_pPick(new QPushButton(QIcon(dropper(48)), QStringLiteral("Contagocce"), this)),
          m_pFromList(new QPushButton(QStringLiteral("Dall'elenco"), this)),
          m_pRestore(new QPushButton(QStringLiteral("Com'era"), this)),
          m_pRestoreAll(new QPushButton(QStringLiteral("Rimetti tutto com'era"), this)),
          m_pBothSides(new QCheckBox(QStringLiteral("Fai lo stesso sull'altro lato"), this)),
          m_pList(new QListWidget(this)) {
    setWindowTitle(QStringLiteral("Tasti del controller"));
    m_pTitle->setStyleSheet(QStringLiteral("font-size: 17px; font-weight: bold;"));
    for (QLabel* pLabel : {m_pTitle, m_pNow, m_pMessage}) {
        pLabel->setWordWrap(true);
    }
    m_pMessage->setObjectName(QStringLiteral("djingHint"));
    m_pMessage->setMinimumHeight(34);
    m_pMessage->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_pPick->setAutoDefault(false);
    m_pPick->setToolTip(QStringLiteral("Poi tocca un comando sullo schermo. Esc per annullare"));
    for (QPushButton* pButton : {m_pFromList, m_pRestore, m_pRestoreAll}) {
        pButton->setAutoDefault(false);
    }
    m_pBothSides->setChecked(true);
    m_pList->setMinimumHeight(90);

    auto* pButtons = new QHBoxLayout();
    pButtons->addWidget(m_pPick, 2);
    pButtons->addWidget(m_pFromList, 1);
    pButtons->addWidget(m_pRestore, 1);
    auto* pListTitle = new QLabel(QStringLiteral("Tasti cambiati"), this);
    pListTitle->setStyleSheet(QStringLiteral("font-weight: bold;"));
    auto* pLayout = new QVBoxLayout(this);
    pLayout->setSpacing(9);
    pLayout->addWidget(m_pTitle);
    pLayout->addWidget(m_pNow);
    pLayout->addLayout(pButtons);
    pLayout->addWidget(m_pBothSides);
    pLayout->addWidget(m_pMessage);
    pLayout->addWidget(pListTitle);
    pLayout->addWidget(m_pList, 1);
    pLayout->addWidget(m_pRestoreAll);
    setFixedWidth(400);
    resize(400, 340);

    auto* pStore = KeyAssignments::instance();
    connect(pStore, &KeyAssignments::pressed, this, [this](const QString& device, const QString& key, const QString& name, bool assignable) {
        m_device = device;
        choose(PhysicalKey::fromString(key), name, assignable);
    });
    connect(pStore, &KeyAssignments::changed, this, &AssignWindow::updateList);
    connect(m_pPicker, &ScreenPicker::picked, this, &AssignWindow::assign);
    connect(m_pPicker, &ScreenPicker::stopped, this, [this] {
        delete m_pBanner;
        if (m_picking) {
            show();
            m_picking = false;
            activateWindow();
        }
    });
    connect(m_pPick, &QPushButton::clicked, this, [this] {
        // si toglie di mezzo: sotto ci sono i comandi da toccare
        m_picking = true;
        hide();
        if (QWidget* pMain = parentWidget()) {
            m_pBanner = new QLabel(QStringLiteral("%1: tocca il comando da copiare. Esc per annullare").arg(m_keyName), pMain);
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
    });
    connect(m_pFromList, &QPushButton::clicked, this, [this] {
        m_pMenu->popup(m_pFromList->mapToGlobal(QPoint(0, m_pFromList->height())));
    });
    connect(m_pRestore, &QPushButton::clicked, this, &AssignWindow::restore);
    connect(m_pRestoreAll, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this,
                    QStringLiteral("Tasti del controller"),
                    QStringLiteral("Tutti i tasti tornano alla mappatura di Djing?")) == QMessageBox::Yes) {
            KeyAssignments::instance()->clear(m_device);
            m_message = QStringLiteral("Tutti i tasti sono tornati com'erano.");
            updateKey();
        }
    });
    connect(m_pList, &QListWidget::itemClicked, this, [this](QListWidgetItem* pItem) {
        const QString key = pItem->data(Qt::UserRole).toString();
        const KeyAction action = KeyAssignments::instance()->all(m_device).value(key);
        choose(PhysicalKey::fromString(key), action.physical, true);
    });
}

AssignWindow::~AssignWindow() {
    if (auto* pStore = KeyAssignments::instance()) {
        pStore->setLearning(false);
    }
}

void AssignWindow::setConnected(const QString& controllerName) {
    if (!controllerName.isEmpty()) {
        m_device = KeyAssignments::deviceKey(controllerName);
    }
}

void AssignWindow::showEvent(QShowEvent* pEvent) {
    QDialog::showEvent(pEvent);
    if (!m_pMenu) {
        m_pMenu = new ControlPickerMenu(this); // centinaia di voci: solo quando serve
        connect(m_pMenu, &ControlPickerMenu::controlPicked, this, [this](const ConfigKey& control) {
            assign(control, m_pMenu->controlTitleForConfigKey(control));
        });
    }
    if (m_picking) {
        return; // torna dal contagocce
    }
    m_key = {};
    m_message = QStringLiteral("Finché questa finestra è aperta i tasti si scelgono e non suonano.");
    updateKey();
    updateList();
    KeyAssignments::instance()->setLearning(true);
}

void AssignWindow::hideEvent(QHideEvent* pEvent) {
    if (m_picking) {
        QDialog::hideEvent(pEvent);
        return;
    }
    m_pPicker->stop();
    if (auto* pStore = KeyAssignments::instance()) {
        pStore->setLearning(false);
    }
    QDialog::hideEvent(pEvent);
}

void AssignWindow::choose(const PhysicalKey& key, const QString& name, bool assignable) {
    if (key == m_key && assignable == m_assignable) {
        return;
    }
    m_key = key;
    m_assignable = assignable;
    m_keyName = !name.isEmpty() ? name
            : key.isKnob()      ? QStringLiteral("Manopola %1").arg(key.number)
                                : QStringLiteral("Tasto %1").arg(key.number);
    if (key.shift && !m_keyName.startsWith(QLatin1String("Shift"))) {
        m_keyName.prepend(QStringLiteral("Shift + "));
    }
    m_message = assignable
            ? QStringLiteral("Prendi il contagocce e tocca un comando sullo schermo, oppure scegli dall'elenco.")
            : QStringLiteral("Le jog e la rotella Browse restano come sono.");
    updateKey();
}

void AssignWindow::updateKey() {
    const bool ready = m_key.isValid() && m_assignable;
    m_pTitle->setText(m_key.isValid()
                    ? m_keyName
                    : QStringLiteral("Premi un tasto o muovi una manopola sul controller"));
    const KeyAction action = KeyAssignments::instance()->all(m_device).value(m_key.toString());
    const bool changed = ready && action.control.isValid();
    m_pNow->setVisible(ready);
    m_pNow->setText(changed ? QStringLiteral("Adesso fa: %1").arg(action.name)
                            : QStringLiteral("Adesso fa: quello previsto da Djing"));
    m_pPick->setEnabled(ready);
    m_pFromList->setEnabled(ready);
    m_pRestore->setEnabled(changed);
    m_pBothSides->setEnabled(ready && mirrored(m_key).isValid());
    m_pMessage->setText(m_message);
}

void AssignWindow::updateList() {
    m_pList->clear();
    const auto actions = KeyAssignments::instance()->all(m_device);
    for (auto it = actions.cbegin(); it != actions.cend(); ++it) {
        auto* pItem = new QListWidgetItem(QStringLiteral("%1:  %2").arg(it->physical, it->name), m_pList);
        pItem->setData(Qt::UserRole, it.key());
    }
    m_pList->sortItems();
    m_pRestoreAll->setEnabled(!actions.isEmpty());
    if (actions.isEmpty()) {
        auto* pItem = new QListWidgetItem(QStringLiteral("Ancora nessuno"), m_pList);
        pItem->setFlags(Qt::NoItemFlags);
    }
}

QString AssignWindow::nameOf(const ConfigKey& control, const QString& text) {
    return controlName(control, text, m_pMenu ? m_pMenu->controlTitleForConfigKey(control) : QString());
}

void AssignWindow::assign(ConfigKey control, const QString& text) {
    if (!m_key.isValid() || !m_assignable) {
        return;
    }
    if (!m_key.isKnob() && isKnobControl(control)) {
        control.item += QStringLiteral("_set_default"); // un tasto non gira: rimette al centro
    } else if (m_key.isKnob() && !isKnobControl(control)) {
        m_message = QStringLiteral("Una manopola può muovere solo manopole e cursori. Tocca uno di quelli.");
        updateKey();
        return;
    }
    const int deck = deckOf(control);
    const int side = keySide(m_key);
    KeyAction action;
    action.control = control;
    action.physical = m_keyName;
    // dallo stesso lato il tasto segue il deck: A o C a sinistra, B o D a destra
    action.followDeck = side >= 0 && deck > 0 && (deck - 1) % 2 == side;
    if (action.followDeck) {
        action.control = onDeck(control, deck, side + 1);
        if (!ControlObject::exists(action.control)) {
            action.control = control;
            action.followDeck = false;
        }
    }
    const auto title = [this, &text](const KeyAction& named, int number) {
        const QString name = nameOf(named.control, text);
        return number > 0 ? QStringLiteral("%1, deck %2").arg(name, QString(QChar('A' + number - 1))) : name;
    };
    action.name = title(action, deckOf(action.control));
    auto* pStore = KeyAssignments::instance();
    pStore->set(m_device, m_key, action);
    m_message = QStringLiteral("Fatto. Chiudi la finestra per provarlo.");

    const PhysicalKey other = mirrored(m_key);
    if (m_pBothSides->isChecked() && other.isValid()) {
        KeyAction twin = action;
        const int number = deckOf(action.control);
        if (number > 0) {
            // A diventa B, C diventa D e viceversa
            const int opposite = number % 2 ? number + 1 : number - 1;
            twin.control = onDeck(action.control, number, opposite);
            twin.name = title(twin, opposite);
        }
        twin.physical.replace(QRegularExpression(QStringLiteral("deck [AB]$")),
                side == 0 ? QStringLiteral("deck B") : QStringLiteral("deck A"));
        if (ControlObject::exists(twin.control)) {
            pStore->set(m_device, other, twin);
            m_message = QStringLiteral("Fatto su tutti e due i lati. Chiudi la finestra per provarli.");
        }
    }
    updateKey();
}

void AssignWindow::restore() {
    auto* pStore = KeyAssignments::instance();
    pStore->remove(m_device, m_key);
    if (m_pBothSides->isChecked() && mirrored(m_key).isValid()) {
        pStore->remove(m_device, mirrored(m_key));
    }
    m_message = QStringLiteral("Tornato com'era.");
    updateKey();
}

} // namespace djing
