/*
    This file is part of Photoflare.

    Photoflare is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    Photoflare is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Photoflare.  If not, see <https://www.gnu.org/licenses/>.
*/

// Main window class for the Photoflare application.

//#include <QDebug>

#include <QClipboard>
#include <QFileDialog>
#include <QGridLayout>
#include <QFrame>
#include <QMessageBox>
#include <QVBoxLayout>
#include <QMdiSubWindow>
#include <QPainterPath>
#include <QtPrintSupport/QPrinter>
#include <QtPrintSupport/QPrintDialog>
#include <QThread>
#include <QPointer>
#include <QtMath>
#include <QMimeData>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QDesktopServices>
#include <QTimer>
#include <QImageReader>
#include <QInputDialog>
#include <QSysInfo>
#include <QProcess>
#include <QTemporaryFile>
#include <QDir>
#include <QSortFilterProxyModel>
#include <QStandardPaths>

#include "HeifLoader.h"
#include "./tools/PaintBrushTool.h"
#include "./tools/PaintBrushAdvTool.h"
#include "./tools/ColourPickerTool.h"
#include "./tools/PaintBucketTool.h"
#include "./tools/PointerTool.h"
#include "./tools/TextTool.h"
#include "./tools/SprayCanTool.h"
#include "./tools/LineTool.h"
#include "./tools/MagicWandTool.h"
#include "./tools/StampTool.h"
#include "./tools/BlurTool.h"
#include "./tools/EraserTool.h"
#include "./tools/SmudgeTool.h"

#include "./toolSettings/pointersettingswidget.h"
#include "./toolSettings/PaintBrushSettingsWidget.h"
#include "./toolSettings/PaintBrushAdvSettingsWidget.h"
#include "./toolSettings/SprayCanSettingsWidget.h"
#include "./toolSettings/LineSettingsWidget.h"
#include "./toolSettings/MagicWandSettingsWidget.h"
#include "./toolSettings/StampSettingsWidget.h"
#include "./toolSettings/BlurSettingsWidget.h"
#include "./toolSettings/erasersettingswidget.h"
#include "./toolSettings/SmudgeSettingsWidget.h"

#include "Settings.h"
#include "Theme.h"
#include "managers/ToolManager.h"
#include "managers/FilterManager.h"

#include <Magick++.h>
#include <QBuffer>
#include <QColorSpace>

#include "qpainterpath.h"
#include "widgets/PaintWidget.h"
#include "dialogs/NewDialog.h"
#include "dialogs/aboutdialog.h"
#include "dialogs/textdialog.h"
#include "dialogs/prefsdialog.h"
#include "dialogs/gradientdialog.h"
#include "dialogs/imagepropertiesdialog.h"
#include "dialogs/outerframedialog.h"
#include "dialogs/dropshadowdialog.h"
#include "dialogs/huedialog.h"
#include "dialogs/compressiondialog.h"
#include "dialogs/transparentdialog.h"
#include "dialogs/batchdialog.h"
#include "dialogs/plugindialog.h"
#include "dialogs/checkupdatedialog.h"

#include "progress/batchprogress.h"
#include "workers/BatchProcessWorker.h"
#include "workers/filterworker.h"
#include "workers/filterworkermp.h"
#include "workers/FloodFillWorker.h"

#include <QTranslator>
#include <QLibraryInfo>
#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "plugins/PluginManager.h"
#include "workers/pluginfilterworker.h"

#include <QSlider>
#include <QCheckBox>
#include <QFormLayout>
#include <QDialogButtonBox>

#define PAINT_BRUSH ToolManager::instance()->paintBrush()
#define PAINT_BRUSH_ADV ToolManager::instance()->paintBrushAdv()
#define COLOUR_PICKER ToolManager::instance()->colourPicker()
#define PAINT_BUCKET ToolManager::instance()->paintBucket()
#define MOUSE_POINTER ToolManager::instance()->mousePointer()
#define TEXT_TOOL ToolManager::instance()->textTool()
#define SPRAY_CAN ToolManager::instance()->sprayCanTool()
#define LINE_TOOL ToolManager::instance()->lineTool()
#define MAGIC_WAND ToolManager::instance()->magicWandTool()
#define STAMP_TOOL ToolManager::instance()->stampTool()
#define BLUR_TOOL ToolManager::instance()->blurTool()
#define ERASER_TOOL ToolManager::instance()->eraserTool()
#define SMUDGE_TOOL ToolManager::instance()->smudgeTool()

namespace
{
    // Evaluated at each call site so it picks up live language changes
    inline QString untitledTabName() { return QObject::tr("Untitled"); }

    // Common UI spacing values, kept in one place so dock/status bar
    // padding stays consistent as the layout evolves.
    constexpr int kDockContentMargin = 4;
    constexpr int kDockContentSpacing = 2;
    constexpr int kStatusBarBatchLabelRightMargin = 100;
    constexpr int kStatusBarSelectionLabelLeftMargin = 10;
}

MainWindow::MainWindow() :
    QMainWindow(),
    ui(new Ui::MainWindow)
{
    // Ensure GraphicsMagick is initialized on the main thread before any
    // worker thread uses it. Without this, the first Magick call happens in
    // a worker thread which can crash on multi-step filters like charcoal.
    FilterManager::instance();

    ui->setupUi(this);

    // Add Settings Widgets to the Dock
    addSettingsWidgets();

    applyIconTheme();

    // Connect signals to the various Tools
    connectTools();

    // Setup additional workspace UI after parsing ui file
    setupWorkspace();

    // Disable actions that are not yet implemented. True = hidden, False = Disabled
    disableUnimplementedActions(true);

    // Create the keyboard shortcut bindings
    createKeyboardShortcuts();

    // Setup some other defaults on startup
    setWindowSize();

    // Update recents
    updateRecentFilesMenu();

    // Enable drag-and-drop of image files onto the main window
    setAcceptDrops(true);

    // Load external plugins from the plugins/ directory
    loadPlugins();
}

MainWindow::~MainWindow()
{
    delete ui;
}

/*

    | Initial GUI Setup |

*/

void MainWindow::setupWorkspace()
{
    // Add zoom ComboBox
    addZoomCombo();

    // Set window mode
    if(SETTINGS->isMultiWindowMode())
    {
        ui->mdiArea->setViewMode(QMdiArea::SubWindowView);
    }
    else
    {
        ui->mdiArea->setViewMode(QMdiArea::TabbedView);
    }
    // Set tab height based on the system DPI, with a minimum of 30px.
    applyTabStyle();
    // Disable the left/right scroll arrow buttons on the tab bar — they overlap the tab labels.
    // Tabs are still navigable via the mouse wheel over the tab bar.
    if (QTabBar *tabBar = ui->mdiArea->findChild<QTabBar*>()) {
        tabBar->setUsesScrollButtons(false);
    }

    // Set dock layout
    if(SETTINGS->getDockLayout() == "1")
    {
        addDockWidget(Qt::LeftDockWidgetArea, ui->dockWidget_palette);
        addDockWidget(Qt::LeftDockWidgetArea, ui->dockWidgetSettings);
    }

    // Center colorBox in tool palette.
    ui->verticalLayout->setAlignment(ui->colorBoxWidget, Qt::AlignCenter);

    // Default the transparent dialog
    transparentDialog = 0;

    // Default the colour mode
    ui->actionRGB_Mode->setChecked(true);

    // Remove Qt contextmenu from the toolbars
    setContextMenuPolicy(Qt::NoContextMenu);

    // Setup status text defaults
    batchLbl = new QLabel(tr("Ready"));
    batchLbl->setContentsMargins(0, 0, kStatusBarBatchLabelRightMargin, 0);
    ui->statusBar->addWidget(batchLbl);

    selectionLbl = new QLabel();
    selectionLbl->setContentsMargins(kStatusBarSelectionLabelLeftMargin, 0, 0, 0);
    ui->statusBar->addWidget(selectionLbl);

    // Disable undo/redo buttons on startup
    ui->actionUndo->setEnabled(false);
    ui->actionRedo->setEnabled(false);

    // Set checked by default
    ui->actionFilterbar->setChecked(true);
    ui->actionToolpalette->setChecked(true);

    // Pointer tool selected by default
    // (overridden in restoreGeometryState if a saved tool exists)
    on_toolButtonPointer_clicked();

    // Load the translator now that the window is constructed
    loadTranslator(SETTINGS->getUserLanguage());
}

void MainWindow::addZoomCombo()
{
    zoomCombo = new QComboBox;
    zoomCombo->setFocusPolicy( Qt::NoFocus );
    zoomCombo->setMinimumContentsLength(6);
    zoomCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    // FIXME: String below should probably be localized.
    QStringList list(QStringList() << "" << "10%" << "25%" << "33%" << "50%" << "66%" << "75%" << "100%" << "200%" << "300%" << "400%" << "500%" << "600%" << "800%");
    zoomCombo->addItems(list);
    zoomCombo->setEnabled(true);
    zoomCombo->insertSeparator(1);
    zoomCombo->insertSeparator(8);
    zoomCombo->insertSeparator(10);
    ui->mainToolBar->addWidget(zoomCombo);
    ui->mainToolBar->addSeparator();
    ui->mainToolBar->addAction(ui->actionZoom_in);
    ui->mainToolBar->addAction(ui->actionZoom_out);
    ui->mainToolBar->addAction(ui->actionOriginal_size);
    ui->mainToolBar->addAction(ui->actionAuto_zoom);
    connect(zoomCombo, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
        onZoomChanged(zoomCombo->itemText(index));
    });
    connect(ui->mdiArea, &QMdiArea::subWindowActivated, this, &MainWindow::onSubWindowActivated);
}

void MainWindow::connectTools()
{
    // Setup Tool Initial Colours and link signals to the colorChanged functions
    PAINT_BRUSH->setPrimaryColor(ui->colorBoxWidget->primaryColor());
    PAINT_BRUSH->setSecondaryColor(ui->colorBoxWidget->secondaryColor());
    QObject::connect(ui->colorBoxWidget, &ColorBoxWidget::primaryColorChanged, PAINT_BRUSH, &PaintBrushTool::setPrimaryColor);
    QObject::connect(ui->colorBoxWidget, &ColorBoxWidget::secondaryColorChanged, PAINT_BRUSH, &PaintBrushTool::setSecondaryColor);

    PAINT_BRUSH_ADV->setPrimaryColor(ui->colorBoxWidget->primaryColor());
    PAINT_BRUSH_ADV->setSecondaryColor(ui->colorBoxWidget->secondaryColor());
    QObject::connect(ui->colorBoxWidget, &ColorBoxWidget::primaryColorChanged, PAINT_BRUSH_ADV, &PaintBrushAdvTool::setPrimaryColor);
    QObject::connect(ui->colorBoxWidget, &ColorBoxWidget::secondaryColorChanged, PAINT_BRUSH_ADV, &PaintBrushAdvTool::setSecondaryColor);

    SPRAY_CAN->setPrimaryColor(ui->colorBoxWidget->primaryColor());
    SPRAY_CAN->setSecondaryColor(ui->colorBoxWidget->secondaryColor());
    QObject::connect(ui->colorBoxWidget, &ColorBoxWidget::primaryColorChanged, SPRAY_CAN, &SprayCanTool::setPrimaryColor);
    QObject::connect(ui->colorBoxWidget, &ColorBoxWidget::secondaryColorChanged, SPRAY_CAN, &SprayCanTool::setSecondaryColor);

    LINE_TOOL->setPrimaryColor(ui->colorBoxWidget->primaryColor());
    LINE_TOOL->setSecondaryColor(ui->colorBoxWidget->secondaryColor());
    QObject::connect(ui->colorBoxWidget, &ColorBoxWidget::primaryColorChanged, LINE_TOOL, &LineTool::setPrimaryColor);
    QObject::connect(ui->colorBoxWidget, &ColorBoxWidget::secondaryColorChanged, LINE_TOOL, &LineTool::setSecondaryColor);

    ERASER_TOOL->setSecondaryColor(ui->colorBoxWidget->secondaryColor());
    QObject::connect(ui->colorBoxWidget, &ColorBoxWidget::secondaryColorChanged, ERASER_TOOL, &EraserTool::setSecondaryColor);

    MOUSE_POINTER->setFillColor(ui->colorBoxWidget->primaryColor());
    QObject::connect(ui->colorBoxWidget, &ColorBoxWidget::primaryColorChanged, MOUSE_POINTER, &PointerTool::setFillColor);

    // Connect PointerTool signals
    QObject::connect(MOUSE_POINTER, SIGNAL(crop(const QRect&, const QPolygon&)), this, SLOT(onCrop(const QRect&, const QPolygon&)));
    QObject::connect(MOUSE_POINTER, SIGNAL(strokeRect(const QRect&, const QColor&, const int&, const QPolygon&)), this, SLOT(onStrokeRect(const QRect&, const QColor&, const int&, const QPolygon&)));
    QObject::connect(MOUSE_POINTER, SIGNAL(fillRect(const QRect&, const QColor&, const QPolygon&)), this, SLOT(onFillRect(const QRect&, const QColor&, const QPolygon&)));
    QObject::connect(MOUSE_POINTER, SIGNAL(save()), this, SLOT(on_actionSave_triggered()));
    QObject::connect(MOUSE_POINTER, SIGNAL(saveAs()), this, SLOT(on_actionSave_As_triggered()));
    QObject::connect(MOUSE_POINTER, SIGNAL(close()), this, SLOT(on_actionClose_triggered()));
    QObject::connect(MOUSE_POINTER, SIGNAL(copy()), this, SLOT(on_actionCopy_triggered()));
    QObject::connect(MOUSE_POINTER, SIGNAL(paste()), this, SLOT(on_actionPaste_triggered()));
    QObject::connect(MOUSE_POINTER, SIGNAL(pasteAsNewImage()), this, SLOT(on_actionPaste_as_new_image_triggered()));
    QObject::connect(MOUSE_POINTER, SIGNAL(imageSize()), this, SLOT(on_actionImage_Size_triggered()));
    QObject::connect(MOUSE_POINTER, SIGNAL(canvasSize()), this, SLOT(on_actionCanvas_Size_triggered()));
    QObject::connect(MOUSE_POINTER, SIGNAL(undo()), this, SLOT(on_actionUndo_triggered()));
    QObject::connect(MOUSE_POINTER, SIGNAL(redo()), this, SLOT(on_actionRedo_triggered()));
    QObject::connect(MOUSE_POINTER, SIGNAL(showhotspots()), this, SLOT(onShowHotspotsTriggered()));
    QObject::connect(MOUSE_POINTER, SIGNAL(overlayCommitted()), this, SLOT(onOverlayCommitted()));

    // Setup signals for more Tools
    QObject::connect(COLOUR_PICKER, SIGNAL(pickPrimaryColor(const QPoint&)), this, SLOT(onPickPrimaryColor(const QPoint&)));
    QObject::connect(COLOUR_PICKER, SIGNAL(pickSecondaryColor(const QPoint&)), this, SLOT(onPickSecondaryColor(const QPoint&)));

    QObject::connect(PAINT_BUCKET, SIGNAL(floodFillPrimaryColor(const QPoint&)), this, SLOT(onFloodFillPrimaryColor(const QPoint&)));
    QObject::connect(PAINT_BUCKET, SIGNAL(floodFillSecondaryColor(const QPoint&)), this, SLOT(onFloodFillSecondaryColor(const QPoint&)));

    QObject::connect(TEXT_TOOL, SIGNAL(editTextFinished()), this, SLOT(onTextToolFinished()));
    QObject::connect(TEXT_TOOL, SIGNAL(editText(const QString&,const QFont&, const QColor&)), this, SLOT(onEditText(const QString&,const QFont&, const QColor&)));

    QObject::connect(MAGIC_WAND, SIGNAL(selectPrimaryColor(const QPoint&,int,bool)), this, SLOT(onSelectPrimaryColor(const QPoint&,int,bool)));
    // Allow right click menu for wand tool
    QObject::connect(MAGIC_WAND, &MagicWandTool::rightClicked, this, [this]() {
        PaintWidget *widget = getCurrentPaintWidget();
        if (widget && !widget->selection().isEmpty())
            MOUSE_POINTER->restoreSelection(widget->selection());
        MOUSE_POINTER->showContextMenu();
    });

    QObject::connect(SETTINGS, SIGNAL(multiWindowModeChanged(bool)), this, SLOT(onMultiWindowModeChanged(bool)));
}

