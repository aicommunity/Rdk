#include <QScrollArea>
#include "UiDensity.h"
#include <QTimer>
#include "UWatchTab.h"
#include "UContextHelp.h"
#include "../../Core/Application/ProjectSettingsOutput.h"
#include "UWatch.h"
#include "ui_UWatchTab.h"
#include "UGuiTelemetry.h"
#include "Plot/PlotDataAdapter.h"
#include "Plot/PlotSettingsSidePanel.h"
#include "Plot/PlotSurface.h"
#include "Plot/UWatchLayoutDialog.h"
#include "Plot/UWatchSeriesWizard.h"
#include "Plot/UWatchQuickAddDialog.h"
#include "Plot/PlotWatchUndoCommands.h"
#include "Plot/WatchPropertyDndPayload.h"
#include "Plot/WatchTemplateStore.h"
#include "Plot/WatchDebug.h"
#include "../../Core/Serialize/USerStorageXML.h"
#include "../../Core/Application/UApplication.h"

#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QElapsedTimer>
#include <QShortcut>
#include <QKeySequence>
#include <QFileDialog>
#include <QDialogButtonBox>
#include <QPlainTextEdit>
#include <QLabel>
#include <QDir>
#include <QDateTime>
#include <QMessageBox>
#include <QCursor>
#include <QToolTip>
#include <QUndoStack>
#include <QToolBar>
#include <QtGlobal>
#include <cstdio>



UWatchTab::UWatchTab(QWidget *parent, RDK::UApplication* app) :
    UVisualControllerWidget(parent, app),
    ui(new Ui::UWatchTab)
{
    ui->setupUi(this);
    colSplitter = nullptr;
    m_undoStack = new QUndoStack(this);
    UContextHelp::assign("watch-window.html#layout", {this});

    mainSplitter = new QSplitter(Qt::Horizontal, this);
    chartsColumn = new QWidget(mainSplitter);
    auto* columnLayout = new QVBoxLayout(chartsColumn);
    columnLayout->setContentsMargins(0, 0, 0, 0);
    columnLayout->setSpacing(0);
    chartsHost = new QWidget(chartsColumn);
    auto* chartsLayout = new QHBoxLayout(chartsHost);
    chartsLayout->setContentsMargins(0, 0, 0, 0);
    chartsLayout->setSpacing(0);
    auto* scroll=new QScrollArea(chartsColumn);
    scroll->setObjectName("watchGridScroll");
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(chartsHost);
    columnLayout->addWidget(scroll,1);
    ensureSharedModeBar();
    mainSplitter->addWidget(chartsColumn);
    ui->horizontalLayout->addWidget(mainSplitter);

    createGridLayout(1,1);
    ensureSettingsPanel();
    syncDocumentFromCharts();
    setActiveChart(0);

    UpdateInterval = UpdateIntervalMs;
    setAccessibleName("UWatchTab");

    auto* escCollapse = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    escCollapse->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escCollapse, &QShortcut::activated, this, [this]() {
        if (isInspectorVisible()) hideInspector();
        else if (m_expandedIndex >= 0)
            collapseExpandedChart();
    });
    auto* undoShortcut = new QShortcut(QKeySequence::Undo, this);
    undoShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(undoShortcut, &QShortcut::activated, m_undoStack, &QUndoStack::undo);
    auto* redoShortcut = new QShortcut(QKeySequence::Redo, this);
    redoShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(redoShortcut, &QShortcut::activated, m_undoStack, &QUndoStack::redo);
    auto* quickAddShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+A")), this);
    quickAddShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(quickAddShortcut, &QShortcut::activated, this, [this]() {
        openQuickAddDialog(m_activeChartIndex);
    });
    auto* panelSearchShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+F")), this);
    panelSearchShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(panelSearchShortcut, &QShortcut::activated, this, &UWatchTab::focusPanelSearch);
    auto* layoutShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+L")), this);
    layoutShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(layoutShortcut, &QShortcut::activated, this, &UWatchTab::layoutOptionTriggered);
}

UWatchTab::~UWatchTab()
{
    delete ui;
}

void UWatchTab::createGraph()
{
    graph.push_back(new NMSDK::Plot::PlotSurface(this));
    graph.last()->setChartIndex(graph.count()-1);
    graph.last()->ensurePanelId();
    auto scheduleAxes=[this]{
        if(property("axisUpdateQueued").toBool())return;
        setProperty("axisUpdateQueued",true);
        QTimer::singleShot(0,this,[this]{setProperty("axisUpdateQueued",false);updateSharedAxes();});
    };
    connect(graph.last()->axisX,&QValueAxis::rangeChanged,this,scheduleAxes);
    connect(graph.last()->axisX,&QValueAxis::titleTextChanged,this,scheduleAxes);
    connect(graph.last()->axisY,&QValueAxis::rangeChanged,this,scheduleAxes);
    connect(graph.last()->axisY,&QValueAxis::titleTextChanged,this,scheduleAxes);
    graph.last()->setChartTitle(tr("Grid graph %1").arg(graph.count()));
    connect(graph.last(), &UWatchChart::viewportChanged, this, [this]() {
        UpdateInterface(true);
    }, Qt::QueuedConnection);

    connect(graph.last(), SIGNAL(addSerieSignal(int)), this, SLOT(createSelectionDialogSlot(int)));
    connect(graph.last(), SIGNAL(openSettingsPanel(int,bool)), this, SLOT(openSettingsPanelSlot(int,bool)));
    connect(graph.last(), SIGNAL(chartActivated(int)), this, SLOT(onChartActivated(int)));
    connect(graph.last(), &UWatchChart::expandToggleRequested, this, &UWatchTab::onExpandToggleRequested);
    connect(graph.last(), &UWatchChart::saveChartAsRequested, this, &UWatchTab::onSaveChartAsRequested);
    connect(graph.last(), &UWatchChart::quickSaveChartRequested, this, &UWatchTab::onQuickSaveChartRequested);
    connect(graph.last(), &UWatchChart::duplicatePanelRequested, this, &UWatchTab::onDuplicatePanelRequested);
    connect(graph.last(), &UWatchChart::hidePanelRequested, this, &UWatchTab::onHidePanelRequested);
    connect(graph.last(), &UWatchChart::deletePanelRequested, this, &UWatchTab::onDeletePanelRequested);
}

void UWatchTab::deleteGraph(int index)
{
    delete graph[index];
    graph.remove(index);
}


void UWatchTab::AAfterReset()
{
    // Hidden tabs can miss the empty interval and next see exactly the old
    // timestamp. Resolve each binding now so unrelated channels keep their data.
    UpdateInterface(true);
}

