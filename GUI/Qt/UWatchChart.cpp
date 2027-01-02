#include <QGraphicsLayout>
#include <cmath>
#include <QToolTip>
#include <QHelpEvent>
#include <QScopeGuard>
#include <QLegend>
#include "UWatchChart.h"
#include "UContextHelp.h"
#include <QSaveFile>
#include "ui_UWatchChart.h"
#include "UStyleManager.h"
#include <QMargins>
#include <QPainter>
#include <QPaintEvent>
#include <QPen>
#include <QVBoxLayout>
#include <QToolBar>
#include <QAction>
#include <QGraphicsView>
#include <QMouseEvent>
#include <QSet>
#include <QtCharts/QXYSeries>
#include <iostream>

#include "UWatchTab.h"
#include "UVisualControllerWidget.h"
#include "Plot/WatchDebug.h"
#include "Plot/WatchPropertyDndPayload.h"
#include "Plot/PlotDataAdapter.h"
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QMimeData>
#include <cstdio>
#include <QFileInfo>
#include <QPainter>
#include <QtSvg/QSvgGenerator>

UWatchChart::UWatchChart(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::UWatchChart),
    pendingUpdate(false)
{
    setAccessibleName("UWatchChart");
    setObjectName(QStringLiteral("UWatchChart"));
    ui->setupUi(this);

    verticalLayout = new QVBoxLayout(this);
    chart = new QChart();
    chartView = new UWatchChartView(this);

    setLayout(verticalLayout);

    modeBar = new QToolBar(tr("Chart tools"), this);
    modeBar->setIconSize(QSize(16, 16));
    modeBar->setMovable(false);
    actPan = modeBar->addAction(tr("Pan"));
    actBoxZoom = modeBar->addAction(tr("Box zoom"));
    actTrack = modeBar->addAction(tr("Track"));
    actReset = modeBar->addAction(tr("Reset"));
    actExpand = modeBar->addAction(tr("Expand"));
    UContextHelp::assign("graph-widget.html#panels", {actExpand});
    UContextHelp::assign("graph-widget.html#zoom", {actPan, actBoxZoom, actTrack, actReset});
    UContextHelp::assign("graph-widget.html#axes", {this, chartView});
    actPan->setCheckable(true);
    actBoxZoom->setCheckable(true);
    actTrack->setCheckable(true);
    actTrack->setChecked(true);
    actBoxZoom->setChecked(true);
    actExpand->setCheckable(true);
    actExpand->setVisible(false);
    actPan->setToolTip(tr("Drag to pan the viewport"));
    actBoxZoom->setToolTip(tr("Drag a rectangle to zoom. Reverse drag (e.g. right-to-left) resets zoom."));
    actTrack->setToolTip(tr("Follow latest X data (time window). Disabled while zoomed."));
    actReset->setToolTip(tr("Restore axes and re-enable Track"));
    actExpand->setToolTip(tr("Expand this chart to fill the grid (double-click). Esc or click again to restore."));
    connect(actPan, &QAction::triggered, this, &UWatchChart::onModePan);
    connect(actBoxZoom, &QAction::triggered, this, &UWatchChart::onModeBoxZoom);
    connect(actTrack, &QAction::triggered, this, &UWatchChart::onModeTrack);
    connect(actReset, &QAction::triggered, this, &UWatchChart::onModeReset);
    connect(actExpand, &QAction::triggered, this, &UWatchChart::onModeExpand);

    verticalLayout->addWidget(modeBar);
    verticalLayout->addWidget(chartView);
    verticalLayout->setSpacing(0);
    // Leave room so selection chrome in paintEvent is not covered by children.
    verticalLayout->setContentsMargins(3, 3, 3, 3);

    //создаем и настраиваем оси
    axisX = new QValueAxis(this);
    axisY = new QValueAxis(this);

    ///Дефолтные подписи осей и их макс и мин
    setAxisXname("time, sec");
    setAxisYname("Output parameter");
    axisXrange = 5;
    axisX->setRange(0, axisXrange);
    axisY->setRange(-1, 1);

    //устанавливаем оси
    chart->addAxis(axisX, Qt::AlignBottom);
    chart->addAxis(axisY, Qt::AlignLeft);
    if (chart->legend())
        chart->legend()->setVisible(m_legendVisible);

    //устанавливаем график в график -_-
    chartView->setChart(chart);
    chartView->setRubberBand(QChartView::NoRubberBand);

    //делаем красивую рамочку для графика
    chartView->setFrameStyle(QFrame::Panel |QFrame::StyledPanel);

    chartView->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(chartView, SIGNAL(customContextMenuRequested(QPoint)), this, SLOT(slotCustomMenuRequested(QPoint)));
    connect(chartView, SIGNAL(updateChartAxes(double, double, double, double)), this, SLOT(updateAxes(double, double, double, double)));
    setAcceptDrops(true);
    if (chartView)
    {
        chartView->setAcceptDrops(true);
        if (chartView->viewport())
        {
            chartView->viewport()->setAcceptDrops(true);
            chartView->viewport()->installEventFilter(this);
        }
    }

    connect(chartView, &UWatchChartView::chartClicked, this, [this]() {
        emit chartActivated(chartIndex);
    });
    connect(chartView, &UWatchChartView::chartDoubleClicked, this, [this]() {
        emit chartActivated(chartIndex);
        emit expandToggleRequested(chartIndex);
    });

    WatchTab = dynamic_cast<UWatchTab*>(parent);

    connect(this, SIGNAL(UpdateTabGuiSignal(bool)), parent, SLOT(UpdateInterface(bool)));

    // Применяем стили темы к графику
    applyTheme();

    for(auto* axis:{axisX,axisY})
        connect(axis,&QValueAxis::rangeChanged,this,[this]{adaptTicks();});
    fixInitialAxesState();
}

UWatchChart::~UWatchChart()
{
    delete ui;
}

QColor UWatchChart::getDefaultColor(int index) const
{
    return UStyleManager::instance()->getChartSeriesColor(index);
}

