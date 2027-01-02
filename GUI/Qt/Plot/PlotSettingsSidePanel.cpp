#include "PlotSettingsSidePanel.h"
#include "../UContextHelp.h"

#include "../UWatchTab.h"
#include "../UWatch.h"
#include "../UWatchChart.h"
#include "../UWatchSerie.h"
#include "../UStyleManager.h"
#include "PlotDocument.h"
#include "PlotDataAdapter.h"

#include <QAbstractButton>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <QApplication>
#include <QClipboard>
#include <QMenu>
#include <QInputDialog>
#include <QScrollArea>
#include <QFrame>
#include <QTimer>

namespace {

void styleForm(QFormLayout* form)
{
    form->setContentsMargins(8, 8, 8, 8);
    form->setSpacing(6);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
}

} // namespace

PlotSettingsSidePanel::PlotSettingsSidePanel(UWatchTab* tab, QWidget* parent)
    : QWidget(parent)
    , m_tab(tab)
{
    setObjectName(QStringLiteral("PlotSettingsSidePanel"));
    setMinimumWidth(320);
    setMaximumWidth(520);
    buildUi();
    connectLiveApply();
    m_calculationStateTimer = new QTimer(this);
    m_calculationStateTimer->setInterval(150);
    connect(m_calculationStateTimer, &QTimer::timeout,
            this, &PlotSettingsSidePanel::updateTemplateLoadAvailability);
    updateTemplateLoadAvailability();
    m_calculationStateTimer->start();
    setAutoFillBackground(true);
    hide();
}