void UWatchTab::AUpdateInterface()
{
    if (m_templatePreview)
        return;
    NMSDK::UGuiTelemetryScope telemetry(QStringLiteral("UWatchTab"), accessibleName());
    const int selected = NMSDK::Plot::resolveWatchChannel(NMSDK::Plot::FollowActiveChannel);
    bool refreshInspector = m_lastSelectedChannel != selected;
    m_lastSelectedChannel = selected;

    for (int graphIndex = 0; graphIndex < graph.count(); graphIndex++) {
        if (graph[graphIndex] && graph[graphIndex]->chartView) {
            graph[graphIndex]->chartView->setUpdatesEnabled(false);
        }
    }

    for (int graphIndex = 0; graphIndex < graph.count(); graphIndex++)
    {
        if (!graph[graphIndex]) {
            continue;
        }

        double x_min = 0.0;
        double x_max = 0.0;
        bool hadXSamples = false;
        const NMSDK::Plot::VizKind panelViz = graph[graphIndex]->getVizKind();
        const bool panelIsXY = NMSDK::Plot::isXYFamily(panelViz);

        for (int serieIndex = 0; serieIndex < graph[graphIndex]->countSeries(); serieIndex++)
        {
            UWatchSerie *current_serie = graph[graphIndex]->getSerie(serieIndex);
            if (!current_serie)
                continue;

            const bool isXY = NMSDK::Plot::isXYFamily(current_serie->vizKind);
            const bool wasOnline = current_serie->isOnline;
            NMSDK::Plot::PlotSeries dto = current_serie->toPlotSeries();
            QVector<QPointF> samplePoints;

            if (current_serie->isMatrixSliceXY())
            {
                samplePoints = NMSDK::Plot::sampleMatrixSlicePair(dto, current_serie->YShift);
                current_serie->setOnlineStatus(!samplePoints.isEmpty());
                refreshInspector |= wasOnline != current_serie->isOnline;
            }
            else
            {
                auto* chart = graph[graphIndex];
                auto env = current_serie->lockReaders(chart->getAxisXrange());
                refreshInspector |= wasOnline != current_serie->isOnline;
                if (!env || !current_serie->isOnline)
                    continue;
                if (isXY)
                {
                    samplePoints = NMSDK::Plot::samplePropertyPair(
                        env.Get(), dto, current_serie->YShift, current_serie->xyRing,
                        current_serie->xyLastXSimTime, current_serie->xyLastYSimTime,
                        current_serie->xyLastAcceptSimTime);
                }
                else if (chart->checkZoomed())
                    samplePoints = NMSDK::Plot::sampleTimeSeries(env.Get(), dto, current_serie->YShift,
                                                                 chart->getAxisXmin(), chart->getAxisXmax());
                else
                    samplePoints = NMSDK::Plot::sampleTimeSeries(env.Get(), dto, current_serie->YShift);
            }

            if (samplePoints.isEmpty())
            {
                if (current_serie->count())
                    current_serie->clear();
            }
            else
            {
                current_serie->replace(samplePoints);

                if (!isXY)
                {
                    if (!hadXSamples || x_min > samplePoints.first().x())
                        x_min = samplePoints.first().x();
                    if (!hadXSamples || x_max < samplePoints.last().x())
                        x_max = samplePoints.last().x();
                    hadXSamples = true;
                }
                else
                {
                    for (const QPointF& pt : samplePoints)
                    {
                        if (!hadXSamples || x_min > pt.x())
                            x_min = pt.x();
                        if (!hadXSamples || x_max < pt.x())
                            x_max = pt.x();
                        hadXSamples = true;
                    }
                }
            }
        }

        const bool zoomed = graph[graphIndex]->checkZoomed();
        const bool trackable = graph[graphIndex]->getIsAxisXtrackable();
        double W = graph[graphIndex]->getAxisXrange();
        double lo = x_min;
        double hi = x_max;
        bool trackApplied = false;

        if (!zoomed && hadXSamples)
        {
            if (!panelIsXY)
            {
                if (trackable)
                {
                    // Single W = axisXrange = reader.TimeInterval.
                    // Pre-refactor pad + clamp when span > W (keeps newest visible).
                    if (W > 0.0)
                    {
                        if (hi - lo < W)
                            hi = lo + W;
                        if (hi - lo > W)
                            lo = hi - W;
                    }
                    graph[graphIndex]->setAxisXRange(lo, hi);
                    graph[graphIndex]->fixInitialAxesState();
                    trackApplied = true;
                }
            }
            else
            {
                // XY: follow sample extents unless Fixed X range is enabled.
                if (!graph[graphIndex]->isFixedXRange())
                {
                    if (!(x_max > x_min))
                    {
                        const double pad = qMax(0.5, qAbs(x_min) * 0.01);
                        x_min -= pad;
                        x_max += pad;
                    }
                    lo = x_min;
                    hi = x_max;
                    graph[graphIndex]->setAxisXRange(x_min, x_max);
                    graph[graphIndex]->fixInitialAxesState();
                    trackApplied = true;
                }
            }
        }

        if (NMSDK::WatchDebug::enabled() && !panelIsXY)
        {
            static QElapsedTimer s_watchDbgTimer;
            static bool s_watchDbgTimerInit = false;
            if (!s_watchDbgTimerInit)
            {
                s_watchDbgTimer.start();
                s_watchDbgTimerInit = true;
            }
            // ~1 Hz across all charts (first chart that hits the gate logs).
            if (graphIndex == 0 && s_watchDbgTimer.elapsed() >= 1000)
            {
                s_watchDbgTimer.restart();
                double rTi = -1.0;
                int rNp = -1;
                int rN = -1;
                double rFront = 0.0;
                double rBack = 0.0;
                if (graph[graphIndex]->countSeries() > 0)
                {
                    UWatchSerie* s0 = graph[graphIndex]->getSerie(0);
                    auto env = s0->lockReaders(W);
                    auto* rd = env ? s0->data_reader : nullptr;
                    if (rd)
                    {
                        rTi = rd->TimeInterval;
                        rNp = rd->NumPoints;
                        rN = static_cast<int>(rd->XData.size());
                        if (!rd->XData.empty())
                        {
                            rFront = rd->XData.front();
                            rBack = rd->XData.back();
                        }
                    }
                }
                const double axisLo = graph[graphIndex]->getAxisXmin();
                const double axisHi = graph[graphIndex]->getAxisXmax();
                const double sampleSpan = hadXSamples ? (x_max - x_min) : -1.0;
                std::fprintf(stderr,
                    "[WatchDebug] g=%d W=%.4f sampleSpan=%.4f x=[%.4f,%.4f] "
                    "lohi=[%.4f,%.4f] axis=[%.4f,%.4f] axisW=%.4f "
                    "zoomed=%d trackable=%d applied=%d "
                    "readerTi=%.4f np=%d n=%d rX=[%.4f,%.4f] rSpan=%.4f\n",
                    graphIndex, W, sampleSpan, x_min, x_max, lo, hi,
                    axisLo, axisHi, axisHi - axisLo,
                    zoomed ? 1 : 0, trackable ? 1 : 0, trackApplied ? 1 : 0,
                    rTi, rNp, rN, rFront, rBack,
                    (rN > 0) ? (rBack - rFront) : -1.0);
                std::fflush(stderr);
            }
        }
    }

    for (int graphIndex = 0; graphIndex < graph.count(); graphIndex++) {
        if (graph[graphIndex] && graph[graphIndex]->chartView) {
            graph[graphIndex]->chartView->setUpdatesEnabled(true);
            graph[graphIndex]->commitUpdate();
        }
    }
    if (refreshInspector)
        refreshInspectorIfOpen();
}


///Очищает интерфейс
void UWatchTab::AClearInterface()
{
 int count=graph.count();
 for(int i=count-1;i>=0;i--)
  deleteGraph(i);
}


/// Безопасно считывает данные серии из ядра
/// @deprecated Используется только для обратной совместимости.
/// Захват среды определяется привязкой ряда, как и для обновления графика.
void UWatchTab::ReadSeriesDataSafe(int graphIndex, int serieIndex, std::list<double> &xdata, std::list<double> &ydata)
{
    xdata.clear();
    ydata.clear();
    if (graphIndex < 0 || graphIndex >= countGraphs())
        return;
    auto* chart = getChart(graphIndex);
    if (!chart || serieIndex < 0 || serieIndex >= chart->countSeries())
        return;
    auto* serie = chart->getSerie(serieIndex);
    if (!serie || serie->isMatrixSliceXY())
        return;
    auto env = serie->lockReaders(chart->getAxisXrange());
    auto* data_reader = serie->data_reader;
    if (!env || !data_reader || !serie->isOnline)
        return;

    xdata = data_reader->XData;
    ydata = data_reader->YData;
}

void UWatchTab::createSelectionDialogSlot(int index)
{
    createSelectionDialog(index);
}

void UWatchTab::setActiveChart(int index)
{
    if (graph.isEmpty())
    {
        m_activeChartIndex = 0;
        return;
    }
    if (index < 0)
        index = 0;
    if (index >= graph.count())
        index = graph.count() - 1;
    m_activeChartIndex = index;
    for (int i = 0; i < graph.count(); ++i)
    {
        if (graph[i])
            graph[i]->setSelected(i == m_activeChartIndex);
    }
    if (settingsPanel && settingsPanel->isVisible())
        settingsPanel->setActiveChart(m_activeChartIndex);
    syncSharedModeBarFromActive();
}

void UWatchTab::onChartActivated(int chartIndex)
{
    setActiveChart(chartIndex);
}

void UWatchTab::updateExpandActionsVisibility()
{
    const bool multi = countGraphs() > 1;
    for (int i = 0; i < graph.count(); ++i)
    {
        if (!graph[i])
            continue;
        graph[i]->setExpandActionVisible(multi);
        graph[i]->setExpandChecked(multi && i == m_expandedIndex);
    }
    if (settingsPanel)
        settingsPanel->refreshExpandControl();
}

void UWatchTab::restoreExpandedSplitterSizes()
{
    if (colSplitter && !m_savedColSizes.isEmpty()
        && m_savedColSizes.size() == colSplitter->count())
    {
        colSplitter->setSizes(m_savedColSizes);
    }
    for (int r = 0; r < rowSplitter.size() && r < m_savedRowSizes.size(); ++r)
    {
        if (rowSplitter[r] && !m_savedRowSizes[r].isEmpty()
            && m_savedRowSizes[r].size() == rowSplitter[r]->count())
        {
            rowSplitter[r]->setSizes(m_savedRowSizes[r]);
        }
    }
}

void UWatchTab::collapseExpandedChart()
{
    if (m_expandedIndex < 0)
        return;
    m_expandedIndex = -1;
    refreshPresentation();
    for (int i = 0; i < graph.count(); ++i)
    {
        if (!graph[i])
            continue;
        graph[i]->show();
        graph[i]->setExpandChecked(false);
    }
    restoreExpandedSplitterSizes();
    m_savedColSizes.clear();
    m_savedRowSizes.clear();
    updateExpandActionsVisibility();
}

void UWatchTab::toggleExpandChart(int chartIndex)
{
    if (countGraphs() <= 1)
        return;
    if (chartIndex < 0 || chartIndex >= graph.count() || !graph[chartIndex])
        return;

    if (m_expandedIndex == chartIndex)
    {
        collapseExpandedChart();
        return;
    }

    if (m_expandedIndex < 0)
    {
        m_savedColSizes = captureColSplitterSizes();
        m_savedRowSizes = captureRowSplitterSizes();
    }

    m_expandedIndex = chartIndex;
    refreshPresentation();
    setActiveChart(chartIndex);
    for (int i = 0; i < graph.count(); ++i)
    {
        if (!graph[i])
            continue;
        const bool show = (i == chartIndex);
        graph[i]->setVisible(show);
        graph[i]->setExpandChecked(show);
    }
    updateExpandActionsVisibility();
}

void UWatchTab::onExpandToggleRequested(int chartIndex)
{
    toggleExpandChart(chartIndex);
}

QString UWatchTab::savedWatchesRoot() const
{
    if (!application)
        return {};
    QString path = QString::fromLocal8Bit(application->GetProjectPath().c_str());
    if (path.isEmpty())
        return {};
    if (!path.endsWith(QLatin1Char('/')) && !path.endsWith(QLatin1Char('\\')))
        path += QLatin1Char('/');
    return path + QStringLiteral("SavedWatches/");
}

