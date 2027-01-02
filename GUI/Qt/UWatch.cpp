#include "UiDensity.h"
#include <QMenuBar>
#include <QScopedValueRollback>
#include "UWatch.h"
#include "UGEngineControlWidget.h"
#include "UGuiShellController.h"
#include "UGuiWindowActivation.h"
#include <QAction>
#include <QApplication>
#include "UContextHelp.h"
#include "ui_UWatch.h"
#include "WindowWorkArea.h"
#include "Plot/PlotDataAdapter.h"
#include "Plot/UWatchSourcePickerWidget.h"
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QStatusBar>
#include <QStackedWidget>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include "../../Core/Application/UApplication.h"
#include <QDebug>
#include <QStringList>
#include <QStyle>
#include <QTabBar>
#include <QTimer>
#include <QFileDialog>
#include <QDir>
#include <QEvent>
#include <QMessageBox>
#include <QScreen>
#include <QWindow>

UWatch::UWatch(QWidget *parent, RDK::UApplication* app)
    : UVisualControllerMainWidget(parent, app), ui(new Ui::UWatch)
{
    ui->setupUi(this);
    setAccessibleName("UWatch");
    const bool ru=NMSDK::Plot::watchUsesRussian();
    m_russian = ru;
    m_legacyAction = ui->menu->addAction(QString());
    m_legacyAction->setObjectName("watchLegacyImport");
    m_legacyAction->setVisible(false);
    auto* legacyButton = new QToolButton(this);
    legacyButton->setDefaultAction(m_legacyAction);
    legacyButton->hide();
    ui->statusbar->addPermanentWidget(legacyButton);
    connect(m_legacyAction, &QAction::changed, legacyButton, [this, legacyButton] {
        legacyButton->setVisible(m_legacyAction->isVisible());
    });
    connect(m_legacyAction, &QAction::triggered, this, &UWatch::recoverLegacySeries);
    UContextHelp::assign("watch-window.html#tabs", {ui->menu->menuAction()});
    UContextHelp::assign("watch-window.html#sources", {m_legacyAction, legacyButton});
    UContextHelp::assign("watch-window.html#templates", {ui->actionSave_watch_template,
        ui->actionLoad_watch_template});
    UContextHelp::assign("watch-window.html#export", {ui->actionSave_chart, ui->actionSave_all_charts,
        ui->actionQuick_save});
    UContextHelp::assign("watch-window.html#series", {ui->actionSeries_settings});
    UContextHelp::assign("watch-window.html#chart", {ui->actionChart_settings});
    UContextHelp::assign("watch-window.html#layout", {ui->actionLayout_settings});
    UContextHelp::assign("watch-window.html#tabs", {this, ui->menu, ui->toolBar, ui->tabWidget,
        ui->actionCreate_tab});
    auto* densityMenu = menuBar()->addMenu(ru?"Вид":"View");
    UContextHelp::assign("watch-window.html#chart", {densityMenu->menuAction()});
    if(auto* designer = qobject_cast<UGEngineControlWidget*>(parent))
    {
        // A Wayland compositor restores keyboard focus to the guide's transient parent.
        if(QGuiApplication::platformName().startsWith("wayland"))
            new UContextHelp(this, app, "watch-window.html#tabs", ru ? "ru" : "en");
        auto* back = densityMenu->addAction(ru ? tr("К Проектировщику") : tr("Back to Designer"));
        back->setObjectName("watchBackToDesigner");
        back->setShortcut(QKeySequence(Qt::Key_F6));
        back->setShortcutContext(Qt::WindowShortcut);
        back->setAutoRepeat(false);
        addAction(back);
        UContextHelp::assign("watch-window.html#tabs", {back});
        connect(back, &QAction::triggered, designer, [this, designer] {
            auto* shell = designer->shellController();
            if(!isVisible() || QApplication::activeModalWidget() || (shell && shell->isExiting()))
                return;
            // A suspended scenario hides its workspace and its separate strip.
            const bool hidden = !designer->isVisible();
            if(hidden && !(shell && shell->isStripVisible()))
                return;
            // Use the ordinary close path so the window manager restores the frame.
            // This persistent Watch keeps its tabs, inspector and plot ranges.
            if(testAttribute(Qt::WA_DeleteOnClose) || !close())
                return;
            if(hidden)
                shell->showWorkspace();
            if(designer->isMinimized())
                designer->setWindowState(designer->windowState() & ~Qt::WindowMinimized);
            UGuiWindowActivation::raiseAndActivateWidget(designer);
        });
        densityMenu->addSeparator();
    }
    NMSDK::Gui::UiDensityController::instance()->addMenu(densityMenu,ru);
    ui->actionChart_settings->setCheckable(true);
    ui->actionSeries_settings->setCheckable(true);
    connect(ui->tabWidget, &QTabWidget::currentChanged, this,
            [this](int) { syncInspectorActions(); });
    
    // Стили для табов теперь применяются через глобальные стили из QSS
    // Это позволяет правильно работать с темной и светлой темами
    
    //создаем первую вкладку
    //createTab();
}

