#!/usr/bin/env python3
"""Trasforma il sorgente di Mixxx (versione in MIXXX_VERSION) in Djing.

Uso: python tools/apply.py CARTELLA_MIXXX
Ogni sostituzione e' controllata: se Mixxx cambia, lo script si ferma e dice dove.
"""
import re
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
VERSION = (ROOT / "VERSION").read_text().strip()


def patch(src, file, *pairs):
    path = src / file
    raw = path.read_bytes()
    text = raw.decode("latin-1")  # conserva ogni byte
    crlf = "\r\n" in text  # su Windows git puo' cambiare i fine riga
    for old, new in pairs:
        if crlf:
            old, new = old.replace("\n", "\r\n"), new.replace("\n", "\r\n")
        if old not in text:
            sys.exit(f"{file}: testo non trovato: {old[:80]!r}")
        text = text.replace(old, new)
    path.write_bytes(text.encode("latin-1"))


def rename_translations(path):
    """Mixxx -> Djing nei testi tradotti (UTF-16, stessa lunghezza). Restano intatti marchio e crediti."""
    data = path.read_bytes()
    old, new = "Mixxx".encode("utf-16-be"), "Djing".encode("utf-16-be")
    keep = [w.encode("utf-16-be") for w in ("Team", "e.V.", "marchio", "trademark", "Development")]
    out, pos, done = bytearray(data), 0, 0
    while (pos := data.find(old, pos)) >= 0:
        around = data[max(0, pos - 160):pos + 160]
        if not any(k in around for k in keep):
            out[pos:pos + len(old)] = new
            done += 1
        pos += len(old)
    if done < 50:
        sys.exit(f"{path.name}: solo {done} testi rinominati, formato cambiato?")
    path.write_bytes(bytes(out))