bool UWatchTab::exportChartToPath(int chartIndex, const QString& path)
{
    if (chartIndex < 0 || chartIndex >= graph.count() || !graph[chartIndex])
        return false;
    AUpdateInterface(); // A channel may have changed since the last timer tick.
    return graph[chartIndex]->exportImage(path);
}

QString UWatchTab::exportGeneratedChart(int index, const QDir& dir, const QString& stem)
{
    const QString base = dir.filePath(stem);
    QString path = base + QStringLiteral(".png");
    for (int suffix = 2; QFileInfo::exists(path); ++suffix)
        path = base + QStringLiteral("_%1.png").arg(suffix);
    return graph[index]->exportNewImage(path) ? path : QString();
}

void UWatchTab::exportChartBatch(const QString& dirPath, const QString& timestamp)
{
    AUpdateInterface();
    const QDir dir(dirPath);
    int saved = 0;
    QStringList failed;
    for (int i = 0; i < graph.count(); ++i)
    {
        if (!graph[i])
            continue;
        const QString name = QStringLiteral("%1_%2").arg(i + 1, 2, 10, QLatin1Char('0'))
                                 .arg(graph[i]->sanitizedTitleForFile());
        const QString stem = timestamp.isEmpty() ? name : name + QLatin1Char('_') + timestamp;
        if (!exportGeneratedChart(i, dir, stem).isEmpty())
            ++saved;
        else
            failed.append(stem + QStringLiteral(".png"));
    }
    QString result = tr("Saved %1 of %2 charts to %3.")
                         .arg(saved).arg(saved + failed.size()).arg(QDir::toNativeSeparators(dirPath));
    if (!failed.isEmpty())
    {
        result += tr("\nFailed to save: %1").arg(failed.join(QStringLiteral(", ")));
        QMessageBox::warning(this, tr("Save charts"), result);
    }
    else
        QToolTip::showText(QCursor::pos(), result, this);
}

void UWatchTab::exportAllChartsToDirectory(const QString& dirPath)
{
    exportChartBatch(dirPath);
}

void UWatchTab::onSaveChartAsRequested(int chartIndex)
{
    setActiveChart(chartIndex);
    QString startDir = savedWatchesRoot();
    if (startDir.isEmpty())
    {
        QMessageBox::warning(this, tr("Save chart"),
                             tr("Open a project first so charts can be saved under the configuration folder."));
        return;
    }
    QDir().mkpath(startDir);
    UWatchChart* chart = getChart(chartIndex);
    if (!chart)
        return;
    const QString defaultName = startDir + chart->sanitizedTitleForFile() + QStringLiteral(".png");
    const QString path = QFileDialog::getSaveFileName(
        this,
        tr("Save chart"),
        defaultName,
        tr("PNG (*.png);;SVG (*.svg);;JPEG (*.jpg *.jpeg)"));
    if (path.isEmpty())
        return;
    if (!exportChartToPath(chartIndex, path))
    {
        QMessageBox::warning(this, tr("Save chart"), tr("Failed to save chart."));
        return;
    }
}

void UWatchTab::onQuickSaveChartRequested(int chartIndex)
{
    if (!quickSaveOneChart(chartIndex))
    {
        // Errors already reported inside when project path missing / IO fail.
    }
}

QString UWatchTab::ensureQuickSaveSessionDir()
{
    if (!m_quickSaveDir.isEmpty() && QDir(m_quickSaveDir).exists())
        return m_quickSaveDir;

    const QString root = savedWatchesRoot();
    if (root.isEmpty())
    {
        QMessageBox::warning(this, tr("Quick save"),
                             tr("Open a project first so charts can be saved under SavedWatches."));
        return {};
    }
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd_HH-mm-ss"));
    const QString dir = root + stamp + QLatin1Char('/');
    if (!QDir().mkpath(dir))
    {
        QMessageBox::warning(this, tr("Quick save"), tr("Cannot create folder:\n%1").arg(dir));
        return {};
    }
    m_quickSaveDir = dir;
    return m_quickSaveDir;
}

void UWatchTab::quickSaveAllCharts()
{
    const QString dir = ensureQuickSaveSessionDir();
    if (!dir.isEmpty())
        exportChartBatch(dir, QDateTime::currentDateTime().toString(QStringLiteral("HH-mm-ss")));
}

bool UWatchTab::quickSaveOneChart(int chartIndex)
{
    const QString dir = ensureQuickSaveSessionDir();
    if (dir.isEmpty())
        return false;
    UWatchChart* chart = getChart(chartIndex);
    if (!chart)
        return false;
    const QString tick = QDateTime::currentDateTime().toString(QStringLiteral("HH-mm-ss"));
    const QString stem = QStringLiteral("%1_%2_%3")
                             .arg(chartIndex + 1, 2, 10, QLatin1Char('0'))
                             .arg(chart->sanitizedTitleForFile(), tick);
    AUpdateInterface();
    const QString path = exportGeneratedChart(chartIndex, QDir(dir), stem);
    if (path.isEmpty())
    {
        QMessageBox::warning(this, tr("Quick save"), tr("Failed to save %1 in %2.").arg(stem, dir));
        return false;
    }
    QToolTip::showText(QCursor::pos(), tr("Saved %1").arg(QDir::toNativeSeparators(path)), this);
    return true;
}

void UWatchTab::showInspector(PlotInspectorPage page, int chartIndex)
{
    ensureSettingsPanel();
    if (!settingsPanel)
        return;
    if (chartIndex < 0)
        chartIndex = m_activeChartIndex;
    if (isInspectorVisible() && m_activeChartIndex == chartIndex
        && settingsPanel->currentPage() == page)
    {
        hideInspector();
        return;
    }
    setActiveChart(chartIndex);
    settingsPanel->showInspector(page, m_activeChartIndex);
    updateInspectorSplitterSizes(true);
    emit inspectorStateChanged();
}

void UWatchTab::hideInspector()
{
    if (!settingsPanel)
        return;
    settingsPanel->hide();
    updateInspectorSplitterSizes(false);
    emit inspectorStateChanged();
}

bool UWatchTab::isInspectorVisible() const
{
    return settingsPanel && settingsPanel->isVisible();
}

PlotInspectorPage UWatchTab::currentInspectorPage() const
{
    return settingsPanel ? settingsPanel->currentPage() : PlotInspectorPage::Chart;
}

void UWatchTab::focusPanelSearch()
{
    ensureSettingsPanel();
    if (!settingsPanel)
        return;
    settingsPanel->showInspector(PlotInspectorPage::Chart, m_activeChartIndex);
    updateInspectorSplitterSizes(true);
    settingsPanel->focusPanelSearch();
    emit inspectorStateChanged();
}

void UWatchTab::updateInspectorSplitterSizes(bool show)
{
    if (!mainSplitter || !settingsPanel)
        return;
    const int total=mainSplitter->width();
    const int preferred=qBound(280,NMSDK::Gui::preferences().value("Ui/v1/Inspector/Width",360).toInt(),520);
    if(!show){
        settingsPanel->hide();
        return;
    }
    const int panelW=qMin(preferred,total);
    if(total<preferred+320){
        if(settingsPanel->parentWidget()!=this)settingsPanel->setParent(this);
        settingsPanel->setMinimumWidth(qMin(280,panelW));
        const int offset=m_sharedModeBar && m_sharedModeBar->isVisible()?m_sharedModeBar->height():0;
        settingsPanel->setGeometry(width()-panelW,offset,panelW,qMax(1,height()-offset));
        settingsPanel->show();
        settingsPanel->raise();
    }else{
        if(settingsPanel->parentWidget()!=mainSplitter){
            mainSplitter->addWidget(settingsPanel);
            mainSplitter->setCollapsible(1,false);
        }
        settingsPanel->setMinimumWidth(280);
        settingsPanel->show();
        mainSplitter->setSizes({total-panelW-mainSplitter->handleWidth(),panelW});
    }
}

void UWatchTab::layoutOptionTriggered()
{
    UWatchLayoutDialog::execForTab(this, this);
}

void UWatchTab::seriesOptionTriggered()
{
    showInspector(PlotInspectorPage::Series, m_activeChartIndex);
}

void UWatchTab::chartsOptionTriggered()
{
    showInspector(PlotInspectorPage::Chart, m_activeChartIndex);
}

void UWatchTab::openSettingsPanelSlot(int chartIndex, bool seriesPage)
{
    showInspector(seriesPage ? PlotInspectorPage::Series : PlotInspectorPage::Chart, chartIndex);
}

void UWatchTab::ensureSettingsPanel()
{
    if (settingsPanel)
        return;
    if (!mainSplitter)
        return;
    settingsPanel = new PlotSettingsSidePanel(this, mainSplitter);
    mainSplitter->addWidget(settingsPanel);
    mainSplitter->setStretchFactor(0, 1);
    mainSplitter->setStretchFactor(1, 0);
    mainSplitter->setCollapsible(1, false);
    mainSplitter->setOpaqueResize(false);
    connect(mainSplitter,&QSplitter::splitterMoved,this,[this]{
        if(settingsPanel->isVisible() && settingsPanel->parentWidget()==mainSplitter)
            NMSDK::Gui::preferences().setValue("Ui/v1/Inspector/Width",settingsPanel->width());
    });
    connect(settingsPanel, &PlotSettingsSidePanel::requestHide, this, &UWatchTab::hideInspector);
    connect(settingsPanel, &PlotSettingsSidePanel::pageChanged, this,
            [this](PlotInspectorPage) { emit inspectorStateChanged(); });
    settingsPanel->hide();
    updateInspectorSplitterSizes(false);
}

