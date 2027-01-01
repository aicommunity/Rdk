#include <QSignalBlocker>
#include "ProjectSettingsWriter.h"
#include "ProjectSaveFeedback.h"
#include "ProjectDecisionDialog.h"
#include "../../Core/Engine/ProjectRevision.h"
#include <QCryptographicHash>
#include <cstring>
#include <memory>
#include "ProjectFileChecks.h"
#include "UiDensity.h"
#include "WindowWorkArea.h"
#include "NmsdkQtCompat.h"
#include "UGEngineControlWidget.h"
#include "ui_UGEngineControllWidget.h"
#include "UStyleManager.h"
#include "UComponentGuiBootstrap.h"
#include "UComponentGuiDndPayload.h"
#include "UGuiShellController.h"
#include "UGuiShellTypes.h"
#include "UEngineControlStripWidget.h"
#include "UComponentGuiDockChrome.h"
#include "UGuiWindowActivation.h"
#include "UContextHelp.h"
#include "UGuiModelSnapshot.h"
#include "UModernDiagramWidget.h"


#include <rdk_application.h>
#include "../../Deploy/Include/rdk_cpp_initdll.h"
#include <QSettings>
#include <QDebug>
#include <QDateTime>
#include <QElapsedTimer>
#include <QDialog>
#include <QHBoxLayout>
#include <QDockWidget>
#include <QMdiSubWindow>
#include <QCloseEvent>
#include <QThread>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QScreen>
#include <QStatusBar>
#include <QDir>
#include <QMessageBox>
#include <QTimer>
#include <QInputDialog>
#include <QLineEdit>
#include <QTreeWidget>
#include <QAction>
#include <QActionGroup>
#include <QTabBar>
#include <QKeyEvent>
#include <QEvent>
#include <QMenuBar>
#include <QMenu>
#include <QProcessEnvironment>
#include <algorithm>
#include <QCursor>
#include <QSet>
#include <QToolButton>
#include <QDialog>
#include <QClipboard>
#include <QApplication>
#include <QDrag>
#include <QMimeData>
#include <QMouseEvent>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QDragLeaveEvent>
#include <QLabel>
#include <QStyle>
#include <QToolBar>
#include <QSizePolicy>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QWidgetAction>
#include <QSignalBlocker>

/*int heheheCounter = 0;
void hehehe(){qDebug("hehehe %d", ++heheheCounter);}*/

UGEngineControlWidget::UGEngineControlWidget(QWidget *parent, RDK::UApplication *app) :
    UVisualControllerMainWidget(parent,app),
    ui(new Ui::UGEngineControllWidget),
    m_componentGuiService(app)
{
    ui->setupUi(this);
    setAccessibleName("UGEngineControllWidget");

    application = app;

    if(application == NULL)
      QApplication::exit(-1);

    qApp->installEventFilter(this);

    m_componentGuiService.setHostMainWindow(this);
    setDockOptions(QMainWindow::AllowNestedDocks |
                   QMainWindow::AllowTabbedDocks |
                   QMainWindow::GroupedDragging);

    QString caption_line=(application->GetProgramName()+" ").c_str();
    caption_line += QCoreApplication::applicationVersion();
    if(!application->GetUserName().empty())
    {
     caption_line=caption_line+" ["+application->GetUserName().c_str();
     if(application->GetUserId()>=0)
      caption_line=caption_line+":"+RDK::sntoa(application->GetUserId()).c_str();
     caption_line=caption_line+="]";
    }
     this->setWindowTitle(caption_line);

    settings = NULL;
    propertyChanger = NULL;
    modernDiagram = NULL;
    componentLinks = NULL;
    breadcrumbsWidget = NULL;
    breadcrumbsToolBar = NULL;
    images = NULL;
    imagesWindow = NULL;
    channels = NULL;
    createConfigurationWizardWidget = NULL;
    createTestWidget = NULL;
    statusPanel = NULL;
#ifndef RDK_DISABLE_EXT_GUI
    videoAnalyticsSimpleWidget=NULL;
#endif
    profilingWindow=NULL;
    profilingWindowWidget=NULL;
    watchWindow = NULL;
    projectDescriptionWindow = NULL;
    clDescWindow = NULL;
    tcpServerControlWindow=NULL;
    tcpServerControlWidget=0;
    curlFtpClientTestWidget=NULL;

    // Initialize theme menu actions
    m_lightThemeAction = NULL;
    m_darkThemeAction = NULL;

    settings = new USettingsReaderWidget(this);
    connect(settings, SIGNAL(readSetting()) , this, SLOT(readSettings()));

    propertyChanger = new UComponentPropertyChanger(this, application);
    ui->dockWidgetComponentsList->setWidget(propertyChanger);

    // Функция для обновления стилей QTabBar в QMdiArea
    // Используется при переключении темы и при создании новых subWindow
    auto updateMdiAreaTabBarStyles = [this]() {
        if (ui && ui->mdiArea)
        {
            QTabBar* tabBar = ui->mdiArea->findChild<QTabBar*>();
            if (tabBar)
            {
                // Очищаем локальные стили, чтобы применились глобальные из QSS
                tabBar->setStyleSheet("");
                tabBar->style()->unpolish(tabBar);
                tabBar->style()->polish(tabBar);
                tabBar->update();
            }
        }
    };

    // Обновляем стили при активации subWindow (когда QTabBar может быть пересоздан)
    connect(ui->mdiArea, &QMdiArea::subWindowActivated, this, [updateMdiAreaTabBarStyles](QMdiSubWindow* window) {
        Q_UNUSED(window);
        QTimer::singleShot(0, updateMdiAreaTabBarStyles);
    });
    ui->mdiArea->setContextMenuPolicy(Qt::CustomContextMenu);
    ui->mdiArea->setAcceptDrops(false);
    connect(ui->mdiArea, &QMdiArea::customContextMenuRequested, this, [this](const QPoint& pos) {
        QMdiSubWindow* sub = nullptr;
        const QList<QMdiSubWindow*> subwindows = ui->mdiArea->subWindowList(QMdiArea::StackingOrder);
        for(auto it = subwindows.crbegin(); it != subwindows.crend(); ++it)
        {
            if(*it && (*it)->geometry().contains(pos))
            {
                sub = *it;
                break;
            }
        }
        if(!sub)
            sub = ui->mdiArea->activeSubWindow();
        if(!sub)
            return;

        UVisualControllerWidget* widget = qobject_cast<UVisualControllerWidget*>(sub->widget());
        if(!widget)
            return;

        showComponentGuiHostMenu(widget, QCursor::pos());
    });
    // Discoverable tab-level menu for component GUI tabs in tabbed MDI mode.
    connect(ui->mdiArea, &QMdiArea::subWindowActivated, this, [this](QMdiSubWindow* window) {
        Q_UNUSED(window);
        QTimer::singleShot(0, this, [this]() {
            const QList<QMdiSubWindow*> subWindows = ui->mdiArea->subWindowList(QMdiArea::CreationOrder);
            for(QMdiSubWindow* sub : subWindows)
            {
                if(!sub)
                    continue;
                sub->setProperty("componentGuiDragSource", true);
                sub->installEventFilter(this);
                if(QWidget* hosted = sub->widget())
                    installDragFilterRecursively(hosted);
            }
            QTabBar* tabBar = ui->mdiArea->findChild<QTabBar*>();
            if(!tabBar)
                return;
            tabBar->setContextMenuPolicy(Qt::CustomContextMenu);
            tabBar->setAcceptDrops(true);
            tabBar->installEventFilter(this);
            if(tabBar->property("nmsdkComponentGuiMenuConnected").toBool())
                return;
            tabBar->setProperty("nmsdkComponentGuiMenuConnected", true);
            QObject::connect(tabBar, &QTabBar::customContextMenuRequested, this, [this, tabBar](const QPoint& pos) {
                const int index = tabBar->tabAt(pos);
                if(index < 0)
                    return;
                const QList<QMdiSubWindow*> list = ui->mdiArea->subWindowList(QMdiArea::CreationOrder);
                if(index >= list.size() || !list[index])
                    return;
                UVisualControllerWidget* widget = qobject_cast<UVisualControllerWidget*>(list[index]->widget());
                if(!widget)
                    return;
                showComponentGuiHostMenu(widget, tabBar->mapToGlobal(pos));
            });
        });
    });

    // Breadcrumbs на всю ширину окна — отдельная строка под mainToolBar (над docks)
    breadcrumbsWidget = new UBreadcrumbsWidget(this);
    breadcrumbsWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    breadcrumbsToolBar = new QToolBar(tr("Breadcrumbs"), this);
    breadcrumbsToolBar->setObjectName(QStringLiteral("breadcrumbsToolBar"));
    breadcrumbsToolBar->setMovable(false);
    breadcrumbsToolBar->setFloatable(false);
    breadcrumbsToolBar->setContextMenuPolicy(Qt::PreventContextMenu);
    breadcrumbsToolBar->setIconSize(QSize(1, 1));
    breadcrumbsToolBar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    breadcrumbsToolBar->addWidget(breadcrumbsWidget);
    ensureBreadcrumbsToolBarRow();

    // Создаем современную диаграмму
    modernDiagram = new UModernDiagramContainerWidget(this, application);
    qRegisterMetaType<UComponentGuiContext>("UComponentGuiContext");
    QMdiSubWindow *modernDiagramSbWindow = new SubWindowCloseIgnore(ui->mdiArea, Qt::SubWindow);
    modernDiagramSbWindow->setWidget(modernDiagram);
    modernDiagramSbWindow->setWindowTitle("Scheme");
    modernDiagramSbWindow->show();
    modernDiagramSbWindow->showMaximized();

    // Настройка синхронизации навигации между breadcrumbs, ComponentsList и Diagram
    // Breadcrumbs -> ComponentsList + Diagram
    connect(breadcrumbsWidget, SIGNAL(componentPathSelected(QString)),
            propertyChanger->componentsList, SLOT(componentSelectedFromScheme(QString)));
    connect(breadcrumbsWidget, SIGNAL(componentPathSelected(QString)),
            modernDiagram, SLOT(componentDoubleClick(QString)));

    // ComponentsList -> Breadcrumbs + Diagram
    connect(propertyChanger->componentsList, SIGNAL(componentSelected(QString)),
            breadcrumbsWidget, SLOT(updateBreadcrumbs(QString)));

    // Diagram -> Breadcrumbs + ComponentsList
    connect(modernDiagram, SIGNAL(componentSelectedFromScheme(QString)),
            breadcrumbsWidget, SLOT(updateBreadcrumbs(QString)));


    // связывание схемы модели и списка отображения компонентов модели
    //  схема -> список
    connect(propertyChanger->componentsList, SIGNAL(componentDoubleClick(QString)),
            modernDiagram, SLOT(componentDoubleClick(QString)));
    connect(propertyChanger->componentsList, SIGNAL(componentSelected(QString)),
            modernDiagram, SLOT(componentSingleClick(QString)));
    connect(propertyChanger->componentsList, SIGNAL(updateScheme(bool)),
            modernDiagram, SLOT(updateScheme(bool)));
    connect(&NMSDK::UGuiModelSnapshot::Instance(), &NMSDK::UGuiModelSnapshot::SnapshotUpdated,
            this, [this](NMSDK::UGuiSnapshotPtr snapshot, const QStringList& added,
                         const QStringList& removed, const QStringList&) {
        if (!snapshot || snapshot->ChannelIndex != Core_GetSelectedChannelIndex()
            || !modernDiagram || !modernDiagram->isVisible() || !application->GetProjectOpenFlag())
            return;
        const QString scope = modernDiagram->modernDiagramWidget()->diagramScopeLongName();
        const auto inScope = [&scope](const QString& name) {
            const int separator = name.lastIndexOf(QLatin1Char('.'));
            return (separator < 0 ? QString() : name.left(separator)) == scope;
        };
        if (std::any_of(added.cbegin(), added.cend(), inScope)
            || std::any_of(removed.cbegin(), removed.cend(), inScope))
            modernDiagram->updateScheme(false);
    }, Qt::QueuedConnection);
    connect(propertyChanger->componentsList, &UComponentsListWidgetModern::openComponentGuiRequested,
            this, &UGEngineControlWidget::openComponentGuiFromScheme);

    //  список -> схема
    connect(modernDiagram, SIGNAL(componentSelectedFromScheme(QString)),
            propertyChanger->componentsList, SLOT(componentSelectedFromScheme(QString)));
    connect(modernDiagram, SIGNAL(componentDoubleClickFromScheme(QString)),
            propertyChanger->componentsList, SLOT(componentDoubleClickFromScheme(QString)));
    connect(modernDiagram, SIGNAL(componentStapBackFromScheme()),
            propertyChanger->componentsList, SLOT(componentStapBackFromScheme()));
    connect(modernDiagram, SIGNAL(updateComponentsListFromScheme()),
            propertyChanger->componentsList, SLOT(updateComponentsListFromScheme()));

    componentLinks = new UComponentLinksWidget(this, application);
    componentLinks->hide();

    // связывание схемы модели и окна отображения связей
    //  связи -> схема
    connect(componentLinks, SIGNAL(updateScheme(bool)), modernDiagram, SLOT(updateScheme(bool)));

    //  схема -> связи
    // обнако слоты находятся в окне главного интерфейса, так как необходимо сначала создать
    // диалоговые окна (QDialog) для отображения виджета связей
    connect(modernDiagram, SIGNAL(viewLinksFromScheme(QString)), this, SLOT(showLinksForSingleComponent(QString)));
    connect(modernDiagram, SIGNAL(createLinksFromScheme(QString,QString)), this, SLOT(showLinksForTwoComponents(QString,QString)));
    connect(modernDiagram, SIGNAL(switchLinksFromScheme(QString,QString)), this, SLOT(switchLinksForTwoComponents(QString,QString)));
    connect(modernDiagram, &UModernDiagramContainerWidget::openComponentGuiFromScheme,
            this, &UGEngineControlWidget::openComponentGuiFromScheme);
    connect(modernDiagram, SIGNAL(openProjectDescriptionRequested()), this, SLOT(actionProjectDescription()));

    images = new UImagesWidget(this, application);
    images->hide();

    channels = new UCalculationChannelsWidget(this, application);
    QRect rect=channels->geometry();
    rect.setWidth(50);
    channels->setGeometry(rect);
    ui->dockWidgetChannels->setWidget(channels);
    // Keep the compact dock but let a detached panel expose the whole toolbar.
    auto* channelDock=ui->dockWidgetChannels;
    const auto dockLimit=channelDock->maximumWidth();
    connect(channelDock,&QDockWidget::topLevelChanged,channelDock,[channelDock,dockLimit](bool floating){
        channelDock->setMaximumWidth(floating ? QWIDGETSIZE_MAX : dockLimit);
    });
    ui->dockWidgetChannels->hide();

    //channels menu actions:
    connect(ui->actionAddCh, SIGNAL(triggered(bool)), channels, SLOT(actionAddChannel()));
    connect(ui->actionInsertCh, SIGNAL(triggered(bool)), channels, SLOT(actionInsertChannel()));
    connect(ui->actionDeleteSelectedCh, SIGNAL(triggered(bool)), channels, SLOT(actionDeleteSelectedChannel()));
    connect(ui->actionCloneCh, SIGNAL(triggered(bool)), channels, SLOT(actionCloneChannel()));
    connect(ui->actionStartCh, SIGNAL(triggered(bool)), channels, SLOT(actionStartChannel()));
    connect(ui->actionPauseCh, SIGNAL(triggered(bool)), channels, SLOT(actionPauseChannel()));
    connect(ui->actionResetCh, SIGNAL(triggered(bool)), channels, SLOT(actionResetChannel()));

    connect(channels, SIGNAL(updateVisibility()), this, SLOT(updateChannelsVisibility()));


    logger = new ULoggerWidget(this, application);
    ui->dockWidgetLoger->setWidget(logger);
    ui->dockWidgetLoger->setFeatures(
        QDockWidget::DockWidgetClosable |
        QDockWidget::DockWidgetMovable |
        QDockWidget::DockWidgetFloatable);
    {
        // Custom title bar so Close/Float stay visible with our QSS (and when floating).
        QWidget* titleBar = new QWidget(ui->dockWidgetLoger);
        titleBar->setObjectName(QStringLiteral("loggerDockTitleBar"));
        auto* titleLayout = new QHBoxLayout(titleBar);
        titleLayout->setContentsMargins(4, 2, 4, 2);
        titleLayout->setSpacing(2);

        QLabel* titleLabel = new QLabel(tr("Logger"), titleBar);
        titleLabel->setObjectName(QStringLiteral("loggerDockTitleLabel"));
        titleLayout->addWidget(titleLabel, 1);

        QToolButton* floatBtn = new QToolButton(titleBar);
        floatBtn->setAutoRaise(true);
        floatBtn->setIcon(style()->standardIcon(QStyle::SP_TitleBarNormalButton));
        floatBtn->setToolTip(tr("Dock / undock"));
        connect(floatBtn, &QToolButton::clicked, this, [this]() {
            QDockWidget* dock = ui->dockWidgetLoger;
            if(!dock)
                return;
            if(dock->isFloating())
            {
                // Re-dock into the shell-appropriate main window.
                rehomeLoggerDock(loggerDockHost(), false);
                dock->show();
            }
            else
            {
                dock->setFloating(true);
            }
            syncStripLoggerExpanded();
        });

        QToolButton* closeBtn = new QToolButton(titleBar);
        closeBtn->setAutoRaise(true);
        closeBtn->setIcon(style()->standardIcon(QStyle::SP_TitleBarCloseButton));
        closeBtn->setToolTip(tr("Close"));
        connect(closeBtn, &QToolButton::clicked, ui->dockWidgetLoger, &QWidget::close);

        UContextHelp::assign("designer.html#layout", {floatBtn, closeBtn});
        titleLayout->addWidget(floatBtn);
        titleLayout->addWidget(closeBtn);
        ui->dockWidgetLoger->setTitleBarWidget(titleBar);
    }
    ui->dockWidgetLoger->hide();
    ui->actionLogger->setCheckable(true);
    ui->actionLogger->setChecked(false);
    connect(ui->dockWidgetLoger, &QDockWidget::visibilityChanged,
            ui->actionLogger, &QAction::setChecked);
    connect(ui->dockWidgetLoger, &QDockWidget::visibilityChanged, this, [this](bool) {
        syncStripLoggerExpanded();
    });
    connect(ui->dockWidgetLoger, &QDockWidget::topLevelChanged, this, [this](bool) {
        syncStripLoggerExpanded();
    });

    watchWindow = new UWatch(this, application);
    watchWindow->setWindowTitle("Watch window");
    watchWindow->hide();

    // hide profiling widget by default
    profilingWindowWidget = new UTableInfo(this, application);
    ui->dockWidgetProfiling->setWidget(profilingWindowWidget);
    profilingWindowWidget->setWindowTitle("Profiling");
    ui->dockWidgetProfiling->hide();

    createConfigurationWizardWidget=new UCreateConfigurationWizardWidget(this, application);
    connect(createConfigurationWizardWidget, &QDialog::accepted, this, [this] {
        syncMaxCalcTimeFromProject();
        // UpdateProject includes a full SaveProject. A cancelled or failed
        // wizard must never move the saved baseline.
        if(application && application->GetProjectOpenFlag())
        {
            setProperty("savedProjectSignature",projectSignature());
            if(statusPanel)statusPanel->AAfterLoadProject();
            if(projectDescriptionWindow)projectDescriptionWindow->AAfterLoadProject();
        }
    });

    createTestWidget = new UCreateTestWidget(this, application);
    createTestWidget->hide();

    tcpServerControlWidget = new UTcpServerControlWidget(this, application);
    tcpServerControlWidget->hide();

    statusPanel = new UStatusPanel(this, application);
    ui->statusBar->addWidget(statusPanel, 1);

    curlFtpClientTestWidget = new UCurlFtpClientTestWidget(NULL, application);
    curlFtpClientTestWidget->hide();

    // GUI actions:

    // file menu actions:
    auto hint=[](QAction* action,const QString& text){
        action->setToolTip(text);
        action->setStatusTip(text);
    };
    hint(ui->actionCreateConfig,tr("Создать проект в мастере / Create a project using the wizard"));
    hint(ui->actionCreateSimple,tr("Создать пустую модель / Create an empty model"));
    hint(ui->actionSaveConfig,tr("Сохранить модель и параметры проекта / Save model and project settings"));
    hint(ui->actionCopyConfig,tr("Создать копию текущей модели без сохранения исходного проекта / Copy the current model without saving the original"));
    hint(ui->actionWatchWindow,tr("Выбрать канал и наблюдаемые свойства / Choose channel and properties to plot"));
    connect(ui->actionCreateConfig, SIGNAL(triggered(bool)), this, SLOT(actionCreateConfig()));
    connect(ui->actionCreateSimple, SIGNAL(triggered(bool)), this, SLOT(actionCreateSimple()));
    connect(ui->actionLoadConfig, SIGNAL(triggered(bool)), this, SLOT(actionLoadConfig()));
    connect(ui->actionSaveConfig, SIGNAL(triggered(bool)), this, SLOT(actionSaveConfig()));
    connect(ui->actionCloseConfig, SIGNAL(triggered(bool)), this, SLOT(actionCloseConfig()));
    connect(ui->actionCopyConfig, SIGNAL(triggered(bool)), this, SLOT(actionCopyConfig()));
    connect(ui->actionAutocopyConfig, SIGNAL(triggered(bool)), this, SLOT(actionAutoCopyConfig()));
    connect(ui->actionRenameConfig, SIGNAL(triggered(bool)), this, SLOT(actionRenameConfig()));
    connect(ui->actionCopyConfigFolderPath, &QAction::triggered, this, &UGEngineControlWidget::actionCopyConfigFolderPath);

    connect(ui->actionConfigOptions, SIGNAL(triggered(bool)), this, SLOT(actionConfigOptions()));

    updateShemeClassesList();
    updateCopyConfigFolderPathAction();
    connect(ui->actionBuildMode1,  SIGNAL(triggered(bool)), this, SLOT(actionBuildMode1()));
    connect(ui->actionBuildMode2,  SIGNAL(triggered(bool)), this, SLOT(actionBuildMode2()));
    connect(ui->actionBuildMode3,  SIGNAL(triggered(bool)), this, SLOT(actionBuildMode3()));

    connect(ui->actionCreateSaveMockLibs,  SIGNAL(triggered(bool)), this, SLOT(actionCreateSaveMockLibs()));

    connect(ui->actionExit, SIGNAL(triggered(bool)), this, SLOT(actionExit()));

    // calculate menu actions:
    connect(ui->actionStart, SIGNAL(triggered(bool)), this, SLOT(actionStart()));
    connect(ui->actionPause, SIGNAL(triggered(bool)), this, SLOT(actionPause()));
    connect(ui->actionReset, SIGNAL(triggered(bool)), this, SLOT(actionReset()));
    connect(ui->actionStep, SIGNAL(triggered(bool)), this, SLOT(actionStep()));
    connect(ui->actionRunNSteps, SIGNAL(triggered(bool)), this, SLOT(actionRunNSteps()));
    setupMaxCalcTimeToolBar();

    // window menu actions:
    connect(ui->actionImagesFromWindow, SIGNAL(triggered(bool)), this, SLOT(actionImages()));
    connect(ui->actionComponentsControl, SIGNAL(triggered(bool)), this, SLOT(actionComponentsControl()));
    connect(ui->actionChannelsControl, SIGNAL(triggered(bool)), this, SLOT(actionChannelsControl()));
    connect(ui->actionLogger, SIGNAL(triggered(bool)), this, SLOT(actionLogger()));
    connect(ui->actionTestCreator, SIGNAL(triggered(bool)), this, SLOT(actionTestCreator()));
    // Keep F6 active in the workspace even when the Control Bar hides this menu.
    ui->actionWatchWindow->setShortcut(QKeySequence(Qt::Key_F6));
    ui->actionWatchWindow->setShortcutContext(Qt::WindowShortcut);
    ui->actionWatchWindow->setAutoRepeat(false);
    addAction(ui->actionWatchWindow);
    connect(ui->actionWatchWindow, SIGNAL(triggered(bool)), this, SLOT(actionWatchWindow()));
    connect(ui->actionProjectDescription, SIGNAL(triggered(bool)), this, SLOT(actionProjectDescription()));
    connect(ui->actionProfiling, SIGNAL(triggered(bool)), this, SLOT(actionProfiling()));
#ifndef RDK_DISABLE_EXT_GUI
    connect(ui->actionVASimpleSettings, SIGNAL(triggered(bool)), this, SIGNAL(showSimpleSettings()));
    connect(ui->actionVASimpleSettings, SIGNAL(triggered(bool)), this, SLOT(actionVASimpleSettings()));
#endif
    connect(ui->actionTcpServer, SIGNAL(triggered(bool)), this, SLOT(actionTcpServer()));
    connect(ui->actionFtpTest, SIGNAL(triggered(bool)), this, SLOT(actionFtpTest()));
    //connect(ui->action, SIGNAL(triggered(bool)), this, SLOT(action)));


    clDesc = new UClDescEditor(this, application);
    clDesc->hide();

    connect(ui->actionClDesc, SIGNAL(triggered(bool)), this, SLOT(actionClDesc()));

    auto* view=new QMenu("View",this);
    view->setObjectName("workspaceView");
    menuBar()->insertMenu(ui->menuWindow->menuAction(),view);
    createThemeMenu();
    auto* density=NMSDK::Gui::UiDensityController::instance();
    density->addMenu(view,false);
    view->addSeparator();
    const auto initialState=saveState();
    auto resetLayout=[this,initialState]{
        auto user=NMSDK::Gui::preferences();
        for(const auto& group:{"Ui/v1/Windows","Ui/v1/Projects","Ui/v1/Components",
                               "Ui/v1/Inspector","StructuralTraining/Geometry","GuiShell/StripGeometry"})
            user.remove(group);
        user.setValue("Ui/v1/IgnoreLegacy",true);
        restoreState(initialState);
        ensureBreadcrumbsToolBarRow();
        showNormal();
        resize(1200,680);
        NMSDK::Gui::UiDensityController::fit(this);
    };
    auto* restoreLayout=view->addAction("Restore window layout",this,resetLayout);
    auto* resetUi=view->addAction("Reset interface preferences",this,[=]{
        resetLayout();
        auto user=NMSDK::Gui::preferences();
        user.remove("Ui/v1/Auto");
        density->setMode(NMSDK::Gui::UiDensity::Auto);
        density->setPlotMode(NMSDK::Gui::PlotDensity::Auto);
        switchToTheme("Modern Light");
        user.setValue("Startup/Theme","Modern Light");
    });
    resetUi->setObjectName("resetUi");
    UContextHelp::assign("designer.html#layout", {restoreLayout, resetUi});
    createWorkspaceLayoutMenu();
    QAction* componentGuiHostAction = ui->menuWindow->addAction(tr("Component GUI Tab Host..."));
    connect(componentGuiHostAction, &QAction::triggered, this, [this]() { promptAndOpenComponentGuiTabHost(); });
    QAction* componentGuiSecondaryHostAction = ui->menuWindow->addAction(tr("Component GUI Secondary Host..."));
    UContextHelp::assign("designer.html#hosts", {componentGuiHostAction, componentGuiSecondaryHostAction});
    connect(componentGuiSecondaryHostAction, &QAction::triggered, this, &UGEngineControlWidget::showComponentGuiSecondaryHostWindow);

    updateRecentConfigsMenu();

    // Исправление проблемы с кликами в меню File
    // На Linux нативное меню может блокировать клики, поэтому отключаем его
    // и убеждаемся, что меню правильно позиционировано
    if (ui->menuBar) {
        ui->menuBar->setNativeMenuBar(false);

        // Убеждаемся, что меню видимо и правильно позиционировано
        ui->menuBar->setVisible(true);
        ui->menuBar->raise(); // Поднимаем меню наверх z-order

        // Диагностика: проверяем виджеты в области меню
        QTimer::singleShot(100, this, [this]() {
            if (ui->menuBar) {
                QRect menuBarRect = ui->menuBar->geometry();
                QPoint globalTopLeft = ui->menuBar->mapToGlobal(menuBarRect.topLeft());

                // Проверяем несколько точек в области меню File (первый пункт)
                for (int x = 0; x < 100 && x < menuBarRect.width(); x += 20) {
                    QPoint testPoint = globalTopLeft + QPoint(x, menuBarRect.height() / 2);
                    QWidget* widget = QApplication::widgetAt(testPoint);

                    if (widget && widget != ui->menuBar && !ui->menuBar->isAncestorOf(widget)) {
                        qWarning() << "MenuBar: Potential blocking widget at position" << testPoint
                                   << ":" << widget->objectName() << widget->metaObject()->className();
                        // Если найден блокирующий виджет, поднимаем меню еще выше
                        ui->menuBar->raise();
                    }
                }
            }
        });
    }

    // Apply the default once, before personal or legacy settings restore the actual layout.
    if (isWindow() && screen()) {
        const auto initial = NMSDK::Gui::designerInitialSize(size(), screen()->availableGeometry().size(),
            NMSDK::Gui::preferences().contains("Ui/v1/Windows/Designer/geometry"));
        if (initial != size())
            resize(initial);
    }
    readSettings();

    aboutDialog = 0;
    auto language = qEnvironmentVariable("NMSDK_TRAINING_LANGUAGE");
    if (language.isEmpty())
        language = QSettings("NeuroModeler","NeuroModeler").value("Startup/Language").toString();
    if (language != "en" && language != "ru")
        language = QLocale::system().language() == QLocale::Russian ? "ru" : "en";
    setProperty("designerHelpLanguage", language);
    guide = new UContextHelp(this,application,"index.html",language);
    UContextHelp::assign("configuration-wizard.html", {ui->actionCreateConfig, ui->actionConfigOptions, createConfigurationWizardWidget});
    UContextHelp::assign("designer.html#open", {ui->actionLoadConfig, ui->actionCreateSimple, ui->actionCloseConfig, ui->actionExit});
    UContextHelp::assign("designer.html#save", {ui->actionSaveConfig});
    UContextHelp::assign("designer.html#copy", {ui->actionCopyConfig, ui->actionAutocopyConfig, ui->actionRenameConfig, ui->actionCopyConfigFolderPath});
    UContextHelp::assign("designer.html#run", {ui->actionStart, ui->actionPause, ui->actionStep, ui->actionReset, ui->actionRunNSteps});
    UContextHelp::assign("channels-widget.html#edit", {ui->actionAddCh, ui->actionInsertCh, ui->actionDeleteSelectedCh, ui->actionCloneCh});
    UContextHelp::assign("channels-widget.html#control", {ui->actionStartCh, ui->actionPauseCh, ui->actionResetCh});
    UContextHelp::assign("channels-widget.html", {ui->actionChannelsControl, ui->dockWidgetChannels, channels});
    UContextHelp::assign("designer.html#description", {ui->actionProjectDescription});
    UContextHelp::assign("component-property-editor.html", {ui->actionComponentsControl, propertyChanger, ui->dockWidgetComponentsList});
    UContextHelp::assign("designer.html#libraries", {ui->actionBuildMode1, ui->actionBuildMode2, ui->actionBuildMode3});
    UContextHelp::assign("images-widget.html", {ui->actionImagesFromWindow, ui->actionImages, images});
    UContextHelp::assign("watch-window.html", {ui->actionWatchWindow, ui->actionWatches, watchWindow});
    UContextHelp::assign("logger-widget.html", {ui->actionLogger, logger, ui->dockWidgetLoger});
    UContextHelp::assign("test-creator.html", {ui->actionTestCreator, createTestWidget});
    UContextHelp::assign("profiling-widget.html", {ui->actionProfiling, profilingWindowWidget, ui->dockWidgetProfiling});
    UContextHelp::assign("index.html#manual", {ui->actionUserGuide, ui->actionAbout});
    UContextHelp::assign("settings-widget.html", {settings});
    UContextHelp::assign("designer.html#availability", {ui->actionApplicationOptions, ui->menuBroadcasters->menuAction()});
    UContextHelp::assign("modern-diagram.html", {modernDiagram});
    UContextHelp::assign("component-links-widget.html", {componentLinks});
    UContextHelp::assign("status-panel.html", {statusPanel});
    markdownDocWindow = nullptr;
}