void MainWindow::addSettingsWidgets()
{
    // Create a proper vertical layout on the dock's content widget so settings
    // widgets stack correctly and don't overlap inside QDockWidgetLayout.
    QVBoxLayout *layout = new QVBoxLayout(ui->dockWidgetContents);
    layout->setContentsMargins(kDockContentMargin, kDockContentMargin, kDockContentMargin, kDockContentMargin);
    layout->setSpacing(kDockContentSpacing);

    m_ptSettingsWidget = new PointerSettingsWidget(ui->dockWidgetContents);
    layout->addWidget(m_ptSettingsWidget);
    connect(m_ptSettingsWidget, &PointerSettingsWidget::settingsChanged, this, &MainWindow::onPointerToolSettingsChanged);

    m_pbSettingsWidget = new PaintBrushSettingsWidget(ui->dockWidgetContents);
    layout->addWidget(m_pbSettingsWidget);
    connect(m_pbSettingsWidget, &PaintBrushSettingsWidget::settingsChanged, this, &MainWindow::onPaintBrushSettingsChanged);

    m_pbAdvSettingsWidget = new PaintBrushAdvSettingsWidget(ui->dockWidgetContents);
    layout->addWidget(m_pbAdvSettingsWidget);
    connect(m_pbAdvSettingsWidget, &PaintBrushAdvSettingsWidget::settingsChanged, this, &MainWindow::onPaintBrushAdvSettingsChanged);

    m_scSettingsWidget = new SprayCanSettingsWidget(ui->dockWidgetContents);
    layout->addWidget(m_scSettingsWidget);
    connect(m_scSettingsWidget, &SprayCanSettingsWidget::settingsChanged, this, &MainWindow::onSprayCanSettingsChanged);

    m_lineSettingsWidget = new LineSettingsWidget(ui->dockWidgetContents);
    layout->addWidget(m_lineSettingsWidget);
    connect(m_lineSettingsWidget, &LineSettingsWidget::settingsChanged, this, &MainWindow::onLineSettingsChanged);

    m_magicWandSettingsWidget = new MagicWandSettingsWidget(ui->dockWidgetContents);
    layout->addWidget(m_magicWandSettingsWidget);
    connect(m_magicWandSettingsWidget, &MagicWandSettingsWidget::settingsChanged, this, &MainWindow::onMagicWandSettingsChanged);

    m_stampSettingsWidget = new StampSettingsWidget(ui->dockWidgetContents);
    layout->addWidget(m_stampSettingsWidget);
    connect(m_stampSettingsWidget, &StampSettingsWidget::settingsChanged, this, &MainWindow::onStampSettingsChanged);

    m_blurSettingsWidget = new BlurSettingsWidget(ui->dockWidgetContents);
    layout->addWidget(m_blurSettingsWidget);
    connect(m_blurSettingsWidget, &BlurSettingsWidget::settingsChanged, this, &MainWindow::onBlurSettingsChanged);

    m_eraserSettingsWidget = new EraserSettingsWidget(ui->dockWidgetContents);
    layout->addWidget(m_eraserSettingsWidget);
    connect(m_eraserSettingsWidget, &EraserSettingsWidget::settingsChanged, this, &MainWindow::onEraserSettingsChanged);

    m_smudgeSettingsWidget = new SmudgeSettingsWidget(ui->dockWidgetContents);
    layout->addWidget(m_smudgeSettingsWidget);
    connect(m_smudgeSettingsWidget, &SmudgeSettingsWidget::settingsChanged, this, &MainWindow::onSmudgeSettingsChanged);

    layout->addStretch();
}

/*

    | FILTER WORKER |

*/

void MainWindow::applyThreadedFilter(QString filterName, double dV, std::function<void(PaintWidget*)> postProcess, bool ignoreSelectionMask)
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (!widget)
        return;

    QThread *thread = new QThread();
    FilterWorker *worker = new FilterWorker();
    worker->setFilter(filterName);
    worker->setImage(widget->image());
    worker->setDoubleVal(dV);
    worker->setParent(this);
    worker->moveToThread(thread);

    const QImage original = widget->image();
    // The tab may be closed, or the canvas edited, while the worker runs:
    // guard the widget with QPointer and discard a stale result whose
    // generation no longer matches instead of overwriting newer edits.
    const QPointer<PaintWidget> guard(widget);
    const quint64 generation = widget->imageGeneration();
    // Disable canvas editing while filters in progress. Re-enable when finished.
    widget->setEnabled(false);
    connect(thread, SIGNAL(started()), worker, SLOT(process()));
    connect(worker, &FilterWorker::filterError, this, [this](const QString &message) {
        showError(message);
    });
    connect(worker, &FilterWorker::filterProcessFinished, this,
            [this, guard, generation, postProcess, original, ignoreSelectionMask](QImage image) {
        if (guard) {
            if (guard->imageGeneration() == generation) {
                applyFilteredImage(guard.data(), original, image, ignoreSelectionMask);
                if (postProcess)
                    postProcess(guard.data());
            }
            guard->setEnabled(true);
        }
        batchLbl->setText(tr("Ready"));
    });
    thread->start();

    batchLbl->setText(tr("Working..."));
}

void MainWindow::applyThreadedFilterMP(QString filterName, double dV)
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (!widget)
        return;

    QThread *thread = new QThread();
    FilterWorkerMP *worker = new FilterWorkerMP();
    worker->setFilter(filterName);
    worker->setImage(widget->image());
    worker->setDoubleVal(dV);
    worker->setParent(this);
    worker->moveToThread(thread);

    const QImage original = widget->image();
    const QPointer<PaintWidget> guard(widget);
    const quint64 generation = widget->imageGeneration();
    // Disable canvas editing while filters in progress. Re-enable when finished.
    widget->setEnabled(false);
    connect(thread, SIGNAL(started()), worker, SLOT(process()));
    connect(worker, &FilterWorkerMP::filterError, this, [this](const QString &message) {
        showError(message);
    });
    connect(worker, &FilterWorkerMP::filterProcessFinished, this,
            [this, guard, generation, original](QImage image) {
        if (guard) {
            if (guard->imageGeneration() == generation)
                applyFilteredImage(guard.data(), original, image);
            guard->setEnabled(true);
        }
        batchLbl->setText(tr("Ready"));
    });
    thread->start();

    batchLbl->setText(tr("Working..."));
}

/*

    | PLUGIN SYSTEM — AppContext implementation |

*/

QImage* MainWindow::currentImage()
{
    PaintWidget* w = getCurrentPaintWidget();
    if (!w) return nullptr;
    m_pluginImageCache = w->image();
    return &m_pluginImageCache;
}

void MainWindow::markCanvasDirty()
{
    PaintWidget* w = getCurrentPaintWidget();
    if (!w || m_pluginImageCache.isNull()) return;
    const QImage original = w->image();
    applyFilteredImage(w, original, m_pluginImageCache);
}

void MainWindow::pushUndoState(const QString& /*label*/)
{
    // No-op for filter plugins — applyFilteredImage() -> setImage() handles undo.
}

void MainWindow::registerMenuAction(const QString& path, QAction* action)
{
    ensureMenuPath(path)->addAction(action);
}

QMenu* MainWindow::ensureMenuPath(const QString& path)
{
    const QStringList parts = path.split('/');
    QMenu* current = nullptr;
    for (QAction* a : menuBar()->actions()) {
        if (a->text().remove('&') == parts.first()) {
            current = a->menu();
            break;
        }
    }
    if (!current)
        current = menuBar()->addMenu(parts.first());

    for (int i = 1; i < parts.size() - 1; ++i) {
        const QString& seg = parts.at(i);
        QMenu* sub = nullptr;
        for (QAction* a : current->actions()) {
            if (a->menu() && a->text().remove('&') == seg) {
                sub = a->menu();
                break;
            }
        }
        if (!sub)
            sub = current->addMenu(seg);
        current = sub;
    }
    return current;
}

void MainWindow::registerDockPanel(const QString& title, QWidget* panel)
{
    auto* dock = new QDockWidget(title, this);
    dock->setWidget(panel);
    addDockWidget(Qt::RightDockWidgetArea, dock);
}

void MainWindow::showStatusMessage(const QString& msg, int ms)
{
    statusBar()->showMessage(msg, ms);
}

QSettings& MainWindow::pluginSettings(const QString& id)
{
    if (!m_pluginSettings.contains(id))
        m_pluginSettings[id] = new QSettings("Photoflare", id, this);
    return *m_pluginSettings[id];
}

/*

    | PLUGIN SYSTEM — Loading & dialogs |

*/

void MainWindow::loadPlugins()
{
    m_pluginManager = new PluginManager(this, this);

    connect(m_pluginManager, &PluginManager::pluginLoadError,
            this, [](const QString& path, const QString& err) {
        qWarning() << "Plugin load error:" << path << err;
    });

    m_pluginManager->scanDirectories({
        qApp->applicationDirPath() + "/plugins",
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/plugins"
    });

    for (IFilterPlugin* f : m_pluginManager->filterPlugins()) {
        auto* action = new QAction(f->displayName(), this);
        connect(action, &QAction::triggered, this, [this, f] { showFilterDialog(f); });
        // Remap plugin-supplied path: replace the first segment with "Plugin Filters"
        // e.g. "Filters/Noise" -> "Plugin Filters/Noise"
        QString path = f->menuPath();
        const int slash = path.indexOf('/');
        if (slash != -1)
            path = QStringLiteral("Plugin Filters") + path.mid(slash);
        else
            path = QStringLiteral("Plugin Filters");
        registerMenuAction(path, action);
    }
}

void MainWindow::showFilterDialog(IFilterPlugin* plugin)
{
    PaintWidget* w = getCurrentPaintWidget();
    if (!w) return;

    const QImage original = w->image();

    auto* dlg = new QDialog(this);
    dlg->setWindowTitle(plugin->displayName());
    auto* layout = new QVBoxLayout(dlg);

    QHash<QString, QWidget*> paramWidgets;
    for (const PluginParam& p : plugin->parameters()) {
        auto* row = new QHBoxLayout();
        row->addWidget(new QLabel(p.label, dlg));
        QWidget* input = nullptr;
        if (p.type == PluginParam::Float || p.type == PluginParam::Int) {
            const int scale = (p.type == PluginParam::Float) ? 100 : 1;
            auto* slider = new QSlider(Qt::Horizontal, dlg);
            slider->setRange(qRound(p.minValue.toDouble() * scale),
                             qRound(p.maxValue.toDouble() * scale));
            slider->setValue(qRound(p.defaultValue.toDouble() * scale));
            input = slider;
        } else if (p.type == PluginParam::Bool) {
            auto* cb = new QCheckBox(dlg);
            cb->setChecked(p.defaultValue.toBool());
            input = cb;
        }
        if (input) { row->addWidget(input); paramWidgets[p.id] = input; }
        layout->addLayout(row);
    }

    auto* buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dlg);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, dlg, &QDialog::reject);

    if (dlg->exec() != QDialog::Accepted) {
        dlg->deleteLater();
        return;
    }

    const QVariantMap params = collectParams(plugin, paramWidgets);
    dlg->deleteLater();

    w->setEnabled(false);
    batchLbl->setText(tr("Working..."));

    const QPointer<PaintWidget> guard(w);
    const quint64 generation = w->imageGeneration();
    QThread *thread = new QThread(this);
    PluginFilterWorker *worker = new PluginFilterWorker(plugin, original, params);
    worker->moveToThread(thread);

    connect(thread, &QThread::started, worker, &PluginFilterWorker::process);
    connect(worker, &PluginFilterWorker::filterProcessFinished,
            this, [this, guard, generation, original](QImage image) {
        if (guard) {
            if (guard->imageGeneration() == generation)
                applyFilteredImage(guard.data(), original, image);
            guard->setEnabled(true);
        }
        batchLbl->setText(tr("Ready"));
    });
    connect(worker, &PluginFilterWorker::filterProcessFinished,
            thread, &QThread::quit);
    connect(thread, &QThread::finished, worker, &QObject::deleteLater);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);

    thread->start();
}

QVariantMap MainWindow::collectParams(IFilterPlugin* plugin,
                                       const QHash<QString, QWidget*>& widgets)
{
    QVariantMap params;
    for (const PluginParam& p : plugin->parameters()) {
        QWidget* w = widgets.value(p.id);
        if (!w) { params[p.id] = p.defaultValue; continue; }
        if (p.type == PluginParam::Float) {
            params[p.id] = qobject_cast<QSlider*>(w)->value() / 100.0;
        } else if (p.type == PluginParam::Int) {
            params[p.id] = qobject_cast<QSlider*>(w)->value();
        } else if (p.type == PluginParam::Bool) {
            params[p.id] = qobject_cast<QCheckBox*>(w)->isChecked();
        } else {
            params[p.id] = p.defaultValue;
        }
    }
    return params;
}

/*

    | FILTER WORKER |

*/

void MainWindow::clearSelection(PaintWidget *widget)
{
    if (widget)
        widget->onSelectionChanged(QPolygon());
    MOUSE_POINTER->restoreSelection(QPolygon());
}

void MainWindow::applyFilteredImage(PaintWidget *widget, const QImage &original, const QImage &filtered, bool ignoreSelectionMask)
{
    if (!widget || filtered.isNull())
        return;
    // If the result has the same dimensions and a selection is active, only
    // apply the filtered pixels inside the selection; leave the rest
    // unchanged. Geometric transforms pass ignoreSelectionMask because the
    // whole image moved relative to the old selection coordinates.
    const QPolygon sel = widget->selection();
    if (!ignoreSelectionMask && !sel.isEmpty() && !original.isNull()
            && filtered.size() == original.size()) {
        QImage result = original;
        QPainter p(&result);
        if (!p.isActive())
            return;
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.setClipPath(PaintWidget::selectionClipPath(sel));
        p.drawImage(0, 0, filtered);
        p.end();
        widget->setImage(result);
    } else {
        widget->setImage(filtered);
        if (filtered.size() != original.size()) {
            // setImage() already cleared the widget selection on the size
            // change; keep the PointerTool copy in sync. A postProcess
            // (rotate) may immediately restore a transformed selection.
            MOUSE_POINTER->restoreSelection(QPolygon());
        }
    }
}

/*

    | FILE MENU |

*/

void MainWindow::on_actionNew_triggered()
{
    NewDialog dialog(this);
    dialog.setMode(NewDialog::NewImage);
    if (dialog.exec())
    {
        if(dialog.backgroundColorEnabled() == true)
        {
            addPaintWidget(createPaintWidget(dialog.newImageSize(),dialog.newImageBackgroundColor()));
        }
        else if(dialog.backgroundColorEnabled() == false){
            addPaintWidget(createPaintWidget(dialog.newImageSize(),Qt::transparent));
        }
    }
}