void UWatchTab::createSplitterGrid(int rowNumber)
{
    colSplitter = new QSplitter(chartsHost ? chartsHost : this);
    colSplitter->setOrientation(Qt::Vertical);

    QList<int> sizes;
    int height = this->height();
    for (int i = 0; i < rowNumber; ++i)
    {
        rowSplitter.push_back(new QSplitter(this));
        rowSplitter.last()->setOrientation(Qt::Horizontal);
        connect(rowSplitter.last(),&QSplitter::splitterMoved,this,[this]{updateSharedAxes();});
        colSplitter->addWidget(rowSplitter.last());
        sizes.push_back(height/rowNumber);
    }
    colSplitter->setSizes(sizes);
    if (chartsHost && chartsHost->layout())
        chartsHost->layout()->addWidget(colSplitter);
    else
        ui->horizontalLayout->addWidget(colSplitter);
}

void UWatchTab::tearDownSplitterLayout()
{
    // Detach chart widgets from splitters without destroying panels/series.
    for (int i = tabRowNumber - 1; i >= 0; --i)
    {
        if (i >= rowSplitter.size() || !rowSplitter[i])
            continue;
        while (rowSplitter[i]->count() > 0)
        {
            QWidget* w = rowSplitter[i]->widget(0);
            if (w)
                w->setParent(nullptr);
        }
        delete rowSplitter.takeLast();
    }
    tabRowNumber = 0;

    if (colSplitter != nullptr)
    {
        if (chartsHost && chartsHost->layout())
            chartsHost->layout()->removeWidget(colSplitter);
        else
            ui->horizontalLayout->removeWidget(colSplitter);
        delete colSplitter;
        colSplitter = nullptr;
    }
}

void UWatchTab::deleteGraphs(int new_graph_count)
{
    // Legacy helper: used only when explicitly shrinking the document composition.
    // Layout changes must call createGridLayout (non-destructive) instead.
    int graphs_to_remove = countGraphs() - new_graph_count;
    if (graphs_to_remove < 0)
        graphs_to_remove = 0;

    tearDownSplitterLayout();

    for (int i = 0; i < graphs_to_remove; ++i)
    {
        if (graph.isEmpty())
            break;
        delete graph.takeLast();
    }
}

void UWatchTab::createGridLayout(int rowNumber, int colNumber)
{
    collapseExpandedChart();

    if (rowNumber < 1)
        rowNumber = 1;
    if (colNumber < 1)
        colNumber = 1;

    // Layout ≠ composition: rebuild geometry only; never delete surplus panels.
    tearDownSplitterLayout();

    tabColNumber = colNumber;
    tabRowNumber = rowNumber;
    createSplitterGrid(rowNumber);

    const int gridSlots = tabColNumber * tabRowNumber;
    while (countGraphs() < gridSlots)
        createGraph();

    // Explicitly hidden panels and panels outside the current grid remain in the
    // document, but only explicitly visible panels may occupy grid slots.
    QVector<UWatchChart*> visibleCharts;
    QVector<UWatchChart*> overflowCharts;
    visibleCharts.reserve(graph.size());
    for (UWatchChart* c : graph)
    {
        if (!c)
            continue;
        if (c->isPanelVisible() && visibleCharts.size() < gridSlots)
            visibleCharts.push_back(c);
        else
            overflowCharts.push_back(c);
    }

    // Grid overflow is a placement state, not the user's explicit Hide state.
    for (UWatchChart* c : visibleCharts)
        c->setInGrid(true);
    for (UWatchChart* c : overflowCharts)
    {
        if (c)
        {
            c->setInGrid(false);
            c->hide();
        }
    }

    const int width = qMax(this->width(), 100);
    int k = 0;
    for (int i = 0; i < rowNumber; ++i)
    {
        QList<int> sizes;
        for (int j = 0; j < colNumber; ++j)
        {
            if (k < visibleCharts.size())
            {
                UWatchChart* cell = visibleCharts[k];
                cell->show();
                // Do not overwrite user titles on layout change.
                if (cell->getChartTitle().trimmed().isEmpty())
                    cell->setChartTitle(tr("Chart %1").arg(k + 1));
                rowSplitter[i]->addWidget(cell);
                sizes.push_back(width / colNumber);
            }
            ++k;
        }
        if (!sizes.isEmpty())
            rowSplitter[i]->setSizes(sizes);
    }

    // Keep graph vector order: visible slot order, then overflow.
    graph.clear();
    for (UWatchChart* c : visibleCharts)
        graph.push_back(c);
    for (UWatchChart* c : overflowCharts)
    {
        if (!graph.contains(c))
            graph.push_back(c);
    }
    for (int i = 0; i < graph.size(); ++i)
    {
        if (graph[i])
            graph[i]->setChartIndex(i);
    }

    // The dense toolbar reads the active chart while refreshing. Its old
    // index can refer to an already deleted panel after loading a smaller tab.
    if (m_activeChartIndex < 0 || m_activeChartIndex >= gridSlots)
        m_activeChartIndex = 0;
    refreshPresentation();
    setActiveChart(m_activeChartIndex);
    updateExpandActionsVisibility();
    syncDocumentFromCharts();
    if (settingsPanel)
        settingsPanel->refreshFromTab();
}

UWatchChart *UWatchTab::getChart(int index)
{
    return graph.value(index, nullptr);
}


int UWatchTab::countGraphs()
{
    return graph.count();
}

void UWatchTab::createSelectionDialog(int chartIndex)
{
    if (chartIndex < 0 || chartIndex >= graph.count() || !graph[chartIndex])
        return;

    UWatchSeriesWizard wiz(graph[chartIndex], application, this);
    wiz.setWindowTitle(tr("Add series"));
    if (wiz.exec() != QDialog::Accepted)
        return;
    if (wiz.applyToChart(graph[chartIndex]) > 0)
        syncDocumentFromCharts();
}

void UWatchTab::saveUpdateInterval(int newInterval)
{
    UpdateIntervalMs = newInterval;
    UpdateInterval = newInterval;
}

void UWatchTab::updateTheme()
{
    // Применяем стили темы ко всем графикам
    for(int i = 0; i < graph.count(); i++)
    {
        if(graph[i])
        {
            graph[i]->applyTheme();
        }
    }
}

int UWatchTab::getColNumber()
{
    return tabColNumber;
}

int UWatchTab::getRowNumber()
{
    return tabRowNumber;
}


// Сохраняет параметры интерфейса в xml
void UWatchTab::ASaveParameters(RDK::USerStorageXML &xml)
{
    if (RDK::project_files::SettingsOutput::copying())
    {
        const auto snapshot = capturePlotDocument();
        xml.DelNodeInternalContent();
        NMSDK::Plot::savePlotDocument(xml, snapshot);
        return;
    }
    // CurrentNode уже выбран SaveParameters (узел вкладки). Нельзя вызывать
    // DelNodeInternalContent, если SelectNodeForce не удался и мы всё ещё на
    // Interfaces — это сносит всё дерево GUI.
    syncDocumentFromCharts();
    xml.DelNodeInternalContent();
    NMSDK::Plot::savePlotDocument(xml, m_document);
}

void UWatchTab::syncDocumentFromCharts()
{
    m_document = capturePlotDocument();
}

NMSDK::Plot::PlotDocument UWatchTab::capturePlotDocument() const
{
    NMSDK::Plot::PlotDocument doc;
    doc.schemaVersion = NMSDK::Plot::PlotDocument::CurrentSchemaVersion;
    doc.gridCols = tabColNumber;
    doc.gridRows = tabRowNumber;
    doc.denseGrid = m_document.denseGrid;
    doc.colSplitterSizes = captureColSplitterSizes();
    doc.rowSplitterSizes = captureRowSplitterSizes();
    for (int i = 0; i < graph.count(); ++i)
    {
        if (!graph[i])
            continue;
        NMSDK::Plot::PlotPanel panel = graph[i]->toPlotPanel();
        panel.updateIntervalMs = UpdateIntervalMs;
        doc.panels.push_back(panel);
    }
    return doc;
}

QList<int> UWatchTab::captureColSplitterSizes() const
{
    if (!colSplitter)
        return {};
    return colSplitter->sizes();
}

QVector<QList<int>> UWatchTab::captureRowSplitterSizes() const
{
    QVector<QList<int>> out;
    out.reserve(rowSplitter.size());
    for (QSplitter* s : rowSplitter)
        out.push_back(s ? s->sizes() : QList<int>());
    return out;
}

void UWatchTab::applySplitterSizes(const NMSDK::Plot::PlotDocument& doc)
{
    if (colSplitter && !doc.colSplitterSizes.isEmpty()
        && doc.colSplitterSizes.size() == colSplitter->count())
    {
        colSplitter->setSizes(doc.colSplitterSizes);
    }
    for (int r = 0; r < rowSplitter.size() && r < doc.rowSplitterSizes.size(); ++r)
    {
        if (rowSplitter[r] && !doc.rowSplitterSizes[r].isEmpty()
            && doc.rowSplitterSizes[r].size() == rowSplitter[r]->count())
        {
            rowSplitter[r]->setSizes(doc.rowSplitterSizes[r]);
        }
    }
}