UWatch::~UWatch()
{
    delete ui;
}

bool UWatch::event(QEvent* event)
{
    const bool handled = UVisualControllerMainWidget::event(event);
    switch (event->type())
    {
    case QEvent::Show:
        updateLegacyAction();
        scheduleScreenFit();
        break;
    case QEvent::WindowStateChange:
    case QEvent::LayoutRequest:
        scheduleScreenFit();
        break;
    default:
        break;
    }
    return handled;
}

void UWatch::scheduleScreenFit()
{
    if (!isVisible() || m_screenFitScheduled)
        return;
    m_screenFitScheduled = true;
    QTimer::singleShot(0, this, [this]() {
        m_screenFitScheduled = false;
        fitToScreen();
    });
}

void UWatch::fitToScreen()
{
    QWindow* window = windowHandle();
    if (!isVisible() || !window || !isWindow())
        return;
    if (!m_screenChanged)
        m_screenChanged = connect(window, &QWindow::screenChanged, this, &UWatch::scheduleScreenFit);

    QScreen* target = window->screen();
    if (m_fitScreen != target)
    {
        disconnect(m_workAreaChanged);
        disconnect(m_dpiChanged);
        m_fitScreen = target;
        if (target)
        {
            m_workAreaChanged = connect(target, &QScreen::availableGeometryChanged,
                                        this, &UWatch::scheduleScreenFit);
            m_dpiChanged = connect(target, &QScreen::logicalDotsPerInchChanged,
                                   this, &UWatch::scheduleScreenFit);
        }
    }
    if (!target || isMinimized() || isMaximized() || isFullScreen())
        return;

    // Both geometries are in Qt's logical coordinates for the window's current screen.
    const QRect workArea = target->availableGeometry();
    const QRect frame = frameGeometry();
    const QRect fitted = NMSDK::Gui::fitWindowFrameToWorkArea(frame, workArea);
    if (fitted.size() != frame.size())
    {
        const QSize frameMargins = frame.size() - size();
        resize((fitted.size() - frameMargins).expandedTo(QSize(1, 1)));
    }
    const QRect resizedFrame = frameGeometry();
    const QRect placed = NMSDK::Gui::fitWindowFrameToWorkArea(resizedFrame, workArea);
    if (placed.topLeft() != resizedFrame.topLeft())
        move(placed.topLeft());
}

UWatchTab *UWatch::getCurrentTab()
{
 if(ui->tabWidget->currentIndex()<0 || ui->tabWidget->currentIndex()>=tab.size())
  return 0;
 return tab[ui->tabWidget->currentIndex()];
}

UWatchTab *UWatch::ensureCurrentTab()
{
    if(UWatchTab* cur = getCurrentTab())
        return cur;
    createTab();
    return getCurrentTab();
}

int UWatch::watchTabCount() const
{
    return ui && ui->tabWidget ? ui->tabWidget->count() : 0;
}

UWatchTab *UWatch::watchTabAt(int index) const
{
    if (!ui || !ui->tabWidget || index < 0 || index >= ui->tabWidget->count())
        return nullptr;
    return qobject_cast<UWatchTab*>(ui->tabWidget->widget(index));
}

QString UWatch::watchTabTitle(int index) const
{
    if (!ui || !ui->tabWidget || index < 0 || index >= ui->tabWidget->count())
        return QString();
    QString title = ui->tabWidget->tabText(index).trimmed();
    if (title.isEmpty())
        title = tr("Watch %1").arg(index + 1);
    return title;
}

