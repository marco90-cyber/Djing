#include "djing/library/foldersfeature.h"

#include <QCollator>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <QSqlQuery>
#include <QStandardPaths>
#include <algorithm>
#include <vector>

#include "library/dao/trackschema.h"
#include "library/library.h"
#include "library/library_decl.h"
#include "library/queryutil.h"
#include "library/trackcollection.h"
#include "library/trackcollectionmanager.h"
#include "library/treeitem.h"
#include "moc_foldersfeature.cpp"
#include "util/db/sqlstringformatter.h"
#include "util/desktophelper.h"
#include "widget/wlibrarysidebar.h"

namespace djing {

namespace {

constexpr int kRefreshDelayMillis = 600;

QString cleaned(const QString& path) {
    return QDir::cleanPath(path);
}

/// Con la barra finale, tranne quando c'è già (C:/ e /).
QString withSlash(const QString& path) {
    return path.endsWith(QChar('/')) ? path : path + QChar('/');
}

bool isInside(const QString& path, const QString& root) {
    return path == root || path.startsWith(withSlash(root));
}

QString folderName(const QString& path) {
    const QString name = QFileInfo(path).fileName();
    return name.isEmpty() ? QDir::toNativeSeparators(path) : name;
}

QString label(const QString& name, int tracks) {
    return QStringLiteral("%1 (%2)").arg(name).arg(tracks);
}

} // namespace

// ----------------------------------------------------------------- lista brani

FolderTableModel::FolderTableModel(QObject* pParent, TrackCollectionManager* pCollections)
        : LibraryTableModel(pParent, pCollections, "mixxx.db.model.library") {
}

void FolderTableModel::selectFolder(const QString& path) {
    if (path == m_folder) {
        return;
    }
    m_searches.insert(m_folder, currentSearch());
    m_folder = path;
    QString& view = m_views[path];
    if (path.isEmpty()) {
        view = QStringLiteral("library_view"); // creata da LibraryTableModel
    } else if (view.isEmpty()) {
        view = QStringLiteral("djing_folder_%1").arg(m_views.size());
        const QString inside = withSlash(path);
        QSqlQuery query(m_database);
        // confronto del prefisso e non LIKE: % e _ nei nomi delle cartelle sono normali
        const bool ok = query.exec(
                QStringLiteral("CREATE TEMPORARY VIEW IF NOT EXISTS %1 AS SELECT library.%2,"
                               "'' AS %3,%4 AS %5 FROM library "
                               "INNER JOIN track_locations ON library.location=track_locations.id "
                               "WHERE mixxx_deleted=0 AND fs_deleted=0 "
                               "AND track_locations.directory NOT LIKE '%/djing-campioni' "
                               "AND (track_locations.directory=%6 "
                               "OR substr(track_locations.directory,1,%7)=%8)")
                        .arg(view,
                                LIBRARYTABLE_ID,
                                LIBRARYTABLE_PREVIEW,
                                LIBRARYTABLE_COVERART_DIGEST,
                                LIBRARYTABLE_COVERART)
                        .arg(SqlStringFormatter::format(m_database, path),
                                QString::number(inside.size()),
                                SqlStringFormatter::format(m_database, inside)));
        if (!ok) {
            LOG_FAILED_QUERY(query);
        }
    }
    setTable(view,
            LIBRARYTABLE_ID,
            {LIBRARYTABLE_ID, LIBRARYTABLE_PREVIEW, LIBRARYTABLE_COVERART},
            m_pTrackCollectionManager->internalCollection()->getTrackSource());
    setSearch(m_searches.value(path));
    setDefaultSort(fieldIndex(QStringLiteral("artist")), Qt::AscendingOrder);
}

// --------------------------------------------------------------------- albero

FoldersFeature::FoldersFeature(Library* pLibrary, UserSettingsPointer pConfig)
        : LibraryFeature(pLibrary, pConfig, QStringLiteral("folders")),
          m_pSidebarModel(make_parented<TreeItemModel>(this)),
          m_pTableModel(new FolderTableModel(this, pLibrary->trackCollectionManager())) {
    m_pSidebarModel->setRootItem(TreeItem::newRoot(this));
    m_refresh.setSingleShot(true);
    m_refresh.setInterval(kRefreshDelayMillis);
    connect(&m_refresh, &QTimer::timeout, this, &FoldersFeature::refresh);

    auto* pManager = pLibrary->trackCollectionManager();
    auto* pTracks = pManager->internalCollection();
    const auto later = [this] {
        m_refresh.start();
    };
    connect(pTracks, &TrackCollection::tracksAdded, this, later);
    connect(pTracks, &TrackCollection::tracksRemoved, this, later);
    connect(pTracks, &TrackCollection::multipleTracksChanged, this, later);
    connect(pManager, &TrackCollectionManager::libraryScanFinished, this, [this] {
        refresh();
        m_pTableModel->select();
    });
    refresh();
}

FoldersFeature::~FoldersFeature() = default;

QVariant FoldersFeature::title() {
    return QStringLiteral("Cartelle");
}

TreeItemModel* FoldersFeature::sidebarModel() const {
    return m_pSidebarModel;
}

void FoldersFeature::bindSidebarWidget(WLibrarySidebar* pSidebarWidget) {
    m_pSidebar = pSidebarWidget;
    // all'avvio le cartelle si vedono subito
    QTimer::singleShot(0, this, [this] {
        const QModelIndex root = rootIndex();
        if (!root.isValid()) {
            return;
        }
        m_pSidebar->expand(root);
        if (m_pSidebar->model()->rowCount(root) == 1) {
            m_pSidebar->expand(m_pSidebar->model()->index(0, 0, root));
        }
    });
}

FoldersFeature::Folder FoldersFeature::readFolders() const {
    auto* pTracks = m_pLibrary->trackCollectionManager()->internalCollection();
    Folder top;
    QStringList roots;
    for (const QString& path : pTracks->getDirectoryDAO().getRootDirStrings()) {
        roots.append(cleaned(path));
    }
    QSqlQuery query(pTracks->database());
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral(
                "SELECT track_locations.directory,COUNT(*) FROM library "
                "INNER JOIN track_locations ON library.location=track_locations.id "
                "WHERE mixxx_deleted=0 AND fs_deleted=0 "
                "AND track_locations.directory NOT LIKE '%/djing-campioni' "
                "GROUP BY track_locations.directory ORDER BY track_locations.directory"))) {
        LOG_FAILED_QUERY(query);
    }
    for (const QString& root : std::as_const(roots)) {
        top.children[root].path = root;
    }
    while (query.next()) {
        const QString path = cleaned(query.value(0).toString());
        const int tracks = query.value(1).toInt();
        const auto it = std::find_if(roots.cbegin(), roots.cend(), [&path](const QString& root) {
            return isInside(path, root);
        });
        const QString root = it == roots.cend() ? path : *it;
        if (it == roots.cend()) {
            // brani aperti da fuori: la loro cartella compare lo stesso
            roots.append(path);
        }
        Folder* pFolder = &top.children[root];
        pFolder->path = root;
        pFolder->tracks += tracks;
        QString current = root;
        const QStringList steps = path.mid(root.size()).split(QChar('/'), Qt::SkipEmptyParts);
        for (const QString& step : steps) {
            current = withSlash(current) + step;
            pFolder = &pFolder->children[step];
            pFolder->path = current;
            pFolder->tracks += tracks;
        }
    }
    return top;
}

