#include "djing/deck/dlgprefstems.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include "djing/deck/djtools.h"
#include "djing/deck/stemmanager.h"
#include "moc_dlgprefstems.cpp"

namespace djing {

namespace {
constexpr int kFast = stems::Fast;

QStringList stemFiles(const QString& folder) {
    return QDir(folder).entryList({QStringLiteral("*.flac")}, QDir::Files);
}

QLabel* hint(const QString& text, QWidget* pParent) {
    auto* pLabel = new QLabel(text, pParent);
    pLabel->setObjectName(QStringLiteral("djingHint"));
    pLabel->setWordWrap(true);
    return pLabel;
}
} // namespace

DlgPrefStems::DlgPrefStems(QWidget* pParent, UserSettingsPointer pConfig)
        : DlgPreferencePage(pParent),
          m_pConfig(pConfig),
          m_pModel(new QComboBox(this)),
          m_pDevice(new QComboBox(this)),
          m_pLoad(new QCheckBox(QStringLiteral("Usa gli stem salvati quando carico un brano"), this)),
          m_pAuto(new QCheckBox(QStringLiteral("Calcola da solo i brani nuovi quando li carico"), this)),
          m_pLimit(new QSpinBox(this)),
          m_pFolder(new QLabel(this)),
          m_pUsage(hint(QString(), this)),
          m_pResult(hint(QString(), this)) {
    m_pModel->addItem(QStringLiteral("Veloce"), static_cast<int>(stems::Fast));
    m_pModel->addItem(QStringLiteral("Alta qualità, più lento"), static_cast<int>(stems::High));
    m_pDevice->addItem(QStringLiteral("Automatico, sceglie il più veloce"), QStringLiteral("auto"));
    m_pDevice->addItem(QStringLiteral("Scheda video (GPU)"), QStringLiteral("gpu"));
    m_pDevice->addItem(QStringLiteral("Processore (CPU)"), QStringLiteral("cpu"));
    m_pFolder->setWordWrap(true);
    m_pFolder->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto* pCompute = new QGroupBox(QStringLiteral("Calcolo"), this);
    auto* pForm = new QFormLayout(pCompute);
    pForm->addRow(QStringLiteral("Qualità"), m_pModel);
    pForm->addRow(QStringLiteral("Calcola con"), m_pDevice);
    pForm->addRow(hint(QStringLiteral("Il modello si scarica la prima volta: 79 MB per Veloce, "
                                      "91 MB per Alta qualità. Poi funziona anche senza Internet."),
            this));
    pForm->addRow(m_pResult);

    auto* pUse = new QGroupBox(QStringLiteral("Uso"), this);
    auto* pUseLayout = new QVBoxLayout(pUse);
    pUseLayout->addWidget(m_pLoad);
    pUseLayout->addWidget(m_pAuto);

    auto* pArchive = new QGroupBox(QStringLiteral("Stem salvati"), this);
    auto* pArchiveLayout = new QVBoxLayout(pArchive);
    pArchiveLayout->addWidget(hint(
            QStringLiteral("Ogni brano si calcola una volta sola, anche se poi lo sposti o lo rinomini."),
            this));
    m_pLimit->setRange(0, 2000);
    m_pLimit->setSuffix(QStringLiteral(" GB"));
    m_pLimit->setSpecialValueText(QStringLiteral("Senza limite"));
    auto* pLimit = new QHBoxLayout();
    pLimit->addWidget(new QLabel(QStringLiteral("Spazio massimo"), this));
    pLimit->addWidget(m_pLimit);
    pLimit->addStretch();
    pArchiveLayout->addLayout(pLimit);
    pArchiveLayout->addWidget(hint(
            QStringLiteral("Quando lo spazio finisce vanno via gli stem che non usi da più tempo. "
                           "I brani non si toccano."),
            this));
    pArchiveLayout->addWidget(m_pFolder);
    pArchiveLayout->addWidget(m_pUsage);
    auto* pButtons = new QHBoxLayout();
    auto* pChange = new QPushButton(QStringLiteral("Cambia cartella"), this);
    auto* pClear = new QPushButton(QStringLiteral("Elimina tutti gli stem"), this);
    pButtons->addWidget(pChange);
    pButtons->addWidget(pClear);
    pButtons->addStretch();
    pArchiveLayout->addLayout(pButtons);

    auto* pLayout = new QVBoxLayout(this);
    pLayout->addWidget(pCompute);
    pLayout->addWidget(pUse);
    pLayout->addWidget(pArchive);
    pLayout->addStretch();

    connect(pChange, &QPushButton::clicked, this, [this] {
        const QString folder = QFileDialog::getExistingDirectory(
                this, QStringLiteral("Dove salvo gli stem?"), m_folder);
        if (!folder.isEmpty()) {
            m_folder = folder;
            updateUsage();
        }
    });
    connect(pClear, &QPushButton::clicked, this, [this] {
        const QStringList files = stemFiles(m_folder);
        if (files.isEmpty()) {
            return;
        }
        QMessageBox box(QMessageBox::Warning,
                QStringLiteral("Elimina gli stem"),
                QStringLiteral("Elimino gli stem salvati di %1 brani? I brani restano, "
                               "ma per usare di nuovo gli stem vanno ricalcolati.")
                        .arg(files.size()),
                QMessageBox::NoButton,
                this);
        auto* pDelete = box.addButton(QStringLiteral("Elimina"), QMessageBox::DestructiveRole);
        box.setDefaultButton(box.addButton(QStringLiteral("Annulla"), QMessageBox::RejectRole));
        box.exec();
        if (box.clickedButton() != pDelete) {
            return;
        }
        for (const QString& file : files) {
            QFile::remove(QDir(m_folder).filePath(file));
        }
        updateUsage();
        if (StemManager::instance()) {
            StemManager::instance()->loadSettings();
        }
    });
    if (StemManager::instance()) {
        connect(StemManager::instance(), &StemManager::resultChanged, this, [this] {
            updateUsage();
        });
    }
    setScrollSafeGuardForAllInputWidgets(this);
    slotUpdate();
}

void DlgPrefStems::updateUsage() {
    const QFileInfoList files = QDir(m_folder).entryInfoList({QStringLiteral("*.flac")}, QDir::Files);
    qint64 bytes = 0;
    for (const QFileInfo& file : files) {
        bytes += file.size();
    }
    m_pFolder->setText(QDir::toNativeSeparators(m_folder));
    m_pUsage->setText(files.isEmpty()
                    ? QStringLiteral("Ancora nessuno stem salvato")
                    : QStringLiteral("Brani salvati: %1. Spazio usato: %2")
                              .arg(files.size())
                              .arg(QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat)));
    const auto* pManager = StemManager::instance();
    m_pResult->setText(pManager ? pManager->lastResult() : QString());
    m_pResult->setVisible(!m_pResult->text().isEmpty());
}