void MainWindow::on_actionOpen_triggered()
{
    const QString filters =
        tr("Image Files") +
        "(*.png *.PNG *.jpg *.jpeg *.JPG *.JPEG *.heic *.HEIC *.heif *.HEIF *.hif *.HIF *.gif *.GIF *.tif *.tiff *.TIF *.TIFF *.bmp *.BMP *.ico *.ICO *.pbm *.PBM *.pgm *.PGM *.ppm *.PPM *.webp);;"
        "PNG(*.png *.PNG);;"
        "JPEG(*.jpg *.jpeg *.JPG *.JPEG);;"
        "HEIC(*.heic *.HEIC *.heif *.HEIF *.hif *.HIF);;"
        "GIF(*.gif *.GIF);;"
        "TIFF(*.tif *.tiff *.TIF *.TIFF);;"
        "BMP(*.bmp *.BMP);;"
        "ICO(*.ico *.ICO);;"
        "PBM(*.pbm *.PBM);;"
        "PGM(*.pgm *.PGM);;"
        "PPM(*.ppm *.PPM);;"
        "WEBP(*.webp *.WEBP);;" +
        tr("All Files") + "(*)";

    // Proxy model that filters out dot-prefixed files/dirs cross-platform.
    // QDir::Hidden is not used because on Windows it matches the OS hidden
    // attribute, not dot-prefixed names.
    class HideDotFilesProxy : public QSortFilterProxyModel {
    public:
        using QSortFilterProxyModel::QSortFilterProxyModel;
    protected:
        bool filterAcceptsRow(int row, const QModelIndex &parent) const override {
            const QString name = sourceModel()
                ->data(sourceModel()->index(row, 0, parent), Qt::DisplayRole)
                .toString();
            return !name.startsWith(QLatin1Char('.'));
        }
    };

    QFileDialog dialog(this, tr("Open File"), SETTINGS->getOpenFolder(), filters);
    dialog.setFileMode(QFileDialog::ExistingFiles);
    dialog.setOption(QFileDialog::DontUseNativeDialog, true);
    dialog.setProxyModel(new HideDotFilesProxy(&dialog));

    // Add an image preview panel to the right side of the dialog layout
    QLabel *previewLabel = new QLabel(tr("No Preview"), &dialog);
    previewLabel->setAlignment(Qt::AlignCenter);
    previewLabel->setMinimumSize(200, 200);
    previewLabel->setFixedWidth(200);
    previewLabel->setWordWrap(true);
    previewLabel->setFrameShape(QFrame::StyledPanel);
    previewLabel->setFrameShadow(QFrame::Sunken);

    QGridLayout *gridLayout = qobject_cast<QGridLayout *>(dialog.layout());
    if (gridLayout) {
        const int rows = gridLayout->rowCount();
        gridLayout->addWidget(previewLabel, 0, gridLayout->columnCount(), rows, 1);
    }

    connect(&dialog, &QFileDialog::currentChanged, previewLabel, [previewLabel](const QString &path) {
        QFileInfo info(path);
        if (!info.isFile()) {
            previewLabel->clear();
            previewLabel->setText(QObject::tr("No Preview"));
            return;
        }
        QImageReader reader(path);
        reader.setAutoTransform(true);
        const QPixmap pixmap = QPixmap::fromImage(reader.read());
        const QPixmap pixmap = HeifLoader::isHeif(path) ? QPixmap::fromImage(HeifLoader::load(path))
                                                        : QPixmap(path);
        if (!pixmap.isNull()) {
            previewLabel->setPixmap(
                pixmap.scaled(previewLabel->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        } else {
            previewLabel->clear();
            previewLabel->setText(QObject::tr("No Preview"));
        }
    });

    if (dialog.exec() != QDialog::Accepted)
        return;

    const QStringList fileName = dialog.selectedFiles();
    if (fileName.length() > 0)
    {
        for (int i = 0; i < fileName.length(); i++)
        {
            openFile(fileName[i]);
        }

        if (SETTINGS->getPreviouslyOpened() == true)
        {
            QDir d = QFileInfo(fileName[0]).absoluteDir();
            SETTINGS->setOpenFolder(d.absolutePath());
        }
    }
}

bool MainWindow::fileTypeSupported(QList<QByteArray> formats, QString ext)
{
    bool status = false;
    for(int i=0;i<formats.length();i++)
    {
        if(formats[i] == ext)
        {
            status = true;
            break;
        }
    }
    return status;
}

QString MainWindow::prepareFile(const QString& fileName)
{
    QString newFileName = fileName;
    QFileInfo info(fileName);
    QImageReader reader(fileName);
    reader.setDecideFormatFromContent(true); // Autodetect file type without depending on extension

    if(!fileTypeSupported(reader.supportedImageFormats(),reader.format())
            || reader.read().isNull())
    {
        newFileName = "";
        showError(tr("Please open a valid image file"));
    }

    return newFileName;
}

void MainWindow::openFile(const QString& fileName)
{
    if(!fileExists(fileName))
    {
        showError(tr("Image does not exist at this file path"));
    }
    else if (HeifLoader::isHeif(fileName))
    {
        QByteArray exif;
        QString error;
        const QImage image = HeifLoader::load(fileName, &exif, &error);
        if (image.isNull())
        {
            showError(tr("Please open a valid image file") + "\n\n" + error);
            return;
        }

        addPaintWidget(new PaintWidget(fileName, image, exif));
        SETTINGS->addRecentFile(fileName);
        updateRecentFilesMenu();
    }
    else
    {
        QString updatedFileName = prepareFile(fileName);

        if (!updatedFileName.isEmpty())
        {
            QImageReader reader(updatedFileName);
            reader.setDecideFormatFromContent(true);
            const int frameCount = reader.imageCount();
            if (frameCount > 1 || (frameCount == 0 && reader.supportsAnimation())) {
                const QString countStr = frameCount > 1 ? QString::number(frameCount) : tr("multiple");
                QMessageBox::warning(this, tr("Animated GIF"),
                    tr("This GIF contains %1 frames. Only the first frame will be opened for editing. "
                       "Animation is not supported in this version.").arg(countStr));
            }

            addPaintWidget(createPaintWidget(updatedFileName));
            SETTINGS->addRecentFile(updatedFileName);
            updateRecentFilesMenu();
        }
    }
}

void MainWindow::handleMessage(const QString& message)
{
    QFileInfo fileInfo(message);
    if(fileInfo.exists())
        openFile(QString(fileInfo.absoluteFilePath()));
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *event)
{
    for (const QUrl &url : event->mimeData()->urls()) {
        if (url.isLocalFile())
            openFile(url.toLocalFile());
    }
}

void MainWindow::on_actionRevert_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        widget->revert();
        MOUSE_POINTER->restoreSelection(widget->selection());
    }
}

bool MainWindow::fileExists(QString path) {
    QFileInfo check_file(path);

    return (check_file.exists() && check_file.isFile());
}

void MainWindow::updateRecentFilesMenu()
{
    ui->menuRecent_Files->clear();

    QList<QVariant> recentFiles = SETTINGS->getRecentFiles();
    QList<QVariant>::iterator i;

    for(i = recentFiles.begin(); i != recentFiles.end(); i++)
    {
        const QString& fileName = (*i).toString();
        if(fileExists(fileName))
        {
            QAction* action = ui->menuRecent_Files->addAction(fileName);
            connect(action, &QAction::triggered, [this, fileName] () {
                openFile(fileName);
            });
        }
    }
}

void MainWindow::on_actionSave_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        saveContent();
    }
}

void MainWindow::on_actionSave_As_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        // Load default filter by image file name.
        QString currentFileName = ui->mdiArea->currentSubWindow()->windowTitle();
        QString suffix = QFileInfo(currentFileName).suffix();

        // Setup file filters
        QStringList filters;
        filters << tr("png (*.png)");
        filters << tr("jpg (*.jpg *.jpeg)");
        filters << tr("bmp (*.bmp)");
        filters << tr("pbm (*.pbm)");
        filters << tr("pgm (*.pgm)");
        filters << tr("ppm (*.ppm)");
        filters << tr("ico (*.ico)");

        // Append exporter plugin formats
        if (m_pluginManager) {
            for (IExporterPlugin* e : m_pluginManager->exporterPlugins()) {
                QStringList exts;
                for (const QString& ext : e->supportedExtensions())
                    exts << "*." + ext;
                filters << QString("%1 (%2)").arg(e->formatName(), exts.join(" "));
            }
        }

        QString defaultFilter;
        if (!suffix.isEmpty())
        {
            foreach (const QString &filter, filters) {
                if (filter.contains(suffix, Qt::CaseInsensitive))
                {
                    defaultFilter = filter;
                    break;
                }
            }
        }
        const int saveFormatIndex = SETTINGS->getSaveFormat().toInt();
        if (defaultFilter.isEmpty() && SETTINGS->getSaveFormatEnabled()
                && saveFormatIndex >= 0 && saveFormatIndex < filters.size())
            defaultFilter = filters.at(saveFormatIndex);
        // HEIC is read-only, so suggest JPEG for iPhone photos.
        if (defaultFilter.isEmpty() && HeifLoader::hasHeifSuffix(widget->imagePath()))
            defaultFilter = filters.at(1);

        // Get fileName from the dialog
        QString fileName = QFileDialog::getSaveFileName(this, tr("Save File"),
            SETTINGS->getSaveFolder(), filters.join(";;"), &defaultFilter);

        // Escape if no fileName
        if (fileName.isEmpty())
            return;

        // Set Save path to previously used location
        if(SETTINGS->getPreviouslyOpenedSave() == true)
        {
            QDir d = QFileInfo(fileName).absoluteDir();
            SETTINGS->setSaveFolder(d.absolutePath());
        }

        // WORKAROUND: Add the extension to the file name manually.
        QString fileNameSuffix = QFileInfo(fileName).suffix();
        if (fileNameSuffix.isEmpty())
        {
            QStringList list = defaultFilter.split(" (");
            if (list.count() == 2)
            {
                fileNameSuffix = list.at(0);
                fileName += "." + fileNameSuffix;
            }
        }
        // Default image quality 100 percent
        int quality = -1;

        // Compression dialog to set the quality
        if(SETTINGS->getCompressionDialogEnabled() && (fileNameSuffix == "jpg" || fileNameSuffix == "jpeg"))
        {
            CompressionDialog dlg;
            dlg.exec();

            // Dialog Accepted
            if(dlg.enableSaveImage)
            {
                quality = dlg.quality();
            }
        }
        // Save image with the selected quality value

        // Check if an exporter plugin handles this extension first
        if (m_pluginManager) {
            const QString ext = QFileInfo(fileName).suffix().toLower();
            for (IExporterPlugin* e : m_pluginManager->exporterPlugins()) {
                if (e->supportedExtensions().contains(ext)) {
                    QString err;
                    if (!e->exportImage(widget->image(), fileName, {}, err))
                        showError(err);
                    else {
                        SETTINGS->addRecentFile(fileName);
                        updateRecentFilesMenu();
                        widget->setImagePath(fileName);
                        ui->mdiArea->currentSubWindow()->setWindowTitle(fileName + " [*]");
                        ui->mdiArea->currentSubWindow()->setWindowModified(false);
                    }
                    return;
                }
            }
        }

        if (saveImage(fileName, quality))
        {
            // Update recents
            SETTINGS->addRecentFile(fileName);
            updateRecentFilesMenu();
            widget->setImagePath(fileName);
            ui->mdiArea->currentSubWindow()->setWindowTitle(fileName + " [*]");
            ui->mdiArea->currentSubWindow()->setWindowModified(false);
        }
        else
            showError(tr("Unable to save image."));
    }
}

bool MainWindow::saveContent()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (!widget)
        return false;

    // HEIC is read-only, so saving one goes through Save As.
    if (widget->imagePath().isEmpty() || HeifLoader::hasHeifSuffix(widget->imagePath()))
    {
        on_actionSave_As_triggered();
        return !ui->mdiArea->currentSubWindow()->isWindowModified();
    }

    if (!saveImage(widget->imagePath(),-1))
    {
        showError(tr("Unable to save image."));
        return false;
    }

    ui->mdiArea->currentSubWindow()->setWindowModified(false);
    return true;
}

bool MainWindow::saveImage(const QString &fileName, int quality)
{
    if (fileName.isEmpty())
        return false;

    PaintWidget *widget = getCurrentPaintWidget();
    if (!widget)
        return false;

    // For JPEG and TIFF, go through GraphicsMagick so the stored EXIF profile
    // is written back into the file.  All other formats fall back to Qt.
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    const bool exifFormat = (suffix == QLatin1String("jpg")  ||
                              suffix == QLatin1String("jpeg") ||
                              suffix == QLatin1String("png")  ||
                              suffix == QLatin1String("tif")  ||
                              suffix == QLatin1String("tiff"));
    const QByteArray exif = widget->exifBlob();

    if (exifFormat && !exif.isEmpty()) {
        try {
            // Convert the current QImage to a GM image via a PNG buffer
            // (same approach used by FilterManager::fromQtImage).
            QByteArray pngBuf;
            QBuffer buffer(&pngBuf);
            buffer.open(QIODevice::WriteOnly);
            QImage stripped = widget->image();
            stripped.setColorSpace(QColorSpace());
            if (!stripped.save(&buffer, "PNG"))
                return false;

            Magick::Blob pngBlob(pngBuf.constData(), static_cast<size_t>(pngBuf.size()));
            Magick::Image gmImage(pngBlob);

            // Re-attach the original EXIF profile
            Magick::Blob exifBlob(exif.constData(), static_cast<size_t>(exif.size()));
            gmImage.profile("EXIF", exifBlob);

            // Set JPEG quality if provided
            if (quality >= 0)
                gmImage.quality(static_cast<size_t>(quality));

            gmImage.write(fileName.toStdString());
            return true;
        } catch (Magick::Exception &) {
            // Fall through to Qt save on GM failure
        }
    }

    return widget->image().save(fileName, nullptr, quality);
}

void MainWindow::on_actionClose_triggered()
{
    handleCloseChildWindow(ui->mdiArea->currentSubWindow());
}

void MainWindow::on_actionClose_all_triggered()
{
    handleCloseTabs();
}

void MainWindow::on_actionPrint_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        QPrinter printer;

        QPrintDialog *dialog = new QPrintDialog(&printer);
        if (dialog->exec() == QDialog::Accepted)
        {
            QPainter painter;
            if (!painter.begin(&printer))
            {
                qWarning("Failed to init printer");
                return;
            }
            PaintWidget *widget = getCurrentPaintWidget();
            if (widget)
            {
                QImage image = widget->image();
                QRect pageRect = printer.pageRect(QPrinter::DevicePixel).toRect();
                QSize scaled = image.size().scaled(pageRect.size(), Qt::KeepAspectRatio);
                QRect destRect(pageRect.topLeft(), scaled);
                painter.drawImage(destRect, image);
            }
            painter.end();
        }
        delete dialog;
    }
}

void MainWindow::on_actionImage_properties_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        imagePropertiesDialog dialog(this);
        if(!widget->imagePath().isEmpty())
        {
            QFileInfo fileInfo(widget->imagePath());

            dialog.setImageName(fileInfo.fileName());
            dialog.setFolder(fileInfo.path());
            dialog.setFileSize(fileInfo.size());
            dialog.setDate(QString("%1").arg(fileInfo.lastModified().toString("dd/MM/yyyy hh:mm")));

            QImageReader reader(widget->imagePath());
            dialog.setFileType(HeifLoader::isHeif(widget->imagePath()) ? QByteArray("heic") : reader.format());
        }
        dialog.setColorCount(widget->image());
        dialog.setSize(widget->image().size());
        int size = widget->image().width() * widget->image().height() * 3;
        dialog.setMemorySize(size);
        dialog.setTotalSize((widget->undoCount()+1)*size);
        dialog.setExifData(widget->exifString());
        dialog.exec();
    }
}

void MainWindow::on_actionQuit_triggered()
{
    if (!handleCloseTabs())
    {
        saveGeometryState();
        qApp->quit();
    }
}

/*

    | EDIT MENU |

*/

void MainWindow::on_actionUndo_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        widget->undo();
        MOUSE_POINTER->restoreSelection(widget->selection());
        updateStatusArea(widget->image().width(),widget->image().height());
    }
}

void MainWindow::on_actionRedo_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        widget->redo();
        MOUSE_POINTER->restoreSelection(widget->selection());
        updateStatusArea(widget->image().width(),widget->image().height());
    }
}

void MainWindow::onCopy()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        QClipboard *clipboard = QApplication::clipboard();
        const QPolygon sel = widget->selection();
        if (sel.isEmpty()) {
            clipboard->setImage(widget->image());
        } else {
            const QRect boundRect = widget->image().rect().intersected(sel.boundingRect());
            if (boundRect.isEmpty())
                return;
            QImage src = widget->image().copy(boundRect);
            // Mask by shape, not point count: a triangle/diamond lasso has
            // four or fewer points but is not a rectangle.
            if (!PaintWidget::isRectSelection(sel)) {
                QImage masked(src.size(), QImage::Format_ARGB32_Premultiplied);
                masked.fill(Qt::transparent);
                QPainter p(&masked);
                if (!p.isActive())
                    return;
                p.setClipPath(PaintWidget::selectionClipPath(
                    QPolygon(sel).translated(-boundRect.topLeft())));
                p.drawImage(0, 0, src);
                p.end();
                clipboard->setImage(masked);
            } else {
                clipboard->setImage(src);
            }
        }
    }
}

void MainWindow::onPaste()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        QClipboard *clipboard = QApplication::clipboard();
        const QMimeData *mimeData = clipboard->mimeData();
        if (mimeData->hasImage())
        {
            on_toolButtonPointer_clicked();
            MOUSE_POINTER->setOverlayImage(clipboard->image());
        }
        else if (mimeData->hasUrls())
        {
            // Clipboard holds file references (e.g. a file copied in a file
            // browser) rather than raw image data. Load the first local
            // image file and paste it as an overlay onto the canvas.
            for (const QUrl &url : mimeData->urls())
            {
                if (!url.isLocalFile())
                    continue;
                const QString fileName = prepareFile(url.toLocalFile());
                if (!fileName.isEmpty())
                {
                    QImageReader reader(fileName);
                    reader.setAutoTransform(true);
                    QImage image = reader.read();
                    if (image.isNull())
                        image = QImage(fileName);
                    if (!image.isNull())
                    {
                        on_toolButtonPointer_clicked();
                        MOUSE_POINTER->setOverlayImage(image);
                    }
                }
                break;
            }
        }
    }
    else
    {
        on_actionPaste_as_new_image_triggered();
    }
}

void MainWindow::on_actionCopy_triggered()
{
    onCopy();
}

void MainWindow::on_actionPaste_triggered()
{
    onPaste();
}

void MainWindow::on_actionPaste_as_new_image_triggered()
{
    QClipboard *clipboard = QApplication::clipboard();
    const QMimeData *mimeData = clipboard->mimeData();
    if(mimeData->hasImage())
    {
        addPaintWidget(createPaintWidget(clipboard->image().size(),Qt::white));
        PaintWidget *widget = getCurrentPaintWidget();
        if (widget)
        {
            widget->setImage(clipboard->image());
        }
    }
    else if (mimeData->hasUrls())
    {
        // Clipboard holds file references (e.g. a file copied in a file
        // browser) rather than raw image data. Open each local image file
        // as a new tab, same as dropping files onto the window.
        for (const QUrl &url : mimeData->urls())
        {
            if (url.isLocalFile())
                openFile(url.toLocalFile());
        }
    }
}

void MainWindow::on_actionClearHistory_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if(widget)
    {
        widget->clearUndoHistory();
        ui->actionUndo->setEnabled(widget->isUndoEnabled());
        ui->actionRedo->setEnabled(widget->isRedoEnabled());
    }
}

void MainWindow::on_actionClearClipboard_triggered()
{
    QClipboard *clipboard = QApplication::clipboard();
    clipboard->clear();
}