void FoldersFeature::structure(const Folder& folder, QStringList* pPaths) {
    for (const auto& [name, child] : folder.children) {
        pPaths->append(child.path);
        structure(child, pPaths);
    }
}

std::unique_ptr<TreeItem> FoldersFeature::makeItem(const Folder& folder, const QString& name) {
    static const QIcon kIcon(QStringLiteral(":/images/library/ic_library_folders.svg"));
    auto pItem = std::make_unique<TreeItem>(label(name, folder.tracks), folder.path);
    pItem->setIcon(kIcon);
    std::vector<QString> names;
    for (const auto& [childName, child] : folder.children) {
        names.push_back(childName);
    }
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(names.begin(), names.end(), collator);
    int row = 0;
    for (const QString& childName : names) {
        pItem->insertChild(row++, makeItem(folder.children.at(childName), childName));
    }
    return pItem;
}

void FoldersFeature::updateLabels(TreeItem* pItem, const Folder& folder) {
    for (const auto& [name, child] : folder.children) {
        for (TreeItem* pChild : pItem->children()) {
            if (pChild->getData().toString() == child.path) {
                pChild->setLabel(label(folderName(child.path), child.tracks));
                updateLabels(pChild, child);
                break;
            }
        }
    }
}

void FoldersFeature::refresh() {
    const Folder top = readFolders();
    QStringList paths;
    structure(top, &paths);
    m_roots.clear();
    for (const QString& path : m_pLibrary->trackCollectionManager()
                                       ->internalCollection()
                                       ->getDirectoryDAO()
                                       .getRootDirStrings()) {
        m_roots.append(cleaned(path));
    }
    TreeItem* pRoot = m_pSidebarModel->getRootItem();
    if (paths == m_structure && pRoot->hasChildren()) {
        updateLabels(pRoot, top);
        m_pSidebarModel->triggerRepaint();
        return;
    }
    m_structure = paths;

    QStringList expanded;
    QString current;
    if (m_pSidebar) {
        const QModelIndex root = rootIndex();
        if (m_pSidebar->isExpanded(root)) {
            expanded.append(QString());
        }
        collectExpanded(root, &expanded);
        const QModelIndex selected = m_pSidebar->currentIndex();
        if (selected.isValid() && selected.internalPointer() != m_pSidebar->model()) {
            const auto* pItem = static_cast<TreeItem*>(selected.internalPointer());
            if (pItem->feature() == this) {
                current = pItem->getData().toString();
            }
        }
    }

    if (pRoot->hasChildren()) {
        m_pSidebarModel->removeRows(0, pRoot->childRows());
    }
    std::vector<std::unique_ptr<TreeItem>> rows;
    std::vector<const Folder*> folders;
    for (const auto& [path, folder] : top.children) {
        folders.push_back(&folder);
    }
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::stable_sort(folders.begin(), folders.end(), [&collator](const Folder* pA, const Folder* pB) {
        return collator.compare(folderName(pA->path), folderName(pB->path)) < 0;
    });
    for (const Folder* pFolder : folders) {
        rows.push_back(makeItem(*pFolder, folderName(pFolder->path)));
    }
    if (rows.empty()) {
        rows.push_back(std::make_unique<TreeItem>(
                QStringLiteral("Aggiungi una cartella…"), QString()));
    }
    m_pSidebarModel->insertTreeItemRows(std::move(rows), 0);

    if (m_pSidebar) {
        const QModelIndex root = rootIndex();
        for (const QString& path : std::as_const(expanded)) {
            const QModelIndex index = path.isEmpty() ? root : findIndex(path, root);
            if (index.isValid()) {
                m_pSidebar->expand(index);
            }
        }
        const QModelIndex index = current.isEmpty() ? QModelIndex() : findIndex(current, root);
        if (index.isValid()) {
            m_pSidebar->setCurrentIndex(index);
        }
    }
}

