lessThan(QT_MAJOR_VERSION, 6) {
    error("This project requires Qt 6.4.0 or later")
}
isEqual(QT_MAJOR_VERSION, 6) : lessThan(QT_MINOR_VERSION, 4) {
    error("This project requires Qt 6.4.0 or later")
}

QT += core gui widgets printsupport network

TARGET = photoflare
TEMPLATE = app
CONFIG += c++11

# This path is used in order to find all of the header files
INCLUDEPATH += ./src/widgets \
               ./src/dialogs \
               ./src/tools \
               ./src/progress \
               ./src/managers
               ./src/workers

# Project settings for Windows. Adjust the paths as needed on your system.
win32 {
    INCLUDEPATH +=  $$PWD/external/GraphicsMagick-1.3.28/Magick++/lib
    LIBS += -L$$PWD/external/GraphicsMagick-1.3.28/VisualMagick/lib -lCORE_RL_Magick++_
    RC_ICONS += assets/light/pixmaps/logo.ico
}

# Suppress warnings from vendored third-party headers we don't control.
win32-msvc {
    # C4828: illegal character in GraphicsMagick's cdl.h (non-UTF-8 byte in a vendored header)
    QMAKE_CXXFLAGS += /wd4828
}

# OpenMP for the multi-threaded filters on Windows. MSVC links vcomp140.dll
# automatically; it has to ship with the application.
win32-msvc: QMAKE_CXXFLAGS += /openmp
win32-g++ {
    QMAKE_CXXFLAGS += -fopenmp
    LIBS += -fopenmp
}

# Project settings for Linux and Hurd. Adjust the paths as needed on your system.
linux|hurd {
    INCLUDEPATH += /usr/include/GraphicsMagick
    LIBS += -lGraphicsMagick++
    QMAKE_CXXFLAGS += -fopenmp
    LIBS += -fopenmp
}

# Project settings for Mac OS. Resolved dynamically via `brew --prefix` so this
# works on both Intel (/usr/local) and Apple Silicon (/opt/homebrew) installs,
# regardless of the installed graphicsmagick/libomp version.
macx {
  GM_PREFIX = $$system(brew --prefix graphicsmagick 2>/dev/null)
  isEmpty(GM_PREFIX): GM_PREFIX = /usr/local
  OMP_PREFIX = $$system(brew --prefix libomp 2>/dev/null)
  isEmpty(OMP_PREFIX): OMP_PREFIX = /usr/local

  INCLUDEPATH += $$GM_PREFIX/include/GraphicsMagick
  DEPENDPATH += $$GM_PREFIX/include/GraphicsMagick
  LIBS += -L$$GM_PREFIX/lib/ -lGraphicsMagick++ -lGraphicsMagick -lGraphicsMagickWand
  LIBS += -lbz2 -lxml2 -lz -lm -L$$OMP_PREFIX/lib $$OMP_PREFIX/lib/libomp.dylib
  QMAKE_CXXFLAGS += -Xpreprocessor -fopenmp -I$$OMP_PREFIX/include
  QMAKE_LFLAGS += -lomp
  ICON = $$PWD/assets/macos/photoflare.icns
}

# HEIC/HEIF (iPhone photos) through libheif. Optional for local builds;
# release builds pass CONFIG+=require_heif so it cannot be silently left out.
win32 {
    LIBHEIF_DIR = $$PWD/external/libheif
    exists($$LIBHEIF_DIR/include/libheif/heif.h) {
        INCLUDEPATH += $$LIBHEIF_DIR/include
        LIBS += -L$$LIBHEIF_DIR/lib -lheif
        CONFIG += has_heif
    }
}
linux|hurd {
    CONFIG += link_pkgconfig
    packagesExist(libheif) {
        PKGCONFIG += libheif
        CONFIG += has_heif
    }
}
macx {
    HEIF_PREFIX = $$system(brew --prefix libheif 2>/dev/null)
    exists($$HEIF_PREFIX/include/libheif/heif.h) {
        INCLUDEPATH += $$HEIF_PREFIX/include
        LIBS += -L$$HEIF_PREFIX/lib -lheif
        CONFIG += has_heif
    }
}
has_heif {
    DEFINES += PHOTOFLARE_HEIF
} else {
    require_heif: error("libheif not found, but CONFIG+=require_heif was set")
    message("libheif not found - building without HEIC/HEIF support")
}