/*

    | IMAGE MENU |

*/

void MainWindow::on_actionRGB_Mode_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        ui->actionIndexed_Mode->setChecked(false);
        if (widget->image().format() == QImage::Format_Indexed8)
        {
            widget->setImage(widget->image().convertToFormat(QImage::Format_ARGB32));
        }
    }
    else
    {
        ui->actionRGB_Mode->setChecked(false);
    }
}

void MainWindow::on_actionIndexed_Mode_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        ui->actionRGB_Mode->setChecked(false);
        if (widget->image().format() != QImage::Format_Indexed8)
        {
            widget->setImage(widget->image().convertToFormat(QImage::Format_Indexed8));
        }
    }
    else
    {
        ui->actionIndexed_Mode->setChecked(false);
    }
}

void MainWindow::on_actionDuplicate_triggered()
{
    PaintWidget *oldwidget = getCurrentPaintWidget();
    if (oldwidget)
    {
        addPaintWidget(createPaintWidget(oldwidget->image().size(),Qt::white));
        PaintWidget *widget = getCurrentPaintWidget();
        if (widget)
        {
            widget->setImage(oldwidget->image());
        }
    }
}

void MainWindow::on_actionFlip_Horizontal_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (!widget)
        return;
    const QSize size = widget->image().size();
    const QPolygon sel = widget->selection();
    applyThreadedFilter("flipHorz", 0.0, [size, sel](PaintWidget *w) {
        QPolygon transformed;
        transformed.reserve(sel.size());
        for (const QPoint &pt : sel)
            transformed << QPoint(size.width() - 1 - pt.x(), pt.y());
        w->onSelectionChanged(transformed);
        MOUSE_POINTER->restoreSelection(transformed);
    }, true);
}

void MainWindow::on_actionFlip_Vertical_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (!widget)
        return;
    const QSize size = widget->image().size();
    const QPolygon sel = widget->selection();
    applyThreadedFilter("flipVert", 0.0, [size, sel](PaintWidget *w) {
        QPolygon transformed;
        transformed.reserve(sel.size());
        for (const QPoint &pt : sel)
            transformed << QPoint(pt.x(), size.height() - 1 - pt.y());
        w->onSelectionChanged(transformed);
        MOUSE_POINTER->restoreSelection(transformed);
    }, true);
}

void MainWindow::on_actionRotate_CCW_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (!widget)
        return;
    // Restore selection after rotation by applying the same transformation to the selection points
    const QSize size = widget->image().size();
    const QPolygon sel = widget->selection();
    applyThreadedFilter("rotateCCW", 0.0, [size, sel](PaintWidget *w) {
        if (sel.isEmpty()) {
            MOUSE_POINTER->restoreSelection(QPolygon());
            return;
        }
        QPolygon transformed;
        transformed.reserve(sel.size());
        for (const QPoint &pt : sel)
            transformed << QPoint(pt.y(), size.width() - 1 - pt.x());
        w->onSelectionChanged(transformed);
        MOUSE_POINTER->restoreSelection(transformed);
    }, true);
}

void MainWindow::on_actionRotate_CW_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (!widget)
        return;
    // Restore selection after rotation by applying the same transformation to the selection points
    const QSize size = widget->image().size();
    const QPolygon sel = widget->selection();
    applyThreadedFilter("rotateCW", 0.0, [size, sel](PaintWidget *w) {
        if (sel.isEmpty()) {
            MOUSE_POINTER->restoreSelection(QPolygon());
            return;
        }
        QPolygon transformed;
        transformed.reserve(sel.size());
        for (const QPoint &pt : sel)
            transformed << QPoint(size.height() - 1 - pt.y(), pt.x());
        w->onSelectionChanged(transformed);
        MOUSE_POINTER->restoreSelection(transformed);
    }, true);
}

void MainWindow::on_actionFree_Rotate_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        bool ok;
        double d = QInputDialog::getDouble(this, tr("Set Rotate Degrees"),
                                               tr("Degrees:"), 1.00, 0.0, 360.00, 0, &ok, Qt::WindowFlags(), 1.0);
        if(ok)
        {
            applyThreadedFilter("rotate", d, [this](PaintWidget *w) {
                clearSelection(w);
            }, true);
        }
    }
}

void MainWindow::on_actionImage_Size_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (!widget)
        return;

    NewDialog dialog(this);
    dialog.setWindowTitle(tr("Resize Image"));
    dialog.setMode(NewDialog::ResizeImage);
    dialog.setImageSize(widget->image().size());
    if (dialog.exec() == QDialog::Accepted)
    {
        const QSize newSize = dialog.newImageSize();
        if (newSize.isEmpty())
            return;
        widget->setImage(widget->image().scaled(newSize, Qt::IgnoreAspectRatio,
                                                Qt::SmoothTransformation));
        // Selection coordinates referred to the old dimensions.
        clearSelection(widget);
        updateStatusArea(widget->image().width(), widget->image().height());
    }
}

void MainWindow::on_actionCanvas_Size_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (!widget)
        return;

    NewDialog dialog(this);
    dialog.setWindowTitle(tr("Resize Canvas"));
    dialog.setMode(NewDialog::ResizeCanvas);
    dialog.setImageSize(widget->image().size());
    if (dialog.exec())
    {
        if (dialog.newImageSize().isEmpty())
            return;
        QImage canvas (dialog.newImageSize(), QImage::Format_ARGB32_Premultiplied);
        canvas.fill(dialog.backgroundColor());
        QPoint pos;
        {
            // Floor, not truncation toward zero: centering an image larger
            // than the canvas gives a negative offset, where -3/2 must be
            // -2, not -1.
            const auto centerOffset = [](int canvasSize, int imageSize) {
                return qFloor((canvasSize - imageSize) / 2.0);
            };
            const int centerX = centerOffset(canvas.width(), widget->image().width());
            const int centerY = centerOffset(canvas.height(), widget->image().height());
            QPainter painter(&canvas);
            if (!painter.isActive())
                return;
            switch(dialog.imagePosition())
            {
                case LeftTop:
                    pos = QPoint(0,0);
                    break;
                case CenterTop:
                    pos = QPoint(centerX, 0);
                    break;
                case RightTop:
                    pos = QPoint(canvas.width() - widget->image().width(), 0);
                    break;
                case LeftCenter:
                    pos = QPoint(0, centerY);
                    break;
                case CenterCenter:
                    pos = QPoint(centerX, centerY);
                    break;
                case RightCenter:
                    pos = QPoint(canvas.width() - widget->image().width(), centerY);
                    break;
                case LeftBottom:
                    pos = QPoint(0, canvas.height() - widget->image().height());
                    break;
                case CenterBottom:
                    pos = QPoint(centerX, canvas.height() - widget->image().height());
                    break;
                case RightBottom:
                    pos = QPoint(canvas.width() - widget->image().width(), canvas.height() - widget->image().height());
                    break;
            }
            painter.drawImage(pos, widget->image());
            painter.end();
            widget->setImage(canvas);
            // The image origin may have shifted inside the new canvas.
            clearSelection(widget);
        }
    }
}

void MainWindow::on_actionAutomatic_Crop_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
        applyThreadedFilter("trim", 0.0, [this](PaintWidget *w) {
            clearSelection(w);
        }, true);
}

void MainWindow::on_actionOutside_frame_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        OuterFrameDialog dialog(this);
        if (dialog.exec() == QDialog::Accepted)
        {
            const QImage framed = FilterManager::instance()->outsideFrame(widget->image(),dialog.width(),dialog.color());
            if (!framed.isNull()) {
                widget->setImage(framed);
                clearSelection(widget);
            }
        }
    }
}

void MainWindow::on_actionOutside_drop_shadow_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        dropshadowDialog dialog(this);
        if (dialog.exec() == QDialog::Accepted)
        {
            const QImage shadowed = FilterManager::instance()->dropShadow(widget->image(),dialog.radius(),dialog.padding(),dialog.color(),dialog.offsetx(),dialog.offsety());
            if (!shadowed.isNull()) {
                widget->setImage(shadowed);
                clearSelection(widget);
            }
            dialog.on_buttonBox_accepted();
        }
    }
}

void MainWindow::on_actionTransparent_colour_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        // Set the previous tool so we can revert back to it after finishing transparent colour operation
        m_previousToolSelected = m_toolSelected;

        origImage = widget->image();
        on_toolButtonDropper_clicked();
        transparentDialog = new TransparentDialog();
        QObject::connect(transparentDialog, SIGNAL(previewTransparent(QColor,int)), this, SLOT(onPreviewTransparent(QColor,int)));
        QObject::connect(transparentDialog, SIGNAL(dialogFinished(int)), this, SLOT(onTransparentFinished()));
        QObject::connect(transparentDialog, SIGNAL(dialogAccepted()), this, SLOT(onTransparentAccepted()));
        QObject::connect(transparentDialog, SIGNAL(dialogRejected()), this, SLOT(onTransparentRejected()));
        transparentDialog->setColor(widget->image().pixel(0,0));
        transparentDialog->setWindowFlags(Qt::WindowStaysOnTopHint);
        transparentDialog->show();
    }
}

void MainWindow::onTransparentFinished()
{
    transparentDialog = 0;
    // Restore previous tool
    m_toolSelected = m_previousToolSelected;
    QTimer::singleShot(1000, this, SLOT(refreshTools()));
}

void MainWindow::onTransparentAccepted()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        try {
            widget->setImage(FilterManager::instance()->floodFillOpacity(widget->image(), transparentDialog->color(), transparentDialog->tolerance()));
        } catch (const std::exception &e) {
            showError(tr("Transparent colour failed: %1").arg(QString::fromUtf8(e.what())));
        } catch (...) {
            showError(tr("Transparent colour failed with an unknown error."));
        }
    }
}

void MainWindow::onTransparentRejected()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
        widget->setImageOriginal(origImage);
}

void MainWindow::onPreviewTransparent(QColor color, int tolerance)
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        try {
            widget->setImageOriginal(FilterManager::instance()->floodFillOpacity(origImage, color, tolerance));
        } catch (const std::exception &e) {
            showError(tr("Transparent colour failed: %1").arg(QString::fromUtf8(e.what())));
        } catch (...) {
            showError(tr("Transparent colour failed with an unknown error."));
        }
    }
}

void MainWindow::onTextToolFinished()
{
    m_toolSelected = m_previousToolSelected;
    QTimer::singleShot(1000, this, SLOT(refreshTools()));
}

void MainWindow::on_actionText_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        textDialog dialog(this);
        if(dialog.exec())
        {
            // Set the previous tool so we can revert back to it after text placement
            m_previousToolSelected = m_toolSelected;

            clearToolpalette();
            m_toolSelected = "text";
            PaintWidget *widget = getCurrentPaintWidget();
            if (widget)
            {
                widget->setPaintTool(TEXT_TOOL);
                TEXT_TOOL->setText(dialog.text(), dialog.font(), dialog.color(), dialog.antialias(), dialog.position());
            }
        }
    }
}

void MainWindow::onEditText(const QString& text,const QFont& font, const QColor& color)
{
    textDialog dialog(this);
    dialog.editText(text, font, color);
    if(dialog.exec())
    {
        TEXT_TOOL->setText(dialog.text(), dialog.font(), dialog.color(), dialog.antialias(), dialog.position());
    }
}

/*

    | SELECTION MENU |

*/

void MainWindow::on_actionShow_selection_triggered(bool checked)
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        widget->setSelectionVisible(checked);
        ui->actionCrop->setEnabled(checked && widget->isSelectionVisible());
        ui->actionFill_Rect->setEnabled(checked && widget->isSelectionVisible());
    }
}

void MainWindow::on_actionSelect_all_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        widget->selectAll();
        // Crop/fill/stroke read the PointerTool copy; keep it in sync or
        // they would act on whatever stale selection it still holds.
        MOUSE_POINTER->restoreSelection(widget->selection());
    }
}

void MainWindow::onSelectionChanged(bool visible)
{
    ui->actionCrop->setEnabled(ui->actionShow_selection->isChecked() && visible);
    ui->actionFill_Rect->setEnabled(ui->actionShow_selection->isChecked() && visible);
    ui->actionShow_selection->setChecked(visible);
    // Update selection information in status bar
    if (visible) {
        PaintWidget *widget = getCurrentPaintWidget();
        if (widget && !widget->selection().isEmpty()) {
            const QRect r = widget->selection().boundingRect();
            selectionLbl->setText(tr("(%1, %2) (%3 x %4 pixels)")
                .arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()));
        }
    } else {
        selectionLbl->setText(QString());
    }
}

/*

    | ADJUST MENU |

*/

void MainWindow::on_actionHue_variation_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        HueDialog dlg(this, widget->image());
        QObject::connect(&dlg, SIGNAL(huePreviewChanged(QImage,bool,QColor,int)), this, SLOT(onHuePreviewChanged(QImage,bool,QColor,int)));
        if (dlg.exec())
        {
            if(dlg.isColorizeMethod())
            {
                applyFilteredImage(widget, widget->image(), FilterManager::instance()->colorize(widget->image(), dlg.color()));
            }
            else
            {
                applyFilteredImage(widget, widget->image(), FilterManager::instance()->hue(widget->image(), dlg.degrees()));
            }
        }
    }
}

void MainWindow::onHuePreviewChanged(QImage image, bool colorize, QColor color, int degrees)
{
    HueDialog *dlg = qobject_cast<HueDialog*>(sender());
    if(colorize)
    {
        dlg->setPreviewImage(FilterManager::instance()->colorize(image, color));
    }
    else
    {
        dlg->setPreviewImage(FilterManager::instance()->hue(image, degrees));
    }
}

void MainWindow::on_actionAuto_levels_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("autoLevels");
}

void MainWindow::on_actionAuto_contrast_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("autoContrast");
}

void MainWindow::on_actionNegative_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("negative");
}

void MainWindow::on_actionOpacity_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        bool ok;
        double d = QInputDialog::getDouble(this, tr("Set Image Opacity"),
                                               tr("Opacity:"), 0.5, 0.0, 1.0, 2, &ok, Qt::WindowFlags(), 0.1);
        if(ok)
        {
            applyThreadedFilter("setOpacity", d);
        }
    }
}

/*

    | FILTER MENU |

*/

void MainWindow::on_actionSoften_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("soften");
}

void MainWindow::on_actionBlur_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("blur");
}

void MainWindow::on_actionSharpen_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("sharpen");
}

void MainWindow::on_actionReinforce_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("reinforce");
}

void MainWindow::on_actionDustReduction_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        if(QSysInfo::productType() == "windows")
        {
            applyThreadedFilter("dustreduction");
        }
        else
        {
            applyThreadedFilterMP("dustreduction");
        }
    }
}

void MainWindow::on_actionDespeckle_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("deSpeckle");
}

void MainWindow::on_actionGaussian_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("gaussianNoise");
}

void MainWindow::on_actionImpulse_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        if(QSysInfo::productType() == "windows")
        {
            applyThreadedFilter("impulseNoise");
        }
        else
        {
            applyThreadedFilterMP("impulseNoise");
        }
    }
}

void MainWindow::on_actionLaplacian_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        if(QSysInfo::productType() == "windows")
        {
            applyThreadedFilter("laplacianNoise");
        }
        else
        {
            applyThreadedFilterMP("laplacianNoise");
        }
    }
}

void MainWindow::on_actionPoisson_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        if(QSysInfo::productType() == "windows")
        {
            applyThreadedFilter("poissonNoise");
        }
        else
        {
            applyThreadedFilterMP("poissonNoise");
        }
    }
}

void MainWindow::on_actionGrayScale_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("grayscale");
}

void MainWindow::on_actionOldPhoto_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("oldPhoto");
}

void MainWindow::on_actionSepia_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("sepia");
}

void MainWindow::on_actionEqualize_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("equalizeColours");
}

void MainWindow::on_actionNormalize_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("normalize");
}

void MainWindow::on_actionBlack_and_white_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("blackwhite");
}

void MainWindow::on_actionColour_Threshold_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("colourthreshold");
}

void MainWindow::on_actionOil_Paint_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        if(QSysInfo::productType() == "windows")
        {
            applyThreadedFilter("oil");
        }
        else
        {
            applyThreadedFilterMP("oil");
        }
    }
}

void MainWindow::on_actionCharcoal_Drawing_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("charcoal");
}

void MainWindow::on_actionSolarize_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("solarize");
}

void MainWindow::on_actionPixelate_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("pixelate");
}

void MainWindow::on_actionVignette_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("vignette");
}

void MainWindow::on_actionPosterize_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("posterize");
}

void MainWindow::on_actionPixel_Scatter_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("pixelScatter");
}

void MainWindow::on_actionSketch_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("sketch");
}

void MainWindow::on_actionMotion_blur_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("motionBlur");
}

void MainWindow::on_actionSwirl_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
   applyThreadedFilter("swirl");
}

void MainWindow::on_actionWave_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("wave");
}

void MainWindow::on_actionImplode_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("implode");
}

void MainWindow::on_actionExplode_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("explode");
}