bool UGEngineControlWidget::eventFilter(QObject* watched, QEvent* event)
{
    if(event && event->type() == QEvent::Resize && watched && watched->property("componentGuiQuickActionsHost").toBool())
    {
        UVisualControllerWidget* host = qobject_cast<UVisualControllerWidget*>(watched);
        if(host)
            positionComponentGuiQuickActions(host);
    }
    return UVisualControllerMainWidget::eventFilter(watched, event);
}



UGEngineControlWidget::~UGEngineControlWidget()
{
    // Drop tracked pointers before QWidget tears down toolbar children.
    m_maxCalcTimeWidgets.clear();
    delete ui;
}


#ifndef RDK_DISABLE_EXT_GUI
void UGEngineControllWidget::setExternVideoAnalyticsSimpleWidget(UVideoAnalyticsSimpleSettingsWidget *externalWidget)
{
    if(externalWidget!=NULL)
    {
        videoAnalyticsSimpleWidget = externalWidget;
    }
}
#endif

void UGEngineControlWidget::showLinksForSingleComponent(QString componentName)
{
    componentLinks->initWidget(componentName);
    execDialogUVisualControllWidget(componentLinks);
}

void UGEngineControlWidget::showLinksForTwoComponents(QString firstComponentName, QString secondComponentName)
{
    componentLinks->initWidget(firstComponentName, secondComponentName);
    execDialogUVisualControllWidget(componentLinks);
}

void UGEngineControlWidget::switchLinksForTwoComponents(QString firstComponentName, QString secondComponentName)
{
    componentLinks->initWidget(firstComponentName, secondComponentName, 3);
    execDialogUVisualControllWidget(componentLinks);
}

void UGEngineControlWidget::openComponentGuiFromScheme(const UComponentGuiContext& context)
{
    if(!m_componentSpecialFormsEnabled)
    {
        QMessageBox::information(this, "Component GUI", "Component special forms are disabled by feature flag.");
        return;
    }

    const auto route=componentWorkspaces.value(context.componentClassName);
    if(route){route(context);return;}

    UComponentGuiHostMode savedMode = UComponentGuiHostMode::Mdi;
    QString savedContainerId;
    const bool hasSavedPlacement = m_componentGuiService.tryGetHostPlacementByContext(context, savedMode, savedContainerId);

    UVisualControllerWidget* widget = m_componentGuiService.createOrActivate(this, context);
    if(!widget)
    {
        QMessageBox::information(this, "Component GUI", "No GUI form is registered for this component class.");
        return;
    }
    ensureComponentGuiQuickActionsInstalled(widget);

    if(hasSavedPlacement)
    {
        if(savedMode == UComponentGuiHostMode::SecondaryDock)
            moveContextToSecondaryHost(context);
        else if(savedMode == UComponentGuiHostMode::TabHost && !savedContainerId.isEmpty())
            moveContextToTabHost(context, savedContainerId);
    }
}

// file menu actions

void UGEngineControlWidget::actionLoadConfig()
{
    emit projectFileAction(ProjectFileAction::LoadBegin);
    // Директория проектов (Configs)
    QString configs_path=QString::fromLocal8Bit((application->GetWorkDirectory()+"/../../Configs/").c_str());
    QDir path1(configs_path);
    if(!path1.exists(configs_path))
    {
        configs_path=QString::fromLocal8Bit((application->GetWorkDirectory()+"/../../../Configs/").c_str());
        QDir path2(configs_path);
        if(!path2.exists(configs_path))
        {
            configs_path=QString::fromLocal8Bit(application->GetWorkDirectory().c_str());
        }
    }

    // Создать Configs/Users и Configs/Users/UserName при необходимости (для других действий)
    if(!application->GetUserName().empty())
    {
        std::string userPathRel = application->GetUserConfigPath();
        if(!userPathRel.empty())
        {
            QString users_dir = configs_path + "Users";
            QDir pathUsers(users_dir);
            if(!pathUsers.exists())
                RDK::CreateNewDirectory(users_dir.toLocal8Bit());
            QString default_user_path = configs_path + QString::fromLocal8Bit(userPathRel.c_str());
            QDir pathUser(default_user_path);
            if(!pathUser.exists())
                RDK::CreateNewDirectory(default_user_path.toLocal8Bit());
        }
    }

    // Начальная папка диалога: последняя открытая или Configs
    auto registrySettings=NMSDK::Gui::preferences();
    QString dialog_initial_dir = registrySettings.value("LastConfigDialogDir").toString();
    if(dialog_initial_dir.isEmpty() || !QDir(dialog_initial_dir).exists())
        dialog_initial_dir = configs_path;

    QString fileName = QFileDialog::getOpenFileName(this, tr("Open config file"), dialog_initial_dir, tr("*.ini"));

    if (fileName.isEmpty())
      return;
    if (openProjectFromGui(fileName)) {
        registrySettings.setValue("LastConfigDialogDir", QFileInfo(fileName).absolutePath());
        emit projectFileAction(ProjectFileAction::ConfigLoaded);
    }
}

void UGEngineControlWidget::loadProjectExternal(const QString &config_path)
{
    openProjectFromGui(config_path);
}

bool UGEngineControlWidget::openProjectFromGui(const QString& path)
{
    const auto recoveryError=NMSDK::Gui::recoverPendingSave(path);
    if(!recoveryError.isEmpty())
    {
        statusBar()->showMessage(recoveryError,15000);
        return false;
    }
    QFile file(path);
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly))
    {
        const QString message = tr("Cannot read configuration: %1").arg(QDir::toNativeSeparators(path));
        statusBar()->showMessage(message, 10000);
        qWarning().noquote() << message;
        return false;
    }
    file.close();
    // OpenProject closes the current model first. Parse the proposed project
    // separately so a readable non-project cannot displace the current one.
    if(application->GetProjectOpenFlag()){
        bool valid=false;
        try {
            RDK::USerStorageXML candidate;
            valid=candidate.LoadFromFile(path.toLocal8Bit().constData(),"Project") &&
                  candidate.GetNodeName()=="Project" && candidate.GetNumNodes()>0;
        }catch(...){valid=false;}
        if(!valid){
            statusBar()->showMessage(tr("Invalid project file. The current model is still open. %1")
                                     .arg(QDir::toNativeSeparators(path)),15000);
            return false;
        }
    }
    if(!confirmProjectChange())return false;

    const auto previousOpening=RDK::ProjectRevision::opening();
    RDK::TProjectLoadDiagnostics diagnostics;
    bool loaded = false;
    try
    {
        if (!watchWindow)
        {
            watchWindow = new UWatch(this, application);
            UContextHelp::assign("watch-window.html", {watchWindow});
            watchWindow->setWindowTitle(tr("Watch window"));
        }
        loaded = application->OpenProject(path.toLocal8Bit().constData(), &diagnostics);
    }
    catch (const std::exception& error)
    {
        diagnostics.errors.emplace_back(error.what());
    }

    UpdateInterface();
    RDK::UIVisualControllerStorage::UpdateInterface(true);
    const bool projectOpen = application->GetProjectOpenFlag();
    if (loaded && projectOpen && diagnostics.isValid
        && diagnostics.channelsLoaded == diagnostics.channelsTotal)
    {
        addToRecentConfigs(path);
        return true;
    }

    if(!loaded && projectOpen && previousOpening==RDK::ProjectRevision::opening())
    {
        QMessageBox::critical(this,tr("Close project"),NMSDK::Gui::projectSaveError(*application));
        return false;
    }
    const QString message = projectOpen
        ? tr("Configuration opened with problems (%1 of %2 channels): %3")
              .arg(diagnostics.channelsLoaded).arg(diagnostics.channelsTotal).arg(path)
        : tr("Could not open configuration: %1").arg(path);
    const QString detail = diagnostics.errors.empty()
        ? message : message + QStringLiteral(" — ") + QString::fromStdString(diagnostics.errors.front());
    statusBar()->showMessage(detail, 15000);
    qWarning().noquote() << message;
    for (const auto& error : diagnostics.errors)
        qWarning().noquote() << QString::fromStdString(error);
    return false;
}

void UGEngineControlWidget::refreshLlmPresentationShell()
{
    UpdateInterface();
    RDK::UIVisualControllerStorage::UpdateInterface(true);
    AUpdateInterface();
}

void UGEngineControlWidget::refreshLlmPresentationDiagram()
{
    if(modernDiagram)
    {
        modernDiagram->updateScheme(true);
        modernDiagram->updateClassesList();
    }
}

void UGEngineControlWidget::registerRecentConfigurationPath(const QString& path)
{
    addToRecentConfigs(path);
}

void UGEngineControlWidget::setLlmActiveChannel(int channel_index)
{
    if(channels)
        channels->setLlmActiveChannel(channel_index);
}

void UGEngineControlWidget::showLlmUiPanel(RDK::LLM::LLMUiPanel panel)
{
    // Note: "show_panel_visible=false" is implemented by sink by requesting LLMUiPanel::None.
    switch(panel)
    {
    case RDK::LLM::LLMUiPanel::None:
        if(ui && ui->dockWidgetComponentsList)
            ui->dockWidgetComponentsList->hide();
        if(ui && ui->dockWidgetChannels)
            ui->dockWidgetChannels->hide();
        if(ui && ui->dockWidgetLoger)
            ui->dockWidgetLoger->hide();
        if(ui && ui->dockWidgetProfiling)
            ui->dockWidgetProfiling->hide();
        if(modernDiagram)
            modernDiagram->hide();
        if(images)
            images->hide();
        if(imagesWindow)
            imagesWindow->hide();
        if(watchWindow)
            watchWindow->hide();
        if(projectDescriptionWindow)
            projectDescriptionWindow->hide();
        break;
    case RDK::LLM::LLMUiPanel::ComponentsList:
        actionComponentsControl();
        break;
    case RDK::LLM::LLMUiPanel::Channels:
        actionChannelsControl();
        break;
    case RDK::LLM::LLMUiPanel::Logger:
        actionLogger();
        break;
    case RDK::LLM::LLMUiPanel::Watch:
        actionWatchWindow();
        break;
    case RDK::LLM::LLMUiPanel::Images:
        actionImages();
        break;
    case RDK::LLM::LLMUiPanel::ProjectDescription:
        actionProjectDescription();
        break;
    case RDK::LLM::LLMUiPanel::Profiling:
        actionProfiling();
        break;
    case RDK::LLM::LLMUiPanel::Diagram:
        refreshLlmPresentationDiagram();
        break;
    case RDK::LLM::LLMUiPanel::ComponentGuiTabHost:
        // Host may require user interaction; the sink executes this on GUI thread.
        promptAndOpenComponentGuiTabHost();
        break;
    }
}

