#pragma once

// Aspetto di Djing fuori dalla console: tema scuro dell'app e finestra delle
// impostazioni a gruppi colorati. Licenza: GPL-2.0-or-later

#include <QHash>
#include <QString>

class QApplication;
class QDialog;
class QTreeWidget;
class QTreeWidgetItem;
class QVBoxLayout;

namespace djing {

/// Tema scuro per menu, finestre e messaggi.
void applyTheme(QApplication* pApp);

/// Riordina le pagine per gruppi e applica lo stile. `items` collega il nome del
/// file dell'icona di ogni pagina alla sua voce nell'elenco.
void stylePreferences(QDialog* pDialog,
        QTreeWidget* pTree,
        QVBoxLayout* pPageLayout,
        const QHash<QString, QTreeWidgetItem*>& items);

} // namespace djing