void PlotSettingsSidePanel::buildUi()
{
    const bool ru = NMSDK::Plot::watchUsesRussian();
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    // --- Compact panel browser ---
    auto* heroCol = new QVBoxLayout();
    m_heroTitle = new QLabel(this);
    QFont heroFont = m_heroTitle->font();
    heroFont.setPointSize(heroFont.pointSize() + 1);
    heroFont.setBold(true);
    m_heroTitle->setFont(heroFont);
    m_heroTitle->setWordWrap(true);
    heroCol->addWidget(m_heroTitle);
    auto* heroRow = new QHBoxLayout();
    heroRow->addLayout(heroCol, 1);
    m_expandPanelBtn = new QPushButton(tr("Expand"), this);
    m_expandPanelBtn->setToolTip(tr("Expand the selected panel (double-click a panel to expand it)"));
    m_expandPanelBtn->setAccessibleName(tr("Expand selected Watch panel"));
    m_panelActionsBtn = new QToolButton(this);
    m_panelActionsBtn->setText(tr("⋯"));
    m_panelActionsBtn->setToolTip(tr("Panel actions"));
    m_panelActionsBtn->setAccessibleName(tr("Watch panel actions"));
    heroRow->addWidget(m_expandPanelBtn, 0, Qt::AlignTop);
    heroRow->addWidget(m_panelActionsBtn, 0, Qt::AlignTop);
    auto* closeInspector=new QToolButton(this);
    closeInspector->setObjectName("closeWatchInspector");
    closeInspector->setText(QString::fromUtf8("×"));
    closeInspector->setToolTip(tr("Close inspector (Esc)"));
    closeInspector->setAccessibleName(closeInspector->toolTip());
    closeInspector->setMinimumSize(24,24);
    connect(closeInspector,&QToolButton::clicked,this,&PlotSettingsSidePanel::requestHide);
    heroRow->addWidget(closeInspector,0,Qt::AlignTop);
    connect(m_expandPanelBtn, &QPushButton::clicked, this, [this]() {
        if (!m_tab)
            return;
        UWatchChart* chart = m_tab->getChart(m_chartIndex);
        if (!chart)
            return;
        if (!chart->isPanelVisible() || !chart->isInGrid())
            m_tab->showPanel(chart->chartIndex);
        m_tab->setActiveChart(chart->chartIndex);
        m_tab->toggleExpandChart(chart->chartIndex);
    });
    root->addLayout(heroRow);
    m_panelFilter = new QLineEdit(this);
    m_panelFilter->setPlaceholderText(tr("Find a panel…"));
    m_panelFilter->setClearButtonEnabled(true);
    m_panelFilter->setToolTip(tr("Filter panels by name or source"));
    m_panelFilter->setAccessibleName(tr("Filter Watch panels"));
    root->addWidget(m_panelFilter);
    m_panelList = new QListWidget(this);
    m_panelList->setMinimumHeight(64);
    m_panelList->setMaximumHeight(104);
    m_panelList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_panelList->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_panelList->setToolTip(tr("Select a panel without clicking its plot"));
    m_panelList->setAccessibleName(tr("Watch panels"));
    root->addWidget(m_panelList);
    connect(m_panelFilter, &QLineEdit::textChanged, this, [this](const QString& text) {
        const QString needle = text.trimmed();
        for (int i = 0; i < m_panelList->count(); ++i) {
            QListWidgetItem* item = m_panelList->item(i);
            item->setHidden(!needle.isEmpty()
                            && !item->text().contains(needle, Qt::CaseInsensitive)
                            && !item->toolTip().contains(needle, Qt::CaseInsensitive));
        }
    });
    connect(m_panelList, &QListWidget::currentRowChanged, this, [this](int row) {
        if (!m_refreshing && m_tab && row >= 0)
            m_tab->setActiveChart(row);
    });
    connect(m_panelList, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem* item) {
        if (!m_tab || !item)
            return;
        const int index = m_panelList->row(item);
        if (UWatchChart* chart = m_tab->getChart(index)) {
            if (!chart->isPanelVisible() || !chart->isInGrid()) {
                m_tab->showPanel(index);
            }
            const int currentIndex = chart->chartIndex;
            m_tab->setActiveChart(currentIndex);
            m_tab->toggleExpandChart(currentIndex);
        }
    });
    connect(m_panelActionsBtn, &QToolButton::clicked,
            this, &PlotSettingsSidePanel::openPanelActionsMenu);
    auto* renameShortcut = new QShortcut(QKeySequence(Qt::Key_F2), m_panelList);
    renameShortcut->setContext(Qt::WidgetShortcut);
    connect(renameShortcut, &QShortcut::activated, this, [this]() {
        const int index = selectedPanelIndex();
        UWatchChart* chart = m_tab ? m_tab->getChart(index) : nullptr;
        if (!chart)
            return;
        bool accepted = false;
        const QString title = QInputDialog::getText(this, tr("Rename panel"), tr("Panel name"),
                                                     QLineEdit::Normal, chart->getChartTitle(),
                                                     &accepted).trimmed();
        if (accepted && !title.isEmpty())
            m_tab->renamePanel(index, title);
    });
    auto* deleteShortcut = new QShortcut(QKeySequence(Qt::Key_Delete), m_panelList);
    deleteShortcut->setContext(Qt::WidgetShortcut);
    connect(deleteShortcut, &QShortcut::activated, this, [this]() {
        if (m_tab)
            m_tab->deletePanel(selectedPanelIndex(), true);
        refreshFromTab();
    });

    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);
    m_tabs->setElideMode(Qt::ElideNone);

    // --- Chart page ---
    auto* chartScroll = new QScrollArea(m_tabs);
    chartScroll->setWidgetResizable(true);
    chartScroll->setFrameShape(QFrame::NoFrame);
    m_chartPage = new QWidget(chartScroll);
    chartScroll->setWidget(m_chartPage);
    auto* chartLayout = new QVBoxLayout(m_chartPage);
    chartLayout->setContentsMargins(4, 8, 4, 4);
    chartLayout->setSpacing(8);

    auto* identityBox = new QGroupBox(tr("Identity"), m_chartPage);
    auto* identityForm = new QFormLayout(identityBox);
    styleForm(identityForm);
    m_titleEdit = new QLineEdit(identityBox);
    m_vizKind = new QComboBox(identityBox);
    m_vizKind->addItem(tr("Time series"), static_cast<int>(NMSDK::Plot::VizKind::TimeSeries));
    m_vizKind->addItem(tr("XY line"), static_cast<int>(NMSDK::Plot::VizKind::XYLine));
    m_vizKind->addItem(tr("XY scatter"), static_cast<int>(NMSDK::Plot::VizKind::XYScatter));
    identityForm->addRow(tr("Title"), m_titleEdit);
    identityForm->addRow(tr("Viz kind"), m_vizKind);
    chartLayout->addWidget(identityBox);

    auto* axesBox = new QGroupBox(tr("Axes"), m_chartPage);
    auto* axesForm = new QFormLayout(axesBox);
    styleForm(axesForm);
    m_axisXEdit = new QLineEdit(axesBox);
    m_axisYEdit = new QLineEdit(axesBox);
    m_yMin = new QDoubleSpinBox(axesBox);
    m_yMax = new QDoubleSpinBox(axesBox);
    m_xMin = new QDoubleSpinBox(axesBox);
    m_xMax = new QDoubleSpinBox(axesBox);
    m_xRange = new QDoubleSpinBox(axesBox);
    const QLocale cLocale = QLocale::c();
    m_yMin->setLocale(cLocale);
    m_yMax->setLocale(cLocale);
    m_xMin->setLocale(cLocale);
    m_xMax->setLocale(cLocale);
    m_xRange->setLocale(cLocale);
    m_yMin->setRange(-1e9, 1e9);
    m_yMax->setRange(-1e9, 1e9);
    m_xMin->setRange(-1e9, 1e9);
    m_xMax->setRange(-1e9, 1e9);
    m_xMin->setDecimals(6);
    m_xMax->setDecimals(6);
    m_yMin->setDecimals(6);
    m_yMax->setDecimals(6);
    m_xMin->setMinimumWidth(88);
    m_xMax->setMinimumWidth(88);
    m_yMin->setMinimumWidth(88);
    m_yMax->setMinimumWidth(88);
    m_xRange->setObjectName(QStringLiteral("watchTimeWindow"));
    m_xRange->setDecimals(6);
    m_xRange->setRange(0.000001, 1e9);
    axesForm->addRow(tr("X axis"), m_axisXEdit);
    axesForm->addRow(tr("Y axis"), m_axisYEdit);
    m_fixedYRange = new QCheckBox(tr("Fixed Y range"), axesBox);
    m_fixedXRange = new QCheckBox(tr("Fixed X range (XY)"), axesBox);
    axesForm->addRow(QString(), m_fixedYRange);
    axesForm->addRow(QString(), m_fixedXRange);
    axesForm->addRow(tr("X min"), m_xMin);
    axesForm->addRow(tr("X max"), m_xMax);
    axesForm->addRow(tr("Y min"), m_yMin);
    axesForm->addRow(tr("Y max"), m_yMax);
    axesForm->addRow(tr("X range / window, s"), m_xRange);
    m_xRangeLabel = qobject_cast<QLabel*>(axesForm->labelForField(m_xRange));
    chartLayout->addWidget(axesBox);

    auto* displayBox = new QGroupBox(tr("Display"), m_chartPage);
    auto* displayLayout = new QVBoxLayout(displayBox);
    displayLayout->setContentsMargins(8, 8, 8, 8);
    m_trackLatest = new QCheckBox(tr("Track latest / follow last data"), displayBox);
    m_legendVisible = new QCheckBox(tr("Show legend"), displayBox);
    m_titleVisible = new QCheckBox(tr("Show title"), displayBox);
    m_denseGrid = new QCheckBox(tr("Compact charts (all windows)"), displayBox);
    m_syncXBtn = new QPushButton(ru ? tr("Синхронизировать длительность") : tr("Sync time window duration"), displayBox);
    m_syncXBtn->setToolTip(ru ? tr("Скопировать длительность окна. Начало и режим слежения на остальных графиках сохранятся.")
                             : tr("Copy the visible duration. Other time plots keep their own start and tracking mode."));
    m_syncXBoundsBtn = new QPushButton(ru ? tr("Зафиксировать границы времени") : tr("Freeze at these time bounds"), displayBox);
    m_syncXBoundsBtn->setToolTip(ru ? tr("Установить одинаковое начало и конец на всех временных графиках. Отключить слежение.")
                                   : tr("Use the same start and end on all time plots. Turn off tracking."));
    // Cyrillic fallback fonts may need an extra pixel in the content rectangle.
    for (auto* action : {m_syncXBtn, m_syncXBoundsBtn})
        action->setMinimumHeight(qMax(action->fontMetrics().height() + 10, action->sizeHint().height() + 4));
    m_resetViewBtn = new QPushButton(tr("Reset view"), displayBox);
    m_autoScaleBtn = new QPushButton(tr("Auto-scale Y"), displayBox);
    m_toggleLegendsBtn = new QPushButton(tr("Toggle all legends"), displayBox);
    displayLayout->addWidget(m_trackLatest);
    displayLayout->addWidget(m_legendVisible);
    displayLayout->addWidget(m_titleVisible);
    displayLayout->addWidget(m_denseGrid);
    displayLayout->addWidget(m_syncXBtn);
    displayLayout->addWidget(m_syncXBoundsBtn);
    displayLayout->addWidget(m_resetViewBtn);
    displayLayout->addWidget(m_autoScaleBtn);
    displayLayout->addWidget(m_toggleLegendsBtn);
    m_saveTemplateBtn = new QPushButton(tr("Save Watch template…"), displayBox);
    m_loadTemplateBtn = new QPushButton(tr("Load Watch template…"), displayBox);
    displayLayout->addWidget(m_saveTemplateBtn);
    displayLayout->addWidget(m_loadTemplateBtn);
    chartLayout->addWidget(displayBox);
    chartLayout->addStretch(1);

    // --- Series page ---
    m_seriesPage = new QWidget(m_tabs);
    auto* seriesLayout = new QVBoxLayout(m_seriesPage);
    seriesLayout->setContentsMargins(4, 8, 4, 4);
    seriesLayout->setSpacing(8);
    auto* scroll = new QScrollArea(m_seriesPage);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* seriesContent = new QWidget;
    auto* contentLayout = new QVBoxLayout(seriesContent);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    scroll->setWidget(seriesContent);
    seriesLayout->addWidget(scroll, 1);

    auto* listBox = new QGroupBox(tr("Series"), seriesContent);
    auto* listLayout = new QVBoxLayout(listBox);
    listLayout->setContentsMargins(8, 8, 8, 8);
    m_seriesList = new QListWidget(listBox);
    m_seriesList->setMinimumHeight(120);
    listLayout->addWidget(m_seriesList);
    auto* seriesActions = new QHBoxLayout();
    m_hideSerieBtn = new QPushButton(tr("Hide"), listBox);
    m_showSerieBtn = new QPushButton(tr("Show"), listBox);
    m_dupSerieBtn = new QPushButton(tr("Dup"), listBox);
    m_delSerieBtn = new QPushButton(tr("Delete"), listBox);
    m_upSerieBtn = new QPushButton(tr("↑"), listBox);
    m_downSerieBtn = new QPushButton(tr("↓"), listBox);
    seriesActions->addWidget(m_hideSerieBtn);
    seriesActions->addWidget(m_showSerieBtn);
    seriesActions->addWidget(m_dupSerieBtn);
    seriesActions->addWidget(m_delSerieBtn);
    seriesActions->addWidget(m_upSerieBtn);
    seriesActions->addWidget(m_downSerieBtn);
    listLayout->addLayout(seriesActions);
    contentLayout->addWidget(listBox, 1);

    auto* selectedBox = new QGroupBox(tr("Selected series"), seriesContent);
    auto* selectedForm = new QFormLayout(selectedBox);
    styleForm(selectedForm);
    m_serieName = new QLineEdit(selectedBox);
    m_channelSpin = new QSpinBox(selectedBox);
    m_channelSpin->setObjectName(QStringLiteral("watchFixedChannel"));
    m_channelSpin->setRange(0, 255);
    m_channelSpin->setKeyboardTracking(false);
    m_followChannel = new QCheckBox(ru ? tr("Следовать за активным каналом") : tr("Follow active channel"), selectedBox);
    m_followChannel->setObjectName(QStringLiteral("watchFollowActiveChannel"));
    m_followChannel->setToolTip(ru ? tr("При переключении канала показывать данные выбранного канала.")
                                   : tr("Use the selected channel instead of a fixed channel number."));
    m_yShift = new QDoubleSpinBox(selectedBox);
    m_yShift->setLocale(QLocale::c());
    m_yShift->setDecimals(3);
    m_yShift->setRange(-1e9, 1e9);
    m_bindingLabel = new QLabel(selectedBox);
    m_bindingLabel->setWordWrap(true);
    m_bindingLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    selectedForm->addRow(tr("Name"), m_serieName);
    selectedForm->addRow(ru ? tr("Канал") : tr("Channel"), m_channelSpin);
    selectedForm->addRow(QString(), m_followChannel);
    selectedForm->addRow(tr("Y shift"), m_yShift);
    selectedForm->addRow(tr("Binding"), m_bindingLabel);
    m_gotoSourceBtn = new QPushButton(tr("Copy source path"), selectedBox);
    selectedForm->addRow(QString(), m_gotoSourceBtn);
    m_lineWidth = new QSpinBox(selectedBox);
    m_lineWidth->setRange(1, 8);
    m_lineStyle = new QComboBox(selectedBox);
    m_lineStyle->addItem(tr("Solid"), static_cast<int>(Qt::SolidLine));
    m_lineStyle->addItem(tr("Dash"), static_cast<int>(Qt::DashLine));
    m_lineStyle->addItem(tr("Dot"), static_cast<int>(Qt::DotLine));
    m_lineStyle->addItem(tr("Dash dot"), static_cast<int>(Qt::DashDotLine));
    selectedForm->addRow(tr("Line width"), m_lineWidth);
    selectedForm->addRow(tr("Line style"), m_lineStyle);

    auto* colorRow = new QHBoxLayout();
    m_serieColorGroup = new QButtonGroup(selectedBox);
    m_serieColorGroup->setExclusive(true);
    auto* autoBtn = new QToolButton(selectedBox);
    autoBtn->setText(tr("Auto"));
    autoBtn->setCheckable(true);
    autoBtn->setChecked(true);
    autoBtn->setToolTip(tr("Next unused palette color"));
    m_serieColorGroup->addButton(autoBtn, -1);
    colorRow->addWidget(autoBtn);
    const int paletteCount = UStyleManager::instance()->getChartSeriesColorCount();
    const int n = qMin(12, qMax(1, paletteCount));
    for (int i = 0; i < n; ++i)
    {
        const QColor c = UStyleManager::instance()->getChartSeriesColor(i);
        QPixmap px(18, 18);
        px.fill(c);
        auto* btn = new QToolButton(selectedBox);
        btn->setIcon(QIcon(px));
        btn->setIconSize(QSize(18, 18));
        btn->setCheckable(true);
        btn->setToolTip(tr("Palette %1").arg(i + 1));
        m_serieColorGroup->addButton(btn, i);
        colorRow->addWidget(btn);
    }
    colorRow->addStretch(1);
    selectedForm->addRow(tr("Color"), colorRow);

    contentLayout->addWidget(selectedBox);

    m_addSerieBtn = new QPushButton(tr("Add series…"), m_seriesPage);
    m_quickAddBtn = new QPushButton(tr("Quick add Y(t)…"), m_seriesPage);
    UContextHelp::assign("graph-widget.html#quick", {m_quickAddBtn});
    UContextHelp::assign("graph-widget.html#advanced", {m_addSerieBtn});
    UContextHelp::assign("graph-widget.html#style", {m_yShift, m_lineWidth, m_lineStyle});
    UContextHelp::assign("graph-widget.html#series", {m_seriesList, m_hideSerieBtn, m_showSerieBtn,
        m_dupSerieBtn, m_delSerieBtn, m_upSerieBtn, m_downSerieBtn, m_serieName, m_channelSpin,
        m_followChannel, m_gotoSourceBtn});
    UContextHelp::assign("watch-window.html#templates", {m_saveTemplateBtn, m_loadTemplateBtn});
    UContextHelp::assign("watch-window.html#sources", {m_syncXBtn, m_syncXBoundsBtn});
    UContextHelp::assign("watch-window.html#chart", {m_legendVisible, m_titleVisible, m_denseGrid,
        m_toggleLegendsBtn});
    UContextHelp::assign("graph-widget.html#axes", {m_tabs, m_titleEdit, m_vizKind, m_axisXEdit,
        m_axisYEdit, m_yMin, m_yMax, m_xMin, m_xMax, m_xRange, m_fixedYRange, m_fixedXRange,
        m_trackLatest, m_resetViewBtn, m_autoScaleBtn});
    UContextHelp::assign("graph-widget.html#panels", {this, m_expandPanelBtn, m_panelActionsBtn,
        closeInspector, m_panelFilter, m_panelList});
    seriesLayout->addWidget(m_addSerieBtn);
    seriesLayout->addWidget(m_quickAddBtn);
    connect(m_addSerieBtn, &QPushButton::clicked, this, [this]() {
        if (m_tab)
            m_tab->createSelectionDialog(m_chartIndex);
        refreshFromTab();
        if (m_tab)
            m_tab->syncDocumentFromCharts();
    });
    connect(m_quickAddBtn, &QPushButton::clicked, this, [this]() {
        if (m_tab)
            m_tab->openQuickAddDialog(m_chartIndex);
        refreshFromTab();
    });
    connect(m_seriesList, &QListWidget::currentRowChanged,
            this, &PlotSettingsSidePanel::onSeriesSelectionChanged);
    connect(m_hideSerieBtn, &QPushButton::clicked, this, [this]() {
        if (!m_tab) return;
        m_tab->pushSerieEnabledUndo(m_chartIndex, m_serieIndex, false);
        refreshFromTab();
    });
    connect(m_showSerieBtn, &QPushButton::clicked, this, [this]() {
        if (!m_tab) return;
        m_tab->pushSerieEnabledUndo(m_chartIndex, m_serieIndex, true);
        refreshFromTab();
    });
    connect(m_delSerieBtn, &QPushButton::clicked, this, [this]() {
        if (!m_tab) return;
        m_tab->pushSerieDeleteUndo(m_chartIndex, m_serieIndex);
        refreshFromTab();
    });
    connect(m_dupSerieBtn, &QPushButton::clicked, this, [this]() {
        if (!m_tab) return;
        m_tab->pushSerieDuplicateUndo(m_chartIndex, m_serieIndex);
        refreshFromTab();
    });
    connect(m_upSerieBtn, &QPushButton::clicked, this, [this]() {
        if (!m_tab) return;
        if (m_serieIndex > 0)
        {
            m_tab->pushSerieMoveUndo(m_chartIndex, m_serieIndex, m_serieIndex - 1);
            --m_serieIndex;
            refreshFromTab();
        }
    });
    connect(m_gotoSourceBtn, &QPushButton::clicked, this, [this]() {
        if (!m_tab) return;
        UWatchChart* chart = m_tab->getChart(m_chartIndex);
        if (!chart) return;
        UWatchSerie* s = chart->getSerie(m_serieIndex);
        if (!s) return;
        const QString path = s->nameComponent + QLatin1Char('.') + s->nameProperty;
        QApplication::clipboard()->setText(path);
        m_bindingLabel->setToolTip(tr("Copied: %1").arg(path));
    });
    connect(m_lineWidth, QOverload<int>::of(&QSpinBox::valueChanged), this, &PlotSettingsSidePanel::applySeriesLive);
    connect(m_lineStyle, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PlotSettingsSidePanel::applySeriesLive);
    connect(m_downSerieBtn, &QPushButton::clicked, this, [this]() {
        if (!m_tab) return;
        if (auto* c = m_tab->getChart(m_chartIndex)) {
            if (m_serieIndex >= 0 && m_serieIndex + 1 < c->countSeries()) {
                m_tab->pushSerieMoveUndo(m_chartIndex, m_serieIndex, m_serieIndex + 1);
                ++m_serieIndex;
                refreshFromTab();
            }
        }
    });
    connect(m_saveTemplateBtn, &QPushButton::clicked, this, [this]() {
        if (m_tab)
            m_tab->saveWatchTemplateDialog();
    });
    connect(m_loadTemplateBtn, &QPushButton::clicked, this, [this]() {
        if (m_tab)
            m_tab->loadWatchTemplateDialog();
        refreshFromTab();
    });

    m_tabs->addTab(chartScroll, tr("Chart"));
    m_tabs->addTab(m_seriesPage, tr("Series"));
    connect(m_tabs, &QTabWidget::currentChanged, this, &PlotSettingsSidePanel::onTabChanged);
    auto* inspectorScroll = new QScrollArea(this);
    inspectorScroll->setWidgetResizable(true);
    inspectorScroll->setFrameShape(QFrame::NoFrame);
    inspectorScroll->setWidget(m_tabs);
    root->addWidget(inspectorScroll, 1);
}