int UWatch::indexOfWatchTab(const UWatchTab *watchTab) const
{
    return ui && ui->tabWidget ? ui->tabWidget->indexOf(const_cast<UWatchTab*>(watchTab)) : -1;
}

bool UWatch::movePanelBetweenTabs(UWatchTab *source, int panelIndex, int destinationTabIndex)
{
    if (!source || !ui || !ui->tabWidget || destinationTabIndex < 0
        || destinationTabIndex >= ui->tabWidget->count())
        return false;
    UWatchTab* destination = watchTabAt(destinationTabIndex);
    if (panelIndex < 0 || panelIndex >= source->countGraphs())
        return false;
    UWatchChart* chart = source->getChart(panelIndex);
    if (!destination || destination == source || !chart)
        return false;

    chart->ensurePanelId();
    const NMSDK::Plot::PlotPanel snapshot = chart->toPlotPanel();
    if (!destination->restorePanelSnapshot(destination->countGraphs(), snapshot, true))
        return false;
    if (!source->deletePanelImpl(panelIndex))
    {
        destination->deletePanelImpl(destination->countGraphs() - 1);
        return false;
    }

    ui->tabWidget->setCurrentWidget(destination);
    return true;
}


void UWatch::on_actionCreate_tab_triggered()
{
    createTab();
}

void UWatch::on_actionLayout_settings_triggered()
{
    UWatchTab* current_tab = getCurrentTab();
    if(!current_tab)
     return;

    current_tab->layoutOptionTriggered();
}

void UWatch::on_actionChart_settings_triggered()
{
    UWatchTab* current_tab = getCurrentTab();
    if(!current_tab)
     return;

    current_tab->chartsOptionTriggered();
}

void UWatch::on_actionSeries_settings_triggered()
{
    UWatchTab* current_tab = getCurrentTab();
    if(!current_tab)
     return;

    current_tab->seriesOptionTriggered();
}

void UWatch::on_actionSave_chart_triggered()
{
    UWatchTab* current_tab = getCurrentTab();
    if (!current_tab || current_tab->countGraphs() <= 0)
        return;
    current_tab->onSaveChartAsRequested(current_tab->activeChartIndex());
}