void UWatchChart::applyTheme()
{
    if(!chart || !axisX || !axisY)
        return;
    
    UStyleManager* styleManager = UStyleManager::instance();
    
    // Применяем фон графика
    chart->setBackgroundBrush(QBrush(styleManager->getChartBackgroundColor()));
    
    // Применяем цвета осей
    QPen axisPen(styleManager->getChartAxisColor());
    axisX->setLinePenColor(styleManager->getChartAxisColor());
    axisY->setLinePenColor(styleManager->getChartAxisColor());
    
    // Применяем цвета подписей осей
    QBrush labelBrush(styleManager->getChartLabelColor());
    axisX->setLabelsBrush(labelBrush);
    axisY->setLabelsBrush(labelBrush);
    const QBrush titleBrush(styleManager->getChartTitleColor());
    axisX->setTitleBrush(titleBrush);
    axisY->setTitleBrush(titleBrush);
    if (chart->legend())
        chart->legend()->setLabelBrush(titleBrush);
    
    // Применяем цвета сетки
    axisX->setGridLineColor(styleManager->getChartGridColor());
    axisY->setGridLineColor(styleManager->getChartGridColor());
    
    // Применяем цвет заголовка
    chart->setTitleBrush(QBrush(styleManager->getChartTitleColor()));
    
    // Обновляем график
    chart->update();
}

void UWatchChart::setChartTitle(QString title)
{
    m_chartTitle = title;
    if (m_titleVisible && !m_denseChrome)
        chart->setTitle(m_chartTitle);
    update();
}

void UWatchChart::setChartIndex(int index)
{
    chartIndex = index;
}

void UWatchChart::setSerieName(int serieIndex, QString name)
{
    series[serieIndex]->setName(name);
    update();
}

void UWatchChart::setSerieColor(int serieIndex, int colorIndex)
{
    if (serieIndex < 0 || serieIndex >= series.count() || !series[serieIndex])
        return;
    const QColor c = getDefaultColor(colorIndex);
    series[serieIndex]->setColor(c);
    QPen pen = series[serieIndex]->pen();
    pen.setColor(c);
    if (pen.widthF() < 1.0)
        pen.setWidth(2);
    series[serieIndex]->setPen(pen);
    update();
}

int UWatchChart::suggestAutoColorIndex(int serieIndex) const
{
    QSet<QRgb> used;
    for (int i = 0; i < series.count(); ++i)
    {
        if (i == serieIndex || !series[i])
            continue;
        used.insert(series[i]->color().rgb());
    }
    // Prefer visually distinct order (avoid red, darkRed as first two).
    static const int kOrder[] = {8, 4, 10, 6, 0, 2, 11, 7, 5, 9, 1, 3, 12, 13, 14};
    const int n = qMax(1, UStyleManager::instance()->getChartSeriesColorCount());
    for (int oi : kOrder)
    {
        if (oi >= n)
            continue;
        if (!used.contains(getDefaultColor(oi).rgb()))
            return oi;
    }
    return serieIndex >= 0 ? (serieIndex % n) : 0;
}

void UWatchChart::setSerieLineType(int serieIndex, Qt::PenStyle lineType)
{
    QPen pen = series[serieIndex]->pen();
    pen.setStyle(lineType);
      series[serieIndex]->setPen(pen);
    update();
}

void UWatchChart::setSerieWidth(int serieIndex, int width)
{
    QPen pen = series[serieIndex]->pen();
    pen.setWidth(width);
    series[serieIndex]->setPen(pen);
    update();
}

void UWatchChart::setSerieStyle(int serieIndex, QColor color, int width, Qt::PenStyle lineType)
{
    QPen pen;
    pen.setColor(color);
    pen.setWidth(width);
    pen.setStyle(lineType);
    series[serieIndex]->setPen(pen);
    update();
}

void UWatchChart::setSerieYshift(int serieIndex, double y_shift)
{
    if (serieIndex < 0 || serieIndex >= series.size() || !series[serieIndex])
        return;
    UWatchSerie* serie = series[serieIndex];
    const double delta = y_shift - serie->YShift;
    if (delta == 0.0)
        return;
    serie->YShift = y_shift;
    for (QPointF& point : serie->xyRing)
        point.ry() += delta;
}

void UWatchChart::setSerieEnabled(int serieIndex, bool enabled)
{
    if (serieIndex < 0 || serieIndex >= series.size() || !series[serieIndex])
        return;
    series[serieIndex]->setVisible(enabled);
    update();
    emit UpdateTabGuiSignal(false);
}

bool UWatchChart::isSerieEnabled(int serieIndex) const
{
    if (serieIndex < 0 || serieIndex >= series.size() || !series[serieIndex])
        return false;
    return series[serieIndex]->isVisible();
}

bool UWatchChart::moveSerie(int fromIndex, int toIndex)
{
    if (fromIndex < 0 || toIndex < 0 || fromIndex >= series.size() || toIndex >= series.size()
        || fromIndex == toIndex)
        return false;
    series.move(fromIndex, toIndex);
    emit UpdateTabGuiSignal(false);
    return true;
}

int UWatchChart::duplicateSerie(int serieIndex)
{
    if (serieIndex < 0 || serieIndex >= series.size() || !series[serieIndex])
        return -1;
    UWatchSerie* src = series[serieIndex];
    const NMSDK::Plot::PlotSeries snap = src->toPlotSeries();
    if (NMSDK::Plot::isXYFamily(src->vizKind))
    {
        createSerieXY(src->indexChannel,
                      src->xNameComponent, src->xNameProperty, src->xJx, src->xJy,
                      src->nameComponent, src->nameProperty, src->Jx, src->Jy,
                      src->YShift, src->vizKind, src->xSlice, src->ySlice);
    }
    else
    {
        createSerie(src->indexChannel, src->nameComponent, src->nameProperty, QString(),
                    src->Jx, src->Jy, axisXrange, src->YShift);
    }
    const int idx = countSeries() - 1;
    if (idx < 0)
        return -1;
    if (!snap.visual.displayName.isEmpty())
        setSerieName(idx, snap.visual.displayName + tr(" (copy)"));
    setSerieWidth(idx, snap.visual.width);
    setSerieLineType(idx, static_cast<Qt::PenStyle>(snap.visual.penStyle));
    getSerie(idx)->setColor(snap.visual.color);
    getSerie(idx)->windowSize = snap.binding.windowSize;
    getSerie(idx)->xyMinIntervalMs = snap.binding.xyMinIntervalMs;
    getSerie(idx)->xyMinDistance = snap.binding.xyMinDistance;
    setSerieEnabled(idx, snap.enabled);
    return idx;
}