void PlotSettingsSidePanel::connectLiveApply()
{
    auto chartLive = [this]() { applyChartLive(); };
    auto seriesLive = [this]() { applySeriesLive(); };

    connect(m_titleEdit, &QLineEdit::editingFinished, this, chartLive);
    connect(m_axisXEdit, &QLineEdit::editingFinished, this, chartLive);
    connect(m_axisYEdit, &QLineEdit::editingFinished, this, chartLive);
    connect(m_yMin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, chartLive);
    connect(m_yMax, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, chartLive);
    connect(m_xMin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, chartLive);
    connect(m_xMax, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, chartLive);
    connect(m_xRange, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, chartLive);
    connect(m_vizKind, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, chartLive]() {
        updateAxesModeVisibility();
        chartLive();
    });
    connect(m_trackLatest, &QCheckBox::toggled, this, chartLive);
    connect(m_legendVisible, &QCheckBox::toggled, this, chartLive);
    connect(m_titleVisible, &QCheckBox::toggled, this, chartLive);
    if (m_fixedYRange)
        connect(m_fixedYRange, &QCheckBox::toggled, this, [this, chartLive]() {
            updateAxesModeVisibility();
            chartLive();
        });
    if (m_fixedXRange)
        connect(m_fixedXRange, &QCheckBox::toggled, this, [this, chartLive]() {
            updateAxesModeVisibility();
            chartLive();
        });
    if (m_denseGrid)
        connect(m_denseGrid, &QCheckBox::toggled, this, [this](bool on) {
            if (m_refreshing || !m_tab)
                return;
            m_tab->setDenseMode(on);
        });
    if (m_syncXBtn)
        connect(m_syncXBtn, &QPushButton::clicked, this, [this]() {
            if (m_tab)
                m_tab->syncTimeSeriesXRangeFromActive();
        });
    if (m_syncXBoundsBtn)
        connect(m_syncXBoundsBtn, &QPushButton::clicked, this, [this]() {
            if (m_tab)
                m_tab->syncTimeSeriesXBoundsFromActive();
        });
    if (m_resetViewBtn)
        connect(m_resetViewBtn, &QPushButton::clicked, this, [this]() {
            if (!m_tab) return;
            if (UWatchChart* c = m_tab->getChart(m_chartIndex))
                c->resetViewport();
        });
    if (m_autoScaleBtn)
        connect(m_autoScaleBtn, &QPushButton::clicked, this, [this]() {
            if (!m_tab) return;
            if (UWatchChart* c = m_tab->getChart(m_chartIndex))
            {
                c->restoreInitialAxesState();
                m_tab->syncDocumentFromCharts();
                refreshFromTab();
            }
        });
    if (m_toggleLegendsBtn)
        connect(m_toggleLegendsBtn, &QPushButton::clicked, this, [this]() {
            if (!m_tab) return;
            bool anyHidden = false;
            for (int i = 0; i < m_tab->countGraphs(); ++i)
            {
                if (UWatchChart* c = m_tab->getChart(i))
                {
                    if (!c->isLegendVisible())
                        anyHidden = true;
                }
            }
            m_tab->setAllLegendsVisible(anyHidden);
        });

    connect(m_serieName, &QLineEdit::editingFinished, this, seriesLive);
    auto applyChannel = [this]() {
        if (m_refreshing || !m_tab || m_chartIndex < 0 || m_chartIndex >= m_tab->countGraphs())
            return;
        auto* chart = m_tab->getChart(m_chartIndex);
        if (!chart || m_serieIndex < 0 || m_serieIndex >= chart->countSeries())
            return;
        auto* serie = chart->getSerie(m_serieIndex);
        serie->indexChannel = m_followChannel->isChecked()
                                  ? NMSDK::Plot::FollowActiveChannel : m_channelSpin->value();
        m_tab->syncDocumentFromCharts();
        static_cast<UVisualControllerWidget*>(m_tab)->AUpdateInterface();
        refreshFromTab();
        emit requestApply();
    };
    connect(m_channelSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, applyChannel);
    connect(m_followChannel, &QCheckBox::toggled, this, applyChannel);
    connect(m_yShift, &QDoubleSpinBox::editingFinished, this, [this]() {
        if (m_refreshing || !m_tab || m_chartIndex < 0 || m_chartIndex >= m_tab->countGraphs())
            return;
        UWatchChart* chart = m_tab->getChart(m_chartIndex);
        if (!chart || m_serieIndex < 0 || m_serieIndex >= chart->countSeries())
            return;
        chart->setSerieYshift(m_serieIndex, m_yShift->value());
        m_tab->syncDocumentFromCharts();
        emit requestApply();
    });
    if (m_serieColorGroup)
    {
        connect(m_serieColorGroup, QOverload<int>::of(&QButtonGroup::idClicked),
                this, &PlotSettingsSidePanel::applySerieColor);
    }
}