void UWatchTab::applyPlotDocument(const NMSDK::Plot::PlotDocument& doc)
{
    collapseExpandedChart();

    int rows = doc.gridRows > 0 ? doc.gridRows : 1;
    int cols = doc.gridCols > 0 ? doc.gridCols : 1;
    const int panelCount = doc.panels.size();
    // GraphCount и rows*cols могут расходиться в старых/битых XML — не бросаем
    // всю конфигурацию серий из-за раннего return.
    if (panelCount > 0 && rows * cols != panelCount)
    {
        if (cols < 1)
            cols = 1;
        rows = (panelCount + cols - 1) / cols;
        if (rows < 1)
            rows = 1;
    }

    createGridLayout(rows, cols);

    const int applyCount = qMin(panelCount, countGraphs());
    for (int graphIndex = 0; graphIndex < applyCount; ++graphIndex)
    {
        const NMSDK::Plot::PlotPanel& panel = doc.panels[graphIndex];
        UWatchChart* chart = graph[graphIndex];
        if (!chart)
            continue;

        while (chart->countSeries() > 0)
            chart->deleteSerie(0);

        chart->applyPlotPanelMeta(panel);
        if (!m_templatePreview && panel.updateIntervalMs > 0)
            saveUpdateInterval(panel.updateIntervalMs);

        for (const NMSDK::Plot::PlotSeries& serie : panel.series)
        {
            const double time_interval = chart->getAxisXrange();
            const bool serieIsXY = serie.binding.x.kind == NMSDK::Plot::DataRoleKind::Property;
            const NMSDK::Plot::VizKind wantViz = serieIsXY
                ? (NMSDK::Plot::isXYFamily(panel.viz) ? panel.viz : NMSDK::Plot::VizKind::XYLine)
                : NMSDK::Plot::VizKind::TimeSeries;
            if (!chart->canAddVizKind(wantViz))
                continue;
            if (serieIsXY)
            {
                chart->createSerieXY(
                    serie.binding.channel,
                    serie.binding.x.prop.component,
                    serie.binding.x.prop.property,
                    serie.binding.x.prop.jx,
                    serie.binding.x.prop.jy,
                    serie.binding.y.prop.component,
                    serie.binding.y.prop.property,
                    serie.binding.y.prop.jx,
                    serie.binding.y.prop.jy,
                    serie.yOffset,
                    wantViz,
                    serie.binding.x.prop.slice,
                    serie.binding.y.prop.slice);
            }
            else
            {
                chart->createSerie(
                    serie.binding.channel,
                    serie.binding.y.prop.component,
                    serie.binding.y.prop.property,
                    QString(),
                    serie.binding.y.prop.jx < 0 ? 0 : serie.binding.y.prop.jx,
                    serie.binding.y.prop.jy < 0 ? 0 : serie.binding.y.prop.jy,
                    time_interval,
                    serie.yOffset);
            }

            const int idx = chart->countSeries() - 1;
            if (idx < 0)
                continue;
            if (chart->getSerie(idx))
                chart->getSerie(idx)->setPlotSeriesId(serie.id);
            if (!serie.visual.displayName.isEmpty())
                chart->setSerieName(idx, serie.visual.displayName);
            chart->setSerieStyle(idx, serie.visual.color, serie.visual.width,
                                static_cast<Qt::PenStyle>(serie.visual.penStyle));
            chart->getSerie(idx)->windowSize = serie.binding.windowSize;
            chart->getSerie(idx)->xyMinIntervalMs = serie.binding.xyMinIntervalMs;
            chart->getSerie(idx)->xyMinDistance = serie.binding.xyMinDistance;
            chart->setSerieEnabled(idx, serie.enabled);
        }
    }
    createGridLayout(rows, cols);
    applySplitterSizes(doc);
    m_document = doc;
    m_document.schemaVersion = NMSDK::Plot::PlotDocument::CurrentSchemaVersion;
    refreshPresentation();
    updateExpandActionsVisibility();
}

// Загружает параметры интерфейса из xml
void UWatchTab::ALoadParameters(RDK::USerStorageXML &xml)
{
    NMSDK::Plot::PlotDocument doc;
    if (!NMSDK::Plot::loadPlotDocument(xml, doc))
    {
        // Fallback empty
        createGridLayout(1, 1);
        return;
    }
    applyPlotDocument(doc);
}

void UWatchTab::setDenseMode(bool dense)
{
    using namespace NMSDK::Gui;
    UiDensityController::instance()->setPlotMode(dense?PlotDensity::Compact:PlotDensity::Detailed);
    refreshPresentation();
}

void UWatchTab::resizeEvent(QResizeEvent* event)
{
    UVisualControllerWidget::resizeEvent(event);
    refreshPresentation();
    if(settingsPanel && !settingsPanel->isHidden())QTimer::singleShot(0,this,[this]{if(!settingsPanel->isHidden())updateInspectorSplitterSizes(true);});
}

void UWatchTab::refreshPresentation()
{
    using namespace NMSDK::Gui;
    const auto mode=UiDensityController::instance()->plotMode();
    const int cells=isChartExpanded()?1:visibleSlotCount();
    const bool dense=mode==PlotDensity::Auto
        ? (cells>1 || height()<800 || width()<1400 || m_document.denseGrid)
        : mode!=PlotDensity::Detailed;
    applyDenseMode(dense);
    if(!property("axisUpdateQueued").toBool()){
        setProperty("axisUpdateQueued",true);
        QTimer::singleShot(0,this,[this]{setProperty("axisUpdateQueued",false);updateSharedAxes();});
    }
}

void UWatchTab::updateSharedAxes()
{
    using namespace NMSDK::Gui;
    const auto mode=UiDensityController::instance()->plotMode();
    const bool share=!isChartExpanded() && tabColNumber>0 && tabRowNumber>1 &&
        chartsHost->height()<=chartsHost->parentWidget()->height() &&
        (mode==PlotDensity::Monitor || (mode==PlotDensity::Auto && tabRowNumber>=3));
    for(int i=0;i<graph.size();++i) {
        auto* c=graph[i];
        if(!c)continue;
        bool hide=false;
        const int last=(tabRowNumber-1)*tabColNumber+(tabColNumber?i%tabColNumber:0);
        if(share && i<last && last<graph.size() && graph[last] && !graph[last]->isHidden() && isAncestorOf(c) && isAncestorOf(graph[last])){
            auto* ref=graph[last];
            hide=c->getVizKind()==NMSDK::Plot::VizKind::TimeSeries && ref->getVizKind()==c->getVizKind()
              && ref->getAxisXName()==c->getAxisXName() && c->axisX->min()==ref->axisX->min()
              && c->axisX->max()==ref->axisX->max() && c->width()==ref->width()
              && c->mapTo(this,QPoint()).x()==ref->mapTo(this,QPoint()).x()
              && qAbs(c->chart->plotArea().left()-ref->chart->plotArea().left())<2
              && qAbs(c->chart->plotArea().right()-ref->chart->plotArea().right())<2;
        }
        if(c->axisX->labelsVisible()==hide)c->axisX->setLabelsVisible(!hide);
        if(c->axisX->isTitleVisible()==hide)c->axisX->setTitleVisible(!hide);
    }
}

void UWatchTab::applyDenseMode(bool dense)
{
    m_denseMode = dense;
    const int fh=fontMetrics().height();

    for (UWatchChart* c : graph)
    {
        if (c) {
            c->setMinimumSize(qMax(196,fh*11),qMax(126,fh*7)+(dense?0:54));
            c->setDenseChrome(dense);
        }
    }
    if (m_sharedModeBar)
        m_sharedModeBar->setVisible(dense && countGraphs() > 0);
    syncSharedModeBarFromActive();
}

void UWatchTab::ensureSharedModeBar()
{
    if (m_sharedModeBar || !chartsColumn)
        return;
    auto* columnLayout = qobject_cast<QVBoxLayout*>(chartsColumn->layout());
    if (!columnLayout)
        return;

    m_sharedModeBar = new QToolBar(tr("Active chart tools"), chartsColumn);
    m_sharedModeBar->setObjectName(QStringLiteral("watchSharedModeBar"));
    m_sharedModeBar->setIconSize(QSize(16, 16));
    m_sharedModeBar->setMovable(false);
    m_sharedPan = m_sharedModeBar->addAction(tr("Pan"));
    m_sharedBoxZoom = m_sharedModeBar->addAction(tr("Box zoom"));
    m_sharedTrack = m_sharedModeBar->addAction(tr("Track"));
    m_sharedReset = m_sharedModeBar->addAction(tr("Reset"));
    m_sharedExpand = m_sharedModeBar->addAction(tr("Expand"));
    UContextHelp::assign("graph-widget.html#panels", {m_sharedExpand});
    UContextHelp::assign("graph-widget.html#zoom", {m_sharedPan, m_sharedBoxZoom, m_sharedTrack,
        m_sharedReset});
    for (QAction* a : {m_sharedPan, m_sharedBoxZoom, m_sharedTrack})
    {
        if (a)
            a->setCheckable(true);
    }
    if (m_sharedExpand)
        m_sharedExpand->setCheckable(true);

    connect(m_sharedPan, &QAction::triggered, this, [this]() {
        if (UWatchChart* c = getChart(m_activeChartIndex))
            c->triggerModePan();
        syncSharedModeBarFromActive();
    });
    connect(m_sharedBoxZoom, &QAction::triggered, this, [this]() {
        if (UWatchChart* c = getChart(m_activeChartIndex))
            c->triggerModeBoxZoom();
        syncSharedModeBarFromActive();
    });
    connect(m_sharedTrack, &QAction::triggered, this, [this]() {
        if (UWatchChart* c = getChart(m_activeChartIndex))
            c->triggerModeTrack();
        syncSharedModeBarFromActive();
    });
    connect(m_sharedReset, &QAction::triggered, this, [this]() {
        if (UWatchChart* c = getChart(m_activeChartIndex))
            c->triggerModeReset();
    });
    connect(m_sharedExpand, &QAction::triggered, this, [this]() {
        toggleExpandChart(m_activeChartIndex);
        syncSharedModeBarFromActive();
    });

    columnLayout->insertWidget(0, m_sharedModeBar);
    m_sharedModeBar->hide();
}