void UWatchChart::ensurePanelId()
{
    if (m_panelId.isEmpty())
        m_panelId = NMSDK::Plot::makePlotObjectId(QStringLiteral("panel"));
}

void UWatchChart::setPanelId(const QString& id)
{
    if (!id.isEmpty())
        m_panelId = id;
}

void UWatchChart::setPanelVisible(bool visible)
{
    m_panelVisible = visible;
}

void UWatchChart::setDenseChrome(bool dense)
{
    m_denseChrome = dense;
    modeBar->setVisible(!dense);
    chart->layout()->setContentsMargins(0,0,0,0);
    const int m=dense?1:6;
    chart->setMargins(QMargins(m,m,m,m));
    chart->setBackgroundRoundness(0);
    chart->setTitle(!dense && m_titleVisible?m_chartTitle:QString());
    chart->legend()->setVisible(!dense && m_legendVisible);
    chart->legend()->setShowToolTips(true);
    int top=dense && (m_titleVisible || m_legendVisible)?fontMetrics().height()+4:3;
    setProperty("uiOwnMetrics",true);
    verticalLayout->setContentsMargins(3,top,3,3);
    adaptTicks();
    update();
}

void UWatchChart::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    adaptTicks();
}

void UWatchChart::adaptTicks()
{
    if(!axisX || !axisY)return;
    const int dx=qMax(64,fontMetrics().horizontalAdvance("-0.000e+00")+8);
    const bool isSmallPanel=m_denseChrome && WatchTab && WatchTab->countGraphs()>=16 &&
        !WatchTab->isChartExpanded() && width()<540;
    // Keep real units on each panel. The generic placeholder contains no scale information.
    const bool show=!(isSmallPanel && axisY->titleText()==QStringLiteral("Output parameter"));
    if(axisY->isTitleVisible()!=show)axisY->setTitleVisible(show);
    int x=qBound(2,(width()-90)/dx+1,9);
    int y=qBound(2,(height()-90)/(fontMetrics().height()+9)+1,5);
    // Prefer a labelled midpoint over long one-third and two-third labels.
    if(isSmallPanel && x==4)x=3;
    if(isSmallPanel && y==4)y=3;
    if(axisX->tickCount()!=x)axisX->setTickCount(x);
    if(axisY->tickCount()!=y)axisY->setTickCount(y);
    for(auto* axis:{axisX,axisY}){
        const auto step=(axis->max()-axis->min())/qMax(1,axis->tickCount()-1);
        const auto scale=qMax(qAbs(axis->max()),qAbs(axis->min()));
        const int precision=step>0 && scale>step?qBound(5,int(std::ceil(std::log10(scale)-std::log10(step)))+2,15):5;
        auto format=QString("%.%1g").arg(precision);
        if(axis->labelFormat()!=format)axis->setLabelFormat(format);
    }
}

void UWatchChart::fixInitialAxesState()
{
    InitialAxesState = {getAxisXmin(), getAxisXmax(), getAxisYmin(), getAxisYmax()};
}

void UWatchChart::restoreInitialAxesState()
{
//    updateTimeIntervals(InitialAxesState[0]);
    setAxisXmin(InitialAxesState[0]);
    setAxisXmax(InitialAxesState[1]);
    setAxisYmin(InitialAxesState[2]);
    setAxisYmax(InitialAxesState[3]);
}

bool UWatchChart::checkZoomed(void)
{
 if(InitialAxesState[0] != getAxisXmin() ||
    InitialAxesState[1] != getAxisXmax() ||
    InitialAxesState[2] != getAxisYmin() ||
    InitialAxesState[3] != getAxisYmax())
  return true;

 return false;
}

void UWatchChart::createSerie(int channelIndex, const QString componentName, const QString propertyName,
                              const QString type, int jx, int jy, double time_interval, double y_shift)
{
    Q_UNUSED(type);
    if (!canAddVizKind(NMSDK::Plot::VizKind::TimeSeries))
    {
        QMessageBox::warning(this, tr("Watch"),
                             tr("This chart already has Y(x) series. Time series cannot be mixed here. "
                                "Use another chart for Time series."));
        return;
    }

    series.push_back(new UWatchSerie());
    chart->addSeries(series.last());
    series.last()->attachAxis(axisX);
    series.last()->attachAxis(axisY);

    series.last()->setName(componentName+ ": " + propertyName +"(" + QString::number(jx)+", "+ QString::number(jy)+")");
    {
        const int autoIdx = suggestAutoColorIndex(series.count() - 1);
        setSerieColor(series.count() - 1, autoIdx);
    }

    series.last()->indexChannel = channelIndex;
    series.last()->nameComponent = componentName;
    series.last()->nameProperty = propertyName;
    series.last()->Jx = jx;
    series.last()->Jy = jy;
    series.last()->YShift = y_shift;
    series.last()->vizKind = NMSDK::Plot::VizKind::TimeSeries;
    series.last()->ySlice = NMSDK::Plot::SliceKind::Cell;

    if (!WatchTab || !WatchTab->isTemplatePreview())
        series.last()->lockReaders(time_interval);
    if (vizKind != NMSDK::Plot::VizKind::TimeSeries)
        setVizKind(NMSDK::Plot::VizKind::TimeSeries);
    connectSerieTooltip(series.last());
    emit UpdateTabGuiSignal(false);
}