int PlotSettingsSidePanel::selectedPanelIndex() const
{
    const int row = m_panelList ? m_panelList->currentRow() : -1;
    return row >= 0 ? row : m_chartIndex;
}

void PlotSettingsSidePanel::updatePanelBrowser()
{
    if (!m_panelList)
        return;

    const QSignalBlocker blocker(m_panelList);
    const QString needle = m_panelFilter ? m_panelFilter->text().trimmed() : QString();
    m_panelList->clear();
    if (!m_tab)
        return;

    for (int i = 0; i < m_tab->countGraphs(); ++i)
    {
        UWatchChart* chart = m_tab->getChart(i);
        if (!chart)
            continue;

        const QString title = chart->getChartTitle().trimmed().isEmpty()
                                  ? tr("Chart %1").arg(i + 1)
                                  : chart->getChartTitle().trimmed();
        QStringList sourcePaths;
        bool hasOffline = false;
        for (int seriesIndex = 0; seriesIndex < chart->countSeries(); ++seriesIndex)
        {
            UWatchSerie* serie = chart->getSerie(seriesIndex);
            if (!serie)
                continue;
            if (!serie->isOnline)
                hasOffline = true;
            QString path = serie->nameComponent + QLatin1Char('.') + serie->nameProperty;
            if (!serie->xNameProperty.isEmpty())
                path = serie->xNameComponent + QLatin1Char('.') + serie->xNameProperty
                       + QStringLiteral(" → ") + path;
            if (serie->Jx >= 0 || serie->Jy >= 0)
                path += QStringLiteral("[%1,%2]").arg(serie->Jx).arg(serie->Jy);
            sourcePaths.push_back(serie->indexChannel == NMSDK::Plot::FollowActiveChannel
                                      ? tr("Active channel · %1").arg(path)
                                      : tr("Channel %1 · %2").arg(serie->indexChannel).arg(path));
        }

        const QString kind = NMSDK::Plot::vizKindToString(chart->getVizKind());
        const QString state = !chart->isPanelVisible()
                                  ? tr("hidden")
                                  : (!chart->isInGrid()
                                         ? tr("outside grid")
                                         : (chart->countSeries() == 0
                                                ? tr("empty")
                                                : (hasOffline ? tr("offline source") : tr("online"))));
        auto* item = new QListWidgetItem(
            tr("%1 · %2 · %3 series · %4")
                .arg(title, kind)
                .arg(chart->countSeries())
                .arg(state),
            m_panelList);
        item->setData(Qt::UserRole, i);
        item->setToolTip(sourcePaths.isEmpty() ? title : sourcePaths.join(QLatin1Char('\n')));
        item->setHidden(!needle.isEmpty()
                        && !item->text().contains(needle, Qt::CaseInsensitive)
                        && !item->toolTip().contains(needle, Qt::CaseInsensitive));
    }

    if (m_chartIndex >= 0 && m_chartIndex < m_panelList->count())
        m_panelList->setCurrentRow(m_chartIndex);
}