nlohmann::json UGEngineControlWidget::listLlmUiPanelsState() const
{
    nlohmann::json out;
    out["items"] = nlohmann::json::array();

    auto addItem = [&out](const char* id, const char* title, bool visible) {
        out["items"].push_back(nlohmann::json{{"id", id}, {"title", title}, {"visible", visible}});
    };

    if(ui)
    {
        addItem("components_list", "Components", ui->dockWidgetComponentsList
                                                   && ui->dockWidgetComponentsList->isVisible());
        addItem("channels", "Channels", ui->dockWidgetChannels
                                             && ui->dockWidgetChannels->isVisible());
        addItem("logger", "Logger", ui->dockWidgetLoger
                                            && ui->dockWidgetLoger->isVisible());
        addItem("profiling", "Profiling", ui->dockWidgetProfiling
                                                && ui->dockWidgetProfiling->isVisible());
    }

    addItem("watch", "Watch", watchWindow && watchWindow->isVisible());
    addItem("images", "Images", imagesWindow && imagesWindow->isVisible());
    addItem("project_description", "Project Description",
            projectDescriptionWindow && projectDescriptionWindow->isVisible());

    addItem("diagram", "Diagram", modernDiagram && modernDiagram->isVisible());

    const bool tabHostVisible =
        !m_componentGuiSecondaryTabHost.isNull() && m_componentGuiSecondaryTabHost->isVisible();
    addItem("component_gui_tab_host", "Component GUI Tab Host", tabHostVisible);

    return out;
}

UWatchTab* UGEngineControlWidget::llmWatchResolveTab(const std::string& surface, int mdi_id,
                                                     int tab_index)
{
    (void)tab_index;
    if(surface == "mdi")
    {
        if(mdi_id < 0)
            return nullptr;
        const QString want = QString("Watches_%1").arg(mdi_id);
        for(UWatchTab* tab : watchesVector)
        {
            if(tab && tab->accessibleName() == want)
                return tab;
        }
        return nullptr;
    }

    // surface == window (standalone Watch)
    actionWatchWindow();
    if(!watchWindow)
        return nullptr;
    return watchWindow->ensureCurrentTab();
}

nlohmann::json UGEngineControlWidget::llmWatchAddSeries(const std::string& surface, int mdi_id,
                                                        int tab_index, int chart_index,
                                                        int channel_index, const QString& longName,
                                                        const QString& propertyName, int jx, int jy)
{
    nlohmann::json out;
    if(surface == "mdi" && mdi_id < 0)
    {
        out["ok"] = false;
        out["error"] = "mdi_id required for surface=mdi; call list_watch_mdi or create_watch_mdi";
        return out;
    }

    UWatchTab* tab = llmWatchResolveTab(surface, mdi_id, tab_index);
    if(!tab)
    {
        out["ok"] = false;
        out["error"] = surface == "mdi" ? "Watch MDI not found for mdi_id"
                                        : "Watch window tab unavailable";
        return out;
    }

    if(tab->countGraphs() <= 0)
        tab->createGridLayout(1, 1);
    if(chart_index < 0 || chart_index >= tab->countGraphs())
    {
        out["ok"] = false;
        out["error"] = "chart_index out of range";
        return out;
    }

    UWatchChart* chart = tab->getChart(chart_index);
    if(!chart)
    {
        out["ok"] = false;
        out["error"] = "chart unavailable";
        return out;
    }

    double time_interval = chart->getAxisXmax() - chart->getAxisXmin();
    if(time_interval <= 0.0)
        time_interval = 1.0;
    const int before = chart->countSeries();
    chart->createSerie(channel_index, longName, propertyName, QString(), jx, jy,
                       time_interval, 0.0);
    const int after = chart->countSeries();
    if(after <= before)
    {
        out["ok"] = false;
        out["error"] = "Failed to create watch series (component/property may be invalid)";
        return out;
    }

    out["ok"] = true;
    out["surface"] = surface;
    out["mdi_id"] = mdi_id;
    out["chart_index"] = chart_index;
    out["serie_index"] = after - 1;
    out["long_name"] = longName.toUtf8().toStdString();
    out["property_name"] = propertyName.toUtf8().toStdString();
    return out;
}

nlohmann::json UGEngineControlWidget::llmWatchListSeries(const std::string& surface, int mdi_id,
                                                         int tab_index, int chart_index)
{
    nlohmann::json out;
    out["items"] = nlohmann::json::array();
    UWatchTab* tab = llmWatchResolveTab(surface, mdi_id, tab_index);
    if(!tab)
    {
        out["ok"] = false;
        out["error"] = "Watch tab not found";
        return out;
    }
    out["ok"] = true;
    const int chart_count = tab->countGraphs();
    const int from = chart_index < 0 ? 0 : chart_index;
    const int to = chart_index < 0 ? chart_count : std::min(chart_count, chart_index + 1);
    for(int ci = from; ci < to; ++ci)
    {
        UWatchChart* chart = tab->getChart(ci);
        if(!chart)
            continue;
        for(int si = 0; si < chart->countSeries(); ++si)
        {
            UWatchSerie* serie = chart->getSerie(si);
            if(!serie)
                continue;
            out["items"].push_back(
                nlohmann::json{{"chart_index", ci},
                               {"serie_index", si},
                               {"long_name", serie->nameComponent.toUtf8().toStdString()},
                               {"property_name", serie->nameProperty.toUtf8().toStdString()},
                               {"channel_index", serie->indexChannel},
                               {"jx", serie->Jx},
                               {"jy", serie->Jy}});
        }
    }
    return out;
}

nlohmann::json UGEngineControlWidget::llmWatchRemoveSeries(const std::string& surface, int mdi_id,
                                                           int tab_index, int chart_index,
                                                           int serie_index, const QString& longName,
                                                           const QString& propertyName)
{
    nlohmann::json out;
    UWatchTab* tab = llmWatchResolveTab(surface, mdi_id, tab_index);
    if(!tab || chart_index < 0 || chart_index >= tab->countGraphs())
    {
        out["ok"] = false;
        out["error"] = "Watch chart not found";
        return out;
    }
    UWatchChart* chart = tab->getChart(chart_index);
    if(!chart)
    {
        out["ok"] = false;
        out["error"] = "chart unavailable";
        return out;
    }

    int target = serie_index;
    if(target < 0 && !longName.isEmpty() && !propertyName.isEmpty())
    {
        for(int si = 0; si < chart->countSeries(); ++si)
        {
            UWatchSerie* serie = chart->getSerie(si);
            if(serie && serie->nameComponent == longName && serie->nameProperty == propertyName)
            {
                target = si;
                break;
            }
        }
    }
    if(target < 0 || target >= chart->countSeries())
    {
        out["ok"] = false;
        out["error"] = "serie not found";
        return out;
    }
    chart->deleteSerie(target);
    out["ok"] = true;
    out["removed_serie_index"] = target;
    return out;
}

nlohmann::json UGEngineControlWidget::llmWatchClearSeries(const std::string& surface, int mdi_id,
                                                          int tab_index, int chart_index)
{
    nlohmann::json out;
    UWatchTab* tab = llmWatchResolveTab(surface, mdi_id, tab_index);
    if(!tab)
    {
        out["ok"] = false;
        out["error"] = "Watch tab not found";
        return out;
    }
    int removed = 0;
    const int chart_count = tab->countGraphs();
    const int from = chart_index < 0 ? 0 : chart_index;
    const int to = chart_index < 0 ? chart_count : std::min(chart_count, chart_index + 1);
    for(int ci = from; ci < to; ++ci)
    {
        UWatchChart* chart = tab->getChart(ci);
        if(!chart)
            continue;
        while(chart->countSeries() > 0)
        {
            chart->deleteSerie(0);
            ++removed;
        }
    }
    out["ok"] = true;
    out["removed_count"] = removed;
    return out;
}

nlohmann::json UGEngineControlWidget::llmWatchSetPanelVizKind(const std::string& surface, int mdi_id,
                                                              int tab_index, int chart_index,
                                                              const QString& vizKind)
{
    nlohmann::json out;
    UWatchTab* tab = llmWatchResolveTab(surface, mdi_id, tab_index);
    if (!tab || chart_index < 0 || chart_index >= tab->countGraphs())
    {
        out["ok"] = false;
        out["error"] = "Watch chart not found";
        return out;
    }
    UWatchChart* chart = tab->getChart(chart_index);
    if (!chart)
    {
        out["ok"] = false;
        out["error"] = "chart unavailable";
        return out;
    }
    chart->setVizKind(NMSDK::Plot::vizKindFromString(vizKind));
    out["ok"] = true;
    out["viz_kind"] = NMSDK::Plot::vizKindToString(chart->getVizKind()).toStdString();
    return out;
}

nlohmann::json UGEngineControlWidget::llmWatchSetSeriesBinding(
    const std::string& surface, int mdi_id, int tab_index, int chart_index, int serie_index,
    int channel_index, const QString& yLongName, const QString& yProperty, int yJx, int yJy,
    const QString& xLongName, const QString& xProperty, int xJx, int xJy, const QString& vizKind)
{
    nlohmann::json out;
    UWatchTab* tab = llmWatchResolveTab(surface, mdi_id, tab_index);
    if (!tab || chart_index < 0 || chart_index >= tab->countGraphs())
    {
        out["ok"] = false;
        out["error"] = "Watch chart not found";
        return out;
    }
    UWatchChart* chart = tab->getChart(chart_index);
    if (!chart)
    {
        out["ok"] = false;
        out["error"] = "chart unavailable";
        return out;
    }

    const NMSDK::Plot::VizKind viz = NMSDK::Plot::vizKindFromString(
        vizKind.isEmpty() ? QStringLiteral("XYLine") : vizKind);
    chart->setVizKind(viz);

    if (serie_index >= 0 && serie_index < chart->countSeries())
        chart->deleteSerie(serie_index);

    if (!xLongName.isEmpty() && !xProperty.isEmpty())
    {
        chart->createSerieXY(channel_index, xLongName, xProperty, xJx, xJy, yLongName, yProperty,
                             yJx, yJy, 0.0, viz);
    }
    else
    {
        const double time_interval = chart->getAxisXrange();
        chart->createSerie(channel_index, yLongName, yProperty, QString(), yJx, yJy, time_interval,
                           0.0);
    }
    out["ok"] = true;
    out["serie_index"] = chart->countSeries() - 1;
    out["viz_kind"] = NMSDK::Plot::vizKindToString(viz).toStdString();
    return out;
}

nlohmann::json UGEngineControlWidget::llmWatchMdiList()
{
    nlohmann::json out;
    out["ok"] = true;
    out["items"] = nlohmann::json::array();
    for(UWatchTab* tab : watchesVector)
    {
        if(!tab)
            continue;
        const QString name = tab->accessibleName();
        int mdi_id = -1;
        if(name.startsWith(QStringLiteral("Watches_")))
            mdi_id = name.mid(8).toInt();
        int series_count = 0;
        for(int ci = 0; ci < tab->countGraphs(); ++ci)
        {
            if(UWatchChart* chart = tab->getChart(ci))
                series_count += chart->countSeries();
        }
        out["items"].push_back(nlohmann::json{{"mdi_id", mdi_id},
                                              {"title", tab->windowTitle().toUtf8().toStdString()},
                                              {"visible", tab->isVisible()},
                                              {"chart_count", tab->countGraphs()},
                                              {"series_count", series_count}});
    }
    return out;
}

nlohmann::json UGEngineControlWidget::llmWatchMdiCreate(int grid_rows, int grid_cols,
                                                        const QString& title)
{
    const int rows = grid_rows > 0 ? grid_rows : 1;
    const int cols = grid_cols > 0 ? grid_cols : 1;
    addWatchesWidged();
    if(watchesVector.empty() || !watchesVector.back())
        return {{"ok", false}, {"error", "Failed to create Watches MDI"}};

    UWatchTab* tab = watchesVector.back();
    tab->createGridLayout(rows, cols);
    if(!title.isEmpty())
        tab->setWindowTitle(title);

    int mdi_id = -1;
    const QString name = tab->accessibleName();
    if(name.startsWith(QStringLiteral("Watches_")))
        mdi_id = name.mid(8).toInt();

    return {{"ok", true},
            {"mdi_id", mdi_id},
            {"title", tab->windowTitle().toUtf8().toStdString()},
            {"grid_rows", rows},
            {"grid_cols", cols}};
}

bool UGEngineControlWidget::llmWatchMdiFocus(int mdi_id)
{
    UWatchTab* tab = llmWatchResolveTab("mdi", mdi_id, 0);
    if(!tab)
        return false;
    QWidget* parent = tab->parentWidget();
    if(auto* sub = qobject_cast<QMdiSubWindow*>(parent))
    {
        sub->showMaximized();
        UGuiWindowActivation::raiseAndActivateMdiSubWindow(ui ? ui->mdiArea : nullptr, sub);
        sub->setFocus();
    }
    else
    {
        UGuiWindowActivation::raiseAndActivateWidget(tab);
        tab->setFocus();
    }
    return true;
}

bool UGEngineControlWidget::llmWatchMdiClose(int mdi_id)
{
    UWatchTab* tab = llmWatchResolveTab("mdi", mdi_id, 0);
    if(!tab)
        return false;
    QWidget* parent = tab->parentWidget();
    if(auto* sub = qobject_cast<QMdiSubWindow*>(parent))
    {
        sub->close();
        return true;
    }
    for(size_t i = 0; i < watchesVector.size(); ++i)
    {
        if(watchesVector[i] == tab)
        {
            delWatchesWidged(i);
            return true;
        }
    }
    return false;
}

// UProject::IsModified does not track model edits performed through the diagram.
// Compare the saved model, parameters and Watch layouts, excluding live state.
QByteArray UGEngineControlWidget::projectSignature() const
{
    auto* app=application;
    if(!app || !app->GetProjectOpenFlag())return {};
    try
    {
        QCryptographicHash hash(QCryptographicHash::Sha256);
        for(int i=0;i<app->GetNumChannels();++i)
        {
            // A freshly inserted channel can have a valid engine but no model.
            // Keep its position in the signature. A serialization failure on
            // an existing model must still fail the entire inspection.
            {
                const auto engine=RDK::GetEngineLock(i);
                if(!engine)return {};
                if(!engine->GetModel())
                {
                    hash.addData(QByteArray(2,'\0'));
                    continue;
                }
            }
            const auto append=[&](const char* text) {
                if(!text)return false;
                const auto release=[i](const char* buffer){MEngine_FreeBufString(i,buffer);};
                const std::unique_ptr<const char,decltype(release)> held(text,release);
                if(!*text)return false;
                hash.addData(QByteArray::fromRawData(text,int(std::strlen(text))));
                return true;
            };
            if(!append(MModel_SaveComponent(i,"")))return {};
            hash.addData(QByteArray(1,'\0'));
            if(!append(MModel_SaveComponentParameters(i,"")))return {};
        }
        const auto addWatch=[&](const UWatchTab* tab)
        {
            if(!tab)return false;
            auto doc=tab->capturePlotDocument();
            // Resizing and new samples must not dirty an otherwise unchanged project.
            doc.colSplitterSizes.clear();
            doc.rowSplitterSizes.clear();
            for(auto& panel:doc.panels)
            {
                if(!panel.fixedYRange)panel.axisYMin=panel.axisYMax=0;
                if(!panel.fixedXRange)panel.axisXMin=panel.axisXMax=0;
                // Legacy curves without an id receive a new one on capture.
                for(auto& series:panel.series)series.id.clear();
            }
            RDK::USerStorageXML xml;
            if(!xml.Create("Watch"))return false;
            NMSDK::Plot::savePlotDocument(xml,doc);
            std::string bytes;
            if(!xml.Save(bytes,false) || bytes.empty())return false;
            hash.addData(tab->accessibleName().toUtf8());
            hash.addData(QByteArray::fromStdString(bytes));
            return true;
        };
        if(watchWindow)
            for(int i=0;i<watchWindow->watchTabCount();++i)
                if(!addWatch(watchWindow->watchTabAt(i)))return {};
        hash.addData(QByteArray(1,'\0'));
        for(const auto* tab:watchesVector)if(!addWatch(tab))return {};
        return hash.result();
    }
    catch(...){return {};}
}

bool UGEngineControlWidget::saveCurrentProject()
{
    if(!application || !application->GetProjectOpenFlag())return false;
    if(projectDescriptionWindow && projectDescriptionWindow->hasUnsavedChanges())
    {
        UGuiWindowActivation::raiseAndActivateWidget(projectDescriptionWindow);
        QMessageBox::warning(projectDescriptionWindow,tr("Save project"),NMSDK::Gui::russianSaveMessages()
            ? QStringLiteral("Сначала сохраните или отмените правки в окне описания проекта.")
            : tr("Save or discard the draft in the project description window first."));
        return false;
    }
    const auto opening=RDK::ProjectRevision::opening();
    const auto signature=projectSignature();
    QString error;
    try
    {
        if(!signature.isEmpty() && application->SaveProject())
        {
            if(opening==RDK::ProjectRevision::opening() && signature==projectSignature())
            {
                setProperty("savedProjectSignature",signature);
                return true;
            }
        }
        else if(!signature.isEmpty())error=NMSDK::Gui::projectSaveError(*application);
    }
    catch(const std::exception& e){qWarning() << e.what();}
    catch(...){qWarning() << "Project save failed";}
    if(opening==RDK::ProjectRevision::opening())setProperty("savedProjectSignature",QByteArray());
    if(error.isEmpty())error=NMSDK::Gui::russianSaveMessages()
        ? QStringLiteral("Не удалось подтвердить, что сохранена текущая версия модели. Остановите расчёт и проверьте проект.")
        : tr("Could not verify the current model was saved. Stop calculation and check the project.");
    NMSDK::Gui::projectDecision(this,"designer",tr("Save project"),error,
                                QDialogButtonBox::Ok,QDialogButtonBox::Ok);
    return false;
}

bool UGEngineControlWidget::hasUnsavedModelChanges() const
{
    if(!application || !application->GetProjectOpenFlag())return false;
    const auto saved=property("savedProjectSignature").toByteArray();
    return saved.isEmpty() || saved!=projectSignature();
}

bool UGEngineControlWidget::confirmProjectChange()
{
    if(projectDescriptionWindow && projectDescriptionWindow->hasUnsavedChanges() &&
       !projectDescriptionWindow->close())return false;
    // CloseProject performs the checked autosave once, after all scenarios
    // have had the opportunity to veto the exit.
    if(!application || !application->GetProjectOpenFlag() ||
       application->GetProjectConfig().ProjectAutoSaveFlag || !hasUnsavedModelChanges())return true;
    using Buttons=QDialogButtonBox;
    const auto opening=RDK::ProjectRevision::opening();
    const auto signature=projectSignature();
    const bool ru=NMSDK::Gui::russianSaveMessages();
    const auto question=ru?QStringLiteral("Сохранить изменения модели в %1 перед закрытием проекта?")
                          :tr("Save model changes to %1 before closing the project?");
    const auto answer=NMSDK::Gui::projectDecision(this,"designer",
        ru?QStringLiteral("Изменения в Проектировщике"):tr("Unsaved changes in Designer"),
        question.arg(QDir::toNativeSeparators(QString::fromLocal8Bit(application->GetProjectPath().c_str()))),
        Buttons::Save|Buttons::Discard|Buttons::Cancel,Buttons::Cancel);
    if(!application->GetProjectOpenFlag() || opening!=RDK::ProjectRevision::opening() ||
       signature!=projectSignature())return false;
    return answer==Buttons::Discard || (answer==Buttons::Save && saveCurrentProject());
}

void UGEngineControlWidget::actionCreateConfig()
{
    createConfigurationWizardWidget->beginCreation([this]{return confirmProjectChange();});
    createConfigurationWizardWidget->show();
}