void UWatchChart::createSerieXY(int channelIndex,
                                const QString& xComponent, const QString& xProperty, int xJx, int xJy,
                                const QString& yComponent, const QString& yProperty, int yJx, int yJy,
                                double y_shift, NMSDK::Plot::VizKind viz,
                                NMSDK::Plot::SliceKind xSlice, NMSDK::Plot::SliceKind ySlice)
{
    if (!NMSDK::Plot::isXYFamily(viz))
        viz = NMSDK::Plot::VizKind::XYLine;
    if (!canAddVizKind(viz))
    {
        QMessageBox::warning(this, tr("Watch"),
                             tr("This chart already has Time series. Y(x) series cannot be mixed here. "
                                "Use another chart for XY plots."));
        return;
    }

    series.push_back(new UWatchSerie());
    chart->addSeries(series.last());
    series.last()->attachAxis(axisX);
    series.last()->attachAxis(axisY);

    series.last()->setName(QStringLiteral("%1.%2 vs %3.%4")
                               .arg(xComponent, xProperty, yComponent, yProperty));
    {
        const int autoIdx = suggestAutoColorIndex(series.count() - 1);
        setSerieColor(series.count() - 1, autoIdx);
    }
    series.last()->indexChannel = channelIndex;
    series.last()->YShift = y_shift;
    series.last()->vizKind = viz;
    series.last()->applyBinding(
        NMSDK::Plot::makeXYBinding(
            channelIndex,
            NMSDK::Plot::PropertyRef{xComponent, xProperty, xJx, xJy, xSlice},
            NMSDK::Plot::PropertyRef{yComponent, yProperty, yJx, yJy, ySlice}),
        viz);

    // Markers so stepped X dwells read as points connected by segments.
    series.last()->setPointsVisible(true);
    if (viz == NMSDK::Plot::VizKind::XYScatter)
    {
        QPen p = series.last()->pen();
        p.setStyle(Qt::NoPen);
        series.last()->setPen(p);
    }

    if (!series.last()->isMatrixSliceXY() && (!WatchTab || !WatchTab->isTemplatePreview()))
        series.last()->lockReaders(0.0);

    if (!NMSDK::Plot::isXYFamily(vizKind))
        setVizKind(viz);
    connectSerieTooltip(series.last());
    emit UpdateTabGuiSignal(false);
}

bool UWatchChart::canAddVizKind(NMSDK::Plot::VizKind kind) const
{
    if (series.isEmpty())
        return true;
    for (const UWatchSerie* s : series)
    {
        if (s && !NMSDK::Plot::sameVizFamily(s->vizKind, kind))
            return false;
    }
    return true;
}

void UWatchChart::deleteSerie(int serieIndex)
{
    delete series[serieIndex];
    series.remove(serieIndex);
    emit UpdateTabGuiSignal(false);

}

void UWatchChart::addDataToSerie(int serieIndex, double x, double y)
{
    series[serieIndex]->append(x, y);
    emit UpdateTabGuiSignal(false);
}

int UWatchChart::countSeries()
{
    return series.count();
}

void UWatchChart::setAxisXname(QString name)
{
    axisX->setTitleText(name);
    emit UpdateTabGuiSignal(false);
}

void UWatchChart::setAxisYname(QString name)
{
    axisY->setTitleText(name);
    adaptTicks();
    emit UpdateTabGuiSignal(false);
}

void UWatchChart::setAxisXmin(double value)
{
    axisX->setMin(value);
    requestUpdate();
}

void UWatchChart::setAxisXmax(double value)
{
    axisX->setMax(value);
    requestUpdate();
}

void UWatchChart::setAxisXRange(double minValue, double maxValue)
{
    if (!axisX)
        return;
    if (!(maxValue > minValue))
    {
        const double pad = qMax(0.5, qAbs(minValue) * 0.01);
        minValue -= pad;
        maxValue = minValue + 2.0 * pad;
    }
    axisX->setRange(minValue, maxValue);
    requestUpdate();
}

bool UWatchChart::getIsAxisXtrackable(void) const
{
 return isAxisXtrackable;
}

void UWatchChart::updateTimeIntervals(double value)
{
    if (!std::isfinite(value) || value <= 0.0)
        return;
    setAxisXrange(value);
    // Frozen charts must update immediately, even when no samples arrive.
    // For tracking charts the next tick can slide this window to the latest data.
    if (axisX && !NMSDK::Plot::isXYFamily(vizKind) && (!isAxisXtrackable || !checkZoomed()))
    {
        const double left = getAxisXmin();
        setAxisXRange(left, left + value);
        fixInitialAxesState();
    }
    if (WatchTab && WatchTab->isTemplatePreview())
        return;

    for (int i = 0; i < series.size(); i++)
    {
        UWatchSerie* serie = series[i];
        if (!serie)
            continue;
        // XY readers keep SetTimeInterval(0) — do not overwrite with time window.
        if (NMSDK::Plot::isXYFamily(serie->vizKind))
            continue;

        auto env = serie->lockReaders(value);
        auto* reader = serie->data_reader;
        if (!env || !reader)
            continue;

        reader->SetTimeInterval(value);
        if (reader->NumPoints > 0)
            serie->windowSize = qMax(serie->windowSize, reader->NumPoints);

        if (NMSDK::WatchDebug::enabled())
        {
            std::fprintf(stderr,
                "[WatchDebug] updateTimeIntervals W=%.4f serie=%s Ti=%.4f NumPoints=%d\n",
                value,
                serie->nameComponent.isEmpty()
                    ? "?"
                    : (serie->nameComponent + QLatin1Char('.') + serie->nameProperty)
                          .toLocal8Bit()
                          .constData(),
                reader->TimeInterval,
                reader->NumPoints);
            std::fflush(stderr);
        }
    }

    emit UpdateTabGuiSignal(false);
}

void UWatchChart::setAxisYmin(double value)
{
    axisY->setMin(value);
    requestUpdate();
}

void UWatchChart::setAxisYmax(double value)
{
    axisY->setMax(value);
    requestUpdate();
}

void UWatchChart::requestUpdate()
{
    pendingUpdate = true;
}

void UWatchChart::commitUpdate()
{
    if (pendingUpdate) {
        pendingUpdate = false;
        chartView->update();
    }
}