void PlotSettingsSidePanel::openPanelActionsMenu()
{
    const int index = selectedPanelIndex();
    UWatchChart* chart = m_tab ? m_tab->getChart(index) : nullptr;
    if (!chart || !m_panelActionsBtn)
        return;

    QMenu menu(this);
    QAction* rename = menu.addAction(tr("Rename…"));
    connect(rename, &QAction::triggered, this, [this, index, chart]() {
        bool accepted = false;
        const QString title = QInputDialog::getText(this, tr("Rename panel"), tr("Panel name"),
                                                     QLineEdit::Normal, chart->getChartTitle(),
                                                     &accepted).trimmed();
        if (accepted && !title.isEmpty())
            m_tab->renamePanel(index, title);
    });
    QAction* duplicate = menu.addAction(tr("Duplicate"));
    connect(duplicate, &QAction::triggered, this, [this, index]() {
        if (m_tab)
            m_tab->duplicatePanel(index);
    });
    QAction* moveUp = menu.addAction(tr("Move earlier"));
    moveUp->setEnabled(index > 0);
    connect(moveUp, &QAction::triggered, this, [this, index]() {
        if (m_tab && index > 0) {
            m_tab->pushPanelMoveUndo(index, index - 1);
            m_chartIndex = index - 1;
            refreshFromTab();
        }
    });
    QAction* moveDown = menu.addAction(tr("Move later"));
    moveDown->setEnabled(m_tab && index + 1 < m_tab->countGraphs());
    connect(moveDown, &QAction::triggered, this, [this, index]() {
        if (m_tab && index + 1 < m_tab->countGraphs()) {
            m_tab->pushPanelMoveUndo(index, index + 1);
            m_chartIndex = index + 1;
            refreshFromTab();
        }
    });
    QAction* toggleVisible = menu.addAction(chart->isPanelVisible() ? tr("Hide") : tr("Show"));
    connect(toggleVisible, &QAction::triggered, this, [this, index, visible = chart->isPanelVisible()]() {
        if (!m_tab)
            return;
        UWatchChart* selected = m_tab->getChart(index);
        if (!selected)
            return;
        if (visible)
            m_tab->hidePanel(index);
        else
            m_tab->showPanel(selected->chartIndex);
        m_chartIndex = selected->chartIndex;
        refreshFromTab();
    });
    if (!chart->isInGrid())
    {
        QAction* bringIntoGrid = menu.addAction(tr("Bring into grid"));
        UContextHelp::assign("graph-widget.html#panels", {bringIntoGrid});
        connect(bringIntoGrid, &QAction::triggered, this, [this, index]() {
            if (!m_tab)
                return;
            UWatchChart* selected = m_tab->getChart(index);
            if (selected) {
                m_tab->bringPanelIntoGrid(selected->chartIndex);
                m_chartIndex = selected->chartIndex;
            }
            refreshFromTab();
        });
    }
    QAction* remove = menu.addAction(tr("Delete…"));
    remove->setEnabled(m_tab->countGraphs() > 1);
    connect(remove, &QAction::triggered, this, [this, index]() {
        if (m_tab)
            m_tab->deletePanel(index, true);
        refreshFromTab();
    });
    QAction* expand = menu.addAction(tr("Expand"));
    connect(expand, &QAction::triggered, this, [this, index]() {
        if (!m_tab)
            return;
        UWatchChart* selected = m_tab->getChart(index);
        if (!selected)
            return;
        if (!selected->isPanelVisible() || !selected->isInGrid())
            m_tab->showPanel(selected->chartIndex);
        m_tab->setActiveChart(selected->chartIndex);
        m_tab->toggleExpandChart(selected->chartIndex);
    });

    UWatch* watch = qobject_cast<UWatch*>(window());
    const int currentTabIndex = watch ? watch->indexOfWatchTab(m_tab) : -1;
    if (watch && watch->watchTabCount() > 1)
    {
        QMenu* moveMenu = menu.addMenu(tr("Move to Watch tab"));
        UContextHelp::assign("graph-widget.html#panels", {moveMenu->menuAction()});
        for (int tabIndex = 0; tabIndex < watch->watchTabCount(); ++tabIndex)
        {
            if (tabIndex == currentTabIndex)
                continue;
            QAction* action = moveMenu->addAction(watch->watchTabTitle(tabIndex));
            UContextHelp::assign("graph-widget.html#panels", {action});
            action->setToolTip(tr("Moves the panel definition; live sample buffers start filling again after the move."));
            connect(action, &QAction::triggered, this, [this, index, tabIndex]() {
                if (m_tab)
                    m_tab->movePanelToWatchTab(index, tabIndex);
                refreshFromTab();
            });
        }
    }

UContextHelp::assign("graph-widget.html#panels", {rename, duplicate, moveUp, moveDown, toggleVisible,
    remove, expand});
    menu.exec(m_panelActionsBtn->mapToGlobal(QPoint(0, m_panelActionsBtn->height())));
}

