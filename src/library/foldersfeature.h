#pragma once

// "Cartelle" nella libreria: l'albero delle cartelle con la musica. Toccandone una si vedono
// i suoi brani, sottocartelle comprese, con BPM, tonalità e onda come nella lista completa.
// Licenza: GPL-2.0-or-later

#include <QPointer>
#include <QTimer>
#include <map>

#include "library/libraryfeature.h"
#include "library/librarytablemodel.h"
#include "library/treeitemmodel.h"
#include "util/parented_ptr.h"

class TrackCollectionManager;

namespace djing {

class FolderTableModel : public LibraryTableModel {
    Q_OBJECT
  public:
    FolderTableModel(QObject* pParent, TrackCollectionManager* pCollections);

    /// Vuoto: tutti i brani.
    void selectFolder(const QString& path);
    const QString& folder() const {
        return m_folder;
    }

  private:
    QString m_folder;
    QHash<QString, QString> m_views; // cartella -> vista del database
    QHash<QString, QString> m_searches; // ogni cartella ricorda la sua ricerca
};

class FoldersFeature : public LibraryFeature {
    Q_OBJECT
  public:
    FoldersFeature(Library* pLibrary, UserSettingsPointer pConfig);
    ~FoldersFeature() override;

    QVariant title() override;
    TreeItemModel* sidebarModel() const override;
    bool hasTrackTable() override {
        return true;
    }
    void bindSidebarWidget(WLibrarySidebar* pSidebarWidget) override;
    bool dropAccept(const QList<QUrl>& urls, QObject* pSource) override;
    bool dragMoveAccept(const QList<QUrl>& urls) override;

  public slots:
    void activate() override;
    void activateChild(const QModelIndex& index) override;
    void onRightClick(const QPoint& globalPos) override;
    void onRightClickChild(const QPoint& globalPos, const QModelIndex& index) override;

  private:
    struct Folder {
        QString path;
        int tracks = 0; // con le sottocartelle
        std::map<QString, Folder> children;
    };

    void refresh();
    Folder readFolders() const;
    static void structure(const Folder& folder, QStringList* pPaths);
    static std::unique_ptr<TreeItem> makeItem(const Folder& folder, const QString& name);
    void updateLabels(TreeItem* pItem, const Folder& folder);
    QModelIndex rootIndex() const;
    QModelIndex findIndex(const QString& path, const QModelIndex& parent) const;
    void collectExpanded(const QModelIndex& parent, QStringList* pPaths) const;
    void show(const QString& path);
    void addFolder(const QString& path);
    void chooseFolder();
    void removeFolder(const QString& path);
    void menu(const QPoint& globalPos, const QString& path);

    parented_ptr<TreeItemModel> m_pSidebarModel;
    FolderTableModel* m_pTableModel;
    QPointer<WLibrarySidebar> m_pSidebar;
    QStringList m_structure;
    QStringList m_roots;
    QTimer m_refresh;
};

} // namespace djing