void MainWindow::on_actionCrop_To_Center_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("cropToCenter", 0.0, [this](PaintWidget *w) {
        clearSelection(w);
    }, true);
}

void MainWindow::on_actionAdd_Simple_Frame_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("simpleFrame", 0.0, [this](PaintWidget *w) {
        clearSelection(w);
    }, true);
}

void MainWindow::on_action3D_frame_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("advFrame", 0.0, [this](PaintWidget *w) {
        clearSelection(w);
    }, true);
}

void MainWindow::on_actionEmboss_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("emboss");
}

void MainWindow::on_actionMonoChromatic_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    applyThreadedFilter("monoChromeEdges");
}

/*

    | VIEW MENU |

*/

void MainWindow::on_actionFilterbar_triggered()
{
    if(ui->toolBar->isVisible())
    {
        ui->toolBar->hide();
    }
    else
    {
        ui->toolBar->show();
    }
}

void MainWindow::on_actionToolpalette_triggered()
{
    if(ui->dockWidget_palette->isVisible())
    {
        ui->dockWidget_palette->hide();
        ui->dockWidgetSettings->hide();
    }
    else
    {
        ui->dockWidget_palette->show();
        ui->dockWidgetSettings->show();
    }
}

void MainWindow::on_actionShow_grid_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        bool enabled = widget->isGridEnabled();
        // Only show cell width dialog if we are about to show the grid
        if(!enabled)
        {
            bool ok;
            int i = QInputDialog::getInt(this, tr("Set Grid size"),
                                                   tr("Cell width"), 1, 1.0, 999, 1, &ok);
            if(ok)
            {
                widget->showGrid(i);
                ui->actionShow_grid->setChecked(true);
            }
            else
            {
                ui->actionShow_grid->setChecked(false);
            }
        }
        else
        {
            widget->showGrid(1);
            ui->actionShow_grid->setChecked(false);
        }
    }
    else
    {
        ui->actionShow_grid->setChecked(false);
    }
}

void MainWindow::on_actionGrid_settings_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (!widget)
        return;

    bool ok;
    int currentSize = widget->isGridEnabled() ? widget->gridWidth() : 1;
    int i = QInputDialog::getInt(this, tr("Grid Settings"),
                                 tr("Cell width"), currentSize, 1, 999, 1, &ok);
    if (ok)
    {
        // If grid is already shown, turn it off so showGrid() can re-enable it with new size
        if (widget->isGridEnabled())
            widget->showGrid(0);
        widget->showGrid(i);
        ui->actionShow_grid->setChecked(true);
    }
}

void MainWindow::on_actionShow_rulers_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget) {
        bool visible = !widget->isRulersVisible();
        widget->showRulers(visible);
        ui->actionShow_rulers->setChecked(visible);
        SETTINGS->setValue("showRulers", visible);
    } else {
        ui->actionShow_rulers->setChecked(false);
    }
}

void MainWindow::on_actionGmicQt_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (!widget) return;

    // Save current canvas to a temp PNG file
    QTemporaryFile inputFile(QDir::tempPath() + "/photoflare_gmic_in_XXXXXX.png");
    inputFile.setAutoRemove(false);
    if (!inputFile.open()) {
        QMessageBox::warning(this, tr("G'MIC-Qt"), tr("Failed to create temporary input file."));
        return;
    }
    const QString inputPath = inputFile.fileName();
    inputFile.close();
    if (!widget->image().save(inputPath, "PNG")) {
        QFile::remove(inputPath);
        QMessageBox::warning(this, tr("G'MIC-Qt"), tr("Failed to save image for G'MIC-Qt."));
        return;
    }

    // Output temp file
    const QString outputPath = inputPath + "_out.png";

    // Locate the gmic-qt binary. Check next to the application executable first
    // (preferred, namespaced name), then fall back to PATH.
    // On Windows the build bat renames the output to gmic_photoflare_qt.exe.
    // A plain gmic_qt / gmic_qt.exe on PATH is also accepted as a fallback so
    // that users who have a system-installed gmic-qt can still use it.
#ifdef Q_OS_WIN
    const QString gmicBinName         = "gmic_photoflare_qt.exe";
    const QString gmicBinNameFallback  = "gmic_qt.exe";
#else
    const QString gmicBinName         = "gmic_photoflare_qt";
    const QString gmicBinNameFallback  = "gmic_qt";
#endif
    QString gmicBin = QDir(QCoreApplication::applicationDirPath()).filePath(gmicBinName);
    if (!QFile::exists(gmicBin)) {
        // Try the namespaced name on PATH, then the plain upstream name.
        if (!QStandardPaths::findExecutable(gmicBinName).isEmpty()) {
            gmicBin = gmicBinName;
        } else if (!QStandardPaths::findExecutable(gmicBinNameFallback).isEmpty()) {
            gmicBin = gmicBinNameFallback;
        } else {
            QMessageBox::warning(this, tr("G'MIC-Qt"),
                tr("gmic_photoflare_qt not found. Please install G'MIC-Qt or place the gmic_photoflare_qt binary next to photoflare."));
            QFile::remove(inputPath);
            return;
        }
    }

    // Launch gmic_qt with the input image; options must come before the input file
    // because the standalone host's arg parser greedily consumes all remaining
    // positional args once it sees the first non-option argument.
    QProcess proc;
    proc.start(gmicBin, {"-o", outputPath, inputPath});
    proc.waitForFinished(-1);

    if (proc.exitCode() != 0) {
        // Non-zero exit = actual failure (bad args, crash, etc.)
        QMessageBox::warning(this, tr("G'MIC-Qt"),
            tr("gmic_qt.exe failed (exit code %1):\n%2")
            .arg(proc.exitCode())
            .arg(QString::fromLocal8Bit(proc.readAllStandardError())));
        QFile::remove(inputPath);
        QFile::remove(outputPath);
        return;
    }

    if (!QFile::exists(outputPath)) {
        // User cancelled the G'MIC dialog — nothing to do
        QFile::remove(inputPath);
        return;
    }

    // Load result and apply via undo-aware helper
    QImage result(outputPath);
    if (!result.isNull()) {
        applyFilteredImage(widget, widget->image(), result);
    }

    QFile::remove(inputPath);
    QFile::remove(outputPath);
}

void MainWindow::getPrevZoomFromScale(QString scaletext)
{
    int count = this->zoomCombo->count();
    for(int i=count;i>0;i--)
    {
        int a = this->zoomCombo->itemText(i-1).replace("%","").toInt();
        int b = scaletext.replace("%","").toInt();

        if((a != 0) && a < b)
        {
            this->zoomCombo->setCurrentIndex(i);
            break;
        }
    }
}

void MainWindow::getNextZoomFromScale(QString scaletext)
{
    int count = this->zoomCombo->count();
    for(int i=1;i<count;i++)
    {
        int a = this->zoomCombo->itemText(i).replace("%","").toInt();
        int b = scaletext.replace("%","").toInt();

        if((a != 0) && a > b)
        {
            this->zoomCombo->setCurrentIndex(i);
            break;
        }
    }
}

void MainWindow::on_actionZoom_in_triggered()
{
    if(this->zoomCombo->currentIndex()==0)
    {
        getNextZoomFromScale(this->zoomCombo->currentText());
    }
    else
    {
        if(this->zoomCombo->currentIndex()+1 < this->zoomCombo->count() && this->zoomCombo->currentIndex()>0)
        {
            this->zoomCombo->setCurrentIndex(this->zoomCombo->currentIndex()+1);
        }

        if(this->zoomCombo->currentText() == "")
        {
            this->zoomCombo->setCurrentIndex(this->zoomCombo->currentIndex()+1);
        }
    }

    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        widget->setScale(this->zoomCombo->currentText());
    }
}

void MainWindow::on_actionZoom_out_triggered()
{
    if(this->zoomCombo->currentIndex()==0)
    {
        getPrevZoomFromScale(this->zoomCombo->currentText());
    }

    if(this->zoomCombo->currentIndex()-1 > 1)
    {
        this->zoomCombo->setCurrentIndex(this->zoomCombo->currentIndex()-1);
    }

    if(this->zoomCombo->currentText() == "")
    {
        this->zoomCombo->setCurrentIndex(this->zoomCombo->currentIndex()-1);
    }

    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        widget->setScale(this->zoomCombo->currentText());
    }
}

void MainWindow::on_actionOriginal_size_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        this->zoomCombo->setCurrentIndex(9);
        widget->setScale(this->zoomCombo->currentText());
    }
}

void MainWindow::on_actionAuto_zoom_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        widget->autoScale();
    }
}

void MainWindow::on_actionFull_screen_triggered()
{
    if(this->isFullScreen())
    {
        this->setWindowState(Qt::WindowMaximized);
        ui->actionFull_screen->setChecked(false);
    }
    else
    {
        this->showFullScreen();
        ui->actionFull_screen->setChecked(true);
    }
}

/*

    | TOOLS MENU |

*/

void MainWindow::on_actionAutomate_Batch_triggered()
{
    batchDialog *dialog = new batchDialog(this);
    if (dialog->exec() == QDialog::Accepted)
    {
        QThread *thread = new QThread();
        BatchProcessWorker *worker = new BatchProcessWorker();
        worker->setParams(dialog);
        worker->setParent(this);
        worker->moveToThread(thread);

        connect(thread, SIGNAL(started()), worker, SLOT(process()));
        connect(worker, SIGNAL(fileProcessFinished(QString,QImage)), this, SLOT(batchProcess_fileProcessFinished(QString,QImage)));
        connect(worker, SIGNAL(batchProgress(int,int)), this, SLOT(batchProcess_batchProgress(int,int)));

        BatchProgress *progress = new BatchProgress(this);
        connect(worker, SIGNAL(batchProgress(int,int)), progress, SLOT(progress(int,int)));
        connect(progress, SIGNAL(cancelled()), worker, SLOT(cancel()), Qt::DirectConnection);
        progress->show();

        thread->start();
    }
}

void MainWindow::batchProcess_fileProcessFinished(QString file, QImage image)
{
    if (QFileInfo::exists(file)
            && QMessageBox::question(this, tr("Overwrite File"),
                   tr("%1 already exists. Overwrite it?").arg(file),
                   QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
    {
        return;
    }

    addPaintWidget(createPaintWidget(image.size(),Qt::white));
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        widget->setImage(image);
    }

    if(saveImage(file,-1))
    {
        if (widget)
            widget->setImagePath(file);
        ui->mdiArea->currentSubWindow()->setWindowTitle(file + " [*]");
        ui->mdiArea->currentSubWindow()->setWindowModified(false);
    }
    else
        showError(tr("Unable to save image."));
}

void MainWindow::batchProcess_batchProgress(int index,int total)
{
    if(index < total)
    {
        this->setWindowTitle(QString("Photoflare - %1/%2 (%3%)").arg(index).arg(total).arg(int(100 * static_cast<float>(index)/static_cast<float>(total))));
    }
    else
    {
        this->setWindowTitle(QString("Photoflare"));
    }
}

void MainWindow::on_actionPreferences_triggered()
{
    prefsDialog = new PrefsDialog(this);
    QObject::connect(prefsDialog, &PrefsDialog::themeChanged, this, &MainWindow::onThemeChanged);
    QObject::connect(prefsDialog, &PrefsDialog::languageChanged, this, &MainWindow::onLanguageChanged);
    QObject::connect(prefsDialog, &PrefsDialog::dockLayoutChanged, this, &MainWindow::onDockLayoutChanged);
    prefsDialog->show();
}

void MainWindow::loadTranslator(const QString &langCode)
{
    if (m_translator) {
        qApp->removeTranslator(m_translator);
        delete m_translator;
        m_translator = nullptr;
    }
    if (m_qtTranslator) {
        qApp->removeTranslator(m_qtTranslator);
        delete m_qtTranslator;
        m_qtTranslator = nullptr;
    }

    m_translator = new QTranslator(this);
    QStringList paths = QStandardPaths::standardLocations(QStandardPaths::AppDataLocation);
    paths.prepend(QCoreApplication::applicationDirPath());
    #ifdef APP_PREFIX
        // Hardcoded fallback in case XDG_DATA_DIRS doesn't include the install prefix's share dir.
        paths.append(QStringLiteral(APP_PREFIX) + "/share/" + QCoreApplication::applicationName());
    #endif
    for (int i = 0; i < paths.length(); i++) {
        QFileInfo check_file(paths[i] + "/languages/" + langCode + ".qm");
        if (check_file.exists() && check_file.isFile()) {
            if (m_translator->load(langCode + ".qm", paths[i] + "/languages/")) {
                break;
            }
        }
    }
    qApp->installTranslator(m_translator);

    // Qt's own dialogs and standard buttons (e.g. the "OK"/"Cancel" text on
    // QDialogButtonBox, QMessageBox, QColorDialog, QFileDialog) are translated
    // via Qt's own "qtbase" catalog, not the application's translation file.
    // Without loading it, those strings stay in English even when the rest
    // of the UI is translated. The .pro file bundles qtbase_<lang>.qm next to
    // our own .qm files so deployed builds (no Qt SDK installed) still work;
    // fall back to the Qt SDK's own translations directory for dev builds
    // where that bundling step hasn't been (re-)run yet.
    m_qtTranslator = new QTranslator(this);
    bool qtTranslatorLoaded = false;
    for (int i = 0; i < paths.length() && !qtTranslatorLoaded; i++) {
        QFileInfo check_file(paths[i] + "/languages/qtbase_" + langCode + ".qm");
        if (check_file.exists() && check_file.isFile()) {
            qtTranslatorLoaded = m_qtTranslator->load(QStringLiteral("qtbase_") + langCode, paths[i] + "/languages/");
        }
    }
    if (!qtTranslatorLoaded) {
        const QString qtTranslationsPath = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
        qtTranslatorLoaded = m_qtTranslator->load(QLocale(langCode), QStringLiteral("qtbase"), QStringLiteral("_"), qtTranslationsPath)
                          || m_qtTranslator->load(QStringLiteral("qtbase_") + langCode, qtTranslationsPath);
    }
    if (qtTranslatorLoaded) {
        qApp->installTranslator(m_qtTranslator);
    }
}

void MainWindow::onLanguageChanged(const QString &langCode)
{
    loadTranslator(langCode);
}

void MainWindow::onDockLayoutChanged()
{
    if(SETTINGS->getDockLayout() == "1")
    {
        addDockWidget(Qt::LeftDockWidgetArea, ui->dockWidget_palette);
        addDockWidget(Qt::LeftDockWidgetArea, ui->dockWidgetSettings);
    }
    else
    {
        addDockWidget(Qt::RightDockWidgetArea, ui->dockWidget_palette);
        addDockWidget(Qt::RightDockWidgetArea, ui->dockWidgetSettings);
    }
}

void MainWindow::changeEvent(QEvent *e)
{
    QMainWindow::changeEvent(e);
    if (e->type() == QEvent::LanguageChange) {
        ui->retranslateUi(this);
        batchLbl->setText(tr("Ready"));
    }
}

void MainWindow::on_actionPlugins_triggered()
{
    PluginDialog dialog(m_pluginManager, this);
    connect(&dialog, &PluginDialog::filterRequested,
            this, &MainWindow::showFilterDialog);
    dialog.exec();
}

/*

    | HELP MENU |

*/

void MainWindow::on_actionCheck_for_updates_triggered()
{
    checkupdateDialog cud(this);
    cud.exec();
}

void MainWindow::on_actionDonate_triggered()
{
    QString link = "https://photoflare.io/donate/";
    QDesktopServices::openUrl(QUrl(link));
}

void MainWindow::on_actionPhotoFlare_Studio_triggered()
{
    QString link = "https://photoflare.io/studio";
    QDesktopServices::openUrl(QUrl(link));
}

void MainWindow::on_actionAbout_triggered()
{
    aboutDialog dialog(this);
    dialog.exec();
}

/*

    | TOOLPALETTE |

*/

void MainWindow::clearToolpalette()
{
    ui->toolButtonPointer->setChecked(false);
    ui->toolButtonDropper->setChecked(false);
    ui->toolButtonWand->setChecked(false);
    ui->toolButtonLine->setChecked(false);
    ui->toolButtonPaintBucket->setChecked(false);
    ui->toolButtonSprayCan->setChecked(false);
    ui->toolButtonPaintBrush->setChecked(false);
    ui->toolButtonPaintBrushAdv->setChecked(false);
    ui->toolButtonStamp->setChecked(false);
    ui->toolButtonBlur->setChecked(false);
    ui->toolButtonEraser->setChecked(false);
    ui->toolButtonSmudge->setChecked(false);

    m_ptSettingsWidget->setVisible(false);
    m_pbSettingsWidget->setVisible(false);
    m_pbAdvSettingsWidget->setVisible(false);
    m_scSettingsWidget->setVisible(false);
    m_lineSettingsWidget->setVisible(false);
    m_magicWandSettingsWidget->setVisible(false);
    m_stampSettingsWidget->setVisible(false);
    m_blurSettingsWidget->setVisible(false);
    m_eraserSettingsWidget->setVisible(false);
    m_smudgeSettingsWidget->setVisible(false);
}

//Make sure the selected tool is re-enabled when we create/open an image
void MainWindow::refreshTools()
{
    if(m_toolSelected == "pointer")
    {
        on_toolButtonPointer_clicked();
    }
    else if(m_toolSelected == "dropper")
    {
        on_toolButtonDropper_clicked();
    }
    else if(m_toolSelected == "wand")
    {
        on_toolButtonWand_clicked();
    }
    else if(m_toolSelected == "line")
    {
        on_toolButtonLine_clicked();
    }
    else if(m_toolSelected == "paintBucket")
    {
        on_toolButtonPaintBucket_clicked();
    }
    else if(m_toolSelected == "sprayCan")
    {
        on_toolButtonSprayCan_clicked();
    }
    else if(m_toolSelected == "paintBrush")
    {
        on_toolButtonPaintBrush_clicked();
    }
    else if(m_toolSelected == "paintBrushAdv")
    {
        on_toolButtonPaintBrushAdv_clicked();
    }
    else if(m_toolSelected == "stamp")
    {
        on_toolButtonStamp_clicked();
    }
    else if(m_toolSelected == "blur")
    {
        on_toolButtonBlur_clicked();
    }
    else if(m_toolSelected == "eraser")
    {
        on_toolButtonEraser_clicked();
    }
    else if(m_toolSelected == "smudge")
    {
        on_toolButtonSmudge_clicked();
    }
}

void MainWindow::on_toolButtonPointer_clicked()
{
    clearToolpalette();
    m_toolSelected = "pointer";
    ui->toolButtonPointer->setChecked(true);
    m_ptSettingsWidget->setVisible(true);
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget) {
        widget->setPaintTool(MOUSE_POINTER);
        MOUSE_POINTER->restoreSelection(widget->selection());
    }
}