void UGEngineControlWidget::actionCreateSimple()
{
  emit projectFileAction(ProjectFileAction::CreateBegin);
  try
  {
    const std::string default_path = application->GetDefaultConfigsDirectory();
    const QString default_path_q = QString::fromLocal8Bit(default_path.c_str());

    // Создание папки проекта автоматическое либо выбор существующей
    if (!isVisible() || !isActiveWindow()) {
        raise();
        activateWindow();
    }

    QMessageBox::StandardButton reply2 = QMessageBox::question(this, "Info", "Autocreate configuration folder?", QMessageBox::Yes|QMessageBox::No);
    std::string err;
    std::string file_name;
    if (reply2 == QMessageBox::Yes)
    {
        file_name = application->PrepareNewProjectIniPath(true, default_path, &err);
        if(file_name.empty())
        {
            QMessageBox::critical(this, "Cannot create project",
                                  QString::fromStdString(
                                      err.empty() ? "Failed to prepare project path" : err),
                                  QMessageBox::Ok);
            return;
        }
    }
    else
    {
        const std::string path_dialog =
            QFileDialog::getExistingDirectory(this, tr("Select project directory"), default_path_q,
                                              QFileDialog::ShowDirsOnly)
                .toLocal8Bit()
                .data();
        if(path_dialog.empty())
            return;
        file_name = application->PrepareNewProjectIniPath(false, path_dialog, &err);
        if(file_name.empty())
        {
            QMessageBox::critical(this, "Cannot create project",
                                  QString::fromStdString(
                                      err.empty() ? "Failed to prepare project path" : err),
                                  QMessageBox::Ok);
            return;
        }
    }

    const auto destination=QString::fromLocal8Bit(file_name.c_str());
    const auto problem=NMSDK::Gui::newProjectError(destination);
    if(!problem.isEmpty())
    {
        QMessageBox::warning(this,tr("New project"),problem);
        return;
    }
    if(!confirmProjectChange())return;
    if(!application->CreateProject(file_name, "Model"))
    {
        const auto status=RDK::project_files::lastSaveStatus(*application);
        QMessageBox::critical(this,tr("New project"),status=="disk_conflict" || status=="busy"
            ? NMSDK::Gui::projectSaveError(*application) : tr("Cannot create %1.").arg(destination));
        return;
    }

    RDK::UIVisualControllerStorage::UpdateInterface();
    emit projectFileAction(ProjectFileAction::SimpleCreated);
  }
  catch(RDK::UException& e)
  {
    QMessageBox::critical(this,"Cannot create project", QString(e.what()), QMessageBox::Ok);
  }
  catch(std::exception& e)
  {
    QMessageBox::critical(this,"Cannot create project", QString(e.what()), QMessageBox::Ok);
  }
}

void UGEngineControlWidget::actionSaveConfig()
{
    emit projectFileAction(ProjectFileAction::SaveBegin);
    if(application && application->GetProjectOpenFlag() && saveCurrentProject())
        emit projectFileAction(ProjectFileAction::ConfigSaved);
}

void UGEngineControlWidget::actionCloseConfig()
{
 if(!confirmProjectChange())return;
 try
 {
  application->PauseChannel(-1);
  if(!application->CloseProject())
  {
   QMessageBox::critical(this,tr("Close project"),NMSDK::Gui::projectSaveError(*application));
   return;
  }
  RDK::UIVisualControllerStorage::UpdateInterface(true);
  AUpdateInterface();
 }
 catch(RDK::UException& e)
 {
  QMessageBox::critical(this,"Error at load project", QString(e.what()), QMessageBox::Ok);
 }
 catch(std::exception& e)
 {
  QMessageBox::critical(this,"Error at load project", QString(e.what()), QMessageBox::Ok);
 }
}

static bool singleThreadCalculationRunning(RDK::UApplication* application);

bool UGEngineControlWidget::calculationScheduled() const
{
    return m_stepsRequested || (application && singleThreadCalculationRunning(application));
}

bool UGEngineControlWidget::hasPendingEditor() const
{
    if(QApplication::activeModalWidget() || QApplication::activePopupWidget() ||
       (createConfigurationWizardWidget && createConfigurationWizardWidget->isVisible()) ||
       (projectDescriptionWindow && projectDescriptionWindow->hasUnsavedChanges()))return true;
    for(auto* dialog:findChildren<UPropertyXMLWidget*>())
        if(dialog->isVisible())return true;
    // A delegate may still be open when the browser takes focus from the
    // window. Check its viewport rather than just QApplication::focusWidget.
    for(auto* tree:findChildren<QTreeWidget*>())
        for(auto* edit:tree->viewport()->findChildren<QLineEdit*>())
            if(!edit->isHidden())return true;
    for(auto* spin:findChildren<QDoubleSpinBox*>(QStringLiteral("maxCalcSeconds")))
        if(spin->hasFocus())return true;
    return false;
}

void UGEngineControlWidget::refreshParameterEditor(int channel,const QString& component)
{
    auto* list=propertyChanger ? propertyChanger->componentsList : nullptr;
    if(list && list->getWorkChannelIndex()==channel && list->getSelectedComponentLongName()==component)
        list->reloadPropertys(true);
}

bool UGEngineControlWidget::saveProjectCopy(const QString& destination)
{
    if(!application || !application->GetProjectOpenFlag() || calculationScheduled() || hasPendingEditor())return false;
    const auto path=destination.toLocal8Bit();
    return QString::fromLocal8Bit(path)==destination && application->SaveProjectAs(path.constData());
}

static bool copyCurrentProject(UGEngineControlWidget* widget,const QString& destination)
{
    if(widget->saveProjectCopy(destination))return true;
    QMessageBox::critical(widget,QObject::tr("Copy project"),
        QObject::tr("Could not create %1. Stop calculation, finish editing and select a separate, empty, writable directory.").arg(destination));
    return false;
}

static bool switchToProjectCopy(UGEngineControlWidget* widget,RDK::UApplication* app,
                                const QString& file,bool automatic)
{
    const bool autosave=app->GetProjectConfig().ProjectAutoSaveFlag;
    if(automatic && !autosave)return true; // openProjectFromGui checks unsaved edits.
    auto text=QObject::tr("Copy created in %1. Open it now?").arg(QDir::toNativeSeparators(file));
    if(autosave)
        text+=QObject::tr("\nOpening the copy will also save the original because autosave is enabled.");
    return QMessageBox::question(widget,QObject::tr("Copy project"),text,
                                 QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes;
}

void UGEngineControlWidget::actionCopyConfig()
{
 try
 {
 QString default_path=QString::fromLocal8Bit((application->GetWorkDirectory()+"/../../Configs/").c_str());
 QDir path1(default_path);
 if(!path1.exists(default_path))
 {
  default_path=QString::fromLocal8Bit((application->GetWorkDirectory()+"/../../../Configs/").c_str());
  QDir path2(default_path);
  if(!path2.exists(default_path))
  {
   default_path=QString::fromLocal8Bit(application->GetWorkDirectory().c_str());
  }
 }

 QString res_path=QFileDialog::getExistingDirectory(this, tr("Select an empty directory for the copy"), default_path, QFileDialog::ShowDirsOnly);
 if(res_path.isEmpty())return;
 const auto file=QDir(res_path).filePath(QString::fromLocal8Bit(application->GetProjectFileName().c_str()));
 if(!copyCurrentProject(this,file))return;

 // Убеждаемся, что виджет видим и активен перед показом диалога (важно для Windows)
 if (!isVisible() || !isActiveWindow()) {
     raise();
     activateWindow();
 }

 if(switchToProjectCopy(this,application,file,false))openProjectFromGui(file);

 }
 catch(RDK::UException& e)
 {
   QMessageBox::critical(this,"Error at load project", QString(e.what()), QMessageBox::Ok);
 }
 catch(std::exception& e)
 {
   QMessageBox::critical(this,"Error at load project", QString(e.what()), QMessageBox::Ok);
 }
}

void UGEngineControlWidget::actionAutoCopyConfig()
{
  try
  {
    // Убеждаемся, что виджет видим и активен перед показом диалога (важно для Windows)
    if (!isVisible() || !isActiveWindow()) {
        raise();
        activateWindow();
    }

    if(!application->GetProjectOpenFlag())
    {
        QMessageBox::question(this, "Error", "Please open configuration for copy first!", QMessageBox::Ok);
        return;
    }

    QMessageBox::StandardButton reply = QMessageBox::question(this, "Info", "Are you sure to autocreate copy of current config?", QMessageBox::Yes|QMessageBox::No);
    if (reply != QMessageBox::Yes)
    {
        return;
    }

    std::string config_path=application->GetProjectPath();
    if(config_path.empty())
        return;

    time_t curr_time;
    time(&curr_time);

    size_t n=config_path.find_last_not_of("\\/");
    if(config_path.find_last_of("\\/") == config_path.size()-1)
        config_path.resize(n+1);

    // Возвращает время в виде понятной строки вида YYYY.MM.DD HH:MM:SS
    std::string date_time_str=RDK::get_text_time(curr_time, '.', '_');
    config_path+=std::string(" ")+date_time_str+"/";

    const auto file=QString::fromLocal8Bit((config_path+application->GetProjectFileName()).c_str());
    if(!copyCurrentProject(this,file))return;
    if(switchToProjectCopy(this,application,file,true))openProjectFromGui(file);
  }
  catch(RDK::UException& e)
  {
    QMessageBox::critical(this,"Error at auto copying project", QString(e.what()), QMessageBox::Ok);
  }
  catch(std::exception& e)
  {
    QMessageBox::critical(this,"Error at auto copying project", QString(e.what()), QMessageBox::Ok);
  }
}

void UGEngineControlWidget::actionRenameConfig()
{
  try
  {
    // Убеждаемся, что виджет видим и активен перед показом диалога (важно для Windows)
    if (!isVisible() || !isActiveWindow()) {
        raise();
        activateWindow();
    }

    if(!application->GetProjectOpenFlag())
    {
        QMessageBox::question(this, "Error", "Please open configuration for copy first!", QMessageBox::Ok);
        return;
    }


    std::string config_path=application->GetProjectPath();
    if(config_path.empty())
        return;

    size_t n=config_path.find_last_not_of("\\/");
    if(config_path.find_last_of("\\/") == config_path.size()-1)
       config_path.resize(n+1);

    std::string project_name=RDK::extract_file_name(config_path.c_str());

    std::string project_path = RDK::extract_file_path(config_path);


    bool ok;
    std::string new_name = QInputDialog::getText(this, tr("Select new configuration name"),
                                         tr("Please enter new name: "), QLineEdit::Normal,
                                         QString::fromStdString(project_name), &ok).toStdString();

    if (ok && !new_name.empty())
    {
        if(!application->RenameProject(project_path+new_name))
        {
            // Убеждаемся, что виджет видим и активен перед показом диалога (важно для Windows)
            if (!isVisible() || !isActiveWindow()) {
                raise();
                activateWindow();
            }
            QMessageBox::question(this, "Error", "Falied to rename configuration!", QMessageBox::Ok);
        }
        else
        {
            AUpdateInterface();
            addToRecentConfigs(QString::fromLocal8Bit(
                (application->GetProjectPath()+application->GetProjectFileName()).c_str()));
        }
    }
  }
  catch(RDK::UException& e)
  {
    QMessageBox::critical(this,"Error at renaming project", QString(e.what()), QMessageBox::Ok);
  }
  catch(std::exception& e)
  {
    QMessageBox::critical(this,"Error at renaming project", QString(e.what()), QMessageBox::Ok);
  }
}

void UGEngineControlWidget::actionExit()
{
  if(m_shell)
    m_shell->requestApplicationExit();
  else
    close();
}

void UGEngineControlWidget::setShellController(UGuiShellController* shell)
{
    m_shell = shell;
}

void UGEngineControlWidget::setHostChromeVisible(bool visible)
{
    if(menuBar())
        menuBar()->setVisible(visible);
    if(ui && ui->mainToolBar)
        ui->mainToolBar->setVisible(visible);
    if(breadcrumbsToolBar)
        breadcrumbsToolBar->setVisible(visible);
    if(statusBar())
        statusBar()->setVisible(visible);
    if(visible)
        ensureBreadcrumbsToolBarRow();
}

bool UGEngineControlWidget::performSessionTeardown()
{
    try
    {
        if(projectDescriptionWindow && projectDescriptionWindow->hasUnsavedChanges() &&
           !projectDescriptionWindow->close())return false;
        if(application)application->PauseChannel(-1);
        const bool open=application && application->GetProjectOpenFlag();
        // Autosave stages settings.qt together with the other project files.
        if(!open || !application->GetProjectConfig().ProjectAutoSaveFlag)writeSettings();
        if(!open || application->CloseProject())return true;
    }
    catch(const std::exception& e){qWarning() << e.what();}
    catch(...){qWarning() << "Project close failed";}
    QMessageBox::critical(this,tr("Close project"),NMSDK::Gui::projectSaveError(*application));
    return false;
}

void UGEngineControlWidget::notifyShellMenusChanged()
{
    if(m_shell)
        m_shell->notifyHostMenusChanged();
}

QToolBar* UGEngineControlWidget::primaryToolBar() const
{
    return ui ? ui->mainToolBar : nullptr;
}

QMenu* UGEngineControlWidget::windowMenu() const
{
    return ui ? ui->menuWindow : nullptr;
}

void UGEngineControlWidget::setupMaxCalcTimeToolBar()
{
    if(!ui || !ui->mainToolBar)
        return;
    auto* wa = new QWidgetAction(this);
    wa->setObjectName(QStringLiteral("maxCalcTimeAction"));
    wa->setDefaultWidget(createMaxCalcTimeWidget(ui->mainToolBar));
    // Place next to Start/Pause/Reset — before Step.
    ui->mainToolBar->insertAction(ui->actionStep, wa);
    syncMaxCalcTimeFromProject();
}

QWidget* UGEngineControlWidget::createMaxCalcTimeWidget(QWidget* parent)
{
    auto* w = new QWidget(parent);
    w->setObjectName(QStringLiteral("maxCalcTimeWidget"));
    auto* lay = new QHBoxLayout(w);
    lay->setContentsMargins(6, 0, 6, 0);
    lay->setSpacing(4);

    auto* unlimited = new QCheckBox(tr("Unlimited"), w);
    unlimited->setObjectName(QStringLiteral("maxCalcUnlimited"));
    unlimited->setToolTip(tr("No max model time limit (0)"));

    auto* spin = new QDoubleSpinBox(w);
    spin->setObjectName(QStringLiteral("maxCalcSeconds"));
    spin->setRange(0.001, 1e9);
    spin->setDecimals(3);
    spin->setSuffix(QStringLiteral(" s"));
    spin->setToolTip(tr("Max model time (seconds)"));
    spin->setMaximumWidth(110);

    lay->addWidget(unlimited);
    lay->addWidget(spin);

    connect(unlimited, &QCheckBox::toggled, this, [this, spin](bool on) {
        spin->setEnabled(!on);
        if(m_maxCalcSyncing)
            return;
        applyMaxCalcTime(on ? 0.0 : spin->value());
    });
    connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this, unlimited](double v) {
        if(m_maxCalcSyncing)
            return;
        if(unlimited->isChecked())
            return;
        applyMaxCalcTime(v);
    });

    // Track with QPointer only — do NOT connect to destroyed() to prune the list.
    // During ~UGEngineControlWidget, members are destroyed before QWidget deletes
    // children; a destroyed lambda calling removeAll() would UAF → SIGSEGV on exit.
    m_maxCalcTimeWidgets.append(w);
    return w;
}

void UGEngineControlWidget::syncMaxCalcTimeFromProject()
{
    if(!application)
        return;

    double seconds = 0.0;
    if(application->GetProjectOpenFlag())
    {
        const int ch = Core_GetSelectedChannelIndex();
        const RDK::TProjectConfig& cfg = application->GetProjectConfig();
        if(ch >= 0 && ch < static_cast<int>(cfg.ChannelsConfig.size()))
            seconds = cfg.ChannelsConfig[ch].MaxCalculationModelTime;
        if(auto env = RDK::GetEnvironmentLock(ch))
            seconds = env->GetMaxCalcTime();
    }

    m_maxCalcSyncing = true;
    for(auto it = m_maxCalcTimeWidgets.begin(); it != m_maxCalcTimeWidgets.end(); )
    {
        if(!*it)
        {
            it = m_maxCalcTimeWidgets.erase(it);
            continue;
        }
        QWidget* wp = *it;
        auto* unlimited = wp->findChild<QCheckBox*>(QStringLiteral("maxCalcUnlimited"));
        auto* spin = wp->findChild<QDoubleSpinBox*>(QStringLiteral("maxCalcSeconds"));
        if(!unlimited || !spin)
        {
            ++it;
            continue;
        }
        const bool isUnlimited = (seconds <= 0.0);
        unlimited->setChecked(isUnlimited);
        spin->setEnabled(!isUnlimited);
        if(!isUnlimited)
            spin->setValue(seconds);
        ++it;
    }
    m_maxCalcSyncing = false;
}

void UGEngineControlWidget::applyMaxCalcTime(double seconds)
{
    if(!application || !application->GetProjectOpenFlag())
        return;
    if(seconds < 0.0)
        seconds = 0.0;

    const int ch = Core_GetSelectedChannelIndex();
    RDK::TProjectConfig cfg = application->GetProjectConfig();
    if(ch < 0 || ch >= static_cast<int>(cfg.ChannelsConfig.size()))
        return;

    if(cfg.ChannelsConfig[ch].MaxCalculationModelTime == seconds)
    {
        if(auto env = RDK::GetEnvironmentLock(ch))
            env->SetMaxCalcTime(seconds);
        syncMaxCalcTimeFromProject();
        return;
    }

    const auto previous=cfg;
    cfg.ChannelsConfig[ch].MaxCalculationModelTime = seconds;
    if(!application->SetProjectConfig(cfg) || !application->SaveProjectConfig())
    {
        application->SetProjectConfig(previous);
        syncMaxCalcTimeFromProject();
        statusBar()->showMessage(NMSDK::Gui::projectSaveError(*application),15000);
        return;
    }
    if(auto env = RDK::GetEnvironmentLock(ch))
        env->SetMaxCalcTime(seconds);
    syncMaxCalcTimeFromProject();
}

void UGEngineControlWidget::actionConfigOptions()
{
 if(projectDescriptionWindow && projectDescriptionWindow->hasUnsavedChanges() &&
    !projectDescriptionWindow->close())return;
 createConfigurationWizardWidget->setWindowModality(Qt::WindowModal);
 createConfigurationWizardWidget->beginEditing();
 UGuiWindowActivation::raiseAndActivateWidget(createConfigurationWizardWidget);
}

void UGEngineControlWidget::updateCopyConfigFolderPathAction()
{
    if(!ui || !ui->actionCopyConfigFolderPath)
        return;
    const bool enabled = application && application->GetProjectOpenFlag()
        && !application->GetProjectPath().empty();
    ui->actionCopyConfigFolderPath->setEnabled(enabled);
}

void UGEngineControlWidget::actionCopyConfigFolderPath()
{
    if(!application || !application->GetProjectOpenFlag())
        return;
    const QString path = QDir::toNativeSeparators(
        QString::fromLocal8Bit(application->GetProjectPath().c_str()));
    if(path.isEmpty())
        return;
    QApplication::clipboard()->setText(path);
}

void UGEngineControlWidget::actionCreateSaveMockLibs()
{
 if(application)
  application->CreateSaveMockLibs();
}

void UGEngineControlWidget::updateShemeClassesList()
{
 if(modernDiagram)
 {
  modernDiagram->updateScheme(true);
  modernDiagram->updateClassesList();
 }
 int build_mode = application->GetStorageBuildMode();
 ui->menuChooseBuildStorageMode->setTitle("Choose Build Storage Mode [" + QString::number(build_mode) +"]");
}

void UGEngineControlWidget::actionBuildMode1()
{
 if(application)
 {
  application->SetStorageBuildMode(1);
  updateShemeClassesList();
 }
}

void UGEngineControlWidget::actionBuildMode2()
{
 if(application)
 {
  application->SetStorageBuildMode(2);
  updateShemeClassesList();
 }
}

void UGEngineControlWidget:: actionBuildMode3()
{
 if(application)
 {
  application->SetStorageBuildMode(3);
  updateShemeClassesList();
 }
}


// calculate menu actions

void UGEngineControlWidget::actionReloadParameters()
{
    application->ReloadParameters();
}
//int ts; // костыль
void UGEngineControlWidget::actionStart()
{
  try
  {
    startChannel(-1);
    //ts = startTimer(150); // костыль
//    ui->statusBar->showMessage("Calculation in progress");
  }
  catch(RDK::UException& e)
  {
    QMessageBox::critical(this,"UError at start calculation", QString(e.what()), QMessageBox::Ok);
  }
  catch(std::exception& e)
  {
    QMessageBox::critical(this,"Error at start calculation", QString(e.what()), QMessageBox::Ok);
  }
}

void UGEngineControlWidget::actionPause()
{
    pauseChannel(-1);
    //killTimer(ts); // костыль
//    ui->statusBar->showMessage("Calculation at pause");
}

void UGEngineControlWidget::actionReset()
{
    resetChannel(-1);
//    ui->statusBar->showMessage("Calculation reseted", 5000);
}

void UGEngineControlWidget::actionStep()
{
  calcOneStepChannel(-1);
}

static bool singleThreadCalculationRunning(RDK::UApplication* application)
{
    // The single-thread engine is scheduled by Qt's timer, not a channel worker.
    return application->GetEngineControl()->GetThreadMode() == 0
        && UVisualControllerWidget::CalculationModeFlag.Get();
}