void UWatchTab::syncSharedModeBarFromActive()
{
    if (!m_sharedModeBar || !m_sharedModeBar->isVisible())
        return;
    UWatchChart* c = getChart(m_activeChartIndex);
    if (!c)
        return;
    QSignalBlocker b1(m_sharedPan);
    QSignalBlocker b2(m_sharedBoxZoom);
    QSignalBlocker b3(m_sharedTrack);
    QSignalBlocker b4(m_sharedExpand);
    if (m_sharedPan)
        m_sharedPan->setChecked(c->isModePanChecked());
    if (m_sharedBoxZoom)
        m_sharedBoxZoom->setChecked(c->isModeBoxZoomChecked());
    if (m_sharedTrack)
        m_sharedTrack->setChecked(c->isModeTrackChecked());
    if (m_sharedExpand)
    {
        m_sharedExpand->setVisible(countGraphs() > 1);
        m_sharedExpand->setChecked(isChartExpanded() && m_expandedIndex == m_activeChartIndex);
        m_sharedExpand->setText(m_sharedExpand->isChecked() ? tr("Restore") : tr("Expand"));
    }
}

void UWatchTab::setAllLegendsVisible(bool visible)
{
    for (UWatchChart* c : graph)
    {
        if (c)
            c->setLegendVisible(visible);
    }
    syncDocumentFromCharts();
    if (settingsPanel)
        settingsPanel->refreshFromTab();
}

bool UWatchTab::hidePanel(int chartIndex)
{
    if (chartIndex < 0 || chartIndex >= graph.size() || !graph[chartIndex])
        return false;
    int visiblePanelCount = 0;
    for (UWatchChart* chart : graph)
        if (chart && chart->isPanelVisible())
            ++visiblePanelCount;
    if (visiblePanelCount <= 1)
        return false;
    graph[chartIndex]->setPanelVisible(false);
    graph[chartIndex]->hide();
    createGridLayout(tabRowNumber, tabColNumber);
    return true;
}

bool UWatchTab::showPanel(int chartIndex)
{
    if (chartIndex < 0 || chartIndex >= graph.size() || !graph[chartIndex])
        return false;
    if (!graph[chartIndex]->isInGrid())
        return bringPanelIntoGrid(chartIndex);
    graph[chartIndex]->setPanelVisible(true);
    createGridLayout(tabRowNumber, tabColNumber);
    return true;
}

bool UWatchTab::bringPanelIntoGrid(int chartIndex)
{
    if (chartIndex < 0 || chartIndex >= graph.size() || !graph[chartIndex])
        return false;
    UWatchChart* chart = graph[chartIndex];
    chart->setPanelVisible(true);
    if (chart->isInGrid())
    {
        setActiveChart(chartIndex);
        return true;
    }

    const int targetIndex = qMin(qMax(0, visibleSlotCount() - 1), graph.size() - 1);
    if (targetIndex == chartIndex)
    {
        createGridLayout(tabRowNumber, tabColNumber);
        setActiveChart(chart->chartIndex);
        return chart->isInGrid();
    }
    return movePanel(chartIndex, targetIndex) && chart->isInGrid();
}

bool UWatchTab::duplicatePanel(int chartIndex)
{
    if (chartIndex < 0 || chartIndex >= graph.size() || !graph[chartIndex])
        return false;
    const NMSDK::Plot::PlotPanel snap = graph[chartIndex]->toPlotPanel();
    createGraph();
    UWatchChart* dst = graph.last();
    dst->ensurePanelId();
    NMSDK::Plot::PlotPanel copy = snap;
    copy.id = dst->panelId();
    copy.title = snap.title.isEmpty() ? tr("Chart copy") : (snap.title + tr(" (copy)"));
    dst->applyPlotPanelMeta(copy);
    for (const NMSDK::Plot::PlotSeries& serie : snap.series)
    {
        const bool serieIsXY = serie.binding.x.kind == NMSDK::Plot::DataRoleKind::Property;
        if (serieIsXY)
        {
            dst->createSerieXY(serie.binding.channel,
                               serie.binding.x.prop.component, serie.binding.x.prop.property,
                               serie.binding.x.prop.jx, serie.binding.x.prop.jy,
                               serie.binding.y.prop.component, serie.binding.y.prop.property,
                               serie.binding.y.prop.jx, serie.binding.y.prop.jy,
                               serie.yOffset, snap.viz,
                               serie.binding.x.prop.slice, serie.binding.y.prop.slice);
        }
        else
        {
            dst->createSerie(serie.binding.channel, serie.binding.y.prop.component,
                             serie.binding.y.prop.property, QString(),
                             serie.binding.y.prop.jx < 0 ? 0 : serie.binding.y.prop.jx,
                             serie.binding.y.prop.jy < 0 ? 0 : serie.binding.y.prop.jy,
                             snap.axisXRange, serie.yOffset);
        }
        const int seriesIndex = dst->countSeries() - 1;
        if (seriesIndex >= 0 && dst->getSerie(seriesIndex))
        {
            UWatchSerie* copiedSerie = dst->getSerie(seriesIndex);
            if (!serie.visual.displayName.isEmpty())
                dst->setSerieName(seriesIndex, serie.visual.displayName);
            dst->setSerieWidth(seriesIndex, serie.visual.width);
            dst->setSerieLineType(seriesIndex, static_cast<Qt::PenStyle>(serie.visual.penStyle));
            copiedSerie->setColor(serie.visual.color);
            copiedSerie->windowSize = serie.binding.windowSize;
            copiedSerie->xyMinIntervalMs = serie.binding.xyMinIntervalMs;
            copiedSerie->xyMinDistance = serie.binding.xyMinDistance;
            dst->setSerieEnabled(seriesIndex, serie.enabled);
        }
    }
    // Expand grid if needed to show the new panel.
    const int need = countGraphs();
    int cols = tabColNumber > 0 ? tabColNumber : 1;
    int rows = (need + cols - 1) / cols;
    createGridLayout(rows, cols);
    // Completing a grid row can append blank charts after the copy.
    setActiveChart(graph.indexOf(dst));
    return true;
}

bool UWatchTab::deletePanel(int chartIndex, bool confirm)
{
    if (chartIndex < 0 || chartIndex >= graph.size() || !graph[chartIndex])
        return false;
    if (countGraphs() <= 1)
        return false;
    UWatchChart* chart = graph[chartIndex];
    if (chart->isPanelVisible())
    {
        int visiblePanelCount = 0;
        for (UWatchChart* candidate : graph)
            if (candidate && candidate->isPanelVisible())
                ++visiblePanelCount;
        if (visiblePanelCount <= 1)
        {
            QMessageBox::information(this, tr("Keep a panel visible"),
                                     tr("Show another panel before deleting the last visible panel."));
            return false;
        }
    }
    const int seriesCount = chart->countSeries();
    if (confirm)
    {
        const QString msg = tr("Delete panel \"%1\" with %2 series?\nUse Undo (Ctrl+Z) to restore.")
                                .arg(chart->getChartTitle())
                                .arg(seriesCount);
        if (QMessageBox::question(this, tr("Delete panel"), msg) != QMessageBox::Yes)
            return false;
        if (m_undoStack)
        {
            m_undoStack->push(new WatchDeletePanelCommand(this, chartIndex, chart->getChartTitle()));
            return true;
        }
    }
    return deletePanelImpl(chartIndex);
}

bool UWatchTab::deletePanelImpl(int chartIndex)
{
    if (chartIndex < 0 || chartIndex >= graph.size() || !graph[chartIndex])
        return false;
    deleteGraph(chartIndex);
    for (int i = 0; i < graph.size(); ++i)
    {
        if (graph[i])
            graph[i]->setChartIndex(i);
    }
    int cols = tabColNumber > 0 ? tabColNumber : 1;
    int rows = qMax(1, (countGraphs() + cols - 1) / cols);
    if (rows * cols < countGraphs())
        rows = (countGraphs() + cols - 1) / cols;
    createGridLayout(qMin(rows, countGraphs()), cols);
    refreshInspectorIfOpen();
    return true;
}

void UWatchTab::onDuplicatePanelRequested(int chartIndex)
{
    duplicatePanel(chartIndex);
}

void UWatchTab::onHidePanelRequested(int chartIndex)
{
    hidePanel(chartIndex);
}

void UWatchTab::onDeletePanelRequested(int chartIndex)
{
    deletePanel(chartIndex, true);
}

bool UWatchTab::quickAddTimeSeries(int chartIndex,
                                   const QString& component,
                                   const QString& property,
                                   int jx,
                                   int jy,
                                   int channel)
{
    if (chartIndex < 0 || chartIndex >= graph.size() || !graph[chartIndex])
        return false;
    UWatchChart* chart = graph[chartIndex];
    if (!chart->canAddVizKind(NMSDK::Plot::VizKind::TimeSeries))
        return false;
    chart->createSerie(channel, component, property, QString(), jx, jy,
                       chart->getAxisXrange(), 0.0);
    syncDocumentFromCharts();
    if (settingsPanel)
        settingsPanel->refreshFromTab();
    return true;
}