namespace {
// The PointerTool only knows the selection shape it created itself. For a
// SelectAll/MagicWand selection it holds just the bounding box, so when
// the widget selection is a non-rectangle with the same bounds, its shape
// is the mask to use.
QPolygon effectiveMask(PaintWidget *widget, const QRect &rect, const QPolygon &maskPoly)
{
    const QPolygon sel = widget->selection();
    if (!sel.isEmpty() && !PaintWidget::isRectSelection(sel)
            && sel.boundingRect() == rect.normalized())
        return sel;
    return maskPoly;
}
} // namespace

void MainWindow::on_actionCrop_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (!widget)
        return;
    // Act on the widget selection (SelectAll/MagicWand never reached the
    // PointerTool), syncing the PointerTool copy before and after.
    const QPolygon sel = widget->selection();
    if (sel.isEmpty()
            || widget->image().rect().intersected(sel.boundingRect()).isEmpty())
        return;
    MOUSE_POINTER->restoreSelection(sel);
    onCrop(sel.boundingRect(),
           PaintWidget::isRectSelection(sel) ? QPolygon() : sel);
    clearSelection(widget);
}

void MainWindow::onCrop(const QRect& rect, const QPolygon& maskPoly)
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        const QRect crop = widget->image().rect().intersected(rect.normalized());
        if (crop.isEmpty())
            return; // selection entirely outside the image: no-op
        const QPolygon mask = effectiveMask(widget, rect, maskPoly);
        QImage result = widget->image().copy(crop);
        if (!mask.isEmpty() && !PaintWidget::isRectSelection(mask)) {
            QImage masked(result.size(), QImage::Format_ARGB32_Premultiplied);
            masked.fill(Qt::transparent);
            QPainter p(&masked);
            if (!p.isActive())
                return;
            p.setClipPath(PaintWidget::selectionClipPath(
                QPolygon(mask).translated(-crop.topLeft())));
            p.drawImage(0, 0, result);
            p.end();
            result = masked;
        }
        widget->setImage(result);
        updateStatusArea(widget->image().width(),widget->image().height());
    }
}

void MainWindow::on_actionFill_Rect_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (!widget)
        return;
    const QPolygon sel = widget->selection();
    if (sel.isEmpty()
            || widget->image().rect().intersected(sel.boundingRect()).isEmpty())
        return;
    MOUSE_POINTER->restoreSelection(sel);
    // PointerTool's fill colour tracks the primary colour.
    onFillRect(sel.boundingRect(), ui->colorBoxWidget->primaryColor(),
               PaintWidget::isRectSelection(sel) ? QPolygon() : sel);
    clearSelection(widget);
}

void MainWindow::onFillRect(const QRect& rect, const QColor& fillColor, const QPolygon& maskPoly)
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        QImage tmpImage = widget->image();
        const QRect fillRect = tmpImage.rect().intersected(rect.normalized());
        if (fillRect.isEmpty())
            return;
        const QPolygon mask = effectiveMask(widget, rect, maskPoly);
        QPainter painter;
        if (!painter.begin(&tmpImage))
        {
            qWarning("Failed to begin QPainter");
            return;
        }
        if (!mask.isEmpty() && !PaintWidget::isRectSelection(mask))
            painter.setClipPath(PaintWidget::selectionClipPath(mask));
        painter.fillRect(fillRect, fillColor);
        painter.end();
        widget->setImage(tmpImage);
    }
}

void MainWindow::on_actionStroke_and_fill_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (!widget)
        return;
    const QPolygon sel = widget->selection();
    if (sel.isEmpty()
            || widget->image().rect().intersected(sel.boundingRect()).isEmpty())
        return;
    MOUSE_POINTER->restoreSelection(sel);
    onStrokeRect(sel.boundingRect(), ui->colorBoxWidget->primaryColor(),
                 m_ptSettingsWidget->strokeWidth(),
                 PaintWidget::isRectSelection(sel) ? QPolygon() : sel);
    clearSelection(widget);
}

void MainWindow::onStrokeRect(const QRect& rect, const QColor& fillColor, const int& strokeWidth, const QPolygon& maskPoly)
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        QImage tmpImage = widget->image();
        const QRect fillRect = tmpImage.rect().intersected(rect.normalized());
        if (fillRect.isEmpty())
            return;
        const QPolygon mask = effectiveMask(widget, rect, maskPoly);
        QPainter painter;
        if (!painter.begin(&tmpImage))
        {
            qWarning("Failed to begin QPainter");
            return;
        }
        QPainterPath path;
        if (!mask.isEmpty() && !PaintWidget::isRectSelection(mask)) {
            // Stroke the boundary itself; no clip expansion here.
            path.addPolygon(mask);
            path.closeSubpath();
        } else {
            // Stroke the pixel-edge rect so the right/bottom border is not
            // drawn through the centre of the last column/row.
            const QRect bounds = rect.normalized();
            path.addRect(QRectF(bounds));
        }
        QPen strokePen(fillColor, strokeWidth);
        painter.strokePath(path, strokePen);
        painter.end();
        widget->setImage(tmpImage);
    }
}

void MainWindow::on_toolButtonDropper_clicked()
{
    clearToolpalette();
    m_toolSelected = "dropper";
    ui->toolButtonDropper->setChecked(true);
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
        widget->setPaintTool(COLOUR_PICKER);
}

void MainWindow::onPickPrimaryColor(const QPoint& pos)
{
    PaintWidget *widget = getCurrentPaintWidget();
    if(widget)
    {
        const QImage& image = widget->image();
        // Make sure we are inside the image area
        if(pos.x() >= 0 && pos.x() < image.width() && pos.y() >= 0 && pos.y() < image.height())
        {
            const QColor& color = image.pixel(pos);
            if(transparentDialog)
            {
                transparentDialog->setColor(color.rgb());
            }
            else
            {
                ui->colorBoxWidget->setPrimaryColor(color);
            }
        }
    }
}

void MainWindow::onPickSecondaryColor(const QPoint& pos)
{
    PaintWidget *widget = getCurrentPaintWidget();
    if(widget)
    {
        const QImage& image = widget->image();
        // Make sure we are inside the image area
        if(pos.x() >= 0 && pos.x() < image.width() && pos.y() >= 0 && pos.y() < image.height())
        {
            const QColor& color = image.pixel(pos);
            ui->colorBoxWidget->setSecondaryColor(color);
        }
    }
}

void MainWindow::on_toolButtonWand_clicked()
{
    clearToolpalette();
    m_toolSelected = "wand";
    ui->toolButtonWand->setChecked(true);
    m_magicWandSettingsWidget->setVisible(true);
    onMagicWandSettingsChanged();
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
        widget->setPaintTool(MAGIC_WAND);
}

void MainWindow::onSelectPrimaryColor(const QPoint& pos, int tolerance, bool color)
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget) {
        const QPolygon sel = FilterManager::instance()->selectArea(widget->image(), pos, tolerance, color);
        MAGIC_WAND->setSelection(sel);
        // Keep the PointerTool copy in sync so crop/fill/stroke (including
        // its right-click menu) act on the wand selection, not a stale one.
        MOUSE_POINTER->restoreSelection(sel);
    }
}

void MainWindow::on_toolButtonLine_clicked()
{
    clearToolpalette();
    m_toolSelected = "line";
    ui->toolButtonLine->setChecked(true);
    m_lineSettingsWidget->setVisible(true);
    onLineSettingsChanged();
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
        widget->setPaintTool(LINE_TOOL);
}

void MainWindow::on_toolButtonPaintBucket_clicked()
{
    clearToolpalette();
    m_toolSelected = "paintBucket";
    ui->toolButtonPaintBucket->setChecked(true);
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
        widget->setPaintTool(PAINT_BUCKET);
}

void MainWindow::onFloodFillPrimaryColor(const QPoint& pos)
{
    const QColor color = ui->colorBoxWidget->primaryColor();
    PaintWidget *widget = getCurrentPaintWidget();
    if (!widget)
        return;

    const QImage snapshot = widget->image();
    const QPolygon sel = widget->selection();

    QThread *thread = new QThread();
    FloodFillWorker *worker = new FloodFillWorker();
    worker->setImage(snapshot);
    worker->setPos(pos);
    worker->setColor(color);
    worker->moveToThread(thread);

    const QPointer<PaintWidget> guard(widget);
    const quint64 generation = widget->imageGeneration();
    connect(thread, &QThread::started, worker, &FloodFillWorker::process);
    connect(worker, &FloodFillWorker::finished, this,
            [this, guard, generation, snapshot, sel](QImage filled) {
        // Discard if the tab closed or the canvas changed meanwhile; the
        // filled snapshot would otherwise overwrite the newer edits.
        if (guard && !filled.isNull() && guard->imageGeneration() == generation) {
            if (!sel.isEmpty()) {
                QImage result = snapshot;
                QPainter p(&result);
                if (p.isActive()) {
                    p.setCompositionMode(QPainter::CompositionMode_Source);
                    p.setClipPath(PaintWidget::selectionClipPath(sel));
                    p.drawImage(0, 0, filled);
                    p.end();
                    filled = result;
                }
            }
            guard->setImage(filled);
        }
        batchLbl->setText(tr("Ready"));
    });
    connect(worker, &FloodFillWorker::finished, thread, &QThread::quit);
    connect(thread, &QThread::finished, worker, &QObject::deleteLater);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();

    batchLbl->setText(tr("Working..."));
}

void MainWindow::onFloodFillSecondaryColor(const QPoint& pos)
{
    const QColor color = ui->colorBoxWidget->secondaryColor();
    PaintWidget *widget = getCurrentPaintWidget();
    if (!widget)
        return;

    const QImage snapshot = widget->image();
    const QPolygon sel = widget->selection();

    QThread *thread = new QThread();
    FloodFillWorker *worker = new FloodFillWorker();
    worker->setImage(snapshot);
    worker->setPos(pos);
    worker->setColor(color);
    worker->moveToThread(thread);

    const QPointer<PaintWidget> guard(widget);
    const quint64 generation = widget->imageGeneration();
    connect(thread, &QThread::started, worker, &FloodFillWorker::process);
    connect(worker, &FloodFillWorker::finished, this,
            [this, guard, generation, snapshot, sel](QImage filled) {
        // Discard if the tab closed or the canvas changed meanwhile; the
        // filled snapshot would otherwise overwrite the newer edits.
        if (guard && !filled.isNull() && guard->imageGeneration() == generation) {
            if (!sel.isEmpty()) {
                QImage result = snapshot;
                QPainter p(&result);
                if (p.isActive()) {
                    p.setCompositionMode(QPainter::CompositionMode_Source);
                    p.setClipPath(PaintWidget::selectionClipPath(sel));
                    p.drawImage(0, 0, filled);
                    p.end();
                    filled = result;
                }
            }
            guard->setImage(filled);
        }
        batchLbl->setText(tr("Ready"));
    });
    connect(worker, &FloodFillWorker::finished, thread, &QThread::quit);
    connect(thread, &QThread::finished, worker, &QObject::deleteLater);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();

    batchLbl->setText(tr("Working..."));
}

void MainWindow::on_toolButtonSprayCan_clicked()
{
    clearToolpalette();
    m_toolSelected = "sprayCan";
    ui->toolButtonSprayCan->setChecked(true);
    m_scSettingsWidget->setVisible(true);
    onSprayCanSettingsChanged();

    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
        widget->setPaintTool(SPRAY_CAN);
}

void MainWindow::on_toolButtonPaintBrush_clicked()
{
    clearToolpalette();
    m_toolSelected = "paintBrush";
    ui->toolButtonPaintBrush->setChecked(true);
    m_pbSettingsWidget->setVisible(true);

    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
        widget->setPaintTool(PAINT_BRUSH);
}

void MainWindow::on_toolButtonPaintBrushAdv_clicked()
{
    clearToolpalette();
    m_toolSelected = "paintBrushAdv";
    ui->toolButtonPaintBrushAdv->setChecked(true);
    m_pbAdvSettingsWidget->setVisible(true);
    onPaintBrushAdvSettingsChanged();

    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
        widget->setPaintTool(PAINT_BRUSH_ADV);

}

void MainWindow::on_toolButtonStamp_clicked()
{
    clearToolpalette();
    m_toolSelected = "stamp";
    ui->toolButtonStamp->setChecked(true);
    m_stampSettingsWidget->setVisible(true);
    onStampSettingsChanged();

    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
        widget->setPaintTool(STAMP_TOOL);
}

void MainWindow::on_toolButtonBlur_clicked()
{
    clearToolpalette();
    m_toolSelected = "blur";
    ui->toolButtonBlur->setChecked(true);
    m_blurSettingsWidget->setVisible(true);
    onBlurSettingsChanged();

    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
        widget->setPaintTool(BLUR_TOOL);

}

void MainWindow::on_toolButtonEraser_clicked()
{
    clearToolpalette();
    m_toolSelected = "eraser";
    ui->toolButtonEraser->setChecked(true);
    m_eraserSettingsWidget->setVisible(true);
    onEraserSettingsChanged();

    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
        widget->setPaintTool(ERASER_TOOL);
}

void MainWindow::on_toolButtonSmudge_clicked()
{
    clearToolpalette();
    m_toolSelected = "smudge";
    ui->toolButtonSmudge->setChecked(true);
    m_smudgeSettingsWidget->setVisible(true);
    onSmudgeSettingsChanged();

    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
        widget->setPaintTool(SMUDGE_TOOL);
}

/*

    | TOOLPALETTE SETTINGS CHANGED |

*/

void MainWindow::onPointerToolSettingsChanged()
{
    MOUSE_POINTER->setStrokeWidth(m_ptSettingsWidget->strokeWidth());
    MOUSE_POINTER->setStroke(m_ptSettingsWidget->stroke());
    MOUSE_POINTER->setFill(m_ptSettingsWidget->fill());
    PointerTool::SelectionShape shape = PointerTool::RECT;
    if (m_ptSettingsWidget->selectionIsLasso())
        shape = PointerTool::LASSO;
    else if (m_ptSettingsWidget->selectionIsEllipse())
        shape = PointerTool::ELLIPSE;
    MOUSE_POINTER->setSelectionShape(shape);
}

void MainWindow::onPaintBrushSettingsChanged()
{
    PAINT_BRUSH->setWidth(m_pbSettingsWidget->brushWidth());
    PAINT_BRUSH->setAntialiasing(m_pbSettingsWidget->antialiasing());
    PAINT_BRUSH->setCapStyle(m_pbSettingsWidget->brushCapStyle());
    PAINT_BRUSH->setPressure(m_pbSettingsWidget->brushPressure());
}

void MainWindow::onPaintBrushAdvSettingsChanged()
{
    PAINT_BRUSH_ADV->setWidth(m_pbAdvSettingsWidget->brushWidth());
    PAINT_BRUSH_ADV->setBrushPixmap(m_pbAdvSettingsWidget->brushPixmap());
    PAINT_BRUSH_ADV->setPressure(m_pbAdvSettingsWidget->pressure());
    PAINT_BRUSH_ADV->setFade(m_pbAdvSettingsWidget->fade());
    PAINT_BRUSH_ADV->setStep(m_pbAdvSettingsWidget->step());
}