SOURCES += src/main.cpp \
    src/HeifLoader.cpp \
    src/SingleInstance.cpp \
    src/mainwindow.cpp \
    src/dialogs/aboutdialog.cpp \
    src/dialogs/NewDialog.cpp \
    src/dialogs/textdialog.cpp \
    src/dialogs/prefsdialog.cpp \
    src/dialogs/batchdialog.cpp \
    src/dialogs/gradientdialog.cpp \
    src/dialogs/transparentdialog.cpp \
    src/dialogs/imagepropertiesdialog.cpp \
    src/dialogs/huedialog.cpp \
    src/dialogs/shadowshighlightsdialog.cpp \
    src/dialogs/outerframedialog.cpp \
    src/dialogs/compressiondialog.cpp \
    src/dialogs/plugindialog.cpp \
    src/widgets/PaintWidget.cpp \
    src/widgets/RulerWidget.cpp \
    src/Settings.cpp \
    src/managers/FilterManager.cpp \
    src/managers/ToolManager.cpp \
    src/tools/Tool.cpp \
    src/tools/PaintBrushTool.cpp \
    src/tools/ColourPickerTool.cpp \
    src/tools/PaintBucketTool.cpp \
    src/tools/PointerTool.cpp \
    src/tools/TextTool.cpp \
    src/tools/PaintBrushAdvTool.cpp \
    src/tools/SprayCanTool.cpp \
    src/tools/LineTool.cpp \
    src/tools/MagicWandTool.cpp \
    src/tools/StampTool.cpp \
    src/tools/BlurTool.cpp \
    src/toolSettings/pointersettingswidget.cpp \
    src/toolSettings/PaintBrushSettingsWidget.cpp \
    src/toolSettings/PaintBrushAdvSettingsWidget.cpp \
    src/toolSettings/SprayCanSettingsWidget.cpp \
    src/toolSettings/LineSettingsWidget.cpp \
    src/toolSettings/MagicWandSettingsWidget.cpp \
    src/toolSettings/PaintBucketSettingsWidget.cpp \
    src/toolSettings/StampSettingsWidget.cpp \
    src/toolSettings/BlurSettingsWidget.cpp \
    src/progress/QProgressIndicator.cpp \
    src/widgets/imagepositionwidget.cpp \
    src/workers/BatchProcessWorker.cpp \
    src/widgets/brushtypecombobox.cpp \
    src/widgets/colorboxwidget.cpp \
    src/progress/batchprogress.cpp \
    src/workers/filterworker.cpp \
    src/workers/filterworkermp.cpp \
    src/workers/pluginfilterworker.cpp \
    src/workers/FloodFillWorker.cpp \
    src/tools/EraserTool.cpp \
    src/toolSettings/erasersettingswidget.cpp \
    src/tools/SmudgeTool.cpp \
    src/toolSettings/SmudgeSettingsWidget.cpp \
    src/dialogs/colourmanagerdialog.cpp \
    src/dialogs/checkupdatedialog.cpp \
    src/dialogs/dropshadowdialog.cpp