void UWatchTab::applyPanelBinding(UWatchChart* chart, const NMSDK::Plot::PlotPanel& panel)
{
    if (!chart)
        return;
    while (chart->countSeries() > 0)
        chart->deleteSerie(0);
    chart->applyPlotPanelMeta(panel);
    for (const NMSDK::Plot::PlotSeries& serie : panel.series)
    {
        const double time_interval = panel.axisXRange > 0 ? panel.axisXRange : chart->getAxisXrange();
        const bool serieIsXY = serie.binding.x.kind == NMSDK::Plot::DataRoleKind::Property;
        const NMSDK::Plot::VizKind wantViz = serieIsXY
            ? (NMSDK::Plot::isXYFamily(panel.viz) ? panel.viz : NMSDK::Plot::VizKind::XYLine)
            : NMSDK::Plot::VizKind::TimeSeries;
        if (!chart->canAddVizKind(wantViz))
            continue;
        if (serieIsXY)
        {
            chart->createSerieXY(
                serie.binding.channel,
                serie.binding.x.prop.component,
                serie.binding.x.prop.property,
                serie.binding.x.prop.jx,
                serie.binding.x.prop.jy,
                serie.binding.y.prop.component,
                serie.binding.y.prop.property,
                serie.binding.y.prop.jx,
                serie.binding.y.prop.jy,
                serie.yOffset,
                wantViz,
                serie.binding.x.prop.slice,
                serie.binding.y.prop.slice);
        }
        else
        {
            chart->createSerie(
                serie.binding.channel,
                serie.binding.y.prop.component,
                serie.binding.y.prop.property,
                QString(),
                serie.binding.y.prop.jx < 0 ? 0 : serie.binding.y.prop.jx,
                serie.binding.y.prop.jy < 0 ? 0 : serie.binding.y.prop.jy,
                time_interval,
                serie.yOffset);
        }
        const int idx = chart->countSeries() - 1;
        if (idx < 0)
            continue;
        if (chart->getSerie(idx))
            chart->getSerie(idx)->setPlotSeriesId(serie.id);
        if (!serie.visual.displayName.isEmpty())
            chart->setSerieName(idx, serie.visual.displayName);
        chart->setSerieWidth(idx, serie.visual.width);
        chart->setSerieLineType(idx, static_cast<Qt::PenStyle>(serie.visual.penStyle));
        chart->getSerie(idx)->setColor(serie.visual.color);
        chart->getSerie(idx)->windowSize = serie.binding.windowSize;
        chart->getSerie(idx)->xyMinIntervalMs = serie.binding.xyMinIntervalMs;
        chart->getSerie(idx)->xyMinDistance = serie.binding.xyMinDistance;
        chart->setSerieEnabled(idx, serie.enabled);
    }
}

bool UWatchTab::restorePanelSnapshot(int insertIndex, const NMSDK::Plot::PlotPanel& panel,
                                     bool preservePanelId)
{
    UWatchChart* chart = nullptr;
    if (preservePanelId && insertIndex >= 0 && insertIndex < graph.size())
    {
        UWatchChart* candidate = graph[insertIndex];
        if (candidate && candidate->countSeries() == 0 && candidate->isPanelVisible())
            chart = candidate;
    }
    const bool created = !chart;
    if (!chart)
        createGraph();
    const int idx = chart ? insertIndex : countGraphs() - 1;
    if (!chart)
        chart = getChart(idx);
    if (!chart)
        return false;
    NMSDK::Plot::PlotPanel copy = panel;
    if (!preservePanelId || copy.id.isEmpty())
        copy.id = chart->panelId();
    applyPanelBinding(chart, copy);
    if (!panel.title.isEmpty())
        chart->setChartTitle(panel.title);
    chart->setPanelVisible(true);

    if (created && insertIndex >= 0 && insertIndex < graph.size() - 1)
    {
        graph.move(graph.size() - 1, insertIndex);
        for (int i = 0; i < graph.size(); ++i)
        {
            if (graph[i])
                graph[i]->setChartIndex(i);
        }
    }
    int cols = tabColNumber > 0 ? tabColNumber : 1;
    int rows = qMax(1, (countGraphs() + cols - 1) / cols);
    createGridLayout(rows, cols);
    setActiveChart(qBound(0, insertIndex, countGraphs() - 1));
    syncDocumentFromCharts();
    return true;
}

bool UWatchTab::movePanelToWatchTab(int chartIndex, int destinationTabIndex)
{
    UWatch* watch = qobject_cast<UWatch*>(window());
    return watch && watch->movePanelBetweenTabs(this, chartIndex, destinationTabIndex);
}

void UWatchTab::openQuickAddDialog(int chartIndex)
{
    if (chartIndex < 0 || chartIndex >= graph.count() || !graph[chartIndex])
        return;
    UWatchQuickAddDialog dlg(application, this, chartIndex, this);
    if (dlg.exec() != QDialog::Accepted || !dlg.selectionComplete())
        return;
    UWatchChart* target = getChart(dlg.targetChartIndex());
    if (!target)
        return;
    if (!target->isPanelVisible() || !target->isInGrid())
        bringPanelIntoGrid(target->chartIndex);
    const int targetIndex = target->chartIndex;
    setActiveChart(targetIndex);
    const auto selected = dlg.selectedSignals();
    for (const auto& signal : selected)
        quickAddTimeSeries(targetIndex, signal.component, signal.property,
                           signal.jx, signal.jy, signal.channel);
}

void UWatchTab::refreshInspectorIfOpen()
{
    if (settingsPanel && settingsPanel->isVisible())
        settingsPanel->refreshFromTab();
}

void UWatchTab::pushSerieEnabledUndo(int chartIndex, int serieIndex, bool enabled)
{
    if (!m_undoStack)
        return;
    UWatchChart* chart = getChart(chartIndex);
    if (!chart || serieIndex < 0 || serieIndex >= chart->countSeries())
        return;
    if (chart->isSerieEnabled(serieIndex) == enabled)
        return;
    m_undoStack->push(new WatchSerieEnabledCommand(this, chartIndex, serieIndex, enabled));
}

void UWatchTab::pushPanelMoveUndo(int fromIndex, int toIndex)
{
    if (!m_undoStack || fromIndex < 0 || toIndex < 0
        || fromIndex >= graph.size() || toIndex >= graph.size() || fromIndex == toIndex)
        return;
    m_undoStack->push(new WatchPanelMoveCommand(this, fromIndex, toIndex));
}

void UWatchTab::pushSerieDeleteUndo(int chartIndex, int serieIndex)
{
    if (!m_undoStack)
        return;
    UWatchChart* chart = getChart(chartIndex);
    if (!chart || serieIndex < 0 || serieIndex >= chart->countSeries())
        return;
    m_undoStack->push(new WatchSerieDeleteCommand(this, chartIndex, serieIndex));
}

void UWatchTab::pushSerieDuplicateUndo(int chartIndex, int serieIndex)
{
    if (!m_undoStack)
        return;
    UWatchChart* chart = getChart(chartIndex);
    if (!chart || serieIndex < 0 || serieIndex >= chart->countSeries())
        return;
    m_undoStack->push(new WatchSerieDuplicateCommand(this, chartIndex, serieIndex));
}

void UWatchTab::pushSerieMoveUndo(int chartIndex, int fromIndex, int toIndex)
{
    if (!m_undoStack || fromIndex == toIndex)
        return;
    UWatchChart* chart = getChart(chartIndex);
    if (!chart || fromIndex < 0 || toIndex < 0
        || fromIndex >= chart->countSeries() || toIndex >= chart->countSeries())
        return;
    m_undoStack->push(new WatchSerieMoveCommand(this, chartIndex, fromIndex, toIndex));
}

bool UWatchTab::movePanel(int fromIndex, int toIndex)
{
    if (fromIndex < 0 || toIndex < 0 || fromIndex >= graph.size() || toIndex >= graph.size()
        || fromIndex == toIndex)
        return false;
    graph.move(fromIndex, toIndex);
    for (int i = 0; i < graph.size(); ++i)
    {
        if (graph[i])
            graph[i]->setChartIndex(i);
    }
    createGridLayout(tabRowNumber, tabColNumber);
    setActiveChart(toIndex);
    syncDocumentFromCharts();
    refreshInspectorIfOpen();
    return true;
}

bool UWatchTab::renamePanel(int chartIndex, const QString& title)
{
    if (chartIndex < 0 || chartIndex >= graph.size() || !graph[chartIndex])
        return false;
    graph[chartIndex]->setChartTitle(title);
    syncDocumentFromCharts();
    refreshInspectorIfOpen();
    return true;
}

QString UWatchTab::watchTemplatesDir() const
{
    const QString projectDir = NMSDK::Plot::watchTemplatesRoot(application);
    if (!projectDir.isEmpty())
    {
        QDir().mkpath(projectDir);
        return projectDir;
    }
    return NMSDK::Plot::sharedWatchTemplatesRoot();
}

bool UWatchTab::saveWatchTemplateAs(const QString& filePath)
{
    syncDocumentFromCharts();
    QString err;
    if (!NMSDK::Plot::saveWatchTemplateFile(filePath, m_document, &err))
    {
        QMessageBox::warning(this, tr("Save Watch template"), err);
        return false;
    }
    return true;
}