void MainWindow::onSprayCanSettingsChanged()
{
    SPRAY_CAN->setRadius(m_scSettingsWidget->radius());
    SPRAY_CAN->setPressure(m_scSettingsWidget->pressure());
    SPRAY_CAN->setDispersion(m_scSettingsWidget->dispersion());
    SPRAY_CAN->setRainbow(m_scSettingsWidget->rainbow());
}

void MainWindow::onLineSettingsChanged()
{
    LINE_TOOL->setWidth(m_lineSettingsWidget->width());
    LINE_TOOL->setOpacity(m_lineSettingsWidget->opacity());
    LINE_TOOL->setAntialias(m_lineSettingsWidget->antialias());
    LINE_TOOL->setStyle(m_lineSettingsWidget->style());
    LINE_TOOL->setArrowStyle(m_lineSettingsWidget->arrowStyle());
}

void MainWindow::onMagicWandSettingsChanged()
{
    MAGIC_WAND->setTolerance(m_magicWandSettingsWidget->tolerance());
    MAGIC_WAND->setColor(m_magicWandSettingsWidget->color());
}

void MainWindow::onStampSettingsChanged()
{
    STAMP_TOOL->setRadius(m_stampSettingsWidget->radius());
    STAMP_TOOL->setPressure(m_stampSettingsWidget->pressure());
    STAMP_TOOL->setStep(m_stampSettingsWidget->step());
    STAMP_TOOL->setFixed(m_stampSettingsWidget->fixed());
    STAMP_TOOL->setPrecise(m_stampSettingsWidget->precise());
    STAMP_TOOL->setDiffuse(m_stampSettingsWidget->diffuse());
}

void MainWindow::onBlurSettingsChanged()
{
    BLUR_TOOL->setRadius(m_blurSettingsWidget->radius());
    BLUR_TOOL->setPressure(m_blurSettingsWidget->pressure());
}

void MainWindow::onEraserSettingsChanged()
{
    ERASER_TOOL->setWidth(m_eraserSettingsWidget->radius());
    ERASER_TOOL->setCapStyle(m_eraserSettingsWidget->capStyle());
}

void MainWindow::onSmudgeSettingsChanged()
{
    SMUDGE_TOOL->setRadius(m_smudgeSettingsWidget->radius());
    SMUDGE_TOOL->setPressure(m_smudgeSettingsWidget->pressure());
}

/*

    | WINDOW FUNCTIONS |

*/

void MainWindow::clearStatusArea()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (!widget) {
        updateStatusArea(0,0);
    }
}

void MainWindow::updateStatusArea(int width, int height)
{
    ui->statusBar->removeWidget(imagesizeLbl);
    imagesizeLbl = new QLabel(QString::number(width)+" x "+QString::number(height));
    if(width == 0 && height == 0)
    {
        imagesizeLbl = new QLabel(QString());
    }
    ui->statusBar->addWidget(imagesizeLbl);
}

void MainWindow::onMultiWindowModeChanged(bool multiWindowMode)
{
    if(multiWindowMode)
    {
        ui->mdiArea->setViewMode(QMdiArea::SubWindowView);
    }
    else
    {
        ui->mdiArea->setViewMode(QMdiArea::TabbedView);
    }
}

void MainWindow::onSubWindowActivated(QMdiSubWindow *window)
{
    // Reset clone stamp position so it doesn't carry over between workspaces
    STAMP_TOOL->reset();
    // Only refresh tools when a real subwindow is activated. When window is
    // null (e.g. focus moved to a dock widget or toolbar), calling refreshTools()
    // triggers clearToolpalette() which hides the focused settings widget, causing
    // Qt to propagate focus back into the MDI area and auto-activate the first
    // subwindow instead of keeping the user's selection.
    if (!window)
        return;
    // Set the previously selected tool as active
    refreshTools();

    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        QString scale = QString::number(static_cast<int>(widget->getScale()*100)).append("%");
        int index = this->zoomCombo->findText(scale);
        if(index < 0)
        {
            this->zoomCombo->setItemText(0, scale);
            this->zoomCombo->setCurrentIndex(0);
        }
        else
        {
            this->zoomCombo->setCurrentIndex(index);
        }
        updateStatusArea(widget->image().width(),widget->image().height());
        ui->actionUndo->setEnabled(widget->isUndoEnabled());
        ui->actionRedo->setEnabled(widget->isRedoEnabled());

        // Set view grid checked status
        if(widget->isGridEnabled())
        {
            ui->actionShow_grid->setChecked(true);
        }
        else
        {
            ui->actionShow_grid->setChecked(false);
        }

        // Set view rulers checked status
        ui->actionShow_rulers->setChecked(widget->isRulersVisible());

        // Set view selection checked status
        bool selectionVisible = widget->isSelectionVisible() && !widget->selection().isEmpty();
        ui->actionShow_selection->setChecked(selectionVisible);
        ui->actionCrop->setEnabled(selectionVisible);
        ui->actionFill_Rect->setEnabled(selectionVisible);

        // Set image mode checked status
        bool isIndexed = widget->image().format() == QImage::Format_Indexed8;
        ui->actionIndexed_Mode->setChecked(isIndexed);
        ui->actionRGB_Mode->setChecked(!isIndexed);

        // Set view toolbar checked status
        if(ui->toolBar->isVisible())
        {
            ui->actionFilterbar->setChecked(true);
        }
        else
        {
            ui->actionFilterbar->setChecked(false);
        }

        // Set view toolPalette checked status
        if(ui->dockWidget_palette->isVisible())
        {
            ui->actionToolpalette->setChecked(true);
        }
        else
        {
            ui->actionToolpalette->setChecked(false);
        }
    }
    else
    {
        updateStatusArea(0, 0);
    }
}

void MainWindow::setWindowSize()
{
    bool maximize = SETTINGS->isMaximizeWindow();

    if (maximize)
    {
        this->setWindowState(Qt::WindowMaximized);
    }
    else
    {
        QRect geometry = SETTINGS->customWindowGeometry();
        if (geometry.isValid())
            this->setGeometry(geometry);
    }

    // Restore toolbar and dock widget positions/configuration.
    // This supersedes the manual dock-layout fallback in setupWorkspace().
    QByteArray state = SETTINGS->mainWindowState();
    if (!state.isEmpty()) {
        this->restoreState(state);
        // Sync menu checkmarks with actual visibility after restore.
        ui->actionFilterbar->setChecked(ui->toolBar->isVisible());
        ui->actionToolpalette->setChecked(ui->dockWidget_palette->isVisible());
    }

    // Restore primary and secondary colours.
    ui->colorBoxWidget->setPrimaryColor(SETTINGS->getPrimaryColor());
    ui->colorBoxWidget->setSecondaryColor(SETTINGS->getSecondaryColor());

    // Restore tool settings panel state.
    m_ptSettingsWidget->loadSettings();
    m_pbSettingsWidget->loadSettings();
    m_pbAdvSettingsWidget->loadSettings();
    m_scSettingsWidget->loadSettings();
    m_lineSettingsWidget->loadSettings();
    m_magicWandSettingsWidget->loadSettings();
    m_stampSettingsWidget->loadSettings();
    m_blurSettingsWidget->loadSettings();
    m_eraserSettingsWidget->loadSettings();
    m_smudgeSettingsWidget->loadSettings();
    // Apply loaded settings to all tools (checkboxes don't trigger settingsChanged on setChecked).
    onPointerToolSettingsChanged();
    onPaintBrushSettingsChanged();
    onPaintBrushAdvSettingsChanged();
    onSprayCanSettingsChanged();
    onLineSettingsChanged();
    onMagicWandSettingsChanged();
    onStampSettingsChanged();
    onBlurSettingsChanged();
    onEraserSettingsChanged();
    onSmudgeSettingsChanged();

    // Restore selected tool.
    m_toolSelected = SETTINGS->getSelectedTool();
    refreshTools();
}

void MainWindow::addChildWindow(PaintWidget *widget)
{
    ui->mdiArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    ui->mdiArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    QMdiSubWindow *mdiSubWindow = ui->mdiArea->addSubWindow(widget);
    QString title = widget->imagePath().isEmpty() ? untitledTabName() : widget->imagePath();
    title = title + " [*]";
    mdiSubWindow->setWindowTitle(title);
    mdiSubWindow->installEventFilter(this);
    mdiSubWindow->show();

    const QPointer<PaintWidget> widgetGuard(widget);
    const QPointer<QMdiSubWindow> subWindowGuard(mdiSubWindow);
    connect(widget, &PaintWidget::contentChanged, [widgetGuard, subWindowGuard, this] () {
        if (!widgetGuard || !subWindowGuard)
            return;
        if (!subWindowGuard->isWindowModified())
            subWindowGuard->setWindowModified(true);

        ui->actionSave->setEnabled(widgetGuard->isUndoEnabled());

        ui->actionUndo->setEnabled(widgetGuard->isUndoEnabled());
        ui->actionRedo->setEnabled(widgetGuard->isRedoEnabled());
    });
    refreshTools();
}

bool MainWindow::handleCloseChildWindow(QMdiSubWindow *subWindow)
{
    if (!subWindow)
        return false;

    ui->mdiArea->setActiveSubWindow(subWindow);

    if (subWindow->isWindowModified())
    {
        int buttonCode = QMessageBox::question(this, tr("Unsaved Changes"), tr("Save changes before leaving?"),
                                               QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Cancel);

        if (buttonCode == QMessageBox::Cancel)
        {
            return true;
        }
        else if (buttonCode == QMessageBox::Yes)
        {
            // Keep the image open if the save failed or was cancelled.
            if (!saveContent())
                return true;
        }
    }
    subWindow->setWindowModified(false);

    // Clear Undo History just before we close the tab
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        widget->clearUndoHistory();
        ui->actionUndo->setEnabled(widget->isUndoEnabled());
        ui->actionRedo->setEnabled(widget->isRedoEnabled());
    }
    subWindow->close();

    clearStatusArea();

    return false;
}

bool MainWindow::handleCloseTabs()
{
    QList<QMdiSubWindow *> windows = ui->mdiArea->subWindowList();

    for (int i = 0; i < windows.size(); ++i)
    {
       QMdiSubWindow *subWindow = windows.at(i);
        if(subWindow->isWindowModified())
        {
            if (handleCloseChildWindow(subWindow))
               return true;
        }
        else
        {
           subWindow->close();
           qCritical() << "Close event";qCritical() << "Close event";
        }
    }

    return false;
}

void MainWindow::saveGeometryState()
{
    // Save maximized window state if user maximizes the window manually.
    if (this->isMaximized())
    {
        SETTINGS->setMaximizeWindow(true);
    }
    else if (!SETTINGS->isMaximizeWindow()) // Save custom window geometry.
    {
        SETTINGS->setCustomWindowGeometry(this->geometry());
    }
    // Save toolbar and dock widget positions/configuration.
    SETTINGS->setMainWindowState(this->saveState());

    // Save primary and secondary colours.
    SETTINGS->setPrimaryColor(ui->colorBoxWidget->primaryColor());
    SETTINGS->setSecondaryColor(ui->colorBoxWidget->secondaryColor());

    // Save selected tool.
    SETTINGS->setSelectedTool(m_toolSelected);

    // Save tool settings panel state.
    m_ptSettingsWidget->saveSettings();
    m_pbSettingsWidget->saveSettings();
    m_pbAdvSettingsWidget->saveSettings();
    m_scSettingsWidget->saveSettings();
    m_lineSettingsWidget->saveSettings();
    m_magicWandSettingsWidget->saveSettings();
    m_stampSettingsWidget->saveSettings();
    m_blurSettingsWidget->saveSettings();
    m_eraserSettingsWidget->saveSettings();
    m_smudgeSettingsWidget->saveSettings();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!handleCloseTabs())
    {
        saveGeometryState();
    }
    else
    {
        event->ignore();
    }
}

void MainWindow::createKeyboardShortcuts()
{
    //File Menu
    ui->actionNew->setShortcut(QString("Ctrl+N"));
    ui->actionOpen->setShortcut(QString("Ctrl+O"));
    ui->actionSave->setShortcut(QString("Ctrl+S"));
    ui->actionSave_As->setShortcut(QString("Ctrl+Shift+S"));
    ui->actionPrint->setShortcut(QString("Ctrl+P"));
    ui->actionClose->setShortcut(QString("Ctrl+Shift+W"));
    ui->actionQuit->setShortcut(QString("Ctrl+Q"));
    //Edit Menu
    ui->actionCut->setShortcut(QString("Ctrl+X")); //not implemented
    ui->actionCopy->setShortcut(QString("Ctrl+C"));
    ui->actionPaste->setShortcut(QString("Ctrl+V"));
    ui->actionPaste_as_new_image->setShortcut(QString("Ctrl+Shift+V"));
    ui->actionUndo->setShortcut(QString("Ctrl+Z"));
    ui->actionRedo->setShortcut(QString("Ctrl+Y"));
    ui->actionImage_properties->setShortcut(QString("Ctrl+J"));
    //Image Menu
    ui->actionDuplicate->setShortcut(QString("Ctrl+U"));
    ui->actionImage_Size->setShortcut(QString("Ctrl+H"));
    ui->actionCrop->setShortcut(QString("Ctrl+Shift+H"));
    ui->actionFill_Rect->setShortcut(QString("Ctrl+B"));
    // Selection Menu
    ui->actionSelect_all->setShortcut(QString("Ctrl+A"));
    //View Menu
    ui->actionToolpalette->setShortcut(QString("Ctrl+L"));
    ui->actionZoom_in->setShortcut(QKeySequence::ZoomIn);
    ui->actionZoom_out->setShortcut(QKeySequence::ZoomOut);
    ui->actionOriginal_size->setShortcut(QString("Ctrl+0"));
    ui->actionAuto_zoom->setShortcut(QString("Ctrl+Shift+0"));
    ui->actionFull_screen->setShortcut(QString("Ctrl+F"));
}

/*

    | CANVAS FUNCTIONS |

*/

PaintWidget *MainWindow::createPaintWidget(const QString &imagePath) const
{
    return new PaintWidget(imagePath);
}

PaintWidget *MainWindow::createPaintWidget(const QSize &imageSize, const QColor &color) const
{
    return new PaintWidget(imageSize,color);
}

void MainWindow::addPaintWidget(PaintWidget *widget)
{
    widget->autoScale();
    widget->showRulers(SETTINGS->value("showRulers", false).toBool());

    connect(widget, &PaintWidget::zoomChanged, [this] (float scale) {
        this->zoomCombo->setItemText(0, QString::number(static_cast<int>(scale*100)).append("%"));
        this->zoomCombo->setCurrentIndex(0);
    });
    connect(widget, &PaintWidget::selectionChanged, this, &MainWindow::onSelectionChanged);
    addChildWindow(widget);
}

PaintWidget* MainWindow::getCurrentPaintWidget()
{
    PaintWidget *widget = nullptr;
    if(ui->mdiArea->currentSubWindow())
    {
        widget = static_cast<PaintWidget *>(ui->mdiArea->currentSubWindow()->widget());
    }
    return widget;
}

void MainWindow::onShowHotspotsTriggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        widget->setHotspotVisble(true);
    }
}

void MainWindow::onOverlayCommitted()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
        widget->clearStrokeSnapshot();
}

/*

    | TOOLBAR ONLY FUNCTIONS |

*/

void MainWindow::onZoomChanged(const QString& scale)
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
        widget->setScale(scale);
}

void MainWindow::on_actionBrightplus_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
        applyThreadedFilter("brightplus");
}

void MainWindow::on_actionBrightminus_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
        applyThreadedFilter("brightminus");
}

void MainWindow::on_actionContrastplus_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();

    if (widget)
    {
        if(QSysInfo::productType() == "windows")
        {
            applyThreadedFilter("contrastplus");
        }
        else
        {
            applyThreadedFilterMP("contrastplus");
        }
    }
}

void MainWindow::on_actionContrastminus_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        if(QSysInfo::productType() == "windows")
        {
            applyThreadedFilter("contrastminus");
        }
        else
        {
            applyThreadedFilterMP("contrastminus");
        }
    }
}

void MainWindow::on_actionSaturationplus_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        if(QSysInfo::productType() == "windows")
        {
            applyThreadedFilter("saturationplus");
        }
        else
        {
            applyThreadedFilterMP("saturationplus");
        }
    }
}

void MainWindow::on_actionSaturationminus_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        if(QSysInfo::productType() == "windows")
        {
            applyThreadedFilter("saturationminus");
        }
        else
        {
            applyThreadedFilterMP("saturationminus");
        }
    }
}

void MainWindow::on_actionGammaCorrectplus_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        if(QSysInfo::productType() == "windows")
        {
            applyThreadedFilter("gammacorrectplus");
        }
        else
        {
            applyThreadedFilterMP("gammacorrectplus");
        }
    }
}

void MainWindow::on_actionGammaCorrectminus_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        if(QSysInfo::productType() == "windows")
        {
            applyThreadedFilter("gammacorrectminus");
        }
        else
        {
            applyThreadedFilterMP("gammacorrectminus");
        }
    }
}