HEADERS += src/mainwindow.h \
    src/HeifLoader.h \
    src/SingleInstance.h \
    src/plugins/AppContext.h \
    src/plugins/IPhotoflarePlugin.h \
    src/plugins/PluginManager.h \
    src/dialogs/aboutdialog.h \
    src/dialogs/NewDialog.h \
    src/dialogs/textdialog.h \
    src/dialogs/prefsdialog.h \
    src/dialogs/batchdialog.h \
    src/dialogs/gradientdialog.h \
    src/dialogs/transparentdialog.h \
    src/dialogs/imagepropertiesdialog.h \
    src/dialogs/huedialog.h \
    src/dialogs/shadowshighlightsdialog.h \
    src/dialogs/outerframedialog.h \
    src/dialogs/compressiondialog.h \
    src/dialogs/plugindialog.h \
    src/widgets/PaintWidget.h \
    src/widgets/RulerWidget.h \
    src/Settings.h \
    src/Theme.h \
    src/managers/FilterManager.h \
    src/managers/ToolManager.h \
    src/tools/Tool.h \
    src/tools/PaintBrushTool.h \
    src/tools/ColourPickerTool.h \
    src/tools/PaintBucketTool.h \
    src/tools/PointerTool.h \
    src/tools/TextTool.h \
    src/tools/MagicWandTool.h \
    src/tools/PaintBrushAdvTool.h \
    src/tools/SprayCanTool.h \
    src/tools/LineTool.h \
    src/tools/StampTool.h \
    src/tools/BlurTool.h \
    src/progress/QProgressIndicator.h \
    src/toolSettings/pointersettingswidget.h \
    src/toolSettings/PaintBrushSettingsWidget.h \
    src/toolSettings/PaintBrushAdvSettingsWidget.h \
    src/toolSettings/SprayCanSettingsWidget.h \
    src/toolSettings/LineSettingsWidget.h \
    src/toolSettings/MagicWandSettingsWidget.h \
    src/toolSettings/PaintBucketSettingsWidget.h \
    src/toolSettings/StampSettingsWidget.h \
    src/toolSettings/BlurSettingsWidget.h \
    src/widgets/imagepositionwidget.h \
    src/workers/BatchProcessWorker.h \
    src/widgets/brushtypecombobox.h \
    src/widgets/colorboxwidget.h \
    src/progress/batchprogress.h \
    src/workers/filterworker.h \
    src/workers/filterworkermp.h \
    src/workers/pluginfilterworker.h \
    src/workers/FloodFillWorker.h \
    src/tools/EraserTool.h \
    src/toolSettings/erasersettingswidget.h \
    src/tools/SmudgeTool.h \
    src/toolSettings/SmudgeSettingsWidget.h \
    src/dialogs/colourmanagerdialog.h \
    src/dialogs/checkupdatedialog.h \
    src/dialogs/dropshadowdialog.h

FORMS += src/mainwindow.ui \
    src/dialogs/aboutdialog.ui \
    src/dialogs/NewDialog.ui \
    src/dialogs/textdialog.ui \
    src/dialogs/prefsdialog.ui \
    src/dialogs/batchdialog.ui \
    src/dialogs/gradientdialog.ui \
    src/dialogs/transparentdialog.ui \
    src/dialogs/imagepropertiesdialog.ui \
    src/dialogs/huedialog.ui \
    src/dialogs/outerframedialog.ui \
    src/dialogs/compressiondialog.ui \
    src/dialogs/plugindialog.ui \
    src/widgets/ColorBoxWidget.ui \
    src/widgets/BrushTypeComboBox.ui \
    src/widgets/imagepositionwidget.ui \
    src/progress/batchprogress.ui \
    src/toolSettings/pointersettingswidget.ui \
    src/toolSettings/PaintBrushSettingsWidget.ui \
    src/toolSettings/PaintBrushAdvSettingsWidget.ui \
    src/toolSettings/SprayCanSettingsWidget.ui \
    src/toolSettings/LineSettingsWidget.ui \
    src/toolSettings/MagicWandSettingsWidget.ui \
    src/toolSettings/PaintBucketSettingsWidget.ui \
    src/toolSettings/StampSettingsWidget.ui \
    src/toolSettings/BlurSettingsWidget.ui \
    src/toolSettings/erasersettingswidget.ui \
    src/toolSettings/smudgesettingswidget.ui \
    src/dialogs/colourmanagerdialog.ui \
    src/dialogs/checkupdatedialog.ui \
    src/dialogs/dropshadowdialog.ui

RESOURCES += \
    Icons.qrc \
    IconsDark.qrc

TRANSLATIONS = languages/en.ts \
               languages/fr.ts \
               languages/nl.ts \
               languages/de.ts \
               languages/zh_TW.ts \
               languages/cs.ts \
               languages/zh_CN.ts \
               languages/pt_PT.ts \
               languages/pt_BR.ts \
               languages/sv.ts \
               languages/ru_RU.ts \
               languages/id.ts \
               languages/es.ts \
               languages/ja.ts \
               languages/tr.ts \
               languages/ko.ts \
               languages/pl.ts \
               languages/it.ts