void UWatchChart::updateAxes(double x_min, double x_max, double y_min, double y_max)
{
    // Reverse ROI first (before dead-zone): restores axes + Track.
    if (x_max < x_min || y_max < y_min)
    {
        restoreInitialAxesState();
        setInteractionTrackLatest(true);
        emit viewportChanged();
        emit UpdateTabGuiSignal(false);
        return;
    }

    // Dead-zone only for forward zoom: ignore if BOTH axes barely moved.
    const double xSpan = getAxisXmax() - getAxisXmin();
    const double ySpan = getAxisYmax() - getAxisYmin();
    if (std::abs(x_max - x_min) < 0.02 * xSpan
        && std::abs(y_max - y_min) < 0.02 * ySpan)
        return;

    setAxisXmin(x_min);
    setAxisXmax(x_max);
    setAxisYmin(y_min);
    setAxisYmax(y_max);

    emit viewportChanged();
    emit UpdateTabGuiSignal(false);
}


QString UWatchChart::getChartTitle()
{
    return m_chartTitle;
}

UWatchSerie *UWatchChart::getSerie(int index)
{
    return series[index];
}

QString UWatchChart::getAxisXName()
{
    return axisX->titleText();
}

QString UWatchChart::getAxisYName()
{
    return axisY->titleText();
}

QString UWatchChart::getSerieName(int serieIndex)
{
    return series[serieIndex]->name();
}

QColor UWatchChart::getSerieColor(int serieIndex)
{
    return series[serieIndex]->color();
}

int UWatchChart::getSerieWidth(int serieIndex)
{
    return series[serieIndex]->pen().width();
}

Qt::PenStyle UWatchChart::getSerieLineType(int serieIndex)
{
    return series[serieIndex]->pen().style();
}

double UWatchChart::getSerieYShift(int serieIndex)
{
    return series[serieIndex]->YShift;
}

double UWatchChart::getAxisXmin()
{
    return axisX->min();
}

double UWatchChart::getAxisXmax()
{
    return axisX->max();
}

double UWatchChart::getAxisYmin()
{
    return axisY->min();
}

double UWatchChart::getAxisYmax()
{
    return axisY->max();
}

double UWatchChart::getAxisXrange(void) const
{
 if(axisX && !isAxisXtrackable && !NMSDK::Plot::isXYFamily(vizKind)
    && axisX->max() > axisX->min())
     return axisX->max() - axisX->min();
 return axisXrange;
}

void UWatchChart::setAxisXrange(double value)
{
 axisXrange=value;
}

double  UWatchChart::getInitialAxisYmin()
{
 return InitialAxesState[2];
}

double  UWatchChart::getInitialAxisYmax()
{
 return InitialAxesState[3];
}


void UWatchChart::wheelEvent(QWheelEvent *event)
{
    //обработка прокрутки колеса мыши
    /// просто прокрутка = скролл
    /// ctrl + прокрутка = зум
    int degrees = event->angleDelta().y() / 8; // Convert from 1/8 degree units to degrees
    if(isCtrlPressed && isAxisYzoomable)
    { 
        if(degrees>0)
        {
           if(axisY->min()>0 && axisY->max()>0)axisY->setRange(axisY->min()*0.9,axisY->max()*1.1);
           else if(axisY->min()<0 && axisY->max()>0)axisY->setRange(axisY->min()*1.1,axisY->max()*1.1);
           else if(axisY->min()<0 && axisY->max()<0)axisY->setRange(axisY->min()*1.1,axisY->max()*0.9);
        }
        else
        {
           if(axisY->min()>0 && axisY->max()>0)axisY->setRange(axisY->min()*1.1,axisY->max()*0.9);
           else if(axisY->min()<0 && axisY->max()>0)axisY->setRange(axisY->min()*0.9,axisY->max()*0.9);
           else if(axisY->min()<0 && axisY->max()<0)axisY->setRange(axisY->min()*0.9,axisY->max()*1.1);
        }
        fixInitialAxesState();
    }
    else if(isAxisYscrollable)
    {
        if(degrees>0)
           axisY->setRange(axisY->min()+0.001*axisY->min(), axisY->max()+0.001*axisY->max());
        else
           axisY->setRange(axisY->min()-0.001*axisY->min(), axisY->max()-0.001*axisY->max());
    }
    emit UpdateTabGuiSignal(false);
}

//обработка кнопки ctrl
void UWatchChart::keyPressEvent(QKeyEvent *event)
{
    if(event->key() == 16777249) isCtrlPressed = true; //ctrl
}

void UWatchChart::keyReleaseEvent(QKeyEvent *event)
{
    if(event->key() == 16777249) isCtrlPressed = false;
}