void PlotSettingsSidePanel::updateHero()
{
    refreshExpandControl();
    if (!m_tab || m_tab->countGraphs() <= 0)
    {
        m_heroTitle->setText(tr("No chart"));
        updatePanelBrowser();
        return;
    }
    UWatchChart* chart = m_tab->getChart(m_chartIndex);
    const QString title = chart ? chart->getChartTitle() : QString();
    QString tabTitle = tr("Tab");
    if (UWatch* watch = qobject_cast<UWatch*>(window()))
    {
        const int tabIndex = watch->indexOfWatchTab(m_tab);
        if (tabIndex >= 0)
            tabTitle = watch->watchTabTitle(tabIndex);
    }
    const auto full=tr("Watch / %1 / %2").arg(tabTitle,title);
    m_heroTitle->setText(tr("Chart %1").arg(m_chartIndex+1));
    m_heroTitle->setToolTip(full.toHtmlEscaped());
    updatePanelBrowser();
}

void PlotSettingsSidePanel::refreshExpandControl()
{
    if (!m_expandPanelBtn)
        return;

    UWatchChart* chart = m_tab ? m_tab->getChart(m_chartIndex) : nullptr;
    const bool expanded = chart && m_tab->isChartExpanded()
                          && m_tab->expandedChartIndex() == chart->chartIndex;
    m_expandPanelBtn->setText(expanded ? tr("Collapse") : tr("Expand"));
    m_expandPanelBtn->setToolTip(expanded
                                     ? tr("Collapse the selected Watch panel and restore the grid")
                                     : tr("Expand the selected panel to fill the grid"));
    m_expandPanelBtn->setAccessibleName(expanded
                                            ? tr("Collapse selected Watch panel")
                                            : tr("Expand selected Watch panel"));
}

void PlotSettingsSidePanel::updateTemplateLoadAvailability()
{
    if (!m_loadTemplateBtn)
        return;

    const bool calculationRunning = UWatchTab::CalculationModeFlag.Get();
    m_loadTemplateBtn->setEnabled(!calculationRunning);
    m_loadTemplateBtn->setToolTip(
        calculationRunning
            ? tr("Pause the calculation before loading a Watch template")
            : tr("Load a saved Watch layout and its chart series"));
}

void PlotSettingsSidePanel::setActiveChart(int chartIndex)
{
    m_chartIndex = chartIndex;
    refreshFromTab();
}

void PlotSettingsSidePanel::showPage(PlotInspectorPage page)
{
    if (!m_tabs)
        return;
    const int idx = static_cast<int>(page);
    if (idx >= 0 && idx < m_tabs->count())
        m_tabs->setCurrentIndex(idx);
    updateHero();
}

PlotInspectorPage PlotSettingsSidePanel::currentPage() const
{
    return m_tabs && m_tabs->currentIndex() == static_cast<int>(PlotInspectorPage::Series)
               ? PlotInspectorPage::Series
               : PlotInspectorPage::Chart;
}