void MainWindow::on_actionGradient_triggered()
{
    PaintWidget *widget = getCurrentPaintWidget();
    if (widget)
    {
        GradientDialog dlg(this);
        if(dlg.exec())
        {
                QImage image = widget->image();
                QPoint startPoint;
                QPoint stopPoint;
                switch (dlg.direction()) {
                case N:
                    startPoint.setX(image.width()/2);startPoint.setY(0);
                    stopPoint.setX(image.width()/2);stopPoint.setY(image.height());
                    break;
                case NE:
                    startPoint.setX(image.width());startPoint.setY(0);
                    stopPoint.setX(0);stopPoint.setY(image.height());
                    break;
                case E:
                    startPoint.setX(image.width());startPoint.setY(image.height()/2);
                    stopPoint.setX(0);stopPoint.setY(image.height()/2);
                    break;
                case SE:
                    startPoint.setX(image.width());startPoint.setY(image.height());
                    stopPoint.setX(0);stopPoint.setY(0);
                    break;
                case S:
                    startPoint.setX(image.width()/2);startPoint.setY(image.height());
                    stopPoint.setX(image.width()/2);stopPoint.setY(0);
                    break;
                case SW:
                    startPoint.setX(0);startPoint.setY(image.height());
                    stopPoint.setX(image.width());stopPoint.setY(0);
                    break;
                case W:
                    startPoint.setX(0);startPoint.setY(image.height()/2);
                    stopPoint.setX(image.width());stopPoint.setY(image.height()/2);
                    break;
                case NW:
                    startPoint.setX(0);startPoint.setY(0);
                    stopPoint.setX(image.width());stopPoint.setY(image.height());
                    break;
                }
                applyFilteredImage(widget, image, FilterManager::instance()->gradient(image, startPoint, stopPoint, dlg.startColor(), dlg.stopColor()));
        }
    }
}

/*

    | MISC FUNCTIONS |

*/

bool MainWindow::eventFilter(QObject * obj, QEvent * e)
{
    switch (e->type())
    {
        case QEvent::Close:
        {
            QMdiSubWindow * subWindow = dynamic_cast<QMdiSubWindow*>(obj);
            Q_ASSERT (subWindow != NULL);
            if(handleCloseChildWindow(subWindow))
            {
                e->ignore();
                return true;
            }
            subWindow->widget()->deleteLater();
            break;
        }
        default:
            qt_noop();
    }
    return QObject::eventFilter(obj, e);
}

void MainWindow::showError(const QString &message)
{
    QMessageBox::critical(this, tr("Error"), message);
}

// This method disables actions that are not yet implemented.
void MainWindow::disableUnimplementedActions(bool hide)
{
    if(hide == true)
    {
        foreach(QAction* action, ui->menuEdit->actions())
        { if (action->isSeparator()) ui->menuEdit->removeAction(action);}

        foreach(QAction* action, ui->menuSelection->actions())
        { if (action->isSeparator()) ui->menuSelection->removeAction(action);}

        foreach(QAction* action, ui->menuAdjust->actions())
        { if (action->isSeparator()) ui->menuAdjust->removeAction(action);}

        ui->actionAged_effect->setVisible(false);
        ui->actionAntialiasing->setVisible(false);
        ui->actionAutomatic_transparency->setVisible(false);
        ui->actionBounding_box->setVisible(false);
        ui->actionBright_Contrast->setVisible(false);
        ui->actionCenter->setVisible(false);
        ui->actionClear->setVisible(false);
        ui->actionColour_balance->setVisible(false);
        ui->actionContract->setVisible(false);
        ui->actionCopy_shape->setVisible(false);
        ui->actionCopyright->setVisible(false);
        ui->actionCut->setVisible(false);
        ui->actionDefine_pattern->setVisible(false);
        ui->actionDithering->setVisible(false);
        ui->actionDuotone->setVisible(false);
        ui->actionExpand->setVisible(false);
        ui->actionExport_as_icon->setVisible(false);
        ui->actionFade->setVisible(false);
        ui->actionFill_with_pattern->setVisible(false);
        ui->actionFit_Image->setVisible(false);
        ui->actionFit_ratio->setVisible(false);
        ui->actionGamma_correct->setVisible(false);
        ui->actionHue_Saturation->setVisible(false);
        ui->actionInformation->setVisible(false);
        ui->actionInvert->setVisible(false);
        ui->actionLevels->setVisible(false);
        ui->actionLoad_shape->setVisible(false);
        ui->actionManual_settings->setVisible(false);
        ui->actionMore_highlights->setVisible(false);
        ui->actionMore_shadows->setVisible(false);
        ui->actionOptimized_Clipping->setVisible(false);
        ui->actionOther->setVisible(false);
        ui->actionOptions->setVisible(false);
        ui->actionPaste_and_text_bounding_box->setVisible(false);
        ui->actionPaste_shape->setVisible(false);
        ui->actionPaste_special->setVisible(false);
        ui->actionRelief->setVisible(false);
        ui->actionReplace_colour->setVisible(false);
        ui->actionReplace_colour_range->setVisible(false);
        ui->actionSave_shape->setVisible(false);
        ui->actionSelect_all->setVisible(true);
        ui->actionSet_shape->setVisible(false);
        ui->actionSet_wallpaper->setVisible(false);
        ui->actionSkew->setVisible(false);
        ui->actionSnap_to_grid->setVisible(false);
        ui->actionStroke_and_fill->setVisible(false);
        ui->actionStylize->setVisible(false);
        ui->actionSwap_RGB_channel->setVisible(false);
        ui->actionTexture->setVisible(false);
        ui->actionTransform->setVisible(false);
        ui->actionTransform_2->setVisible(false);
        ui->actionTransparency_mask->setVisible(false);
        ui->actionValidate->setVisible(false);
    }
    else
    {
        ui->actionAged_effect->setEnabled(false);
        ui->actionAntialiasing->setEnabled(false);
        ui->actionAutomatic_transparency->setEnabled(false);
        ui->actionBounding_box->setEnabled(false);
        ui->actionBright_Contrast->setEnabled(false);
        ui->actionCenter->setEnabled(false);
        ui->actionClear->setEnabled(false);
        ui->actionColour_balance->setEnabled(false);
        ui->actionContract->setEnabled(false);
        ui->actionCopy_shape->setEnabled(false);
        ui->actionCopyright->setEnabled(false);
        ui->actionCut->setEnabled(false);
        ui->actionDefine_pattern->setEnabled(false);
        ui->actionDithering->setEnabled(false);
        ui->actionDuotone->setEnabled(false);
        ui->actionExpand->setEnabled(false);
        ui->actionExport_as_icon->setEnabled(false);
        ui->actionFade->setEnabled(false);
        ui->actionFill_with_pattern->setEnabled(false);
        ui->actionFit_Image->setEnabled(false);
        ui->actionFit_ratio->setEnabled(false);
        ui->actionGamma_correct->setEnabled(false);
        ui->actionHue_Saturation->setEnabled(false);
        ui->actionInformation->setEnabled(false);
        ui->actionInvert->setEnabled(false);
        ui->actionLevels->setEnabled(false);
        ui->actionLoad_shape->setEnabled(false);
        ui->actionManual_settings->setEnabled(false);
        ui->actionMore_highlights->setEnabled(false);
        ui->actionMore_shadows->setEnabled(false);
        ui->actionOptimized_Clipping->setEnabled(false);
        ui->actionOther->setEnabled(false);
        ui->actionOptions->setEnabled(false);
        ui->actionPaste_and_text_bounding_box->setEnabled(false);
        ui->actionPaste_shape->setEnabled(false);
        ui->actionPaste_special->setEnabled(false);
        ui->actionRelief->setEnabled(false);
        ui->actionReplace_colour->setEnabled(false);
        ui->actionReplace_colour_range->setEnabled(false);
        ui->actionSave_shape->setEnabled(false);
        ui->actionSet_shape->setEnabled(false);
        ui->actionSet_wallpaper->setVisible(false);
        ui->actionSkew->setEnabled(false);
        ui->actionSnap_to_grid->setEnabled(false);
        ui->actionStroke_and_fill->setEnabled(false);
        ui->actionStylize->setEnabled(false);
        ui->actionSwap_RGB_channel->setEnabled(false);
        ui->actionTexture->setEnabled(false);
        ui->actionTransform->setEnabled(false);
        ui->actionTransform_2->setEnabled(false);
        ui->actionTransparency_mask->setEnabled(false);
        ui->actionValidate->setEnabled(false);
    }
}

static QString iconPath(const QString &lightPath, bool dark)
{
    if (!dark)
        return lightPath;
    QString p = lightPath;
    p.replace(QLatin1String(":/icons/"),       QLatin1String(":/icons-dark/"));
    p.replace(QLatin1String(":/toolpalette/"), QLatin1String(":/toolpalette-dark/"));
    p.replace(QLatin1String(":/pixmaps/"),     QLatin1String(":/pixmaps-dark/"));
    p.replace(QLatin1String(":/brushes/"),     QLatin1String(":/brushes-dark/"));
    p.replace(QLatin1String(":/lines/"),       QLatin1String(":/lines-dark/"));
    p.replace(QLatin1String(":/cursors/"),     QLatin1String(":/cursors-dark/"));
    return p;
}

void MainWindow::applyTabStyle()
{
    const bool dark = Theme::isDark(Theme::modeFromSetting(SETTINGS->getTheme()));
    const QPalette pal = dark ? Theme::darkPalette() : Theme::lightPalette();
    const QString selectedBg = dark ? QStringLiteral("#505050") : QStringLiteral("#ffffff");

    // Workspace behind the documents (visible when no image is open).
    ui->mdiArea->setBackground(QBrush(dark ? QColor(0x1e, 0x1e, 0x1e) : QColor(0xd8, 0xd8, 0xd8)));

    // Tab height follows the system DPI, with a minimum of 30px.
    const int tabHeight = qMax(30, qRound(30.0 * ui->mdiArea->logicalDpiY() / 96.0));
    ui->mdiArea->setStyleSheet(QString(
        "QTabBar { background: %2; }"
        "QTabBar::tab { height: %1px; padding: 0 12px; background: %3; color: %4;"
        "  border: 1px solid %5; border-bottom: none; }"
        "QTabBar::tab:selected { background: %6; border-bottom: 2px solid %7; }"
        "QTabBar::tab:hover:!selected { background: %8; }")
        .arg(tabHeight)
        .arg(pal.color(QPalette::Window).name())
        .arg(pal.color(QPalette::Button).name())
        .arg(pal.color(QPalette::ButtonText).name())
        .arg(dark ? QStringLiteral("#555555") : QStringLiteral("#c0c0c0"))
        .arg(selectedBg)
        .arg(pal.color(QPalette::Highlight).name())
        .arg(dark ? QStringLiteral("#464646") : QStringLiteral("#eeeeee")));
}

void MainWindow::onThemeChanged()
{
    Theme::apply(Theme::modeFromSetting(SETTINGS->getTheme()));
    applyIconTheme();
}

void MainWindow::applyIconTheme()
{
    const bool dark = Theme::isDark(Theme::modeFromSetting(SETTINGS->getTheme()));

    applyTabStyle();

    // Toolpalette checked/hover style
    const QString darkToolButtonStyle =
        "QToolButton { border: none; }"
        "QToolButton:hover   { background: #555; border-radius:4px; border: 1px solid #666; }"
        "QToolButton:checked { background: #555; border-radius:4px; border: 1px solid #444; }";
    const QString lightToolButtonStyle =
        "QToolButton { border: none; }"
        "QToolButton:hover   { background: #ddd; border-radius:4px; border: 1px solid #eee; }"
        "QToolButton:checked { background: #ddd; border-radius:4px; border: 1px solid #c0c2c2; }";
    const QString &toolButtonStyle = dark ? darkToolButtonStyle : lightToolButtonStyle;

    ui->dockWidgetContentsToolpalette->setStyleSheet(toolButtonStyle);
    ui->dockWidgetContents->setStyleSheet(toolButtonStyle);
    // Toolbar 1 actions
    ui->actionNew->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/new.png", dark)));
    ui->actionOpen->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/open.png", dark)));
    ui->actionSave->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/save.png", dark)));
    ui->actionPrint->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/print.png", dark)));
    ui->actionUndo->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/undo.png", dark)));
    ui->actionRedo->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/redo.png", dark)));
    ui->actionCopy->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/copy.png", dark)));
    ui->actionPaste->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/paste.png", dark)));
    ui->actionPaste_as_new_image->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/pasteasnew.png", dark)));
    ui->actionZoom_in->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/zoomin.png", dark)));
    ui->actionZoom_out->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/zoomout.png", dark)));
    ui->actionOriginal_size->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/originalsize.png", dark)));
    ui->actionAuto_zoom->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/autozoom.png", dark)));
    ui->actionAuto_zoom->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/autozoom.png", dark)));
    ui->actionImage_Size->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/imgsize.png", dark)));
    ui->actionCanvas_Size->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/cansize.png", dark)));
    ui->actionTransparent_colour->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/trans.png", dark)));
    ui->actionText->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/text.png", dark)));
    ui->actionShow_selection->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/show.png", dark)));
    ui->actionGrid_settings->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/grid.png", dark)));
    ui->actionAutomate_Batch->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/batch.png", dark)));
    ui->actionPreferences->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/pref.png", dark)));
    ui->actionScan->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/scan.png", dark)));
    ui->actionRGB_Mode->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/rgb.png", dark)));
    ui->actionIndexed_Mode->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar1/index.png", dark)));
    // Toolbar 2 actions
    ui->actionFlip_Vertical->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/flipV.png", dark)));
    ui->actionFlip_Horizontal->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/flipH.png", dark)));
    ui->actionAuto_levels->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/autolevel.png", dark)));
    ui->actionAuto_contrast->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/autobright.png", dark)));
    ui->actionHue_variation->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/hue.png", dark)));
    ui->actionSoften->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/soften.png", dark)));
    ui->actionSharpen->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/sharpen.png", dark)));
    ui->actionBrightminus->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/brightness-.png", dark)));
    ui->actionBrightplus->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/brightness+.png", dark)));
    ui->actionContrastminus->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/contrast-.png", dark)));
    ui->actionContrastplus->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/contrast+.png", dark)));
    ui->actionSaturationminus->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/saturation-.png", dark)));
    ui->actionSaturationplus->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/saturation+.png", dark)));
    ui->actionGammaCorrectminus->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/gammacorrect-.png", dark)));
    ui->actionGammaCorrectplus->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/gammacorrect+.png", dark)));
    ui->actionGrayScale->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/grayscale.png", dark)));
    ui->actionOldPhoto->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/old_photo.png", dark)));
    ui->actionDustReduction->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/dustreduction.png", dark)));
    ui->actionBlur->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/blur.png", dark)));
    ui->actionReinforce->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/reinforce.png", dark)));
    ui->actionGradient->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/gradient.png", dark)));
    ui->actionRotate_CCW->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/rotateCCW.png", dark)));
    ui->actionRotate_CW->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/rotateCW.png", dark)));
    ui->actionSepia->setIcon(QIcon(iconPath(":/icons/assets/icons/toolbar2/sepia.png", dark)));
    // Tool palette buttons
    ui->toolButtonEraser->setIcon(QIcon(iconPath(":/toolpalette/assets/toolpalette_icons/Eraser.png", dark)));
    ui->toolButtonSprayCan->setIcon(QIcon(iconPath(":/toolpalette/assets/toolpalette_icons/Spraycan.png", dark)));
    ui->toolButtonPointer->setIcon(QIcon(iconPath(":/toolpalette/assets/toolpalette_icons/Pointer.png", dark)));
    ui->toolButtonLine->setIcon(QIcon(iconPath(":/toolpalette/assets/toolpalette_icons/Line.png", dark)));
    ui->toolButtonWand->setIcon(QIcon(iconPath(":/toolpalette/assets/toolpalette_icons/Wand.png", dark)));
    ui->toolButtonPaintBrush->setIcon(QIcon(iconPath(":/toolpalette/assets/toolpalette_icons/PaintBrush.png", dark)));
    ui->toolButtonPaintBrushAdv->setIcon(QIcon(iconPath(":/toolpalette/assets/toolpalette_icons/PaintBrush-Plus.png", dark)));
    ui->toolButtonBlur->setIcon(QIcon(iconPath(":/toolpalette/assets/toolpalette_icons/Blur.png", dark)));
    ui->toolButtonSmudge->setIcon(QIcon(iconPath(":/toolpalette/assets/toolpalette_icons/Smudge.png", dark)));
    ui->toolButtonStamp->setIcon(QIcon(iconPath(":/toolpalette/assets/toolpalette_icons/Stamp.png", dark)));
    ui->toolButtonPaintBucket->setIcon(QIcon(iconPath(":/toolpalette/assets/toolpalette_icons/Bucket.png", dark)));
    ui->toolButtonDropper->setIcon(QIcon(iconPath(":/toolpalette/assets/toolpalette_icons/ColourPicker.png", dark)));
    if (m_ptSettingsWidget)
        m_ptSettingsWidget->setIconTheme(dark);
}