QModelIndex FoldersFeature::rootIndex() const {
    const QAbstractItemModel* pModel = m_pSidebar ? m_pSidebar->model() : nullptr;
    for (int row = 0; pModel && row < pModel->rowCount(); ++row) {
        const QModelIndex index = pModel->index(row, 0);
        if (index.data().toString() == QLatin1String("Cartelle")) {
            return index;
        }
    }
    return {};
}

QModelIndex FoldersFeature::findIndex(const QString& path, const QModelIndex& parent) const {
    const QAbstractItemModel* pModel = m_pSidebar->model();
    for (int row = 0; row < pModel->rowCount(parent); ++row) {
        const QModelIndex index = pModel->index(row, 0, parent);
        const QString folder =
                static_cast<TreeItem*>(index.internalPointer())->getData().toString();
        if (folder == path) {
            return index;
        }
        if (!folder.isEmpty() && isInside(path, folder)) {
            return findIndex(path, index);
        }
    }
    return {};
}

void FoldersFeature::collectExpanded(const QModelIndex& parent, QStringList* pPaths) const {
    const QAbstractItemModel* pModel = m_pSidebar->model();
    for (int row = 0; parent.isValid() && row < pModel->rowCount(parent); ++row) {
        const QModelIndex index = pModel->index(row, 0, parent);
        if (m_pSidebar->isExpanded(index)) {
            pPaths->append(static_cast<TreeItem*>(index.internalPointer())->getData().toString());
            collectExpanded(index, pPaths);
        }
    }
}

// --------------------------------------------------------------------- azioni

void FoldersFeature::show(const QString& path) {
    emit saveModelState();
    m_pTableModel->selectFolder(path);
    emit showTrackModel(m_pTableModel);
    emit enableCoverArtDisplay(true);
}

void FoldersFeature::activate() {
    m_refresh.start(); // le cartelle si cambiano anche dalle preferenze
    if (m_pSidebar) {
        m_pSidebar->expand(rootIndex());
    }
    show(QString());
}