# Generate translations in build
TRANSLATIONS_FILES =

qtPrepareTool(LRELEASE, lrelease)
QT_TRANSLATIONS_DIR = $$[QT_INSTALL_TRANSLATIONS]
for(tsfile, TRANSLATIONS) {
    qmfile = $$shadowed($$tsfile)
    qmfile ~= s,.ts$,.qm,
    qmdir = $$dirname(qmfile)
    !exists($$qmdir) {
        mkpath($$qmdir)|error("Aborting.")
    }
    command = $$LRELEASE -removeidentical $$tsfile -qm $$qmfile
    system($$command)|error("Failed to run: $$command")
    TRANSLATIONS_FILES += $$qmfile

    # Bundle Qt's own "qtbase" catalog (translates standard dialog/button
    # text such as OK/Cancel) alongside our app catalog. Without this, those
    # strings only translate on machines that have the Qt SDK installed,
    # since our loader otherwise only looks next to the executable.
    langCode = $$basename(tsfile)
    langCode ~= s,\\.ts$,,
    qtBaseQmSrc = $${QT_TRANSLATIONS_DIR}/qtbase_$${langCode}.qm
    # Qt names some catalogs by language only (e.g. qtbase_ru.qm for ru_RU).
    !exists($$qtBaseQmSrc) {
        qtBaseQmSrc = $${QT_TRANSLATIONS_DIR}/qtbase_$$section(langCode, _, 0, 0).qm
    }
    exists($$qtBaseQmSrc) {
        qtBaseQmDest = $$qmdir/qtbase_$${langCode}.qm
        copycmd = $$QMAKE_COPY $$system_path($$qtBaseQmSrc) $$system_path($$qtBaseQmDest)
        system($$copycmd)|error("Failed to run: $$copycmd")
        TRANSLATIONS_FILES += $$qtBaseQmDest
    } else {
        # Not fatal (English-only Qt dialogs still work), but easy to miss:
        # on Ubuntu/Debian, qt6-base-dev does NOT ship qtbase_*.qm - they are
        # in the separate qt6-translations-l10n package.
        warning("qtbase_$${langCode}.qm not found under $$QT_TRANSLATIONS_DIR - Qt's own dialog strings (OK/Cancel/etc) will not be translated for $$langCode. Install qt6-translations-l10n to fix.")
    }
}

# installs
unix:!macx {
    isEmpty(PREFIX) {
      packaging {
        PREFIX = /usr
      } else {
        PREFIX = /usr/local
      }
    }
    DEFINES += APP_PREFIX=\\\"$$PREFIX\\\"

    target.path = $${PREFIX}/bin/
    qmfile.path = $${PREFIX}/share/$${TARGET}/languages/
    qmfile.files = $${TRANSLATIONS_FILES}
    icon.path = $${PREFIX}/share/icons/
    icon.files = installers/deb/DEBIAN/usr/share/icons/*
    pixmaps.path = $${PREFIX}/share/pixmaps/
    pixmaps.files = installers/deb/DEBIAN/usr/share/icons/hicolor/48x48/apps/photoflare.png
    desktopentry.path = $${PREFIX}/share/applications
    desktopentry.files = installers/deb/DEBIAN/usr/share/applications/$${TARGET}.desktop
    manpage.path = $${PREFIX}/share/man/man1/
    manpage.files = photoflare.1
    appstream.path = $${PREFIX}/share/metainfo/
    appstream.files = io.photoflare.photoflare.appdata.xml

    # Do not strip data files (icons, pixmaps, translations, etc.) during install.
    # qmake applies $(STRIP) to all INSTALLS targets; clearing QMAKE_STRIP here
    # prevents it from being called on non-binary files. Packagers can handle binary
    # stripping independently.
    QMAKE_STRIP =

     INSTALLS += target \
        qmfile \
        icon \
        pixmaps \
        desktopentry \
        manpage \
        appstream
}