void UWatch::on_actionSave_all_charts_triggered()
{
    UWatchTab* current_tab = getCurrentTab();
    if (!current_tab || current_tab->countGraphs() <= 0)
        return;

    QString startDir = current_tab->savedWatchesRoot();
    if (startDir.isEmpty())
    {
        QMessageBox::warning(this, tr("Save all charts"),
                             tr("Open a project first so charts can be saved under the configuration folder."));
        return;
    }
    QDir().mkpath(startDir);
    const QString dir = QFileDialog::getExistingDirectory(
        this,
        tr("Save all charts"),
        startDir,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (dir.isEmpty())
        return;

    current_tab->exportAllChartsToDirectory(dir);
}

void UWatch::on_actionQuick_save_triggered()
{
    UWatchTab* current_tab = getCurrentTab();
    if (!current_tab || current_tab->countGraphs() <= 0)
        return;
    current_tab->quickSaveAllCharts();
}

void UWatch::on_actionSave_watch_template_triggered()
{
    UWatchTab* current_tab = ensureCurrentTab();
    if (!current_tab)
        return;
    current_tab->saveWatchTemplateDialog();
}

void UWatch::on_actionLoad_watch_template_triggered()
{
    UWatchTab* current_tab = ensureCurrentTab();
    if (!current_tab)
        return;
    current_tab->loadWatchTemplateDialog();
}

void UWatch::createTab()
{
    // пока что так
    int index = 1;
    if(!tab.empty())
        index = tab.last()->accessibleName().replace("tab_","").toInt()+1;

    QString tabKey = QString("tab_%0").arg(index);
    // Imported or renamed tabs may end in a non-numeric key.
    while (std::any_of(tab.cbegin(), tab.cend(), [&](UWatchTab* t) {
        return t->accessibleName() == tabKey;
    }))
        tabKey = QStringLiteral("tab_%1").arg(++index);

    //создаем каждую новую вкладку с именем tab + номер
    // accessibleName задаём сразу: CalcFullName() → ключ XML Interface.xml
    tab.push_back(new UWatchTab(this, application));
    tab.last()->setAccessibleName(tabKey);
    UWatchTab* createdTab = tab.last();
    connect(createdTab, &UWatchTab::inspectorStateChanged, this,
            [this, createdTab]() {
                if (getCurrentTab() == createdTab)
                    syncInspectorActions();
            });

    ui->tabWidget->addTab(tab.last(), tabKey);
    ui->tabWidget->setCurrentIndex(ui->tabWidget->count()-1);
    syncInspectorActions();

    // Обновляем стили табов после создания новой вкладки
    QTimer::singleShot(0, this, [this]() {
        if(ui && ui->tabWidget)
        {
            QTabBar* tabBar = ui->tabWidget->tabBar();
            if(tabBar)
            {
                tabBar->setStyleSheet("");
                tabBar->style()->unpolish(tabBar);
                tabBar->style()->polish(tabBar);
                tabBar->update();
            }
        }
    });
}

void UWatch::deleteTab(int index)
{
    //спрашиваем юзера точно ли он уверен в закрытие вкладки
    QMessageBox messageBox;
    messageBox.setText("Are you sure you want to close the tab?");
    messageBox.setInformativeText("All data will be lost");
    messageBox.setWindowTitle("Closing tab");
    messageBox.setStandardButtons(QMessageBox::Yes|QMessageBox::No);
    messageBox.setIcon(QMessageBox::Question);

    if(messageBox.exec() == QMessageBox::Yes)
    {
        ui->tabWidget->removeTab(index);
        delete tab[index];
        tab.remove(index);
    }
    else return;
}

void UWatch::on_tabWidget_tabCloseRequested(int index)
{
    deleteTab(index);
}


// Обновление интерфейса
void UWatch::AUpdateInterface(void){}

// Возврат интерфейса в исходное состояние
void UWatch::AClearInterface(void)
{
    m_legacyRows.clear();
    m_legacyAction->setVisible(false);
    int count=tab.count();
    for(int i=count-1;i>=0;i--)
    {
        ui->tabWidget->removeTab(i);
        delete tab[i];
        tab.remove(i);
    }
}

// Метод, вызываемый после загрузки проекта
void UWatch::AAfterLoadProject(void)
{
    updateLegacyAction();
}

// Метод, вызываемый перед закрытием проекта
void UWatch::ABeforeCloseProject(void)
{
    m_legacyRows.clear();
    m_legacyAction->setVisible(false);
}

void UWatch::updateLegacyAction()
{
    m_legacyRows.clear();
    if (application && application->GetProjectOpenFlag())
        m_legacyRows = NMSDK::Plot::readLegacyWatchRows(application->GetInterfaceXml());
    m_legacyAction->setText((m_russian ? tr("Прежняя разметка · рядов %1 · восстановить…")
                                       : tr("Legacy layout · %1 series · recover…")).arg(m_legacyRows.size()));
    m_legacyAction->setVisible(!m_legacyRows.isEmpty());
}

void UWatch::recoverLegacySeries()
{
    using namespace NMSDK::Plot;
    if (m_legacyRows.isEmpty() || !application)
        return;
    const auto source = m_legacyRows;
    const auto project = application->GetProjectPath();
    const bool ru = m_russian;
    QDialog dialog(this);
    UContextHelp::assign("watch-window.html#sources", {&dialog});
    dialog.setObjectName("watchLegacyReview");
    dialog.setWindowTitle(ru ? tr("Восстановление наблюдений") : tr("Recover observations"));
    dialog.resize(910, 650);
    auto* layout = new QVBoxLayout(&dialog);
    auto* help = new QLabel(ru
        ? tr("Отметьте проверенные адреса. Чтобы изменить источник Y(t), выберите строку и нажмите «Сопоставить». "
             "Будет создана новая вкладка. Прежняя разметка сохранится.")
        : tr("Check the addresses to use. To change a Y(t) source, select the row and click Map. "
             "A new tab will be created. The original layout will be preserved."));
    help->setWordWrap(true);
    help->setTextFormat(Qt::PlainText);
    layout->addWidget(help);
    const auto instructions = help->text();
    auto* pages = new QStackedWidget(&dialog);
    layout->addWidget(pages, 1);
    auto* table = new QTableWidget(source.size(), 3);
    table->setObjectName("watchLegacyRows");
    table->setHorizontalHeaderLabels({ru ? tr("Панель / ряд") : tr("Panel / series"),
                                      ru ? tr("Прежний источник") : tr("Original source"),
                                      ru ? tr("Новый источник Y(t)") : tr("New Y(t) source")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    pages->addWidget(table);
    auto* picker = new UWatchSourcePickerWidget(&dialog);
    picker->configureForWatch(application, true);
    picker->setMatrixPickMode(MatrixPickMode::SingleCell);
    picker->setTimeSeriesCompactMode(true);
    pages->addWidget(picker);
    auto* change = new QPushButton(ru ? tr("Сопоставить…") : tr("Map…"));
    change->setObjectName("watchLegacyMap");
    layout->addWidget(change);
    auto* assign = new QPushButton(ru ? tr("Назначить выбранный источник строке")
                                     : tr("Assign selected source to this row"));
    assign->setObjectName("watchLegacyAssign");
    layout->addWidget(assign);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto* copy = buttons->button(QDialogButtonBox::Ok);
    copy->setObjectName("watchLegacyCopy");
    auto* cancel = buttons->button(QDialogButtonBox::Cancel);
    const auto cancelText = ru ? tr("Отмена") : cancel->text();
    layout->addWidget(buttons);

    QVector<DataBinding> mapped(source.size());
    const auto setMapping = [&](int i, const PropertyRef& ref, int channel, bool selected) {
        auto* item = table->item(i, 0);
        const QString issue = watchCellIssue(channel, ref);
        auto* info = table->item(i, 2);
        if (!issue.isEmpty())
        {
            if (selected)
                QMessageBox::warning(&dialog, dialog.windowTitle(), issue);
            else
                info->setText(issue);
            return false;
        }
        mapped[i].channel = channel;
        mapped[i].y = {DataRoleKind::Property, ref};
        const QString text = (ru ? tr("Канал %1 · %2.%3 [%4,%5]") : tr("Channel %1 · %2.%3 [%4,%5]"))
            .arg(channel).arg(ref.component, ref.property).arg(ref.jx).arg(ref.jy);
        info->setText(text);
        info->setToolTip(text);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(selected ? Qt::Checked : Qt::Unchecked);
        return true;
    };
    for (int i = 0; i < source.size(); ++i)
    {
        const auto& row = source[i];
        auto* id = new QTableWidgetItem(row.frame.section('_', -1) + " / " + row.index);
        id->setToolTip(row.frame + " / " + row.index);
        id->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        table->setItem(i, 0, id);
        const auto axis = [](const QString& axisName, const QString& component, const QString& prop,
                             const QString& number) {
            if (component.isEmpty() && prop.isEmpty())
                return QString();
            return axisName + " " + component + (prop.isEmpty() ? " #" + number : "." + prop) + " ";
        };
        const auto before = row.label + "\n" + axis("X", row.xSource, row.xProperty, row.xNumber)
            + axis("Y", row.ySource, row.yProperty, row.yNumber)
            + QStringLiteral("[%1,%2]").arg(row.matrixRow).arg(row.matrixCol);
        auto* original = new QTableWidgetItem(before);
        original->setToolTip(before);
        table->setItem(i, 1, original);
        auto* status = new QTableWidgetItem;
        table->setItem(i, 2, status);
        if (row.hasNamedTimeSeries())
            setMapping(i, {row.ySource, row.yProperty, row.matrixRow, row.matrixCol}, 0, false);
        else if (row.type == "256")
            status->setText(ru ? tr("Моменты импульсов. Укажите источник Y(t).")
                               : tr("Event times. Choose a Y(t) source."));
        else if (row.matrixRow < 0 || row.matrixCol < 0)
            status->setText(ru ? tr("Неверный индекс. Укажите ячейку.")
                               : tr("Invalid index. Choose a cell."));
        else if (row.xSource.isEmpty() && row.ySource.isEmpty())
            status->setText(ru ? tr("Укажите компонент и свойство.") : tr("Choose a component and property."));
        else
            status->setText(ru ? tr("Номер выхода. Укажите свойство.") : tr("Output number. Choose a property."));
    }
    table->resizeRowsToContents();
    table->selectRow(0);
    const auto refresh = [&] {
        int n = 0;
        for (int i = 0; i < source.size(); ++i)
            n += table->item(i, 0)->checkState() == Qt::Checked;
        const bool editing = pages->currentWidget() == picker;
        copy->setVisible(!editing);
        copy->setEnabled(!editing && n > 0);
        change->setVisible(!editing);
        change->setEnabled(table->currentRow() >= 0);
        assign->setVisible(editing);
        cancel->setText(editing ? (ru ? tr("Назад") : tr("Back")) : cancelText);
        copy->setText((ru ? tr("Создать копию (%1 из %2)") : tr("Create copy (%1 of %2)"))
                       .arg(n).arg(source.size()));
        assign->setEnabled(table->currentRow() >= 0 && picker->isComplete() && picker->cells().size() == 1);
    };
    connect(table, &QTableWidget::itemChanged, &dialog, refresh);
    connect(table, &QTableWidget::currentCellChanged, &dialog, refresh);
    connect(picker, &UWatchSourcePickerWidget::selectionChanged, &dialog, refresh);
    const auto showTable = [&] {
        pages->setCurrentWidget(table);
        help->setText(instructions);
        refresh();
    };
    connect(change, &QPushButton::clicked, &dialog, [&] {
        if (table->currentRow() < 0)
            return;
        const auto original = table->item(table->currentRow(), 1)->text();
        help->setText((ru ? tr("Выберите источник Y(t) для ряда %1") : tr("Choose a Y(t) source for %1"))
                      .arg(original));
        pages->setCurrentWidget(picker);
        refresh();
    });
    connect(assign, &QPushButton::clicked, &dialog, [&] {
        const auto cells = picker->cells();
        if (table->currentRow() < 0 || !picker->isComplete() || cells.size() != 1)
            return;
        if (!setMapping(table->currentRow(), {picker->componentLongName(), picker->propertyName(),
                                              cells.first().jx, cells.first().jy}, picker->channelIndex(), true))
            return;
        table->resizeRowsToContents();
        showTable();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, [&] {
        if (pages->currentWidget() == picker)
            showTable();
        else
            dialog.reject();
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    refresh();
    if (dialog.exec() != QDialog::Accepted || project != application->GetProjectPath())
        return;

    PlotDocument doc;
    for (int i = 0; i < source.size(); ++i)
    {
        if (table->item(i, 0)->checkState() != Qt::Checked)
            continue;
        const auto& row = source[i];
        const auto& binding = mapped[i];
        const auto issue = watchCellIssue(binding.channel, binding.y.prop);
        if (!issue.isEmpty() || CalculationModeFlag.Get())
        {
            QMessageBox::warning(this, dialog.windowTitle(), issue.isEmpty()
                ? (ru ? tr("Сначала остановите расчёт.") : tr("Stop the calculation first.")) : issue);
            return;
        }
        if (doc.panels.isEmpty() || doc.panels.last().title != row.frame)
        {
            PlotPanel panel;
            panel.title = row.frame;
            doc.panels.append(panel);
        }
        PlotSeries series;
        series.binding = binding;
        series.enabled = row.visible;
        series.yOffset = row.offset;
        const auto& ref = binding.y.prop;
        // A manually reassigned signal must not be labelled as the old one.
        if (row.hasNamedTimeSeries() && binding.channel == 0 && ref.component == row.ySource
            && ref.property == row.yProperty && ref.jx == row.matrixRow && ref.jy == row.matrixCol)
            series.visual.displayName = row.label;
        else
            series.visual.displayName = table->item(i, 2)->text();
        series.visual.color = row.color;
        series.visual.width = row.width;
        doc.panels.last().series.append(series);
    }
    if (!doc.panels.isEmpty())
    {
        doc.gridRows = doc.panels.size();
        reassignPlotObjectIds(doc);
        createTab();
        getCurrentTab()->applyPlotDocument(doc);
    }
}

// Метод, вызываемый перед сбросом модели
void UWatch::ABeforeReset(void){}

// Метод, вызываемый после сброса модели
void UWatch::AAfterReset(void){}

// Метод, вызываемый перед шагом расчета
void UWatch::ABeforeCalculate(void){}

// Метод, вызываемый после шага расчета
void UWatch::AAfterCalculate(void){}

// Сохраняет параметры интерфейса в xml
void UWatch::ASaveParameters(RDK::USerStorageXML &xml)
{
    // Штатно: родитель пишет только реестр вкладок.
    // Тело (сетка/серии) сохраняет каждый UWatchTab через
    // UIVisualControllerStorage → SaveParameters → ASaveParameters.
    xml.WriteInteger("TabCount", tab.count());
    xml.SelectNodeForce("Tabs");

    for(int i=0; i < tab.count(); i++)
    {
        if(!tab.at(i) || ui->tabWidget->indexOf(tab.at(i)) == -1)
            continue;
        // Ключ XML = accessibleName (CalcFullName у вкладки).
        QString tab_key = tab.at(i)->accessibleName();
        if(tab_key.isEmpty())
            tab_key = ui->tabWidget->tabText(ui->tabWidget->indexOf(tab.at(i)));
        xml.WriteString("name_"+RDK::sntoa(i+1), tab_key.toStdString().c_str());
    }
    xml.SelectUp();
}

void UWatch::LoadParameters(RDK::USerStorageXML &xml)
{
    // On Wayland, build the saved tabs before the first mapping. Otherwise
    // the minimum size can change after configure but before the first buffer.
    QScopedValueRollback<bool> defer(m_positionAfterTabs,
        !isVisible() && QGuiApplication::platformName().startsWith("wayland"));
    UVisualControllerMainWidget::LoadParameters(xml);
}

void UWatch::LoadFormPosition(RDK::USerStorageXML &xml)
{
    if(!m_positionAfterTabs)
        UVisualControllerMainWidget::LoadFormPosition(xml);
}

// Загружает параметры интерфейса из xml
void UWatch::ALoadParameters(RDK::USerStorageXML &xml)
{
    // Штатно: пересоздаём вкладки и выставляем accessibleName.
    // PlotDocument каждой вкладки подтянет storage на следующем проходе
    // (см. UIVisualControllerStorage::LoadParameters).
    int tab_size = tab.size();
    for(int i=0; i < tab_size; i++)
    {
        ui->tabWidget->removeTab(0);
        delete tab[0];
        tab.remove(0);
    }

    int count=xml.ReadInteger("TabCount", 0);

    xml.SelectNodeForce("Tabs");
    QStringList names;
    names.reserve(count);
    for(int i=0; i < count; i++)
    {
        names << QString::fromStdString(
            xml.ReadString("name_"+RDK::sntoa(i+1), "tab_" + RDK::sntoa(i+1)));
    }
    xml.SelectUp();

    for(int i=0; i < count; i++)
    {
        createTab();
        const QString& tab_key = names.at(i);
        ui->tabWidget->setTabText(i, tab_key);
        tab.at(i)->setAccessibleName(tab_key);
    }
    if(m_positionAfterTabs)
        UVisualControllerMainWidget::LoadFormPosition(xml);
}

void UWatch::on_tabWidget_currentChanged(int index)
{
 if(index >=0 && index<tab.size())
  tab[index]->UpdateInterface();
 syncInspectorActions();
}

void UWatch::syncInspectorActions()
{
    UWatchTab* current = getCurrentTab();
    const bool visible = current && current->isInspectorVisible();
    const PlotInspectorPage page = visible ? current->currentInspectorPage()
                                           : PlotInspectorPage::Chart;
    ui->actionChart_settings->setChecked(visible && page == PlotInspectorPage::Chart);
    ui->actionSeries_settings->setChecked(visible && page == PlotInspectorPage::Series);
}

void UWatch::updateTheme()
{
    // Обновляем стили табов
    if(ui && ui->tabWidget)
    {
        QTabBar* tabBar = ui->tabWidget->tabBar();
        if(tabBar)
        {
            // Очищаем локальные стили, чтобы применились глобальные из QSS
            tabBar->setStyleSheet("");
            tabBar->style()->unpolish(tabBar);
            tabBar->style()->polish(tabBar);
            tabBar->update();
        }
    }
    
    // Обновляем стили всех табов и их графиков
    for(int i = 0; i < tab.count(); i++)
    {
        if(tab[i])
        {
            tab[i]->updateTheme();
        }
    }
}