namespace {
// A single chart has one X axis family. Keep every binding, moving only
// incompatible series to a sibling panel before creating any live readers.
int prepareTemplatePanels(NMSDK::Plot::PlotDocument& doc, QStringList& notes,
                          bool& needsAddressConfirmation)
{
    using namespace NMSDK::Plot;
    QVector<PlotPanel> extra;
    int total = 0;
    for (int i = 0; i < doc.panels.size(); ++i)
    {
        auto& panel = doc.panels[i];
        const bool xy = isXYFamily(panel.viz);
        QVector<PlotSeries> keep, move;
        for (auto& serie : panel.series)
        {
            ++total;
            auto& binding = serie.binding;
            const bool pair = binding.x.kind == DataRoleKind::Property;
            for (auto* role : {&binding.x, &binding.y})
            {
                if (role->kind != DataRoleKind::Property)
                    continue;
                auto& p = role->prop;
                const bool useRow = p.slice != SliceKind::Column;
                const bool useColumn = p.slice != SliceKind::Row;
                const QString address = QStringLiteral("%1.%2[%3,%4]").arg(p.component, p.property)
                                            .arg(p.jx).arg(p.jy);
                if ((useRow && p.jx < -1) || (useColumn && p.jy < -1))
                {
                    notes << QObject::tr("%1: invalid negative index in %2. The tab is unchanged.")
                                 .arg(serie.visual.displayName, address);
                    return -1;
                }
                // A missing legacy field decodes as -1. Only a user-approved
                // import may turn it into the first cell. Ignore unused slice axes.
                if ((useRow && p.jx == -1) || (useColumn && p.jy == -1))
                {
                    needsAddressConfirmation = true;
                    if (useRow && p.jx == -1)
                        p.jx = 0;
                    if (useColumn && p.jy == -1)
                        p.jy = 0;
                    notes << QObject::tr("%1: missing index in %2. Use [%3,%4]?")
                                 .arg(serie.visual.displayName, address).arg(p.jx).arg(p.jy);
                }
            }
            if (resolveWatchChannel(binding.channel) < 0)
                notes << QObject::tr("%1: channel %2 is unavailable. The series will remain offline.")
                             .arg(serie.visual.displayName).arg(binding.channel);
            (pair == xy ? keep : move).append(serie);
        }
        if (move.isEmpty())
            continue;
        PlotPanel other = panel;
        other.series = move;
        other.viz = xy ? VizKind::TimeSeries : VizKind::XYLine;
        other.axisXName = xy ? QObject::tr("time, sec") : move.first().binding.x.prop.property;
        other.fixedXRange = false;
        other.trackLatest = xy;
        other.interaction = xy ? InteractionMode::TrackLatest : InteractionMode::FrozenZoom;
        const auto family = xy ? QObject::tr("Time") : QObject::tr("XY");
        if (keep.isEmpty())
        {
            panel = other;
            notes << QObject::tr("Panel %1: all %2 series use %3. The X axis will be adjusted.")
                         .arg(i + 1).arg(move.size()).arg(family);
            continue;
        }
        panel.series = keep;
        other.id = makePlotObjectId(QStringLiteral("panel"));
        other.title = QObject::tr("%1 (%2)").arg(panel.title, family);
        extra.append(other);
        notes << QObject::tr("Panel %1: keep %2 series. Move %3 to panel %4 (%5) because the X axes differ.")
                     .arg(i + 1).arg(keep.size()).arg(move.size()).arg(doc.panels.size() + extra.size()).arg(family);
    }
    if (!extra.isEmpty())
    {
        doc.panels += extra;
        doc.gridRows = (doc.panels.size() + doc.gridCols - 1) / doc.gridCols;
        doc.colSplitterSizes.clear();
        doc.rowSplitterSizes.clear();
    }
    return total;
}

bool confirmTemplatePlan(QWidget* parent, int count, const QStringList& notes)
{
    QDialog dialog(parent);
    UContextHelp::assign("watch-window.html#templates", {&dialog});
    dialog.setObjectName(QStringLiteral("watchTemplateReview"));
    dialog.setWindowTitle(QObject::tr("Review Watch template"));
    auto* layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(QObject::tr("All %1 series will be kept. Replace this tab?").arg(count), &dialog));
    auto* details = new QPlainTextEdit(&dialog);
    details->setReadOnly(true);
    details->setPlainText(notes.join(QLatin1Char('\n')));
    layout->addWidget(details);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Open | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.resize(510, 280);
    return dialog.exec() == QDialog::Accepted;
}
} // namespace

bool UWatchTab::loadWatchTemplateFrom(const QString& filePath, bool reassignIds,
                                      bool confirmAdjustments)
{
    m_templateLoadNotes.clear();
    if (CalculationModeFlag.Get())
        return false;

    NMSDK::Plot::PlotDocument doc;
    QString err;
    if (!NMSDK::Plot::loadWatchTemplateFile(filePath, doc, &err))
    {
        m_templateLoadNotes << err;
        if (confirmAdjustments)
            QMessageBox::warning(this, tr("Load Watch template"), err);
        return false;
    }
    if (doc.gridCols > qMax(8, int(doc.panels.size()))
        || qint64(doc.gridRows) * doc.gridCols > std::numeric_limits<int>::max())
    {
        m_templateLoadNotes << tr("Invalid Watch grid size.");
        if (confirmAdjustments)
            QMessageBox::warning(this, tr("Load Watch template"), m_templateLoadNotes.first());
        return false;
    }
    bool needsAddressConfirmation = false;
    const int expected = prepareTemplatePanels(doc, m_templateLoadNotes, needsAddressConfirmation);
    if (expected < 0)
    {
        if (confirmAdjustments)
            QMessageBox::warning(this, tr("Load Watch template"), m_templateLoadNotes.last());
        return false;
    }
    if (needsAddressConfirmation && !confirmAdjustments)
        return false;
    if (reassignIds)
        NMSDK::Plot::reassignPlotObjectIds(doc);
    {
        // Exercise the same panel and series builders, without registering
        // readers or changing the active tab's sampling window on cancellation.
        UWatchTab preview(nullptr, application);
        preview.m_templatePreview = true;
        preview.applyPlotDocument(doc);
        int actual = 0;
        for (int i = 0; i < preview.countGraphs(); ++i)
            actual += preview.getChart(i)->countSeries();
        preview.deleteGraphs(0);
        if (actual != expected)
        {
            m_templateLoadNotes << tr("The preview could place only %1 of %2 series. The current tab is unchanged.")
                                       .arg(actual).arg(expected);
            if (confirmAdjustments)
                QMessageBox::warning(this, tr("Load Watch template"), m_templateLoadNotes.join(QLatin1Char('\n')));
            return false;
        }
    }
    if (confirmAdjustments && !m_templateLoadNotes.isEmpty()
        && !confirmTemplatePlan(this, expected, m_templateLoadNotes))
        return false;
    // The calculation may have started while the file chooser was open.
    // Creating series registers readers and needs the environment lock.
    if (CalculationModeFlag.Get())
        return false;
    collapseExpandedChart();
    deleteGraphs(0); // A document replacement also removes hidden overflow panels.
    applyPlotDocument(doc);
    m_undoStack->clear();
    syncDocumentFromCharts();
    refreshInspectorIfOpen();
    return true;
}

void UWatchTab::saveWatchTemplateDialog()
{
    QString startDir = watchTemplatesDir();
    if (startDir.isEmpty())
        startDir = QDir::homePath();
    QDir().mkpath(startDir);
    const QString path = QFileDialog::getSaveFileName(
        this,
        tr("Save Watch template"),
        startDir + QStringLiteral("layout.watch.xml"),
        tr("Watch template (*.watch.xml);;XML (*.xml)"));
    if (path.isEmpty())
        return;
    QString out = path;
    if (!out.endsWith(QStringLiteral(".watch.xml"), Qt::CaseInsensitive)
        && !out.endsWith(QStringLiteral(".xml"), Qt::CaseInsensitive))
        out += QStringLiteral(".watch.xml");
    saveWatchTemplateAs(out);
}

void UWatchTab::loadWatchTemplateDialog()
{
    if (CalculationModeFlag.Get())
    {
        QToolTip::showText(QCursor::pos(),
                           tr("Pause the calculation before loading a Watch template"),
                           this);
        return;
    }

    QString startDir = watchTemplatesDir();
    if (startDir.isEmpty())
        startDir = QDir::homePath();
    const QString path = QFileDialog::getOpenFileName(
        this,
        tr("Load Watch template"),
        startDir,
        tr("Watch template (*.watch.xml);;XML (*.xml);;All (*)"));
    if (path.isEmpty())
        return;
    if (!loadWatchTemplateFrom(path, true, true) && CalculationModeFlag.Get())
    {
        QToolTip::showText(QCursor::pos(),
                           tr("Pause the calculation before loading a Watch template"),
                           this);
    }
}

void UWatchTab::syncTimeSeriesXRangeFromActive()
{
    if (m_activeChartIndex < 0 || m_activeChartIndex >= graph.size() || !graph[m_activeChartIndex])
        return;
    UWatchChart* src = graph[m_activeChartIndex];
    if (NMSDK::Plot::isXYFamily(src->getVizKind()))
        return;
    const double range = src->getAxisXmax() - src->getAxisXmin();
    for (int i = 0; i < graph.size(); ++i)
    {
        if (i == m_activeChartIndex || !graph[i])
            continue;
        if (NMSDK::Plot::isXYFamily(graph[i]->getVizKind()))
            continue;
        graph[i]->updateTimeIntervals(range);
    }
    syncDocumentFromCharts();
    refreshInspectorIfOpen();
}

void UWatchTab::syncTimeSeriesXBoundsFromActive()
{
    auto* src = graph.value(m_activeChartIndex, nullptr);
    if (!src || NMSDK::Plot::isXYFamily(src->getVizKind()))
        return;
    const double left = src->getAxisXmin(), right = src->getAxisXmax();
    if (!(right > left))
        return;
    for (auto* chart : graph)
    {
        if (!chart || NMSDK::Plot::isXYFamily(chart->getVizKind()))
            continue;
        chart->setInteractionTrackLatest(false);
        chart->updateTimeIntervals(right - left);
        chart->setAxisXRange(left, right);
        chart->fixInitialAxesState();
    }
    syncSharedModeBarFromActive();
    syncDocumentFromCharts();
    refreshInspectorIfOpen();
}