void PlotSettingsSidePanel::showInspector(PlotInspectorPage page, int chartIndex)
{
    if (chartIndex >= 0)
        setActiveChart(chartIndex);
    showPage(page);
    show();
    raise();
}

void PlotSettingsSidePanel::focusPanelSearch()
{
    if (!m_panelFilter)
        return;
    m_panelFilter->setFocus(Qt::ShortcutFocusReason);
    m_panelFilter->selectAll();
}

void PlotSettingsSidePanel::onTabChanged(int)
{
    refreshFromTab();
    updateHero();
    emit pageChanged(currentPage());
}

void PlotSettingsSidePanel::updateAxesModeVisibility()
{
    const auto viz = static_cast<NMSDK::Plot::VizKind>(
        m_vizKind ? m_vizKind->currentData().toInt() : 0);
    const bool xy = NMSDK::Plot::isXYFamily(viz);
    const bool fixedY = m_fixedYRange && m_fixedYRange->isChecked();
    const bool fixedX = m_fixedXRange && m_fixedXRange->isChecked();
    if (m_fixedXRange)
        m_fixedXRange->setVisible(xy);
    if (m_xMin)
    {
        m_xMin->setVisible(xy);
        m_xMin->setEnabled(xy && fixedX);
    }
    if (m_xMax)
    {
        m_xMax->setVisible(xy);
        m_xMax->setEnabled(xy && fixedX);
    }
    if (m_yMin)
        m_yMin->setEnabled(fixedY);
    if (m_yMax)
        m_yMax->setEnabled(fixedY);
    if (m_xRange)
        m_xRange->setVisible(!xy);
    if (m_xRangeLabel)
        m_xRangeLabel->setVisible(!xy);
    if (m_trackLatest)
        m_trackLatest->setVisible(!xy);
    m_syncXBtn->setVisible(!xy);
    m_syncXBoundsBtn->setVisible(!xy);
    // Show labels for X min/max when XY
    if (m_xMin && m_xMin->parentWidget())
    {
        if (auto* form = qobject_cast<QFormLayout*>(m_xMin->parentWidget()->layout()))
        {
            if (QWidget* lab = form->labelForField(m_xMin))
                lab->setVisible(xy);
            if (QWidget* lab = form->labelForField(m_xMax))
                lab->setVisible(xy);
        }
    }
}

void PlotSettingsSidePanel::refreshFromTab()
{
    if (!m_tab)
        return;

    m_refreshing = true;

    if (m_tab->countGraphs() <= 0)
    {
        m_chartIndex = 0;
        updateHero();
        m_refreshing = false;
        return;
    }
    if (m_chartIndex < 0 || m_chartIndex >= m_tab->countGraphs())
        m_chartIndex = 0;

    updateHero();

    UWatchChart* chart = m_tab->getChart(m_chartIndex);
    if (!chart)
    {
        m_refreshing = false;
        return;
    }

    {
        QSignalBlocker b1(m_titleEdit);
        QSignalBlocker b2(m_axisXEdit);
        QSignalBlocker b3(m_axisYEdit);
        QSignalBlocker b4(m_yMin);
        QSignalBlocker b5(m_yMax);
        QSignalBlocker bXmin(m_xMin);
        QSignalBlocker bXmax(m_xMax);
        QSignalBlocker b6(m_xRange);
        QSignalBlocker b7(m_trackLatest);
        QSignalBlocker b8(m_legendVisible);
        QSignalBlocker b9(m_titleVisible);
        QSignalBlocker b10(m_vizKind);

        m_titleEdit->setText(chart->getChartTitle());
        m_axisXEdit->setText(chart->getAxisXName());
        m_axisYEdit->setText(chart->getAxisYName());
        m_yMin->setValue(chart->getAxisYmin());
        m_yMax->setValue(chart->getAxisYmax());
        m_xMin->setValue(chart->getAxisXmin());
        m_xMax->setValue(chart->getAxisXmax());
        m_xRange->setValue(chart->getAxisXrange());
        m_trackLatest->setChecked(chart->getIsAxisXtrackable());
        m_legendVisible->setChecked(chart->isLegendVisible());
        m_titleVisible->setChecked(chart->isTitleVisible());
        if (m_fixedYRange)
            m_fixedYRange->setChecked(chart->isFixedYRange());
        if (m_fixedXRange)
            m_fixedXRange->setChecked(chart->isFixedXRange());
        if (m_denseGrid)
            m_denseGrid->setChecked(m_tab->isDenseMode());

        const int viz = static_cast<int>(chart->getVizKind());
        const int vizIdx = m_vizKind->findData(viz);
        if (vizIdx >= 0)
            m_vizKind->setCurrentIndex(vizIdx);
    }
    updateAxesModeVisibility();

    {
        QSignalBlocker blocker(m_seriesList);
        m_seriesList->clear();
        for (int i = 0; i < chart->countSeries(); ++i)
        {
            UWatchSerie* s = chart->getSerie(i);
            QString label = s ? s->name() : QStringLiteral("serie_%1").arg(i);
            if (s && !s->isVisible())
                label += tr(" [hidden]");
            if (s && !s->isOnline)
                label += tr(" [offline]");
            m_seriesList->addItem(label);
        }
        if (chart->countSeries() > 0)
        {
            if (m_serieIndex < 0 || m_serieIndex >= chart->countSeries())
                m_serieIndex = 0;
            m_seriesList->setCurrentRow(m_serieIndex);
        }
    }
    onSeriesSelectionChanged();

    m_refreshing = false;
}