void UGEngineControlWidget::actionRunNSteps()
{
    if (!application->GetProjectOpenFlag() || m_stepsRequested)
        return;
    if (singleThreadCalculationRunning(application))
    {
        statusBar()->showMessage(tr("Pause calculation before running steps."), 8000);
        return;
    }
    for (int channel = 0; channel < application->GetNumChannels(); ++channel)
    {
        const auto state = application->CheckCalcState(channel);
        if (state == RDK::UEngineControl::csRunning || state == RDK::UEngineControl::csHanging)
        {
            statusBar()->showMessage(tr("Pause calculation before running steps."), 8000);
            return;
        }
    }
    bool accepted = false;
    const QString text = QInputDialog::getText(this, tr("Run several steps"),
        tr("Enter steps number: "), QLineEdit::Normal, QString(), &accepted);
    if (!accepted || !application->GetProjectOpenFlag())
        return;
    bool numeric = false;
    const unsigned count = text.toUInt(&numeric);
    if (!numeric || count == 0)
    {
        statusBar()->showMessage(tr("Enter a positive integer number of steps."), 8000);
        return;
    }
    m_stepsRequested = count;
    m_stepsExecuted = 0;
    const quint64 generation = ++m_stepBatchGeneration;
    QTimer::singleShot(0, this, [this, generation]() { runStepBatch(generation); });
}

void UGEngineControlWidget::runStepBatch(quint64 generation)
{
    if (generation != m_stepBatchGeneration || !m_stepsRequested)
        return;
    if (!application->GetProjectOpenFlag() || singleThreadCalculationRunning(application))
    {
        cancelStepBatch();
        return;
    }

    QElapsedTimer budget;
    budget.start();
    using StepResult = RDK::UEngineControl::ModelStepResult;
    StepResult result = StepResult::Unavailable;
    try
    {
        do
        {
            result = application->GetEngineControl()->StepModelChannels(-1);
            if (generation != m_stepBatchGeneration)
                return;
            if (result != StepResult::Advanced)
                break;
            ++m_stepsExecuted;
        } while (m_stepsExecuted < m_stepsRequested && budget.elapsed() < 8);
    }
    catch (const std::exception& error)
    {
        cancelStepBatch();
        statusBar()->showMessage(tr("Step run failed: %1").arg(QString::fromLocal8Bit(error.what())), 15000);
        return;
    }
    if (result != StepResult::Advanced)
    {
        m_stepsRequested = 0;
        RDK::UIVisualControllerStorage::UpdateInterface(true);
        const QString message = result == StepResult::TimeLimitReached
            ? tr("Step run stopped at the model time limit after %1 steps.")
            : tr("Step run stopped after %1 steps. No channel advanced.");
        statusBar()->showMessage(message.arg(m_stepsExecuted), 8000);
        return;
    }
    if (m_stepsExecuted == m_stepsRequested)
    {
        m_stepsRequested = 0;
        RDK::UIVisualControllerStorage::UpdateInterface(true);
        statusBar()->showMessage(tr("Step run finished: %1 model steps.").arg(m_stepsExecuted), 8000);
        return;
    }
    statusBar()->showMessage(tr("Step run: %1 of %2. Use Pause to stop.").arg(m_stepsExecuted).arg(m_stepsRequested));
    QTimer::singleShot(0, this, [this, generation]() { runStepBatch(generation); });
}

void UGEngineControlWidget::cancelStepBatch()
{
    if (!m_stepsRequested)
        return;
    ++m_stepBatchGeneration;
    m_stepsRequested = 0;
    RDK::UIVisualControllerStorage::UpdateInterface(true);
    statusBar()->showMessage(tr("Step run stopped after %1 model steps.").arg(m_stepsExecuted), 8000);
}

// window menu action

void UGEngineControlWidget::actionImages()
{
    if(!imagesWindow)
    {
        imagesWindow = new QMainWindow(this);
        imagesWindow->setCentralWidget(images);
    }
    imagesWindow->resize(images->size());
    images->show();
    imagesWindow->showNormal();
    UGuiWindowActivation::raiseAndActivateWidget(imagesWindow);
}

void UGEngineControlWidget::actionNewImages()
{
 addImagesWidged();
}

void UGEngineControlWidget::actionComponentsControl()
{
    UGuiWindowActivation::raiseAndActivateDock(ui->dockWidgetComponentsList);
}

void UGEngineControlWidget::actionChannelsControl()
{
  UGuiWindowActivation::raiseAndActivateDock(ui->dockWidgetChannels);
}

void UGEngineControlWidget::actionLogger()
{
  // Menu checkbox / toggle: hide if already visible, otherwise open on shell host.
  if(ui->dockWidgetLoger->isVisible())
  {
    ui->dockWidgetLoger->hide();
    ui->actionLogger->setChecked(false);
    syncStripLoggerExpanded();
    return;
  }

  QMainWindow* hostWin = loggerDockHost();
  const bool preferFloating = (hostWin == static_cast<QMainWindow*>(this));
  rehomeLoggerDock(hostWin, preferFloating);
  UGuiWindowActivation::raiseAndActivateDock(ui->dockWidgetLoger);
  ui->actionLogger->setChecked(true);
  syncStripLoggerExpanded();
}

QMainWindow* UGEngineControlWidget::loggerDockHost() const
{
    if(m_shell && m_shell->preset() == GuiShellPreset::ControlBar)
    {
        if(UEngineControlStripWidget* strip = m_shell->strip())
            return strip;
    }
    return const_cast<UGEngineControlWidget*>(this);
}

void UGEngineControlWidget::rehomeLoggerDock(QMainWindow* target, bool floating)
{
    QDockWidget* dock = ui ? ui->dockWidgetLoger : nullptr;
    if(!dock || !target)
        return;

    QMainWindow* currentHost = qobject_cast<QMainWindow*>(dock->parentWidget());
    // When floating, parent may still be the previous main window.
    if(!currentHost)
        currentHost = this;

    if(currentHost != target)
    {
        const bool wasVisible = dock->isVisible();
        currentHost->removeDockWidget(dock);
        target->addDockWidget(Qt::BottomDockWidgetArea, dock);
        if(wasVisible)
            dock->show();
    }
    else if(!target->dockWidgetArea(dock))
    {
        target->addDockWidget(Qt::BottomDockWidgetArea, dock);
    }

    dock->setFloating(floating);
    if(!floating)
        target->addDockWidget(Qt::BottomDockWidgetArea, dock);

    syncStripLoggerExpanded();
}

void UGEngineControlWidget::syncStripLoggerExpanded()
{
    if(!m_shell)
        return;
    UEngineControlStripWidget* strip = m_shell->strip();
    if(!strip)
        return;

    QDockWidget* dock = ui ? ui->dockWidgetLoger : nullptr;
    const bool onStrip = dock && (dock->parentWidget() == strip ||
                                  strip->dockWidgetArea(dock) != Qt::NoDockWidgetArea);
    const bool expanded = onStrip && dock && dock->isVisible() && !dock->isFloating();
    strip->setLoggerDockExpanded(expanded);
}

void UGEngineControlWidget::ensureLoggerForShellPreset()
{
    QDockWidget* dock = ui ? ui->dockWidgetLoger : nullptr;
    if(!dock)
        return;

    QMainWindow* hostWin = loggerDockHost();
    if(hostWin != static_cast<QMainWindow*>(this))
    {
        // Control Bar: logger opens docked into the strip by default.
        rehomeLoggerDock(hostWin, false);
        dock->show();
        dock->raise();
        ui->actionLogger->setChecked(true);
    }
    else
    {
        // Studio: if dock lived on strip, bring it back as floating; keep visibility.
        const bool wasVisible = dock->isVisible();
        rehomeLoggerDock(this, true);
        if(wasVisible)
        {
            dock->show();
            dock->raise();
            ui->actionLogger->setChecked(true);
        }
        else
        {
            dock->hide();
            ui->actionLogger->setChecked(false);
        }
    }
    syncStripLoggerExpanded();
}

void UGEngineControlWidget::actionTestCreator()
{
  execDialogUVisualControllWidget(createTestWidget);
}

void UGEngineControlWidget::actionWatchWindow()
{
    if (!watchWindow)
    {
        watchWindow = new UWatch(this, application);
        UContextHelp::assign("watch-window.html#tabs", {watchWindow});
        watchWindow->setWindowTitle(tr("Watch window"));
    }
    watchWindow->setWindowState(watchWindow->windowState() & ~Qt::WindowMinimized);
    watchWindow->show();
    watchWindow->scheduleScreenFit();
    watchWindow->raise();
    watchWindow->activateWindow();
}

void UGEngineControlWidget::actionProjectDescription()
{
    if(projectDescriptionWindow != NULL)
    {
        // Устанавливаем размер окна равным размеру главного окна
        projectDescriptionWindow->resize(this->size());
        projectDescriptionWindow->setWindowState(projectDescriptionWindow->windowState() & ~Qt::WindowMaximized);
        projectDescriptionWindow->showNormal();
        UGuiWindowActivation::raiseAndActivateWidget(projectDescriptionWindow);
        // Обновляем содержимое при показе окна (на случай, если проект был открыт после создания окна)
        if(application && application->GetProjectOpenFlag())
        {
            projectDescriptionWindow->AUpdateInterface();
        }
    }
    else
    {
        projectDescriptionWindow = new UProjectDescriptionWindow(this, application);
        projectDescriptionWindow->setWindowTitle("Project Description");

        // Устанавливаем размер окна равным размеру главного окна
        projectDescriptionWindow->resize(this->size());
        projectDescriptionWindow->setWindowState(Qt::WindowNoState);
        UGuiWindowActivation::raiseAndActivateWidget(projectDescriptionWindow);
    }
}

void UGEngineControlWidget::actionProfiling()
{
    UGuiWindowActivation::raiseAndActivateDock(ui->dockWidgetProfiling);
}

void UGEngineControlWidget::actionTcpServer()
{
    if(!tcpServerControlWindow )
    {
        tcpServerControlWindow = new QMainWindow(this);
        tcpServerControlWindow->setWindowTitle("TcpServerControl");
        tcpServerControlWindow->setCentralWidget(tcpServerControlWidget);
    }

    tcpServerControlWindow->resize(tcpServerControlWidget->size());
    tcpServerControlWidget->show();
    tcpServerControlWindow->showNormal();
    UGuiWindowActivation::raiseAndActivateWidget(tcpServerControlWindow);
}

void UGEngineControlWidget::actionFtpTest()
{
    UGuiWindowActivation::raiseAndActivateWidget(curlFtpClientTestWidget);
}

void UGEngineControlWidget::actionClDesc()
{
    /*
    if(clDescWindow != NULL)
        clDescWindow->show();
    else
    {
        clDescWindow = new UClDescEditor();
        clDescWindow->setWindowTitle("Classes Description Editor");
        clDescWindow->show();
    }
    */
    if(!clDescWindow)
    {
        clDescWindow = new QMainWindow(this);
        clDescWindow->setCentralWidget(clDesc);
        clDescWindow->setWindowTitle("Classes Description Editor");
    }
    clDescWindow->resize(clDesc->size());
    clDesc->show();
    clDescWindow->showNormal();
    UGuiWindowActivation::raiseAndActivateWidget(clDescWindow);
}

void UGEngineControlWidget::actionNewWatches()
{
    addWatchesWidged();
}

#ifndef RDK_DISABLE_EXT_GUI
void UGEngineControllWidget::actionVASimpleSettings()
{
    if(videoAnalyticsSimpleWidget)
    {
        videoAnalyticsSimpleWidget->show();
    }
}
#endif

void UGEngineControlWidget::startChannel(int chanelIndex)
{
    cancelStepBatch();
    if(!application->GetProjectOpenFlag())
        return;

    application->StartChannel(chanelIndex);
}

void UGEngineControlWidget::pauseChannel(int chanelIndex)
{
    cancelStepBatch();
    if(!application->GetProjectOpenFlag())
        return;

    application->PauseChannel(chanelIndex);
}

void UGEngineControlWidget::resetChannel(int chanelIndex)
{
    cancelStepBatch();
    if(!application->GetProjectOpenFlag())
        return;

    application->ResetChannel(chanelIndex);
}

void UGEngineControlWidget::calcOneStepChannel(int chanelIndex)
{
    cancelStepBatch();
    if(!application->GetProjectOpenFlag())
        return;
    if (singleThreadCalculationRunning(application))
    {
        statusBar()->showMessage(tr("Pause calculation before running steps."), 8000);
        return;
    }

    const auto result = application->GetEngineControl()->StepModelChannels(chanelIndex);
    RDK::UIVisualControllerStorage::UpdateInterface(true);
    if (result == RDK::UEngineControl::ModelStepResult::TimeLimitReached)
        statusBar()->showMessage(tr("Model time limit reached."), 8000);
    else if (result == RDK::UEngineControl::ModelStepResult::Unavailable)
        statusBar()->showMessage(tr("No idle channel advanced."), 8000);
}

/// Добавляет новый виджет в imagesVector
void UGEngineControlWidget::addImagesWidged()
{
    int index = 1;
    if(!imagesVector.empty())
        index = imagesVector.back()->accessibleName().replace("Images_","").toInt()+1;

    //создаем каждую новый виджет с именем Images + номер
    imagesVector.push_back(new UImagesWidget(this));
    UContextHelp::assign("images-widget.html#source", {imagesVector.back()});
    imagesVector.back()->setAccessibleName(QString("Images_")+RDK::sntoa(index).c_str());
    imagesVector.back()->setWindowTitle(QString("Images_")+RDK::sntoa(index).c_str());

    QMdiSubWindow *imagesSbWindow = new QMdiSubWindow(ui->mdiArea, Qt::SubWindow);
    imagesSbWindow->setWidget(imagesVector.back());
    imagesSbWindow->setAttribute(Qt::WA_DeleteOnClose);
    imagesSbWindow->showMaximized();
    UGuiWindowActivation::raiseAndActivateMdiSubWindow(ui->mdiArea, imagesSbWindow);

    // когда закрывается вкладка Watches, необходиом грамотно очистить вектор
    connect(imagesSbWindow, SIGNAL(destroyed(QObject*)), this, SLOT(delImagesWidgetSlot(QObject*)) );
}

void UGEngineControlWidget::delImagesWidgetSlot(QObject* obj)
{
    // Виджет Watches уже удален на данный момент
    // он не виден в отличие от других, необходиом его вычислить и удалить из массива
    int index = -1;
    for(size_t i=0;i<imagesVector.size(); i++)
    {
        if(!imagesVector[i]->isVisible())
        {
            index = int(i);
            break;
        }
    }
    delImagesWidged(size_t(index));
}

/// Удаляет виджет из imagesVector по имени
void UGEngineControlWidget::delImagesWidged(size_t index)
{
 if(index>=imagesVector.size())
     return;

 delete imagesVector[index];
 imagesVector.erase(imagesVector.begin()+int(index));
}


/// Добавляет новый виджет отображения графиков
void UGEngineControlWidget::addWatchesWidged()
{
    int index = 1;
    if(!watchesVector.empty())
        index = watchesVector.back()->accessibleName().replace("Watches_","").toInt()+1;

    //создаем каждую новый виджет с именем Watches + номер
    watchesVector.push_back(new UWatchTab(this, application));
    UContextHelp::assign("watch-window.html#layout", {watchesVector.back()});
    watchesVector.back()->setAccessibleName(QString("Watches_")+RDK::sntoa(index).c_str());
    watchesVector.back()->setWindowTitle(QString("Watches_")+RDK::sntoa(index).c_str());

    QMdiSubWindow *imagesSbWindow = new QMdiSubWindow(ui->mdiArea, Qt::SubWindow);
    imagesSbWindow->setWidget(watchesVector.back());
    imagesSbWindow->setAttribute(Qt::WA_DeleteOnClose);
    imagesSbWindow->showMaximized();
    UGuiWindowActivation::raiseAndActivateMdiSubWindow(ui->mdiArea, imagesSbWindow);

    // когда закрывается вкладка Watches, необходиом грамотно очистить вектор
    connect(imagesSbWindow, SIGNAL(destroyed(QObject*)), this, SLOT(delWatchesWidgetSlot(QObject*)) );
}

void UGEngineControlWidget::delWatchesWidgetSlot(QObject* obj)
{
    // Виджет Watches уже удален на данный момент
    // он не виден в отличие от других, необходиом его вычислить и удалить из массива
    int index = -1;
    for(size_t i=0;i<watchesVector.size(); i++)
    {
        if(!watchesVector[i]->isVisible())
        {
            index = int(i);
            break;
        }
    }
    delWatchesWidged(size_t(index));
}

/// Удаляет виджет отображения графиков
void UGEngineControlWidget::delWatchesWidged(size_t index)
{
    if(index>=watchesVector.size())
        return;

    delete watchesVector[index];
    watchesVector.erase(watchesVector.begin()+int(index));
}


void UGEngineControlWidget::execDialogUVisualControllWidget(UVisualControllerWidget *widget)
{
    QWidget *widgetOldParent = widget->parentWidget();

    QDialog dialogWindow(this);
    QHBoxLayout *lay = new QHBoxLayout(&dialogWindow);
    NMSDK_QT_LAYOUT_SET_MARGIN(lay, 0);
    lay->addWidget(widget);
    dialogWindow.resize(widget->size());
    dialogWindow.setLayout(lay);
    dialogWindow.setWindowTitle(widget->accessibleName());
    connect(&dialogWindow, SIGNAL(rejected()), widget, SLOT(unInit()));
    connect(widget, SIGNAL(closeWindow()), &dialogWindow, SLOT(reject()));
    widget->show();
    dialogWindow.exec();
    widget->hide();
    widget->setParent(widgetOldParent);
}

void UGEngineControlWidget::ensureBreadcrumbsToolBarRow()
{
    if(!breadcrumbsToolBar)
        return;

    // Detach then re-add on a fresh row under whatever is already in TopToolBarArea
    // (typically mainToolBar). Survives QMainWindow::restoreState merging toolbars.
    removeToolBar(breadcrumbsToolBar);
    addToolBarBreak(Qt::TopToolBarArea);
    addToolBar(Qt::TopToolBarArea, breadcrumbsToolBar);
    breadcrumbsToolBar->setMovable(false);
    breadcrumbsToolBar->setFloatable(false);
    breadcrumbsToolBar->show();
}

void UGEngineControlWidget::writeSettings()
{
    if(!application) return;

    if(!RDK::project_files::SettingsOutput::copying())
    {
        auto user=NMSDK::Gui::preferences();
        user.setValue("Ui/v1/Windows/Designer/geometry",saveGeometry());
        user.setValue("Ui/v1/Windows/Designer/state",saveState());
        if(!application->GetProjectOpenFlag())return;
        const auto path=QString::fromLocal8Bit(application->GetProjectPath().c_str())+"settings.qt";
        user.beginGroup(NMSDK::Gui::projectUiKey(path));
        if(watchWindow)user.setValue("WatchGeometry",watchWindow->saveGeometry());
        if(imagesWindow)
        {
            user.setValue("ImagesGeometry", imagesWindow->saveGeometry());
            user.setValue("ImagesState", imagesWindow->saveState());
        }
        writeComponentGuiSettings(user);
        if(propertyChanger)propertyChanger->ASaveParameters();
    }
    // Closing without autosave writes personal preferences only. The flags
    // below are read from the project or environment and are not user edits.
    if(!RDK::project_files::SettingsOutput::active)return;
    RDK::writeProjectSettings(application,[&](QSettings& projectSettings) {
        projectSettings.beginGroup(accessibleName());
        projectSettings.setValue("EnableComponentSpecialFormsQt", m_componentSpecialFormsEnabled);
        projectSettings.setValue("EnableComponentSpecialFormsQt.MotionControl", m_componentSpecialFormsMotionControlEnabled);
        projectSettings.setValue("EnableComponentSpecialFormsQt.PulseLib", m_componentSpecialFormsPulseLibEnabled);
        projectSettings.setValue("EnableComponentSpecialFormsQt.BasicLib", m_componentSpecialFormsBasicLibEnabled);
        projectSettings.setValue("EnableComponentSpecialFormsQt.CvBasicLib", m_componentSpecialFormsCvBasicLibEnabled);
        projectSettings.setValue("EnableComponentSpecialFormsQt.HardwareLib", m_componentSpecialFormsHardwareLibEnabled);
        projectSettings.endGroup();
    });
}