void UWatchChart::slotCustomMenuRequested(QPoint pos)
{
    QMenu * menu = new QMenu(this);
    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);

    QAction * quickAddAction =      new QAction(tr("Quick add Y(t)…"), menu);
    QAction * addSeiesAction =      new QAction(tr("Add series (advanced)…"), menu);
    QAction * seriesOptionAction =  new QAction(tr("Series settings"), menu);
    QAction * chartOptionAction =   new QAction(tr("Chart settings"), menu);
    seriesOptionAction->setCheckable(true);
    chartOptionAction->setCheckable(true);
    if (WatchTab && WatchTab->isInspectorVisible())
    {
        seriesOptionAction->setChecked(
            WatchTab->currentInspectorPage() == PlotInspectorPage::Series);
        chartOptionAction->setChecked(
            WatchTab->currentInspectorPage() == PlotInspectorPage::Chart);
    }
    QAction * duplicateAction =     new QAction(tr("Duplicate panel"), menu);
    QAction * hideAction =          new QAction(tr("Hide panel"), menu);
    QAction * deleteAction =        new QAction(tr("Delete panel"), menu);
    QAction * expandAction =        new QAction(tr("Expand"), menu);
    QAction * saveAsAction =        new QAction(tr("Save chart…"), menu);
    QAction * quickSaveAction =     new QAction(tr("Quick save chart"), menu);
    QAction * restoreAxesAction =   new QAction(tr("Restore Axes"), menu);
    UContextHelp::assign("graph-widget.html#zoom", {restoreAxesAction});
    UContextHelp::assign("watch-window.html#export", {saveAsAction, quickSaveAction});
    UContextHelp::assign("graph-widget.html#panels", {duplicateAction, hideAction, deleteAction,
        expandAction});
    UContextHelp::assign("graph-widget.html#axes", {chartOptionAction});
    UContextHelp::assign("graph-widget.html#series", {seriesOptionAction});
    UContextHelp::assign("graph-widget.html#advanced", {addSeiesAction});
    UContextHelp::assign("graph-widget.html#quick", {quickAddAction});

    connect(quickAddAction, &QAction::triggered, this, [this]() {
        emit chartActivated(chartIndex);
        if (WatchTab)
            WatchTab->openQuickAddDialog(chartIndex);
    });
    connect(addSeiesAction, &QAction::triggered, this, &UWatchChart::addSeriesSlot);
    connect(seriesOptionAction, &QAction::triggered, this, &UWatchChart::seriesOptionSlot);
    connect(chartOptionAction, &QAction::triggered, this, &UWatchChart::chartOptionSlot);
    connect(duplicateAction, &QAction::triggered, this, [this]() { emit duplicatePanelRequested(chartIndex); });
    connect(hideAction, &QAction::triggered, this, [this]() { emit hidePanelRequested(chartIndex); });
    connect(deleteAction, &QAction::triggered, this, [this]() { emit deletePanelRequested(chartIndex); });
    connect(expandAction, &QAction::triggered, this, &UWatchChart::onModeExpand);
    connect(saveAsAction, &QAction::triggered, this, &UWatchChart::saveChartAsSlot);
    connect(quickSaveAction, &QAction::triggered, this, &UWatchChart::quickSaveChartSlot);
    connect(restoreAxesAction, &QAction::triggered, this, &UWatchChart::restoreAxes);

    menu->addAction(quickAddAction);
    menu->addAction(addSeiesAction);
    menu->addAction(seriesOptionAction);
    menu->addAction(chartOptionAction);
    menu->addSeparator();
    menu->addAction(duplicateAction);
    menu->addAction(hideAction);
    menu->addAction(deleteAction);
    menu->addAction(expandAction);
    menu->addSeparator();
    menu->addAction(saveAsAction);
    menu->addAction(quickSaveAction);
    menu->addAction(restoreAxesAction);

    menu->popup(mapToGlobal(pos));
}

void UWatchChart::addSeriesSlot()
{
    emit addSerieSignal(chartIndex);
}

void UWatchChart::seriesOptionSlot()
{
    emit openSettingsPanel(chartIndex, true);
}

void UWatchChart::chartOptionSlot()
{
    emit openSettingsPanel(chartIndex, false);
}

void UWatchChart::setSelected(bool selected)
{
    if (m_selected == selected)
    {
        update();
        return;
    }
    m_selected = selected;
    update();
}

bool UWatchChart::event(QEvent* event)
{
    if(event->type()==QEvent::ToolTip && m_denseChrome){
        auto* help=static_cast<QHelpEvent*>(event);
        QStringList names;
        if(m_titleVisible)names<<m_chartTitle;
        names<<axisX->titleText()<<axisY->titleText();
        if(m_legendVisible)for(auto* s:chart->series())names<<s->name();
        QToolTip::showText(help->globalPos(),names.join("\n").toHtmlEscaped().replace("\n","<br>"),this);
        return true;
    }
    return QWidget::event(event);
}

void UWatchChart::paintEvent(QPaintEvent* event)
{
    QWidget::paintEvent(event);

    if(m_denseChrome && (m_titleVisible || m_legendVisible)) {
        QPainter p(this);
        const auto fm=fontMetrics();
        const auto list=chart->series();
        int remaining=width()-12, x=6;
        int n=(m_titleVisible?1:0)+(m_legendVisible?list.size():0);
        auto draw=[&](QString name,QColor color){
            if(remaining<=0 || n<=0)return;
            int share=remaining/n--;
            if(color.isValid()){
                p.fillRect(x,4+fm.height()/2-2,9,4,color);
                x+=12;remaining-=12;share-=12;
            }
            const auto text=fm.elidedText(name,Qt::ElideRight,qMax(0,share-6));
            p.setPen(palette().color(QPalette::WindowText));
            p.drawText(x,2+fm.ascent(),text);
            int used=fm.horizontalAdvance(text)+6;
            x+=used;remaining-=used;
        };
        if(m_titleVisible)draw(m_chartTitle,QColor());
        if(m_legendVisible)for(auto* s:list)
            if(auto* xy=qobject_cast<QXYSeries*>(s))
                draw(xy->name(),xy->isVisible()?xy->color():palette().color(QPalette::Disabled,QPalette::Text));
    }

    const bool multiChart = WatchTab && WatchTab->countGraphs() > 1;
    if (!multiChart)
        return;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, false);
    if (m_selected)
    {
        QPen pen(QColor(47, 128, 237), 3);
        pen.setJoinStyle(Qt::MiterJoin);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(rect().adjusted(1, 1, -2, -2));
    }
    else
    {
        QPen pen(QColor(154, 160, 166), 1);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
    }
}

void UWatchChart::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
        emit chartActivated(chartIndex);
    QWidget::mousePressEvent(event);
}

void UWatchChart::saveChartAsSlot()
{
    emit chartActivated(chartIndex);
    emit saveChartAsRequested(chartIndex);
}

void UWatchChart::quickSaveChartSlot()
{
    emit chartActivated(chartIndex);
    emit quickSaveChartRequested(chartIndex);
}

QString UWatchChart::sanitizedTitleForFile() const
{
    QString title = m_chartTitle;
    for (QChar& c : title)
    {
        if (QStringLiteral("\\/:*?\"<>|").contains(c))
            c = QLatin1Char('_');
    }
    title = title.trimmed();
    if (title.isEmpty())
        title = QStringLiteral("chart_%1").arg(chartIndex + 1);
    return title;
}

bool UWatchChart::exportImage(const QString& path) const
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    return renderImage(file, QFileInfo(path).suffix().toLower()) && file.commit();
}

bool UWatchChart::exportNewImage(const QString& path) const
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return false;
    const bool written = renderImage(file, QFileInfo(path).suffix().toLower()) && file.flush();
    file.close();
    if (!written)
        file.remove();
    return written;
}