def main():
    src = Path(sys.argv[1]).resolve()

    # grafica e mappature
    skin = src / "res/skins/Djing"
    if skin.exists():
        shutil.rmtree(skin)
    shutil.copytree(ROOT / "skin/Djing", skin)
    for f in (ROOT / "controllers").glob("*AIR*Plus*"):
        shutil.copy(f, src / "res/controllers")
    patch(src, "src/skin/skinloader.cpp",
          ('QString SkinLoader::getDefaultSkinName() const {\n    return "LateNight";', 'QString SkinLoader::getDefaultSkinName() const {\n    return "Djing";'))

    # nome dell'app: da qui dipende anche la cartella delle impostazioni, separata da Mixxx
    patch(src, "src/util/versionstore.cpp", ('kMixxx = QStringLiteral("Mixxx")', 'kMixxx = QStringLiteral("Djing")'))
    patch(src, "src/preferences/upgrade.cpp", ("/Local Settings/Application Data/Mixxx/", "/Local Settings/Application Data/Djing/"))
    patch(src, "src/mixxx.rc",
          ('VER_PRODUCTNAME_STR         "Mixxx\\0"', 'VER_PRODUCTNAME_STR         "Djing\\0"'),
          ('"Mixxx digital DJ software"', '"Djing, software DJ basato su Mixxx"'))

    # primo avvio: impostazioni pensate per mixare (tonalita' Camelot, KEY e SNAP accesi, effetti gia' caricati)
    (src / "res/effects/djing").mkdir(parents=True, exist_ok=True)
    shutil.copy(ROOT / "defaults/effects.xml", src / "res/effects/djing/effects.xml")
    patch(src, "src/preferences/upgrade.cpp",
          ("            m_bFirstRun = true;\n            return config;",
           """            config->set(ConfigKey(QStringLiteral("[Config]"), QStringLiteral("Locale")),
                    ConfigValue(QStringLiteral("it")));
            config->set(ConfigKey(QStringLiteral("[Config]"), QStringLiteral("show_menubar_hint")),
                    ConfigValue(0));
            config->set(ConfigKey(QStringLiteral("[Config]"), QStringLiteral("hide_menubar")),
                    ConfigValue(0));
            for (int deck = 1; deck <= 4; ++deck) {
                const QString group = QStringLiteral("[Channel%1]").arg(deck);
                config->set(ConfigKey(group, QStringLiteral("keylock")), ConfigValue(1));
                config->set(ConfigKey(group, QStringLiteral("quantize")), ConfigValue(1));
            }
            const QString effectsFile = QDir(CmdlineArgs::Instance().getSettingsPath())
                                                .filePath(QStringLiteral("effects.xml"));
            if (!QFile::exists(effectsFile)) {
                QFile::copy(QDir(config->getResourcePath())
                                    .filePath(QStringLiteral("effects/djing/effects.xml")),
                        effectsFile);
                QFile::setPermissions(effectsFile,
                        QFile::permissions(effectsFile) | QFileDevice::WriteOwner);
            }
            m_bFirstRun = true;
            return config;"""))
    path = src / "src/preferences/keydetectionsettings.h"
    text = path.read_text(encoding="utf-8")
    text, n = re.subn(r"(KEY_NOTATION,\s+|return )KEY_NOTATION_TRADITIONAL", r"\1KEY_NOTATION_LANCELOT", text)
    if n < 1:
        sys.exit("keydetectionsettings.h: formato predefinito della tonalita' non trovato")
    path.write_text(text, encoding="utf-8", newline="\n")

    # libreria: prima le colonne che servono per scegliere il brano dopo, il resto si riattiva col tasto destro
    patch(src, "src/library/basetracktablemodel.cpp",
          ("    return column == fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_ALBUMARTIST) ||\n",
           "    return column == fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_ALBUMARTIST) ||\n" + "".join(
               f"            column == fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_{c}) ||\n"
               for c in ("ALBUM", "GENRE", "COMMENT", "LAST_PLAYED_AT", "DATETIMEADDED"))))
    patch(src, "src/widget/wtracktableviewheader.cpp",
          ("            resizeSection(i, header_size);\n        }\n    }\n}\n",
           """            resizeSection(i, header_size);
        }
    }
    const TrackModel* pTrackModel = getTrackModel();
    if (!pTrackModel) {
        return;
    }
    int visual = 0;
    const QStringList djColumns = {QStringLiteral("coverart"),
            QStringLiteral("title"),
            QStringLiteral("artist"),
            QStringLiteral("wavesummaryhex"),
            QStringLiteral("bpm"),
            QStringLiteral("key"),
            QStringLiteral("duration"),
            QStringLiteral("rating"),
            QStringLiteral("preview")};
    for (const QString& name : djColumns) {
        const int column = pTrackModel->fieldIndex(name);
        if (column >= 0 && column < count()) {
            moveSection(visualIndex(column), visual++);
        }
    }
}
"""))

    # tema scuro dell'app e finestra delle impostazioni
    (src / "src/djing").mkdir(exist_ok=True)
    for name in ("djingstyle.h", "djingstyle.cpp"):
        shutil.copy(ROOT / "src" / name, src / "src/djing")
    patch(src, "CMakeLists.txt",
          ("  src/preferences/dialog/dlgpreferences.cpp\n", "  src/preferences/dialog/dlgpreferences.cpp\n  src/djing/djingstyle.cpp\n"))
    patch(src, "src/main.cpp",
          ('QApplication::setStyle("windowsvista");', 'QApplication::setStyle("Fusion");'),
          ('QApplication::style()->objectName() != "windowsvista"', 'QApplication::style()->objectName() != "fusion"'),
          ("is not set to 'windowsvista'", "is not set to 'fusion'"),
          ("    applyStyleOverride(&args);\n\n    qInfo()", "    applyStyleOverride(&args);\n    djing::applyTheme(&app);\n\n    qInfo()"),
          ('#include "coreservices.h"\n', '#include "coreservices.h"\n#include "djing/djingstyle.h"\n'))
    patch(src, "src/preferences/dialog/dlgpreferences.cpp",
          ('#include "controllers/dlgprefcontrollers.h"\n', '#include "controllers/dlgprefcontrollers.h"\n#include "djing/djingstyle.h"\n'),
          ("    // Find accept and apply buttons\n",
           """    QHash<QString, QTreeWidgetItem*> djingPages;
    for (const PreferencesPage& page : std::as_const(m_allPages)) {
        djingPages.insert(page.iconFile, page.pTreeItem);
    }
    djing::stylePreferences(this,
            contentsTreeWidget,
            qobject_cast<QVBoxLayout*>(layoutWidget->layout()),
            djingPages);

    // Find accept and apply buttons
"""))

    shutil.copytree(ROOT / "branding/ui", src / "res/images/djing", dirs_exist_ok=True)
    patch(src, "res/mixxx.qrc",
          ("        <file>images/mixxx-icon-logo-symbolic.svg</file>",
           "".join(f"        <file>images/djing/{f}.svg</file>\n" for f in ("check", "down", "up"))
           + "        <file>images/mixxx-icon-logo-symbolic.svg</file>"))

    # tasto nella console che apre le impostazioni complete
    patch(src, "src/mixxxmainwindow.h",
          ("class ControlObject;\n", "class ControlObject;\nclass ControlPushButton;\n"),
          ("    QSet<ControlObject*> m_skinCreatedControls;\n",
           "    QSet<ControlObject*> m_skinCreatedControls;\n    std::unique_ptr<ControlPushButton> m_pDjingPreferences;\n"))
    patch(src, "src/mixxxmainwindow.cpp",
          ("void MixxxMainWindow::initialize() {\n",
           """void MixxxMainWindow::initialize() {
    m_pDjingPreferences = std::make_unique<ControlPushButton>(
            ConfigKey(QStringLiteral("[Djing]"), QStringLiteral("preferences")));
    connect(
            m_pDjingPreferences.get(),
            &ControlObject::valueChanged,
            this,
            [this](double value) {
                if (value > 0 && m_pPrefDlg) {
                    slotOptionsPreferences();
                }
            },
            Qt::QueuedConnection);

"""),
          ('#include "controllers/keyboard/keyboardeventfilter.h"\n', '#include "control/controlpushbutton.h"\n#include "controllers/keyboard/keyboardeventfilter.h"\n'))

    # nome nei testi in italiano e versione nella finestra Informazioni
    rename_translations(src / "res/translations/mixxx_it.qm")
    patch(src, "src/dialog/dlgabout.cpp",
          ("""    version_label->setText(VersionStore::applicationName() +
            QStringLiteral(" ") + VersionStore::version());""",
           f"""    version_label->setText(QStringLiteral("Djing {VERSION}, basato su Mixxx ") +
            VersionStore::version());"""))

    # crossfader: NORMALE = curva lineare, SCRATCH = taglio netto
    patch(src, "src/engine/enginexfader.cpp", ("kTransformMin = 0.6;", "kTransformMin = 1.0;"))

    # logo di avvio e icona
    shutil.copy(ROOT / "branding/djing-logo.svg", src / "res/images/mixxx-icon-logo-symbolic.svg")
    shutil.copy(ROOT / "branding/djing-logo.svg", src / "res/images/mixxx-icon-logo-christmas.svg")
    shutil.copy(ROOT / "branding/djing.ico", src / "res/images/icons/ic_mixxx.ico")

    # programma di installazione: identita' propria, cosi' non tocca un Mixxx gia' installato
    patch(src, "CMakeLists.txt",
          ('set(CPACK_PACKAGE_NAME "Mixxx")', 'set(CPACK_PACKAGE_NAME "Djing")'),
          ('set(CPACK_PACKAGE_VENDOR "Mixxx Project")', 'set(CPACK_PACKAGE_VENDOR "marco90-cyber")'),
          ('set(CPACK_PACKAGE_INSTALL_DIRECTORY "Mixxx")', 'set(CPACK_PACKAGE_INSTALL_DIRECTORY "Djing")'),
          ('set(CPACK_PACKAGE_EXECUTABLES "mixxx;Mixxx")', 'set(CPACK_PACKAGE_EXECUTABLES "mixxx;Djing")'),
          ('set(CPACK_PACKAGE_HOMEPAGE_URL "https://www.mixxx.org/")', 'set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/marco90-cyber/Djing")'),
          ("921DC99C-4DCF-478D-B950-50685CB9E6BE", "5B1F0C62-7E0A-4C7B-9B57-3D0B7A6C1D90"),
          ("  add_subdirectory(packaging/wix)\n", ""))
    path = src / "CMakeLists.txt"
    text = path.read_text(encoding="utf-8")
    text, n = re.subn(r'  file\(\n    GENERATE OUTPUT\n      "\$\{CMAKE_CURRENT_BINARY_DIR\}/packaging/wix/MixxxUpgradePatch\.xml".*?\n  \)\n'
                      r'  set\(\n    CPACK_WIX_PATCH_FILE\n.*?\n  \)\n', "", text, flags=re.S)
    if n != 1:
        sys.exit("CMakeLists.txt: blocco di aggiornamento WiX non trovato")
    text, n = re.subn(r"^include\(CPack\)$", f'set(CPACK_PACKAGE_VERSION "{VERSION}")\ninclude(CPack)', text, flags=re.M)
    if n != 1:
        sys.exit("CMakeLists.txt: include(CPack) non trovato")
    path.write_text(text, encoding="utf-8", newline="\n")
    print(f"Djing {VERSION} applicato a {src}")


if __name__ == "__main__":
    main()