void UGEngineControlWidget::readSettings()
{
    if(!application) return;

    QSettings projectSettings(QString::fromLocal8Bit(
                         application->GetProjectPath().c_str())+"settings.qt",
                       QSettings::IniFormat);
    projectSettings.beginGroup(accessibleName());

    auto user=NMSDK::Gui::preferences();
    const bool legacy=!user.value("Ui/v1/IgnoreLegacy").toBool();
    auto saved=[&](QString key){
        return user.value("Ui/v1/Windows/Designer/"+key,legacy?projectSettings.value(key):QVariant()).toByteArray();
    };
    if(!saved("geometry").isEmpty())restoreGeometry(saved("geometry"));
    if(!saved("state").isEmpty())restoreState(saved("state"));
    if(isVisible())NMSDK::Gui::UiDensityController::fit(this);
    // restoreState may put breadcrumbs back on the mainToolBar row — force own row
    ensureBreadcrumbsToolBarRow();
    // The constructor hides the log for a new profile. Keep the saved visibility on restore.
    if(ui && ui->dockWidgetLoger && ui->actionLogger) {
        const QSignalBlocker blocker(ui->actionLogger);
        ui->actionLogger->setChecked(!ui->dockWidgetLoger->isHidden());
    }

    if(!user.contains("Startup/Theme") && legacy && projectSettings.contains("theme")) {
        switchToTheme(projectSettings.value("theme").toString());
        user.setValue("Startup/Theme",UStyleManager::instance()->getThemeName());
    }
    updateThemeMenuState();
    // Feature flags: component special forms
    // Priority: environment variable > settings value > default(true)
    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    auto parseEnabled = [](const QString& value) -> bool
    {
        const QString normalized = value.trimmed().toLower();
        return (normalized == "1" || normalized == "true" || normalized == "yes" || normalized == "on");
    };
    auto readFlag = [&](const char* envName, const char* settingsName, bool defaultValue) -> bool
    {
        if(env.contains(envName))
            return parseEnabled(env.value(envName));
        return projectSettings.value(settingsName, defaultValue).toBool();
    };
    m_componentSpecialFormsEnabled =
        readFlag("NMSDK_ENABLE_COMPONENT_SPECIAL_FORMS_QT", "EnableComponentSpecialFormsQt", true);
    m_componentSpecialFormsMotionControlEnabled =
        readFlag("NMSDK_ENABLE_COMPONENT_SPECIAL_FORMS_QT_MOTIONCONTROL", "EnableComponentSpecialFormsQt.MotionControl", true);
    m_componentSpecialFormsPulseLibEnabled =
        readFlag("NMSDK_ENABLE_COMPONENT_SPECIAL_FORMS_QT_PULSELIB", "EnableComponentSpecialFormsQt.PulseLib", true);
    m_componentSpecialFormsBasicLibEnabled =
        readFlag("NMSDK_ENABLE_COMPONENT_SPECIAL_FORMS_QT_BASICLIB", "EnableComponentSpecialFormsQt.BasicLib", true);
    m_componentSpecialFormsCvBasicLibEnabled =
        readFlag("NMSDK_ENABLE_COMPONENT_SPECIAL_FORMS_QT_CVBASICLIB", "EnableComponentSpecialFormsQt.CvBasicLib", true);
    m_componentSpecialFormsHardwareLibEnabled =
        readFlag("NMSDK_ENABLE_COMPONENT_SPECIAL_FORMS_QT_HARDWARELIB", "EnableComponentSpecialFormsQt.HardwareLib", true);

    if(m_componentSpecialFormsEnabled)
    {
        UComponentGuiRegistrationOptions options;
        options.enableMotionControl = m_componentSpecialFormsMotionControlEnabled;
        options.enablePulseLib = m_componentSpecialFormsPulseLibEnabled;
        options.enableBasicLib = m_componentSpecialFormsBasicLibEnabled;
        options.enableCvBasicLib = m_componentSpecialFormsCvBasicLibEnabled;
        options.enableHardwareLib = m_componentSpecialFormsHardwareLibEnabled;
        RegisterComponentGuiForms(application, options);
    }

    if(!imagesWindow)
    {
        imagesWindow = new QMainWindow(this);
        imagesWindow->setCentralWidget(images);
    }
    imagesWindow->resize(images->size());
    user.beginGroup(NMSDK::Gui::projectUiKey(projectSettings.fileName()));
    auto& layout=legacy && user.childKeys().isEmpty() && user.childGroups().isEmpty()?projectSettings:user;
    if(watchWindow && user.contains("WatchGeometry"))watchWindow->restoreGeometry(user.value("WatchGeometry").toByteArray());
    imagesWindow->restoreGeometry(layout.value("ImagesGeometry").toByteArray());
    imagesWindow->restoreState(layout.value("ImagesState").toByteArray());
    readComponentGuiSettings(layout);

    if(propertyChanger)
        propertyChanger->ALoadParameters();

    projectSettings.endGroup();
}

void UGEngineControlWidget::on_mdiArea_destroyed(QObject *arg1)
{
 /*
 for(size_t i=0;i<imagesVector.size();i++)
 {
  if(imagesVector[i].SubWindow == arg1)
  {
   delImagesWidged(i);
   break;
  }
 }*/
}

void UGEngineControlWidget::showChannelsWidget (void)
{
    channels->show();
}

void UGEngineControlWidget::keyPressEvent(QKeyEvent *event)
{
    if(event->key() == Qt::Key_F1 && event->modifiers() == Qt::NoModifier && !event->isAutoRepeat())
    {
        openHelpWindow();
        event->accept();
        return;
    }
    UVisualControllerMainWidget::keyPressEvent(event);
}

void UGEngineControlWidget::showCustomWidgetById(const QString& id)
{
    createOrActivateCustomWidget(id);
}

static QMenu* ensureTopLevelMenu(QMenuBar* menuBar, const QString& title,
                                 const QString& insertBeforeTitle)
{
    for(QAction* action : menuBar->actions())
    {
        QMenu* menu = action->menu();
        if(menu && menu->title() == title)
            return menu;
    }

    QMenu* menu = new QMenu(title, menuBar);
    if(insertBeforeTitle.isEmpty())
    {
        menuBar->addMenu(menu);
        return menu;
    }

    QAction* before = nullptr;
    for(QAction* action : menuBar->actions())
    {
        QMenu* existing = action->menu();
        if(existing && existing->title() == insertBeforeTitle)
        {
            before = action;
            break;
        }
    }
    if(before)
        menuBar->insertMenu(before, menu);
    else
        menuBar->addMenu(menu);
    return menu;
}

static QMenu* menuForPath(QMenuBar* menuBar, const QString& menuPath,
                          const QString& insertBeforeTitle = QString())
{
    if(!menuBar || menuPath.isEmpty())
        return nullptr;
    QStringList parts = menuPath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if(parts.isEmpty())
        return nullptr;

    QMenu* currentMenu = nullptr;
    const QString first = parts.first();
    for(QAction* action : menuBar->actions())
    {
        QMenu* menu = action->menu();
        if(menu && menu->title() == first)
        {
            currentMenu = menu;
            break;
        }
    }
    // AI Assistant (and other dynamic top-level menus) append after Help by default.
    if(!currentMenu)
        currentMenu = ensureTopLevelMenu(menuBar, first, insertBeforeTitle);

    for(int i = 1; i < parts.size(); ++i)
    {
        const QString& segment = parts[i];
        QMenu* nextMenu = nullptr;
        for(QAction* action : currentMenu->actions())
        {
            QMenu* submenu = action->menu();
            if(submenu && submenu->title() == segment)
            {
                nextMenu = submenu;
                break;
            }
        }
        if(!nextMenu)
            nextMenu = currentMenu->addMenu(segment);
        currentMenu = nextMenu;
    }
    return currentMenu;
}

void UGEngineControlWidget::appendMenuAction(const QString& menuPath, QAction* action)
{
    if(!action || !ui || !ui->menuBar)
        return;
    QMenu* menu = menuForPath(ui->menuBar, menuPath);
    if(menu)
        menu->addAction(action);
    notifyShellMenusChanged();
}

void UGEngineControlWidget::appendMenuSeparator(const QString& menuPath)
{
    if(!ui || !ui->menuBar)
        return;
    QMenu* menu = menuForPath(ui->menuBar, menuPath);
    if(menu)
        menu->addSeparator();
    notifyShellMenusChanged();
}

void UGEngineControlWidget::registerCustomWidget(const UCustomWidgetDescriptor &descriptor)
{
    if (descriptor.id.isEmpty() || !descriptor.factory)
        return;

    // Сохраняем дескриптор
    customWidgets.push_back(descriptor);

    // Создаём QAction в меню по menuPath
    if (ui && ui->menuBar && !descriptor.menuPath.isEmpty())
    {
        QMenu* currentMenu = menuForPath(ui->menuBar, descriptor.menuPath);
        if(currentMenu)
        {
            QAction *action = currentMenu->addAction(descriptor.title);
            UContextHelp::assign("designer.html#hosts", {action});
            if (!descriptor.shortcut.isEmpty())
            {
                action->setShortcut(descriptor.shortcut);
            }
            action->setData(descriptor.id);
            QObject::connect(action, &QAction::triggered,
                             this, &UGEngineControlWidget::handleCustomWidgetActionTriggered);
        }
    }
    notifyShellMenusChanged();
}

void UGEngineControlWidget::handleCustomWidgetActionTriggered()
{
    QAction *action = qobject_cast<QAction *>(sender());
    if (!action)
        return;
    const QString id = action->data().toString();
    if (id.isEmpty())
        return;
    createOrActivateCustomWidget(id);
}

void UGEngineControlWidget::createOrActivateCustomWidget(const QString &id)
{
    // Находим дескриптор
    const UCustomWidgetDescriptor *found = nullptr;
    for (const auto &desc : customWidgets)
    {
        if (desc.id == id)
        {
            found = &desc;
            break;
        }
    }
    if (!found || !application)
        return;

    auto &instances = customWidgetInstances[id];

    // Если singleInstance и уже есть живой экземпляр — просто активируем его
    if (found->singleInstance)
    {
        for (auto &ptr : instances)
        {
            if (!ptr.isNull())
            {
                QWidget *w = ptr.data();
                if(auto* sub = qobject_cast<QMdiSubWindow*>(w->parentWidget()))
                    UGuiWindowActivation::raiseAndActivateMdiSubWindow(ui ? ui->mdiArea : nullptr, sub);
                else if(auto* dock = qobject_cast<QDockWidget*>(w->parentWidget()))
                    UGuiWindowActivation::raiseAndActivateDock(dock);
                else
                    UGuiWindowActivation::raiseAndActivateWidget(w);
                return;
            }
        }
    }

    // Создаём новый виджет через фабрику
    UVisualControllerWidget *widget = found->factory(application);
    if (!widget)
        return;

    widget->setParent(this);

    if (found->placement == UCustomWidgetPlacement::Dock)
    {
        auto *dock = new QDockWidget(found->title, this);
        dock->setWidget(widget);
        dock->setFeatures(QDockWidget::DockWidgetMovable |
                          QDockWidget::DockWidgetFloatable |
                          QDockWidget::DockWidgetClosable);
        installComponentGuiFloatingChrome(dock);
        addDockWidget(found->defaultDockArea, dock);
        UGuiWindowActivation::raiseAndActivateDock(dock);
    }
    else
    {
        if (ui && ui->mdiArea)
        {
            QMdiSubWindow *sub = new QMdiSubWindow(ui->mdiArea, Qt::SubWindow);
            sub->setWidget(widget);
            sub->setAttribute(Qt::WA_DeleteOnClose);
            ui->mdiArea->addSubWindow(sub);
            sub->showMaximized();
            UGuiWindowActivation::raiseAndActivateMdiSubWindow(ui->mdiArea, sub);
        }
        else
        {
            UGuiWindowActivation::raiseAndActivateWidget(widget);
        }
    }

    instances.push_back(QPointer<UVisualControllerWidget>(widget));
}

void UGEngineControlWidget::closeEvent(QCloseEvent *event)
{
 if(m_shell && m_shell->isExiting())
 {
  event->accept();
  return;
 }
 if(m_shell && m_shell->preset() == GuiShellPreset::ControlBar && m_shell->isStripVisible())
 {
  event->ignore();
  hide();
  m_shell->notifyWorkspaceVisibilityChanged();
  return;
 }
 if(m_shell)
 {
  m_shell->requestApplicationExit();
  event->ignore();
  return;
 }

 if(!confirmProjectChange()){event->ignore();return;}
 if(!performSessionTeardown()){event->ignore();return;}
 event->accept();
}

void UGEngineControlWidget::updateChannelsVisibility()
{
    if(application->GetNumChannels()>1)
    {
        if(!ui->dockWidgetChannels->isVisible())
        {
            ui->dockWidgetChannels->show();
        }
    }

    if(application->GetNumChannels()==1)
    {
        if(ui->dockWidgetChannels->isVisible())
        {
            ui->dockWidgetChannels->hide();
        }
    }
}

// Обновление интерфейса
void UGEngineControlWidget::AUpdateInterface(void)
{
 QString baseCaption=(application->GetProgramName()+" ").c_str();
 baseCaption += QCoreApplication::applicationVersion();
 baseCaption += property("workspaceCaption").toString();
 if(!application->GetUserName().empty())
 {
  baseCaption=baseCaption+" ["+application->GetUserName().c_str();
  if(application->GetUserId()>=0)
   baseCaption=baseCaption+":"+RDK::sntoa(application->GetUserId()).c_str();
  baseCaption=baseCaption+="]";
 }
 QString configSuffix;
 if(application->GetProjectOpenFlag())
 {
  configSuffix = QStringLiteral(" [Configuration: %1]")
      .arg(QString::fromLocal8Bit(
          (application->GetProjectPath()+application->GetProjectFileName()).c_str()));
 }

 const bool controlBarActive = m_shell
     && m_shell->preset() == GuiShellPreset::ControlBar
     && m_shell->strip();
 if(controlBarActive)
 {
  this->setWindowTitle(baseCaption);
  m_shell->strip()->setSessionWindowTitle(baseCaption + configSuffix);
 }
 else
 {
  const QString fullCaption = baseCaption + configSuffix;
  this->setWindowTitle(fullCaption);
  if(m_shell && m_shell->strip() && m_shell->isStripVisible())
   m_shell->strip()->setSessionWindowTitle(fullCaption);
 }
}

void UGEngineControlWidget::syncShellWindowTitles()
{
 AUpdateInterface();
}

// Возврат интерфейса в исходное состояние
void UGEngineControlWidget::AClearInterface(void)
{
 AUpdateInterface();

 //Очистка Watches окон и Images окон
    int count=int(watchesVector.size());
    for(int i=count-1;i>=0;i--)
        delete watchesVector[i];

    watchesVector.clear();

    count=int(imagesVector.size());
    for(int i=count-1;i>=0;i--)
        delete imagesVector[i];

    imagesVector.clear();

    QList<QMdiSubWindow *> SubWindows = ui->mdiArea->findChildren<QMdiSubWindow *>();
    foreach(QWidget * widget, SubWindows)
    {
        // Игнорируем UModernDiagramContainerWidget
        if(dynamic_cast<SubWindowCloseIgnore*>(widget))
            continue;

        // Удаляем все остальные subWindows (Images, Watches)
        QMdiSubWindow* wid = dynamic_cast<QMdiSubWindow*>(widget);
        if(wid!=nullptr)
            delete widget;
    }
}

// Метод, вызываемый после загрузки проекта
void UGEngineControlWidget::AAfterLoadProject(void)
{
 const auto opening=RDK::ProjectRevision::opening();
 if(!property("savedProjectOpening").isValid() || property("savedProjectOpening").toULongLong()!=opening)
 {
  setProperty("savedProjectOpening",QVariant::fromValue<qulonglong>(opening));
  setProperty("savedProjectSignature",projectSignature());
 }
 UpdateInterface();
 syncMaxCalcTimeFromProject();
 updateCopyConfigFolderPathAction();
 if(propertyChanger)
 {
   propertyChanger->ALoadParameters();
   // После раскладки доков из restoreState — ещё раз
   QTimer::singleShot(0, this, [this]() {
     if(propertyChanger)
       propertyChanger->ALoadParameters();
   });
 }
}

// Метод, вызываемый перед закрытием проекта
void UGEngineControlWidget::ABeforeCloseProject(void)
{
    cancelStepBatch();
    writeSettings();
    m_componentGuiService.clearAllInstances();
    m_componentGuiTabHosts.clear();
    if(ui && ui->actionCopyConfigFolderPath)
        ui->actionCopyConfigFolderPath->setEnabled(false);
}

// Метод, вызываемый перед сбросом модели
void UGEngineControlWidget::ABeforeReset(void)
{
    cancelStepBatch();
}

// Метод, вызываемый после сброса модели
void UGEngineControlWidget::AAfterReset(void)
{
    if(modernDiagram)
        modernDiagram->invalidatePortsCache();
}

// Метод, вызываемый перед шагом расчета
void UGEngineControlWidget::ABeforeCalculate(void)
{

}

// Метод, вызываемый после шага расчета
void UGEngineControlWidget::AAfterCalculate(void)
{

}

// Сохраняет параметры интерфейса в xml
void UGEngineControlWidget::ASaveParameters(RDK::USerStorageXML &xml)
{
    if(RDK::project_files::SettingsOutput::active)
    {
        writeSettings();
        // The container's parameter methods do not override the XML callbacks.
        // Never transfer a previous project's timer data to a newly created one.
        if(modernDiagram && modernDiagram->modernDiagramWidget() &&
           property("savedProjectOpening").toULongLong()==RDK::ProjectRevision::opening())
            modernDiagram->modernDiagramWidget()->SaveViewState();
    }
    // Штатно: реестр MDI Watches/Images; тело каждого виджета пишет storage.
    xml.WriteInteger("WatchesCount", int(watchesVector.size()));
    xml.SelectNodeForce("Watches");

    for(size_t i=0; i < watchesVector.size(); i++)
    {
        QString watches_name = watchesVector[i]->accessibleName();
        xml.WriteString("name_"+RDK::sntoa(i+1), watches_name.toStdString().c_str());
    }
    xml.SelectUp();

    xml.WriteInteger("ImagesCount", int(imagesVector.size()));
    xml.SelectNodeForce("Images");

    for(size_t i=0; i < imagesVector.size(); i++)
    {
        QString images_name = imagesVector[i]->accessibleName();
        xml.WriteString("name_"+RDK::sntoa(i+1), images_name.toStdString().c_str());
    }
    xml.SelectUp();

    saveComponentGuiLayoutToXml(xml);
}

// Загружает параметры интерфейса из xml
void UGEngineControlWidget::ALoadParameters(RDK::USerStorageXML &xml)
{
    if(modernDiagram && modernDiagram->modernDiagramWidget())
        modernDiagram->modernDiagramWidget()->LoadViewState();

    // Штатно: пересоздаём MDI-окна и выставляем accessibleName.
    // PlotDocument подтянет UIVisualControllerStorage на следующем проходе.
    size_t watches_size = watchesVector.size();
    for(size_t i=0; i < watches_size; i++)
    {
        delete watchesVector[0];
        watchesVector.erase(watchesVector.begin());
    }

    int count=xml.ReadInteger("WatchesCount", 0);

    for(int i=0; i < count; i++)
        addWatchesWidged();

    xml.SelectNodeForce("Watches");
    for(size_t i=0; i < watchesVector.size(); i++)
    {
        QString watches_name = xml.ReadString("name_"+RDK::sntoa(i+1), "Watches_" + RDK::sntoa(i+1)).c_str();
        watchesVector.at(i)->setAccessibleName(watches_name);
        watchesVector.at(i)->setWindowTitle(watches_name);
    }
    xml.SelectUp();

    // Очистка существующих Images
    size_t images_size = imagesVector.size();
    for(size_t i=0; i < images_size; i++)
    {
        delete imagesVector[0];
        imagesVector.erase(imagesVector.begin());
    }

    count=xml.ReadInteger("ImagesCount", 0);

    for(int i=0; i < count; i++)
        addImagesWidged();

    xml.SelectNodeForce("Images");
    for(size_t i=0; i < imagesVector.size(); i++)
    {
        QString images_name = xml.ReadString("name_"+RDK::sntoa(i+1), "Images_" + RDK::sntoa(i+1)).c_str();
        imagesVector.at(i)->setAccessibleName(images_name);
        imagesVector.at(i)->setWindowTitle(images_name);
    }
    xml.SelectUp();

    loadComponentGuiLayoutFromXml(xml);
}

UComponentGuiTabHostWidget* UGEngineControlWidget::ensureComponentGuiTabHost(const QString& hostId)
{
    if(hostId == QStringLiteral("Secondary"))
        return ensureComponentGuiSecondaryTabHost();

    if(m_componentGuiTabHosts.contains(hostId) && !m_componentGuiTabHosts[hostId].isNull())
        return m_componentGuiTabHosts[hostId].data();

    UComponentGuiTabHostWidget* host = new UComponentGuiTabHostWidget(hostId, &m_componentGuiService, ui->mdiArea, application);
    QMdiSubWindow* sub = ui->mdiArea->addSubWindow(host, Qt::SubWindow);
    if(sub)
    {
        sub->setAttribute(Qt::WA_DeleteOnClose, true);
        sub->setWindowTitle(QStringLiteral("Component Tab Host: %1").arg(hostId));
        UGuiWindowActivation::raiseAndActivateMdiSubWindow(ui->mdiArea, sub);
    }
    m_componentGuiTabHosts[hostId] = host;
    m_componentGuiService.setTabHostMainWindow(nullptr);
    wireComponentGuiTabHostPruning(host);
    return host;
}