void FoldersFeature::activateChild(const QModelIndex& index) {
    if (!index.isValid()) {
        return;
    }
    const QString path = static_cast<TreeItem*>(index.internalPointer())->getData().toString();
    if (path.isEmpty()) {
        chooseFolder();
    } else {
        show(path);
    }
}

void FoldersFeature::onRightClick(const QPoint& globalPos) {
    menu(globalPos, QString());
}

void FoldersFeature::onRightClickChild(const QPoint& globalPos, const QModelIndex& index) {
    // una copia: mentre il menu è aperto l'albero può aggiornarsi
    menu(globalPos, static_cast<TreeItem*>(index.internalPointer())->getData().toString());
}

void FoldersFeature::menu(const QPoint& globalPos, const QString& path) {
    QMenu menu(m_pSidebar);
    menu.addAction(QStringLiteral("Aggiungi una cartella…"), this, &FoldersFeature::chooseFolder);
    menu.addAction(QStringLiteral("Cerca brani nuovi"),
            m_pLibrary->trackCollectionManager(),
            &TrackCollectionManager::startLibraryScan);
    if (!path.isEmpty()) {
        menu.addAction(QStringLiteral("Apri la cartella sul PC"), this, [path] {
            mixxx::DesktopHelper::openInFileBrowser(QStringList{path});
        });
        if (m_roots.contains(path)) {
            menu.addSeparator();
            menu.addAction(QStringLiteral("Togli dalla libreria"), this, [this, path] {
                removeFolder(path);
            });
        }
    }
    menu.exec(globalPos);
}

void FoldersFeature::chooseFolder() {
    const QString path = QFileDialog::getExistingDirectory(m_pSidebar,
            QStringLiteral("Scegli una cartella con la tua musica"),
            QStandardPaths::writableLocation(QStandardPaths::MusicLocation));
    if (!path.isEmpty()) {
        addFolder(path);
    }
}

void FoldersFeature::addFolder(const QString& path) {
    if (m_pLibrary->requestAddDir(path)) {
        // rimettendo una cartella tolta prima, tornano anche i suoi brani
        auto* pManager = m_pLibrary->trackCollectionManager();
        const QString root = cleaned(path);
        QSqlQuery query(pManager->internalCollection()->database());
        query.prepare(QStringLiteral(
                "SELECT library.id,track_locations.directory FROM library "
                "INNER JOIN track_locations ON library.location=track_locations.id "
                "WHERE mixxx_deleted=1"));
        if (!query.exec()) {
            LOG_FAILED_QUERY(query);
        }
        QList<TrackId> hidden;
        while (query.next()) {
            if (isInside(cleaned(query.value(1).toString()), root)) {
                hidden.append(TrackId(query.value(0)));
            }
        }
        if (!hidden.isEmpty()) {
            pManager->unhideTracks(hidden);
        }
        refresh();
        m_pLibrary->trackCollectionManager()->startLibraryScan();
    }
}

void FoldersFeature::removeFolder(const QString& path) {
    const auto answer = QMessageBox::question(m_pSidebar,
            QStringLiteral("Togli dalla libreria"),
            QStringLiteral("Tolgo \"%1\" e i suoi brani dalla libreria? I file sul PC non si toccano.")
                    .arg(folderName(path)));
    if (answer != QMessageBox::Yes) {
        return;
    }
    if (m_pLibrary->requestRemoveDir(path, LibraryRemovalType::HideTracks)) {
        if (isInside(m_pTableModel->folder(), path)) {
            m_pTableModel->selectFolder(QString());
        }
        refresh();
        m_pTableModel->select();
    }
}

bool FoldersFeature::dragMoveAccept(const QList<QUrl>& urls) {
    return std::any_of(urls.cbegin(), urls.cend(), [](const QUrl& url) {
        return QFileInfo(url.toLocalFile()).isDir();
    });
}

bool FoldersFeature::dropAccept(const QList<QUrl>& urls, QObject* pSource) {
    if (pSource) {
        return false;
    }
    QStringList folders;
    for (const QUrl& url : urls) {
        if (QFileInfo(url.toLocalFile()).isDir()) {
            folders.append(url.toLocalFile());
        }
    }
    // dopo il rilascio: i messaggi non devono bloccare la finestra da cui si trascina
    QTimer::singleShot(0, this, [this, folders] {
        for (const QString& folder : folders) {
            addFolder(folder);
        }
    });
    return !folders.isEmpty();
}

} // namespace djing