bool UWatchChart::renderImage(QIODevice& output, const QString& suffix) const
{
    if (!chartView)
        return false;
    const bool labels=axisX->labelsVisible(),title=axisX->isTitleVisible();
    const bool yTitle=axisY->isTitleVisible();
    const auto oldTitle=chart->title();
    const bool legend=chart->legend()->isVisible();
    const auto original=chartView->size();
    auto restore=qScopeGuard([&]{
        chart->setTitle(oldTitle);chart->legend()->setVisible(legend);
        axisX->setLabelsVisible(labels);axisX->setTitleVisible(title);
        axisY->setTitleVisible(yTitle);
        chartView->resize(original);
        chart->layout()->activate();
    });
    chartView->resize(original.expandedTo(QSize(900,540)));
    chart->setTitle(m_titleVisible?m_chartTitle:QString());
    chart->legend()->setVisible(m_legendVisible);
    axisX->setLabelsVisible(true);axisX->setTitleVisible(true);
    axisY->setTitleVisible(true);
    chart->layout()->activate();
    if (suffix == QLatin1String("svg"))
    {
        QSvgGenerator generator;
        generator.setOutputDevice(&output);
        const QSize sz = chartView->size().expandedTo(QSize(64, 64));
        generator.setSize(sz);
        generator.setViewBox(QRect(QPoint(0, 0), sz));
        generator.setTitle(sanitizedTitleForFile());
        generator.setDescription(tr("NeuroModeler Watch chart export"));
        QPainter painter;
        if (!painter.begin(&generator))
            return false;
        chartView->render(&painter);
        return painter.end() && output.pos() > 0;
    }

    const QPixmap shot = chartView->grab();
    if (shot.isNull())
        return false;
    const char* format = "PNG";
    if (suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg"))
        format = "JPEG";
    else if (suffix == QLatin1String("bmp"))
        format = "BMP";
    return shot.save(&output, format);
}

void UWatchChart::setExpandActionVisible(bool visible)
{
    if (actExpand)
        actExpand->setVisible(visible);
}

void UWatchChart::setExpandChecked(bool expanded)
{
    if (actExpand)
    {
        actExpand->setChecked(expanded);
        actExpand->setText(expanded ? tr("Restore") : tr("Expand"));
    }
}

bool UWatchChart::isExpandChecked() const
{
    return actExpand && actExpand->isChecked();
}

void UWatchChart::onModeExpand()
{
    emit expandToggleRequested(chartIndex);
}

 void UWatchChart::restoreAxes()
 {
     restoreInitialAxesState();
     emit UpdateTabGuiSignal(false);
 }

void UWatchChart::setVizKind(NMSDK::Plot::VizKind kind)
{
    const bool defaultTimeAxis = !NMSDK::Plot::isXYFamily(vizKind)
        && NMSDK::Plot::isXYFamily(kind) && getAxisXName() == QStringLiteral("time, sec");
    vizKind = kind;
    if (defaultTimeAxis)
        setAxisXname(QStringLiteral("X"));
}

bool UWatchChart::isLegendVisible() const
{
    return m_legendVisible;
}

void UWatchChart::setLegendVisible(bool visible)
{
    m_legendVisible = visible;
    if (chart && chart->legend())
        setDenseChrome(m_denseChrome);
}

bool UWatchChart::isTitleVisible() const
{
    return m_titleVisible;
}

void UWatchChart::setTitleVisible(bool visible)
{
    m_titleVisible = visible;
    if (chart)
        setDenseChrome(m_denseChrome);
}

void UWatchChart::setInteractionTrackLatest(bool track)
{
    isAxisXtrackable = track;
    if (actTrack)
        actTrack->setChecked(track);
}

void UWatchChart::setInteractionPan(bool pan)
{
    if (!chartView)
        return;
    if (pan)
    {
        chartView->setRubberBand(QChartView::NoRubberBand);
        chartView->setDragMode(QGraphicsView::ScrollHandDrag);
        chartView->setRoiCaptureEnabled(false);
        if (actPan)
            actPan->setChecked(true);
        if (actBoxZoom)
            actBoxZoom->setChecked(false);
    }
    else
    {
        chartView->setDragMode(QGraphicsView::NoDrag);
        chartView->setRubberBand(QChartView::NoRubberBand);
        chartView->setRoiCaptureEnabled(true);
        if (actPan)
            actPan->setChecked(false);
        if (actBoxZoom)
            actBoxZoom->setChecked(true);
    }
}

void UWatchChart::resetViewport()
{
    restoreInitialAxesState();
    isAxisXtrackable = true;
    if (actTrack)
        actTrack->setChecked(true);
    emit viewportChanged();
    emit UpdateTabGuiSignal(false);
}

void UWatchChart::onModePan()
{
    setInteractionPan(true);
}

void UWatchChart::onModeBoxZoom()
{
    setInteractionPan(false);
}

void UWatchChart::onModeTrack()
{
    setInteractionTrackLatest(actTrack && actTrack->isChecked());
}

void UWatchChart::onModeReset()
{
    resetViewport();
}

void UWatchChart::connectSerieTooltip(UWatchSerie* serie)
{
    if (!serie)
        return;
    connect(serie, &QXYSeries::hovered, this, [this, serie](const QPointF& point, bool state) {
        if (!state || !chartView)
        {
            if (chartView)
                chartView->setToolTip(QString());
            return;
        }
        QString tip = QStringLiteral("%1\nX=%2  Y=%3")
                          .arg(serie->name())
                          .arg(point.x(), 0, 'g', 6)
                          .arg(point.y(), 0, 'g', 6);
        if (!serie->isOnline)
            tip += tr("\nSource unavailable");
        tip += QStringLiteral("\nY: %1.%2[%3,%4]")
                   .arg(serie->nameComponent, serie->nameProperty)
                   .arg(serie->Jx)
                   .arg(serie->Jy);
        if (!serie->xNameComponent.isEmpty())
        {
            tip += QStringLiteral("\nX: %1.%2[%3,%4]")
                       .arg(serie->xNameComponent, serie->xNameProperty)
                       .arg(serie->xJx)
                       .arg(serie->xJy);
        }
        else
        {
            tip += QStringLiteral("\nX: time");
        }
        chartView->setToolTip(tip);
    });
}

NMSDK::Plot::PlotPanel UWatchChart::toPlotPanel() const
{
    NMSDK::Plot::PlotPanel panel;
    panel.id = m_panelId.isEmpty()
                   ? QStringLiteral("graph_%1").arg(chartIndex)
                   : m_panelId;
    panel.visible = m_panelVisible;
    panel.viz = vizKind;
    panel.title = m_chartTitle;
    panel.axisXName = axisX ? axisX->titleText() : QString();
    panel.axisYName = axisY ? axisY->titleText() : QString();
    panel.axisYMin = axisY ? axisY->min() : -1.0;
    panel.axisYMax = axisY ? axisY->max() : 1.0;
    panel.axisXMin = axisX ? axisX->min() : 0.0;
    panel.axisXMax = axisX ? axisX->max() : 1.0;
    panel.axisXRange = getAxisXrange();
    panel.legendVisible = m_legendVisible;
    panel.titleVisible = m_titleVisible;
    panel.fixedYRange = m_fixedYRange;
    panel.fixedXRange = m_fixedXRange;
    panel.trackLatest = isAxisXtrackable;
    if (chartView && chartView->dragMode() == QGraphicsView::ScrollHandDrag)
        panel.interaction = NMSDK::Plot::InteractionMode::Pan;
    else if (isAxisXtrackable)
        panel.interaction = NMSDK::Plot::InteractionMode::TrackLatest;
    else
        panel.interaction = NMSDK::Plot::InteractionMode::FrozenZoom;
    for (int i = 0; i < series.size(); ++i)
    {
        if (series[i])
        {
            NMSDK::Plot::PlotSeries ps = series[i]->toPlotSeries();
            if (ps.id.isEmpty())
                ps.id = NMSDK::Plot::makePlotObjectId(QStringLiteral("serie"));
            ps.enabled = series[i]->isVisible();
            panel.series.push_back(ps);
        }
    }
    return panel;
}

void UWatchChart::applyPlotPanelMeta(const NMSDK::Plot::PlotPanel& panel)
{
    if (!panel.id.isEmpty())
        m_panelId = panel.id;
    else
        ensurePanelId();
    m_panelVisible = panel.visible;
    m_fixedYRange = panel.fixedYRange;
    m_fixedXRange = panel.fixedXRange;
    setVizKind(panel.viz);
    setChartTitle(panel.title);
    setAxisXname(panel.axisXName);
    setAxisYname(panel.axisYName);
    setAxisYmin(panel.axisYMin);
    setAxisYmax(panel.axisYMax);
    const bool xy = panel.viz == NMSDK::Plot::VizKind::XYLine
                    || panel.viz == NMSDK::Plot::VizKind::XYScatter;
    const bool frozenTime = !xy && !panel.trackLatest && panel.axisXMax > panel.axisXMin;
    setInteractionTrackLatest(panel.trackLatest);
    updateTimeIntervals(frozenTime ? panel.axisXMax - panel.axisXMin
                                   : (panel.axisXRange > 0.0 ? panel.axisXRange : 5.0));
    if ((xy || frozenTime) && panel.axisXMax > panel.axisXMin)
        setAxisXRange(panel.axisXMin, panel.axisXMax);
    setLegendVisible(panel.legendVisible);
    setTitleVisible(panel.titleVisible);
    if (panel.interaction == NMSDK::Plot::InteractionMode::Pan)
        setInteractionPan(true);
    else
        setInteractionPan(false);
    for(auto* axis:{axisX,axisY})
        connect(axis,&QValueAxis::rangeChanged,this,[this]{adaptTicks();});
    fixInitialAxesState();
}

void UWatchChart::triggerModePan()
{
    onModePan();
}

void UWatchChart::triggerModeBoxZoom()
{
    onModeBoxZoom();
}

void UWatchChart::triggerModeTrack()
{
    onModeTrack();
}

void UWatchChart::triggerModeReset()
{
    onModeReset();
}

void UWatchChart::triggerModeExpand()
{
    onModeExpand();
}

bool UWatchChart::isModePanChecked() const
{
    return actPan && actPan->isChecked();
}

bool UWatchChart::isModeBoxZoomChecked() const
{
    return actBoxZoom && actBoxZoom->isChecked();
}

bool UWatchChart::isModeTrackChecked() const
{
    return actTrack && actTrack->isChecked();
}

bool UWatchChart::eventFilter(QObject* watched, QEvent* event)
{
    if (chartView && watched == chartView->viewport())
    {
        if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove
            || event->type() == QEvent::Drop)
        {
            auto* e = static_cast<QDropEvent*>(event);
            using namespace NMSDK::Plot;
            if (e->mimeData() && e->mimeData()->hasFormat(WatchPropertyDndPayload::mimeType()))
            {
                WatchPropertyDragRef ref;
                QString issue;
                const bool ru = watchUsesRussian();
                if (!WatchTab || !WatchPropertyDndPayload::decode(e->mimeData(), ref))
                    issue = ru ? tr("Неверный адрес свойства.") : tr("Invalid property address.");
                else if (!canAddVizKind(VizKind::TimeSeries))
                    issue = ru ? tr("Для XY нужны два свойства. Выберите X и Y через команду добавления ряда.")
                               : tr("XY requires two properties. Use Add series to choose both X and Y.");
                else if (event->type() != QEvent::DragMove)
                    issue = watchCellIssue(ref.channel, {ref.component, ref.property, ref.jx, ref.jy});
                if (issue.isEmpty() && event->type() == QEvent::Drop)
                {
                    if (WatchTab->quickAddTimeSeries(chartIndex, ref.component, ref.property,
                                                     ref.jx, ref.jy, ref.channel))
                        emit chartActivated(chartIndex);
                    else
                        issue = ru ? tr("Не удалось добавить источник на график.")
                                   : tr("Could not add this source to the chart.");
                }
                if (issue.isEmpty())
                    e->acceptProposedAction();
                else
                {
                    e->ignore();
                    QToolTip::showText(QCursor::pos(), issue, chartView->viewport());
                }
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}