UComponentGuiTabHostWidget* UGEngineControlWidget::findComponentGuiTabHost(const QString& hostId) const
{
    if(!m_componentGuiTabHosts.contains(hostId) || m_componentGuiTabHosts.value(hostId).isNull())
        return nullptr;
    return m_componentGuiTabHosts.value(hostId).data();
}

QStringList UGEngineControlWidget::componentGuiTabHostIds() const
{
    QStringList ids;
    for(auto it = m_componentGuiTabHosts.constBegin(); it != m_componentGuiTabHosts.constEnd(); ++it)
    {
        if(!it.value().isNull())
            ids.push_back(it.key());
    }
    if(!m_componentGuiSecondaryTabHost.isNull() && !ids.contains(QStringLiteral("Secondary")))
        ids.push_back(QStringLiteral("Secondary"));
    ids.sort();
    return ids;
}

bool UGEngineControlWidget::moveContextToTabHost(const UComponentGuiContext& context, const QString& hostId)
{
    UComponentGuiTabHostWidget* host = findComponentGuiTabHost(hostId);
    if(!host)
        return false;
    wireComponentGuiTabHostPruning(host);
    return host->assignContext(context);
}

UComponentGuiTabHostWidget* UGEngineControlWidget::ensureComponentGuiSecondaryTabHost()
{
    if(!m_componentGuiSecondaryTabHost.isNull())
        return m_componentGuiSecondaryTabHost.data();

    if(m_componentGuiSecondaryHostWindow.isNull())
        showComponentGuiSecondaryHostWindow();

    QMainWindow* secondary = m_componentGuiSecondaryHostWindow.data();
    if(!secondary)
        return nullptr;

    auto* host = new UComponentGuiTabHostWidget(QStringLiteral("Secondary"),
                                                &m_componentGuiService,
                                                secondary,
                                                application);
    secondary->setCentralWidget(host);
    m_componentGuiSecondaryTabHost = host;
    m_componentGuiTabHosts[QStringLiteral("Secondary")] = host;
    m_componentGuiService.setSecondaryTabHostWidget(host);
    wireComponentGuiTabHostPruning(host);
    return host;
}

bool UGEngineControlWidget::moveContextToSecondaryHost(const UComponentGuiContext& context)
{
    showComponentGuiSecondaryHostWindow();
    UComponentGuiTabHostWidget* host = ensureComponentGuiSecondaryTabHost();
    if(!host)
        return false;
    if(!host->assignContext(context))
        return false;
    pruneEmptyTabHostSlotsForContext(context);
    return true;
}

void UGEngineControlWidget::wireComponentGuiTabHostPruning(UComponentGuiTabHostWidget* host)
{
    if(!host)
        return;
    const QString hostId = host->hostId();
    host->setAfterAssignContextHook([this, hostId](const UComponentGuiContext& ctx) {
        pruneEmptyTabHostSlotsForContext(ctx);
        if(hostId == QStringLiteral("Secondary"))
        {
            m_componentGuiService.assignHostModeForContext(ctx,
                                                           UComponentGuiHostMode::SecondaryDock,
                                                           QStringLiteral("Secondary"));
        }
    });
}

void UGEngineControlWidget::pruneEmptyTabHostSlotsForContext(const UComponentGuiContext& context)
{
    for(auto it = m_componentGuiTabHosts.begin(); it != m_componentGuiTabHosts.end(); ++it)
    {
        if(it.value().isNull())
            continue;
        it.value()->pruneStaleTabForContext(context);
    }
}

void UGEngineControlWidget::saveComponentGuiLayoutToXml(RDK::USerStorageXML &xml)
{
    const QList<UComponentGuiSessionSnapshot> sessions = m_componentGuiService.snapshotOpenSessions();

    xml.SelectNodeForce("ComponentGuiLayout");
    xml.DelNodeInternalContent();
    xml.WriteInteger("SchemaVersion", kComponentGuiLayoutSchemaVersion);
    xml.WriteInteger("SessionCount", sessions.size());

    for(int i = 0; i < sessions.size(); ++i)
    {
        const UComponentGuiSessionSnapshot& s = sessions[i];
        xml.SelectNodeForce("Session_" + RDK::sntoa(i + 1));
        xml.WriteString("SessionId", s.sessionId.toStdString());
        xml.WriteString("FormId", s.formId.toStdString());
        xml.WriteString("ComponentClassName", s.componentClassName.toStdString());
        xml.WriteString("ComponentLongName", s.componentLongName.toStdString());
        xml.WriteInteger("ChannelIndex", s.channelIndex);
        xml.WriteString("HostMode", hostModeToString(s.hostMode).toStdString());
        xml.WriteString("ContainerId", s.containerId.toStdString());
        xml.WriteInteger("CellRow", s.cellRow);
        xml.WriteInteger("CellCol", s.cellCol);
        xml.WriteInteger("OrderIndex", s.orderIndex);
        xml.WriteBool("IsActive", s.isActive);
        xml.SelectUp();
    }

    const QStringList tabHostIds = componentGuiTabHostIds();
    xml.WriteInteger("TabHostCount", tabHostIds.size());
    for(int i = 0; i < tabHostIds.size(); ++i)
    {
        xml.SelectNodeForce("TabHost_" + RDK::sntoa(i + 1));
        xml.WriteString("HostId", tabHostIds[i].toStdString());
        xml.SelectUp();
    }
    xml.SelectUp();
}

void UGEngineControlWidget::loadComponentGuiLayoutFromXml(RDK::USerStorageXML &xml)
{
    if(!xml.SelectNode("ComponentGuiLayout"))
        return;

    const int hostCount = xml.ReadInteger("TabHostCount", 0);
    for(int i = 0; i < hostCount; ++i)
    {
        if(!xml.SelectNode("TabHost_" + RDK::sntoa(i + 1)))
            continue;
        const QString hostId = QString::fromStdString(xml.ReadString("HostId", "MainTabHost"));
        ensureComponentGuiTabHost(hostId);
        xml.SelectUp();
    }

    // Legacy compatibility: old grid layout nodes map to a tab host (TD-011).
    const int legacyGridCount = xml.ReadInteger("GridCount", 0);
    QStringList migrationWarnings;
    if(legacyGridCount > 0)
    {
        ensureComponentGuiTabHost(QStringLiteral("MainTabHost"));
        migrationWarnings << QStringLiteral("GridCount=%1 migrated to MainTabHost").arg(legacyGridCount);
    }

    // Strict schema audit: unknown/legacy Grid_* child nodes.
    // (Permissive restore still succeeds; warnings recorded for diagnostics.)
    for(int i = 0; i < legacyGridCount; ++i)
    {
        if(xml.SelectNode("Grid_" + RDK::sntoa(i + 1)))
        {
            migrationWarnings << QStringLiteral("legacy Grid_%1 node present; sessions remapped via HostMode").arg(i + 1);
            xml.SelectUp();
        }
    }

    QList<UComponentGuiSessionSnapshot> sessions;
    const int sessionCount = xml.ReadInteger("SessionCount", 0);
    sessions.reserve(sessionCount);
    for(int i = 0; i < sessionCount; ++i)
    {
        if(!xml.SelectNode("Session_" + RDK::sntoa(i + 1)))
            continue;
        UComponentGuiSessionSnapshot s;
        s.sessionId = QString::fromStdString(xml.ReadString("SessionId", ""));
        s.formId = QString::fromStdString(xml.ReadString("FormId", ""));
        s.componentClassName = QString::fromStdString(xml.ReadString("ComponentClassName", ""));
        s.componentLongName = QString::fromStdString(xml.ReadString("ComponentLongName", ""));
        s.channelIndex = xml.ReadInteger("ChannelIndex", -1);
        const QString rawHostMode = QString::fromStdString(xml.ReadString("HostMode", "mdi"));
        if(rawHostMode == QStringLiteral("grid"))
            migrationWarnings << QStringLiteral("session %1 HostMode=grid -> tabhost").arg(s.sessionId);
        else if(rawHostMode != QStringLiteral("mdi") &&
                rawHostMode != QStringLiteral("floating") &&
                rawHostMode != QStringLiteral("tabhost") &&
                rawHostMode != QStringLiteral("secondary_dock"))
            migrationWarnings << QStringLiteral("session %1 unknown HostMode=%2 -> mdi")
                                     .arg(s.sessionId, rawHostMode);
        s.hostMode = hostModeFromString(rawHostMode);
        s.containerId = QString::fromStdString(xml.ReadString("ContainerId", ""));
        s.cellRow = xml.ReadInteger("CellRow", -1);
        s.cellCol = xml.ReadInteger("CellCol", -1);
        s.orderIndex = xml.ReadInteger("OrderIndex", i);
        s.isActive = xml.ReadBool("IsActive", false);
        sessions.push_back(s);
        xml.SelectUp();
    }
    xml.SelectUp();

    if(!migrationWarnings.isEmpty())
        qWarning() << "ComponentGuiLayout migration:" << migrationWarnings.join(QStringLiteral("; "));

    std::sort(sessions.begin(), sessions.end(), [](const UComponentGuiSessionSnapshot& a, const UComponentGuiSessionSnapshot& b) {
        return a.orderIndex < b.orderIndex;
    });

    bool hasActive = false;
    UComponentGuiContext activeContext;
    for(const UComponentGuiSessionSnapshot& s : sessions)
    {
        UComponentGuiContext context;
        context.componentClassName = s.componentClassName;
        context.componentLongName = s.componentLongName;
        context.channelIndex = s.channelIndex;
        if(componentWorkspaces.contains(context.componentClassName))continue;

        UVisualControllerWidget* widget = m_componentGuiService.createOrActivate(this, context);
        if(!widget)
            continue;
        ensureComponentGuiQuickActionsInstalled(widget);

        if(s.hostMode == UComponentGuiHostMode::Floating)
        {
            m_componentGuiService.detachToFloating(context);
            pruneEmptyTabHostSlotsForContext(context);
        }
        else if((s.hostMode == UComponentGuiHostMode::TabHost || s.hostMode == UComponentGuiHostMode::Grid) && !s.containerId.isEmpty())
        {
            UComponentGuiTabHostWidget* host = ensureComponentGuiTabHost(s.containerId);
            if(host)
                host->assignContext(context);
        }
        else if(s.hostMode == UComponentGuiHostMode::SecondaryDock)
        {
            moveContextToSecondaryHost(context);
        }
        if(s.isActive && !hasActive)
        {
            hasActive = true;
            activeContext = context;
        }
    }

    if(application)
    {
        QSettings projectSettings(QString::fromLocal8Bit(application->GetProjectPath().c_str()) + "settings.qt",
                                  QSettings::IniFormat);
        projectSettings.beginGroup(accessibleName());
        auto user=NMSDK::Gui::preferences();
        const bool legacy=!user.value("Ui/v1/IgnoreLegacy").toBool();
        user.beginGroup(NMSDK::Gui::projectUiKey(projectSettings.fileName()));
        readComponentGuiSettings(legacy && user.childGroups().isEmpty()?projectSettings:user);
        projectSettings.endGroup();
    }

    if(hasActive)
    {
        UVisualControllerWidget* widget = m_componentGuiService.createOrActivate(this, activeContext);
        ensureComponentGuiQuickActionsInstalled(widget);
    }
}