void DlgPrefStems::slotUpdate() {
    const auto key = &StemManager::key;
    m_pModel->setCurrentIndex(m_pModel->findData(m_pConfig->getValue(key("stems_model"), kFast)));
    m_pDevice->setCurrentIndex(m_pDevice->findData(
            m_pConfig->getValue(key("stems_device"), QStringLiteral("auto"))));
    m_pLoad->setChecked(m_pConfig->getValue(key("stems_load"), true));
    m_pAuto->setChecked(m_pConfig->getValue(key("stems_auto"), true));
    m_pLimit->setValue(m_pConfig->getValue(key("stems_limit"), StemManager::kDefaultLimit));
    m_folder = stems::folder();
    updateUsage();
}

void DlgPrefStems::slotApply() {
    const auto key = &StemManager::key;
    const QString device = m_pDevice->currentData().toString();
    if (device != m_pConfig->getValue(key("stems_device"), QStringLiteral("auto"))) {
        // tornando su Automatico il confronto fra GPU e processore si rifà
        m_pConfig->remove(key("stems_best_fast"));
        m_pConfig->remove(key("stems_best_high"));
    }
    m_pConfig->setValue(key("stems_model"), m_pModel->currentData().toInt());
    m_pConfig->setValue(key("stems_device"), device);
    m_pConfig->setValue(key("stems_load"), m_pLoad->isChecked());
    m_pConfig->setValue(key("stems_auto"), m_pAuto->isChecked());
    m_pConfig->setValue(key("stems_folder"), m_folder);
    m_pConfig->setValue(key("stems_limit"), m_pLimit->value());
    if (StemManager::instance()) {
        StemManager::instance()->loadSettings();
    }
}

void DlgPrefStems::slotResetToDefaults() {
    m_pModel->setCurrentIndex(0);
    m_pDevice->setCurrentIndex(0);
    m_pLoad->setChecked(true);
    m_pAuto->setChecked(true);
    m_pLimit->setValue(StemManager::kDefaultLimit);
    m_folder = StemManager::instance() ? StemManager::instance()->defaultFolder() : m_folder;
    updateUsage();
}

// -------------------------------------------------------------- automatismi

DlgPrefHelpers::DlgPrefHelpers(QWidget* pParent, UserSettingsPointer pConfig)
        : DlgPreferencePage(pParent),
          m_pConfig(pConfig) {
    auto* pBox = new QGroupBox(QStringLiteral("Aiuti mentre mixi"), this);
    auto* pBoxLayout = new QVBoxLayout(pBox);
    for (const DjTools::Option& option : DjTools::options()) {
        auto* pCheck = new QCheckBox(QString::fromUtf8(option.title), this);
        m_boxes.insert(QString::fromLatin1(option.key), pCheck);
        pBoxLayout->addWidget(pCheck);
    }
    auto* pLayout = new QVBoxLayout(this);
    pLayout->addWidget(pBox);
    pLayout->addStretch();
    slotUpdate();
}

void DlgPrefHelpers::slotUpdate() {
    for (auto it = m_boxes.cbegin(); it != m_boxes.cend(); ++it) {
        it.value()->setChecked(
                m_pConfig->getValue(ConfigKey(QStringLiteral("[Djing]"), it.key()), false));
    }
}

void DlgPrefHelpers::slotApply() {
    for (auto it = m_boxes.cbegin(); it != m_boxes.cend(); ++it) {
        m_pConfig->setValue(ConfigKey(QStringLiteral("[Djing]"), it.key()), it.value()->isChecked());
    }
}

void DlgPrefHelpers::slotResetToDefaults() {
    for (QCheckBox* pCheck : std::as_const(m_boxes)) {
        pCheck->setChecked(false);
    }
}

} // namespace djing