void PlotSettingsSidePanel::onSeriesSelectionChanged()
{
    if (!m_tab || m_chartIndex < 0 || m_chartIndex >= m_tab->countGraphs())
        return;
    UWatchChart* chart = m_tab->getChart(m_chartIndex);
    if (!chart)
        return;
    m_serieIndex = m_seriesList->currentRow();
    if (m_serieIndex < 0 || m_serieIndex >= chart->countSeries())
        return;
    UWatchSerie* s = chart->getSerie(m_serieIndex);
    if (!s)
        return;

    QSignalBlocker b1(m_serieName);
    QSignalBlocker b2(m_channelSpin);
    QSignalBlocker b3(m_yShift);
    m_serieName->setText(s->name());
    QSignalBlocker b4(m_followChannel);
    const bool follows = s->indexChannel == NMSDK::Plot::FollowActiveChannel;
    m_followChannel->setChecked(follows);
    m_channelSpin->setEnabled(!follows);
    const int shown = follows ? NMSDK::Plot::resolveWatchChannel(s->indexChannel) : s->indexChannel;
    m_channelSpin->setRange(qMin(0, shown), qMax(255, shown));
    m_channelSpin->setValue(shown);
    m_yShift->setValue(s->YShift);
    if (m_lineWidth)
    {
        QSignalBlocker bw(m_lineWidth);
        m_lineWidth->setValue(chart->getSerieWidth(m_serieIndex));
    }
    if (m_lineStyle)
    {
        QSignalBlocker bs(m_lineStyle);
        const int style = static_cast<int>(chart->getSerieLineType(m_serieIndex));
        const int idx = m_lineStyle->findData(style);
        if (idx >= 0)
            m_lineStyle->setCurrentIndex(idx);
    }
    QString binding = QStringLiteral("Y: %1.%2[%3,%4]")
                          .arg(s->nameComponent, s->nameProperty)
                          .arg(s->Jx)
                          .arg(s->Jy);
    if (!s->xNameComponent.isEmpty())
    {
        binding += QStringLiteral("\nX: %1.%2[%3,%4]")
                       .arg(s->xNameComponent, s->xNameProperty)
                       .arg(s->xJx)
                       .arg(s->xJy);
    }
    else
    {
        binding += QStringLiteral("\nX: time");
    }
    m_bindingLabel->setText(binding);

    syncSerieColorSelection(chart, s);
}

void PlotSettingsSidePanel::syncSerieColorSelection(UWatchChart* chart, UWatchSerie* serie)
{
    if (!m_serieColorGroup || !chart || !serie)
        return;
    const QRgb rgb = serie->color().rgb();
    int matched = -1;
    const int paletteCount = UStyleManager::instance()->getChartSeriesColorCount();
    for (int i = 0; i < paletteCount; ++i)
    {
        if (chart->getDefaultColor(i).rgb() == rgb)
        {
            matched = i;
            break;
        }
    }
    m_serieColorIndex = matched;
    QSignalBlocker blocker(m_serieColorGroup);
    if (QAbstractButton* btn = m_serieColorGroup->button(matched))
        btn->setChecked(true);
    else if (QAbstractButton* autoBtn = m_serieColorGroup->button(-1))
        autoBtn->setChecked(true);
}

void PlotSettingsSidePanel::applySerieColor(int colorId)
{
    if (m_refreshing || !m_tab || m_chartIndex < 0 || m_chartIndex >= m_tab->countGraphs())
        return;
    UWatchChart* chart = m_tab->getChart(m_chartIndex);
    if (!chart)
        return;
    if (m_serieIndex < 0 || m_serieIndex >= chart->countSeries())
        return;

    m_serieColorIndex = colorId;
    if (colorId < 0)
        chart->setSerieColor(m_serieIndex, chart->suggestAutoColorIndex(m_serieIndex));
    else
        chart->setSerieColor(m_serieIndex, colorId);
    m_tab->syncDocumentFromCharts();
    emit requestApply();
}

void PlotSettingsSidePanel::applyChartLive()
{
    if (m_refreshing || !m_tab || m_chartIndex < 0 || m_chartIndex >= m_tab->countGraphs())
        return;
    UWatchChart* chart = m_tab->getChart(m_chartIndex);
    if (!chart)
        return;

    chart->setChartTitle(m_titleEdit->text());
    chart->setAxisXname(m_axisXEdit->text());
    chart->setAxisYname(m_axisYEdit->text());
    if (m_fixedYRange)
        chart->setFixedYRange(m_fixedYRange->isChecked());
    if (m_fixedXRange)
        chart->setFixedXRange(m_fixedXRange->isChecked());
    if (m_yMin->value() >= m_yMax->value())
    {
        QSignalBlocker b1(m_yMin);
        QSignalBlocker b2(m_yMax);
        m_yMin->setValue(chart->getAxisYmin());
        m_yMax->setValue(chart->getAxisYmax());
        return;
    }
    if (!m_fixedYRange || m_fixedYRange->isChecked())
    {
        chart->setAxisYmin(m_yMin->value());
        chart->setAxisYmax(m_yMax->value());
    }
    const auto viz = static_cast<NMSDK::Plot::VizKind>(m_vizKind->currentData().toInt());
    if (chart->countSeries() > 0 && !NMSDK::Plot::sameVizFamily(chart->getVizKind(), viz))
    {
        QSignalBlocker b(m_vizKind);
        const int idx = m_vizKind->findData(static_cast<int>(chart->getVizKind()));
        if (idx >= 0)
            m_vizKind->setCurrentIndex(idx);
        updateAxesModeVisibility();
        if (m_heroTitle)
            m_heroTitle->setToolTip(
                tr("Cannot switch Time series ↔ Y(x) while series exist. Clear series or use another chart."));
        return;
    }
    const bool xy = NMSDK::Plot::isXYFamily(viz);
    if (xy)
    {
        if (m_fixedXRange && m_fixedXRange->isChecked())
        {
            if (m_xMin->value() >= m_xMax->value())
                return;
            chart->setAxisXmin(m_xMin->value());
            chart->setAxisXmax(m_xMax->value());
        }
        chart->isAxisXtrackable = false;
    }
    else
    {
        chart->setInteractionTrackLatest(m_trackLatest->isChecked());
        chart->updateTimeIntervals(m_xRange->value());
    }
    chart->setLegendVisible(m_legendVisible->isChecked());
    chart->setTitleVisible(m_titleVisible->isChecked());
    chart->setVizKind(viz);
    m_axisXEdit->setText(chart->getAxisXName());
    chart->fixInitialAxesState();
    m_tab->syncDocumentFromCharts();
    updateHero();
    emit requestApply();
}

void PlotSettingsSidePanel::applySeriesLive()
{
    if (m_refreshing || !m_tab || m_chartIndex < 0 || m_chartIndex >= m_tab->countGraphs())
        return;
    UWatchChart* chart = m_tab->getChart(m_chartIndex);
    if (!chart)
        return;
    if (m_serieIndex < 0 || m_serieIndex >= chart->countSeries())
        return;
    UWatchSerie* s = chart->getSerie(m_serieIndex);
    if (!s)
        return;
    chart->setSerieName(m_serieIndex, m_serieName->text());
    if (m_lineWidth)
        chart->setSerieWidth(m_serieIndex, m_lineWidth->value());
    if (m_lineStyle)
        chart->setSerieLineType(m_serieIndex,
                                static_cast<Qt::PenStyle>(m_lineStyle->currentData().toInt()));
    m_tab->syncDocumentFromCharts();
    if (m_serieIndex >= 0 && m_serieIndex < m_seriesList->count())
    {
        QSignalBlocker blocker(m_seriesList);
        QString label = m_serieName->text();
        if (!s->isVisible())
            label += tr(" [hidden]");
        if (!s->isOnline)
            label += tr(" [offline]");
        m_seriesList->item(m_serieIndex)->setText(label);
    }
    emit requestApply();
}