void UGEngineControlWidget::writeComponentGuiSettings(QSettings& projectSettings)
{
    const QList<UComponentGuiSessionSnapshot> sessions = m_componentGuiService.snapshotOpenSessions();
    QSet<QString> liveFloatingSessions;
    QSet<QString> liveTabHostIds;

    // TD-009: backup + aggressive prune of obsolete ComponentGui/Grid and orphan keys.
    projectSettings.beginGroup(QStringLiteral("ComponentGui"));
    const QStringList topGroups = projectSettings.childGroups();
    projectSettings.endGroup();
    if(topGroups.contains(QStringLiteral("Grid")))
    {
        const QString backupRoot = QStringLiteral("ComponentGuiBackup/%1")
                                       .arg(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        projectSettings.beginGroup(QStringLiteral("ComponentGui/Grid"));
        const QStringList gridKeys = projectSettings.allKeys();
        QVariantMap gridSnapshot;
        for(const QString& k : gridKeys)
            gridSnapshot.insert(k, projectSettings.value(k));
        projectSettings.endGroup();
        for(auto it = gridSnapshot.constBegin(); it != gridSnapshot.constEnd(); ++it)
            projectSettings.setValue(backupRoot + QStringLiteral("/Grid/") + it.key(), it.value());
        projectSettings.beginGroup(QStringLiteral("ComponentGui/Grid"));
        projectSettings.remove(QString());
        projectSettings.endGroup();
        projectSettings.remove(QStringLiteral("ComponentGui/Grid"));
    }

    projectSettings.beginGroup("ComponentGui");
    projectSettings.beginGroup("Floating");
    const QStringList storedFloating = projectSettings.childGroups();
    projectSettings.endGroup();
    projectSettings.beginGroup("TabHost");
    const QStringList storedHosts = projectSettings.childGroups();
    projectSettings.endGroup();
    projectSettings.endGroup();

    for(const UComponentGuiSessionSnapshot& s : sessions)
    {
        if(s.hostMode != UComponentGuiHostMode::Floating)
            continue;
        liveFloatingSessions.insert(s.sessionId);
        m_componentGuiService.captureFloatingState(s.sessionId);
        const QString prefix = QStringLiteral("ComponentGui/Floating/%1").arg(s.sessionId);
        projectSettings.setValue(prefix + "/Geometry", m_componentGuiService.floatingGeometry(s.sessionId));
        projectSettings.setValue(prefix + "/WindowState", m_componentGuiService.floatingWindowState(s.sessionId));
    }
    for(const QString& staleId : storedFloating)
    {
        if(!liveFloatingSessions.contains(staleId))
        {
            projectSettings.beginGroup(QStringLiteral("ComponentGui/Floating/%1").arg(staleId));
            projectSettings.remove(QString());
            projectSettings.endGroup();
            projectSettings.remove(QStringLiteral("ComponentGui/Floating/%1").arg(staleId));
        }
    }

    const QStringList hostIds = componentGuiTabHostIds();
    for(const QString& hostId : hostIds)
    {
        UComponentGuiTabHostWidget* host = findComponentGuiTabHost(hostId);
        if(!host)
            continue;
        liveTabHostIds.insert(hostId);
        projectSettings.setValue(QStringLiteral("ComponentGui/TabHost/%1/Geometry").arg(hostId),
                                 host->saveGeometry());
        projectSettings.setValue(QStringLiteral("ComponentGui/TabHost/%1/State").arg(hostId),
                                 host->saveState());
    }
    for(const QString& staleHost : storedHosts)
    {
        if(!liveTabHostIds.contains(staleHost))
        {
            projectSettings.beginGroup(QStringLiteral("ComponentGui/TabHost/%1").arg(staleHost));
            projectSettings.remove(QString());
            projectSettings.endGroup();
            projectSettings.remove(QStringLiteral("ComponentGui/TabHost/%1").arg(staleHost));
        }
    }

    if(m_componentGuiSecondaryHostWindow)
    {
        projectSettings.setValue("ComponentGui/SecondaryWindow/Geometry", m_componentGuiSecondaryHostWindow->saveGeometry());
        projectSettings.setValue("ComponentGui/SecondaryWindow/State", m_componentGuiSecondaryHostWindow->saveState());
    }
}

void UGEngineControlWidget::readComponentGuiSettings(QSettings& projectSettings)
{
    projectSettings.beginGroup("ComponentGui/TabHost");
    const QStringList hostIds = projectSettings.childGroups();
    projectSettings.endGroup();
    for(const QString& hostId : hostIds)
    {
        const QByteArray tabHostGeometry = projectSettings.value(QStringLiteral("ComponentGui/TabHost/%1/Geometry").arg(hostId)).toByteArray();
        const QByteArray tabHostState = projectSettings.value(QStringLiteral("ComponentGui/TabHost/%1/State").arg(hostId)).toByteArray();
        if(tabHostGeometry.isEmpty() && tabHostState.isEmpty())
            continue;
        UComponentGuiTabHostWidget* host = nullptr;
        if(hostId == QStringLiteral("Secondary"))
            host = ensureComponentGuiSecondaryTabHost();
        else
            host = ensureComponentGuiTabHost(hostId);
        if(host)
        {
            if(!tabHostGeometry.isEmpty())
                host->restoreGeometry(tabHostGeometry);
            if(!tabHostState.isEmpty())
                host->restoreState(tabHostState);
        }
    }

    const QList<UComponentGuiSessionSnapshot> sessions = m_componentGuiService.snapshotOpenSessions();
    for(const UComponentGuiSessionSnapshot& s : sessions)
    {
        if(s.hostMode != UComponentGuiHostMode::Floating)
            continue;
        const QString prefix = QStringLiteral("ComponentGui/Floating/%1").arg(s.sessionId);
        const QByteArray geometry = projectSettings.value(prefix + "/Geometry").toByteArray();
        const QByteArray state = projectSettings.value(prefix + "/WindowState").toByteArray();
        m_componentGuiService.applyFloatingState(s.sessionId, geometry, state);
    }

    const QByteArray secondaryGeometry = projectSettings.value("ComponentGui/SecondaryWindow/Geometry").toByteArray();
    const QByteArray secondaryState = projectSettings.value("ComponentGui/SecondaryWindow/State").toByteArray();
    if(!secondaryGeometry.isEmpty() || !secondaryState.isEmpty())
    {
        showComponentGuiSecondaryHostWindow();
        if(m_componentGuiSecondaryHostWindow)
        {
            if(!secondaryGeometry.isEmpty())
                m_componentGuiSecondaryHostWindow->restoreGeometry(secondaryGeometry);
            if(!secondaryState.isEmpty())
                m_componentGuiSecondaryHostWindow->restoreState(secondaryState);
        }
    }
}

QString UGEngineControlWidget::hostModeToString(UComponentGuiHostMode mode) const
{
    switch(mode)
    {
    case UComponentGuiHostMode::Mdi:
        return QStringLiteral("mdi");
    case UComponentGuiHostMode::Floating:
        return QStringLiteral("floating");
    case UComponentGuiHostMode::TabHost:
        return QStringLiteral("tabhost");
    case UComponentGuiHostMode::SecondaryDock:
        return QStringLiteral("secondary_dock");
    case UComponentGuiHostMode::Grid:
        return QStringLiteral("grid");
    }
    return QStringLiteral("mdi");
}

UComponentGuiHostMode UGEngineControlWidget::hostModeFromString(const QString& mode) const
{
    if(mode == QStringLiteral("floating"))
        return UComponentGuiHostMode::Floating;
    if(mode == QStringLiteral("tabhost"))
        return UComponentGuiHostMode::TabHost;
    if(mode == QStringLiteral("secondary_dock"))
        return UComponentGuiHostMode::SecondaryDock;
    if(mode == QStringLiteral("grid"))
        return UComponentGuiHostMode::TabHost;
    return UComponentGuiHostMode::Mdi;
}

void UGEngineControlWidget::showComponentGuiHostMenu(UVisualControllerWidget* widget, const QPoint& globalPos)
{
    UComponentGuiContext context;
    UComponentGuiHostMode mode = UComponentGuiHostMode::Mdi;
    if(!resolveComponentGuiWidgetContext(widget, context, &mode))
        return;

    QMenu menu(this);
    QAction* detachAction = menu.addAction("Detach");
    QAction* attachAction = menu.addAction("Attach to MDI");
    QAction* moveToTabHostAction = menu.addAction("Move to Tab Host...");
    QAction* moveToSecondaryDockAction = menu.addAction("Move to Secondary Host");
    UContextHelp::assign("designer.html#hosts", {detachAction, attachAction, moveToTabHostAction, moveToSecondaryDockAction});
    detachAction->setEnabled(mode == UComponentGuiHostMode::Mdi ||
                             mode == UComponentGuiHostMode::TabHost ||
                             mode == UComponentGuiHostMode::SecondaryDock);
    attachAction->setEnabled(mode == UComponentGuiHostMode::Floating);
    moveToTabHostAction->setEnabled(mode != UComponentGuiHostMode::TabHost);
    moveToSecondaryDockAction->setEnabled(mode != UComponentGuiHostMode::SecondaryDock);

    QAction* chosen = menu.exec(globalPos);
    if(chosen == detachAction)
    {
        m_componentGuiService.detachToFloating(context);
        pruneEmptyTabHostSlotsForContext(context);
        return;
    }
    if(chosen == attachAction)
    {
        m_componentGuiService.attachToMdi(context, ui->mdiArea);
        pruneEmptyTabHostSlotsForContext(context);
        return;
    }
    if(chosen == moveToSecondaryDockAction)
    {
        if(!moveContextToSecondaryHost(context))
        {
            QMessageBox::warning(this, tr("Move to Secondary Host"),
                                 tr("Failed to move GUI to secondary host window."));
        }
        return;
    }
    if(chosen == moveToTabHostAction)
    {
        const QStringList hosts = componentGuiTabHostIds();
        if(hosts.isEmpty())
        {
            ensureComponentGuiTabHost(QStringLiteral("MainTabHost"));
        }

        bool ok = false;
        const QString hostId = QInputDialog::getItem(this,
                                                     tr("Move to Tab Host"),
                                                     tr("Host ID:"),
                                                     componentGuiTabHostIds(),
                                                     0,
                                                     false,
                                                     &ok);
        if(!ok || hostId.trimmed().isEmpty())
            return;

        if(!moveContextToTabHost(context, hostId))
        {
            QMessageBox::warning(this, tr("Move to Tab Host"),
                                 tr("Failed to move GUI to tab host '%1'.").arg(hostId));
        }
    }
}

bool UGEngineControlWidget::resolveComponentGuiWidgetContext(UVisualControllerWidget* widget,
                                                             UComponentGuiContext& context,
                                                             UComponentGuiHostMode* mode) const
{
    if(!widget)
        return false;
    if(!m_componentGuiService.tryGetContextByWidget(widget, context))
        return false;
    if(mode)
    {
        UComponentGuiHostMode resolved = UComponentGuiHostMode::Mdi;
        if(m_componentGuiService.tryGetHostModeByWidget(widget, resolved))
            *mode = resolved;
    }
    return true;
}

void UGEngineControlWidget::promptAndOpenComponentGuiTabHost()
{
    UComponentGuiTabHostWidget* host = ensureComponentGuiTabHost(QStringLiteral("MainTabHost"));
    if(!host)
        return;
    if(auto* sub = qobject_cast<QMdiSubWindow*>(host->parentWidget()))
        UGuiWindowActivation::raiseAndActivateMdiSubWindow(ui ? ui->mdiArea : nullptr, sub);
    else
        UGuiWindowActivation::raiseAndActivateWidget(host);
}

void UGEngineControlWidget::startComponentGuiDrag(const UComponentGuiContext& context, QWidget* dragSource, bool detachOnIgnoredDrop)
{
    QDrag* drag = new QDrag(dragSource ? dragSource : this);
    QMimeData* mime = new QMimeData();
    mime->setData(UComponentGuiDndPayload::mimeType(), UComponentGuiDndPayload::encode(context));
    drag->setMimeData(mime);
    const Qt::DropAction result = drag->exec(Qt::MoveAction);
    if(detachOnIgnoredDrop && result != Qt::MoveAction)
    {
        m_componentGuiService.detachToFloating(context);
        pruneEmptyTabHostSlotsForContext(context);
    }
}

void UGEngineControlWidget::ensureComponentGuiDragSourcesInstalled(UVisualControllerWidget* widget)
{
    Q_UNUSED(widget);
}

void UGEngineControlWidget::installDragFilterRecursively(QWidget* root)
{
    Q_UNUSED(root);
}

void UGEngineControlWidget::ensureComponentGuiQuickActionsInstalled(UVisualControllerWidget* widget)
{
    if(!widget)
        return;

    QWidget* panel = widget->findChild<QWidget*>(QStringLiteral("ComponentGuiQuickActionsPanel"));
    if(!panel)
    {
        panel = new QWidget(widget);
        panel->setObjectName(QStringLiteral("ComponentGuiQuickActionsPanel"));
        // Docked and floating forms need the same menu as MDI tabs.
        panel->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(panel, &QWidget::customContextMenuRequested, this, [this, widget, panel](const QPoint& point) {
            showComponentGuiHostMenu(widget, panel->mapToGlobal(point));
        });
        panel->setStyleSheet(QStringLiteral(
            "QWidget#ComponentGuiQuickActionsPanel {"
            " background: rgba(40,40,40,120);"
            " border-radius: 4px;"
            "}"
            "QToolButton {"
            " color: white;"
            " padding: 2px 6px;"
            "}"
        ));
        auto* layout = new QHBoxLayout(panel);
        layout->setContentsMargins(4, 2, 4, 2);
        layout->setSpacing(4);

        auto makeButton = [panel, layout](const QString& text, const QString& tip) -> QToolButton*
        {
            QToolButton* button = new QToolButton(panel);
            button->setText(text);
            button->setToolTip(tip);
            layout->addWidget(button);
            return button;
        };

        QToolButton* toMdi = makeButton(QStringLiteral("To MDI"), tr("Move to MDI area"));
        QToolButton* toTab = makeButton(QStringLiteral("To Tab"), tr("Move to Tab Host"));
        QToolButton* toSecondary = makeButton(QStringLiteral("To Secondary"), tr("Move to Secondary Host"));

        // The form can leave the Designer tree when detached.
        new UContextHelp(panel,application,"index.html",property("designerHelpLanguage").toString());
        UContextHelp::assign("designer.html#hosts", {toMdi, toTab, toSecondary});
        connect(toMdi, &QToolButton::clicked, this, [this, widget]() {
            UComponentGuiContext context;
            if(!m_componentGuiService.tryGetContextByWidget(widget, context))
                return;
            m_componentGuiService.attachToMdi(context, ui->mdiArea);
            pruneEmptyTabHostSlotsForContext(context);
        });
        connect(toTab, &QToolButton::clicked, this, [this, widget]() {
            UComponentGuiContext context;
            if(!m_componentGuiService.tryGetContextByWidget(widget, context))
                return;
            ensureComponentGuiTabHost(QStringLiteral("MainTabHost"));
            moveContextToTabHost(context, QStringLiteral("MainTabHost"));
        });
        connect(toSecondary, &QToolButton::clicked, this, [this, widget]() {
            UComponentGuiContext context;
            if(!m_componentGuiService.tryGetContextByWidget(widget, context))
                return;
            moveContextToSecondaryHost(context);
        });
    }

    widget->setProperty("componentGuiQuickActionsHost", true);
    widget->installEventFilter(this);
    positionComponentGuiQuickActions(widget);
    panel->show();
    panel->raise();
}

void UGEngineControlWidget::positionComponentGuiQuickActions(UVisualControllerWidget* widget)
{
    if(!widget)
        return;
    QWidget* panel = widget->findChild<QWidget*>(QStringLiteral("ComponentGuiQuickActionsPanel"));
    if(!panel)
        return;
    panel->adjustSize();
    const int margin = 8;
    const int x = std::max(0, widget->width() - panel->width() - margin);
    const int y = margin;
    panel->move(x, y);
}

void UGEngineControlWidget::showComponentGuiSecondaryHostWindow()
{
    if(m_componentGuiSecondaryHostWindow.isNull())
    {
        QMainWindow* secondary = new QMainWindow(this);
        secondary->setObjectName(QStringLiteral("ComponentGuiSecondaryHostWindow"));
        secondary->setWindowTitle(tr("Component GUI Secondary Host"));
        secondary->setAttribute(Qt::WA_DeleteOnClose, true);
        secondary->setAcceptDrops(true);
        secondary->installEventFilter(this);
        connect(secondary, &QObject::destroyed, this, [this]() {
            m_componentGuiSecondaryHostWindow = nullptr;
            m_componentGuiSecondaryTabHost = nullptr;
            m_componentGuiTabHosts.remove(QStringLiteral("Secondary"));
            m_componentGuiService.setSecondaryHostMainWindow(nullptr);
            m_componentGuiService.setSecondaryTabHostWidget(nullptr);
        });
        m_componentGuiSecondaryHostWindow = secondary;
        m_componentGuiService.setSecondaryHostMainWindow(secondary);
    }
    ensureComponentGuiSecondaryTabHost();
    UGuiWindowActivation::raiseAndActivateWidget(m_componentGuiSecondaryHostWindow.data());
}

bool UGEngineControlWidget::handleDropToSecondaryHost(const QMimeData* mimeData)
{
    UComponentGuiContext context;
    QString sourceHostId;
    int sourceIndex = -1;
    int sourceCol = -1;
    if(!UComponentGuiDndPayload::decode(mimeData, context, sourceHostId, sourceIndex, sourceCol))
        return false;
    Q_UNUSED(sourceCol);

    if(!moveContextToSecondaryHost(context))
        return false;
    Q_UNUSED(sourceHostId);
    Q_UNUSED(sourceIndex);
    return true;
}

bool UGEngineControlWidget::handleDropToTabHost(const QMimeData* mimeData, const QString& hostId)
{
    UComponentGuiContext context;
    QString sourceHostId;
    int sourceIndex = -1;
    int sourceCol = -1;
    if(!UComponentGuiDndPayload::decode(mimeData, context, sourceHostId, sourceIndex, sourceCol))
        return false;
    Q_UNUSED(sourceCol);

    if(!moveContextToTabHost(context, hostId))
        return false;
    Q_UNUSED(sourceHostId);
    Q_UNUSED(sourceIndex);
    return true;
}

QString UGEngineControlWidget::resolveTabHostDropTargetAtCursor() const
{
    const QPoint cursorPos = QCursor::pos();
    QWidget* const underCursor = QApplication::widgetAt(cursorPos);
    auto belongsTo = [](QWidget* root, QWidget* candidate) -> bool
    {
        QWidget* current = candidate;
        while(current)
        {
            if(current == root)
                return true;
            current = current->parentWidget();
        }
        return false;
    };

    for(auto it = m_componentGuiTabHosts.constBegin(); it != m_componentGuiTabHosts.constEnd(); ++it)
    {
        if(it.value().isNull())
            continue;
        QWidget* hostWidget = it.value().data();
        if(underCursor && belongsTo(hostWidget, underCursor))
            return it.key();
        const QRect globalRect(hostWidget->mapToGlobal(QPoint(0, 0)), hostWidget->size());
        if(globalRect.contains(cursorPos))
            return it.key();
    }
    return QString();
}

bool UGEngineControlWidget::isCursorOverSecondaryHost() const
{
    if(m_componentGuiSecondaryHostWindow.isNull())
        return false;

    const QPoint cursorPos = QCursor::pos();
    QWidget* const underCursor = QApplication::widgetAt(cursorPos);
    auto belongsTo = [](QWidget* root, QWidget* candidate) -> bool
    {
        QWidget* current = candidate;
        while(current)
        {
            if(current == root)
                return true;
            current = current->parentWidget();
        }
        return false;
    };

    QWidget* secondary = m_componentGuiSecondaryHostWindow.data();
    if(underCursor && belongsTo(secondary, underCursor))
        return true;
    const QRect secondaryRect(secondary->mapToGlobal(QPoint(0, 0)), secondary->size());
    return secondaryRect.contains(cursorPos);
}

void UGEngineControlWidget::on_actionAbout_triggered()
{
 if(!aboutDialog)
 {
  aboutDialog = new UAboutDialog(this, application);
 }
 aboutDialog->show();
}

void UGEngineControlWidget::openHelpWindow(const QString& topic)
{
    if(guide)guide->open(topic);
}

void UGEngineControlWidget::openClassDescriptionWindow(const std::string& class_name)
{
 if(class_name.empty())
  return;
 QMainWindow* classDescWindow = new QMainWindow(this);
 classDescWindow->setAttribute(Qt::WA_DeleteOnClose);
 UClassDescriptionDisplay* display =
     new UClassDescriptionDisplay(class_name, classDescWindow, application);
 classDescWindow->setCentralWidget(display);
 classDescWindow->setWindowTitle(tr("Class Description: %1").arg(QString::fromStdString(class_name)));
 classDescWindow->resize(display->size().isEmpty() ? QSize(640, 480) : display->size());
 display->show();
 classDescWindow->showNormal();
 classDescWindow->raise();
 classDescWindow->activateWindow();
}

bool UGEngineControlWidget::openMarkdownDocWindow(const QString& absPath, const QString& title)
{
 if(absPath.isEmpty())
  return false;
 if(!markdownDocWindow)
  markdownDocWindow = new UMarkdownDocWindow(this);
 return markdownDocWindow->openFile(absPath, title);
}

void UGEngineControlWidget::on_actionUserGuide_triggered()
{
 openHelpWindow(QString());
}


void UGEngineControlWidget::on_actionWatches_triggered()
{
 addWatchesWidged();
}


void UGEngineControlWidget::on_actionImages_triggered()
{
 addImagesWidged();
}

void UGEngineControlWidget::createThemeMenu()
{
    QMenu* themeMenu = new QMenu(tr("Theme"), this);

    QActionGroup* themeGroup = new QActionGroup(this);
    themeGroup->setExclusive(true);

    m_lightThemeAction = themeMenu->addAction(tr("Light"));
    m_lightThemeAction->setCheckable(true);
    themeGroup->addAction(m_lightThemeAction);

    m_darkThemeAction = themeMenu->addAction(tr("Dark"));
    m_darkThemeAction->setCheckable(true);
    themeGroup->addAction(m_darkThemeAction);

    UContextHelp::assign("designer.html#theme", {m_lightThemeAction, m_darkThemeAction});

    // Connect theme actions
    connect(m_lightThemeAction, &QAction::triggered, this, [this]() {
        switchToTheme("Modern Light");
        NMSDK::Gui::preferences().setValue("Startup/Theme",UStyleManager::instance()->getThemeName());
    });

    connect(m_darkThemeAction, &QAction::triggered, this, [this]() {
        switchToTheme("Modern Dark");
        NMSDK::Gui::preferences().setValue("Startup/Theme",UStyleManager::instance()->getThemeName());
    });

    findChild<QMenu*>("workspaceView")->addMenu(themeMenu);
    connect(themeMenu,&QMenu::aboutToShow,this,&UGEngineControlWidget::updateThemeMenuState);

    // Update menu state based on current theme
    updateThemeMenuState();
    notifyShellMenusChanged();
}

void UGEngineControlWidget::captureNamedWorkspace(const QString& key)
{
    QSettings workspaceSettings(QSettings::IniFormat, QSettings::UserScope,
                                QStringLiteral("NeuroModeler"), QStringLiteral("Workspaces"));
    workspaceSettings.setValue(key + QStringLiteral("/state"), saveState());
    workspaceSettings.setValue(key + QStringLiteral("/geometry"), saveGeometry());
}

void UGEngineControlWidget::applyNamedWorkspace(const QString& key)
{
    QSettings workspaceSettings(QSettings::IniFormat, QSettings::UserScope,
                                QStringLiteral("NeuroModeler"), QStringLiteral("Workspaces"));
    const QByteArray state = workspaceSettings.value(key + QStringLiteral("/state")).toByteArray();
    const QByteArray geometry = workspaceSettings.value(key + QStringLiteral("/geometry")).toByteArray();
    if (!geometry.isEmpty())
        restoreGeometry(geometry);
    if (!state.isEmpty())
    {
        restoreState(state);
        ensureBreadcrumbsToolBarRow();
    }
}

void UGEngineControlWidget::createWorkspaceLayoutMenu()
{
    if (!ui || !ui->menuWindow)
        return;

    QMenu* workspaceMenu = new QMenu(tr("Workspace layout"), this);
    const struct Preset
    {
        const char* id;
        const char* labelEn;
    } presets[] = {
        {"model", "Model"},
        {"monitoring", "Monitoring"},
        {"debug", "Debug"},
    };
    for (const Preset& p : presets)
    {
        const QString key = QString::fromUtf8(p.id);
        const QString label = tr(p.labelEn);
        QAction* apply = workspaceMenu->addAction(label);
        connect(apply, &QAction::triggered, this, [this, key]() { applyNamedWorkspace(key); });
        QAction* save = workspaceMenu->addAction(tr("Save as \"%1\"…").arg(label));
        UContextHelp::assign("designer.html#preset", {apply, save});
        connect(save, &QAction::triggered, this, [this, key]() { captureNamedWorkspace(key); });
    }
    workspaceMenu->addSeparator();
    QAction* reset = workspaceMenu->addAction(tr("Reset to factory layout"));
    connect(reset, &QAction::triggered, this, [this]() { applyNamedWorkspace(QStringLiteral("factory")); });
    QAction* captureFactory = workspaceMenu->addAction(tr("Capture factory layout"));
    UContextHelp::assign("designer.html#preset", {reset, captureFactory});
    connect(captureFactory, &QAction::triggered, this, [this]() { captureNamedWorkspace(QStringLiteral("factory")); });

    ui->menuWindow->addSeparator();
    ui->menuWindow->addMenu(workspaceMenu);
}

void UGEngineControlWidget::updateThemeMenuState()
{
    if (!m_lightThemeAction || !m_darkThemeAction)
        return;

    UStyleManager* styleManager = UStyleManager::instance();
    QString currentTheme = styleManager->getThemeName();

    // Update checkboxes based on current theme
    m_lightThemeAction->setChecked(currentTheme == "Modern Light");
    m_darkThemeAction->setChecked(currentTheme == "Modern Dark");
}

static QString recentConfigDisplayName(const QString& path)
{
    QFileInfo info(path);
    QString canonical = QDir::cleanPath(info.absoluteFilePath());
    QString fileName = info.fileName();
    QString parentDirName = info.dir().dirName();

    if (fileName.isEmpty())
        return path;

    QString pathWithSlash = QDir::fromNativeSeparators(canonical);
    QString basePath;
    int configsIdx = pathWithSlash.indexOf(QStringLiteral("Configs"));
    if (configsIdx >= 0)
        basePath = pathWithSlash.mid(configsIdx);
    else
        basePath = pathWithSlash;

    QStringList segments = basePath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (segments.size() <= 2)
        return basePath;
    return segments.first() + QStringLiteral("/.../") + parentDirName + QLatin1Char('/') + fileName;
}

void UGEngineControlWidget::updateRecentConfigsMenu()
{
    ui->menuRecentConfigs->clear();

    auto registrySettings=NMSDK::Gui::preferences();
    QStringList paths = registrySettings.value("RecentConfigs").toStringList();

    if (paths.isEmpty())
    {
        QAction* noRecent = ui->menuRecentConfigs->addAction(tr("No recent configs"));
        noRecent->setEnabled(false);
        notifyShellMenusChanged();
        return;
    }

    for (const QString& path : paths)
    {
        QString displayName = recentConfigDisplayName(path);
        if (displayName.isEmpty())
            displayName = path;
        QAction* action = ui->menuRecentConfigs->addAction(displayName);
        UContextHelp::assign("designer.html#open", {action});
        action->setData(path);
        action->setToolTip(path);
        connect(action, &QAction::triggered, this, [this, path]() { loadProjectExternal(path); });
    }
    notifyShellMenusChanged();
}

void UGEngineControlWidget::addToRecentConfigs(const QString& path)
{
    QString canonical = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    if (canonical.isEmpty())
        return;

    auto registrySettings=NMSDK::Gui::preferences();
    QStringList paths = registrySettings.value("RecentConfigs").toStringList();
    paths.removeAll(canonical);
    paths.prepend(canonical);
    while (paths.size() > kMaxRecentConfigs)
        paths.removeLast();
    registrySettings.setValue("RecentConfigs", paths);
    updateRecentConfigsMenu();
}

void UGEngineControlWidget::switchToTheme(const QString& themeName)
{
    UStyleManager* styleManager = UStyleManager::instance();
    QApplication* app = qobject_cast<QApplication*>(QCoreApplication::instance());

    if (styleManager->switchTheme(themeName, app))
    {
        // Force update of all widgets
        for (QWidget* widget : QApplication::allWidgets())
        {
            widget->style()->unpolish(widget);
            widget->style()->polish(widget);
            widget->update();
        }

        // Принудительно обновляем стили QTabBar в QMdiArea
        // Это необходимо, так как QMdiArea создает свой собственный QTabBar
        // Используем QTimer для гарантированного обновления после применения глобальных стилей
        QTimer::singleShot(0, this, [this]() {
            if (ui && ui->mdiArea)
            {
                QTabBar* tabBar = ui->mdiArea->findChild<QTabBar*>();
                if (tabBar)
                {
                    // Очищаем локальные стили, чтобы применились глобальные из QSS
                    tabBar->setStyleSheet("");
                    tabBar->style()->unpolish(tabBar);
                    tabBar->style()->polish(tabBar);
                    tabBar->update();
                }
            }
        });

        // Update the modern diagram widget if it exists
        // This invalidates cache and forces repaint of all nodes with new theme colors
        if (modernDiagram)
        {
            modernDiagram->updateTheme();
        }

        // Update Watch window if it exists
        if (watchWindow)
        {
            watchWindow->updateTheme();
        }

        // Update all Watch tabs in MDI area
        for(size_t i = 0; i < watchesVector.size(); i++)
        {
            if(watchesVector[i])
            {
                watchesVector[i]->updateTheme();
            }
        }

        // Update menu state
        updateThemeMenuState();
    }
    else
    {
        statusBar()->showMessage(tr("Theme unavailable: %1. See the log for checked locations.")
                                     .arg(themeName), 10000);
    }
}

// --------------------------- SubWindowCloseIgnore ---------------------------

void SubWindowCloseIgnore::keyPressEvent(QKeyEvent *event)
{
    // Forward F1 to parent window if it's UGEngineControlWidget
    if(event->key() == Qt::Key_F1 && event->modifiers() == Qt::NoModifier && !event->isAutoRepeat())
    {
        QWidget* parent = parentWidget();
        while(parent)
        {
            if(auto* mainWidget = qobject_cast<UGEngineControlWidget*>(parent))
            {
                mainWidget->openHelpWindow();
                event->accept();
                return;
            }
            parent = parent->parentWidget();
        }
    }
    QMdiSubWindow::keyPressEvent(event);
}
