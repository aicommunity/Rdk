#include "UModernDiagramViewportManager.h"
#include "UContextHelp.h"
#include "UiDensity.h"
#include "ProjectSettingsWriter.h"
#include "UModernDiagramWidget.h"
#include "UModernDiagramView.h"
#include "UModernDiagramScene.h"
#include "UStyleManager.h"

#include <QSettings>
#include <QGraphicsView>
#include <QGraphicsScene>
#include <QTransform>
#include <QRectF>
#include <QSize>
#include <QPushButton>
#include <QTimer>
#include <QScrollBar>
#include <QStyle>
#include <QApplication>
#include "UGuiTelemetry.h"

UModernDiagramViewportManager::UModernDiagramViewportManager(UModernDiagramWidget* owner)
    : m_owner(owner)
    , m_projectDescriptionButton(nullptr)
    , m_resetZoomButton(nullptr)
    , m_classesListButton(nullptr)
{
}

void UModernDiagramViewportManager::saveCurrentViewState(const QString& componentName)
{
    if(componentName.isEmpty() || !m_owner || !m_owner->m_mainView)
        return;

    UModernDiagramViewState state;
    QTransform transform = m_owner->m_mainView->transform();
    state.scale = transform.m11();  // Масштаб по X (обычно равен масштабу по Y)
    state.center = m_owner->m_mainView->mapToScene(m_owner->m_mainView->viewport()->rect().center());
    state.isValid = true;

    m_viewStates[componentName] = state;
}

// Only persist usable scales. Leave manual zoom and Ctrl+0 unconstrained.
static bool restorableScale(double value)
{
    return value >= 1.0 / 256 && value <= 64;
}

// The root scope has no component name. Keep its camera in the user's
// per-project preferences, separate from the model and the project transaction.
void UModernDiagramViewportManager::rememberRoot(bool leaving)
{
    if(m_rootKey.isEmpty()) return;
    auto* view = m_owner->m_mainView;
    if((m_rootView.isValid || m_autoView.isValid) && !m_owner->m_nodes.isEmpty() &&
       !view->viewport()->size().isEmpty()) {
        const auto middle = QRectF(view->viewport()->rect()).center();
        const auto center = view->viewportTransform().inverted().map(middle);
        const auto scale = view->transform().m11();
        // A disappearing scrollbar can shift the layout by half its width.
        // Only a scrollable axis can record panning by the user.
        const auto shifted = [scale](const QScrollBar* bar, double delta) {
            return bar->maximum()>bar->minimum() && qAbs(delta)*scale>1.5;
        };
        if(!m_autoView.isValid || !qFuzzyCompare(scale,m_autoView.scale) ||
           shifted(view->horizontalScrollBar(),center.x()-m_autoView.center.x()) ||
           shifted(view->verticalScrollBar(),center.y()-m_autoView.center.y()))
            m_rootView = {scale, center, true};
    }
    if(leaving) {
        if(m_rootView.isValid && restorableScale(m_rootView.scale))
            NMSDK::Gui::preferences().setValue(m_rootKey, QVariantList{m_rootView.scale, m_rootView.center});
        m_rootKey.clear();
        m_rootView = {};
        m_autoView = {};
    }
}

void UModernDiagramViewportManager::fitFreshRoot()
{
    if(m_rootKey.isEmpty() || m_rootView.isValid || !m_owner->m_componentName.isEmpty()) return;
    if(m_autoView.isValid) rememberRoot(false);
    if(m_rootView.isValid || m_owner->m_nodes.isEmpty()) return;
    const auto bounds = m_owner->m_scene->itemsBoundingRect();
    auto* view = m_owner->m_mainView;
    const auto area = view->maximumViewportSize() - QSize(36,36);
    if(area.isEmpty() || bounds.isEmpty()) return;
    const auto scale = qMin(DEFAULT_SCALE,qMin(area.width()/bounds.width(),area.height()/bounds.height()));
    m_autoView = {scale, bounds.center(), true};
    view->setTransform(QTransform::fromScale(scale,scale));
    view->centerOn(bounds.center());
}

void UModernDiagramViewportManager::restoreViewState(const QString& componentName)
{
    if(!m_owner || !m_owner->m_mainView || !m_owner->m_scene || m_owner->m_scene->items().isEmpty())
        return;
    if(componentName.isEmpty()) {
        const auto* app = m_owner->m_application;
        if(!app || app->GetProjectPath().empty()) return;
        const auto key = NMSDK::Gui::projectUiKey(QString::fromLocal8Bit(
            (app->GetProjectPath() + app->GetProjectFileName()).c_str())) + "RootDiagramView";
        if(key != m_rootKey) {
            m_rootKey = key;
            m_rootView = {};
            const auto saved = NMSDK::Gui::preferences().value(key).toList();
            if(saved.size() == 2 && saved.at(1).canConvert<QPointF>()) {
                const double scale = saved.at(0).toDouble();
                const auto center = saved.at(1).toPointF();
                if(restorableScale(scale) && m_owner->m_scene->sceneRect().contains(center))
                    m_rootView = {scale, center, true};
            }
        }
        m_autoView = {};
        if(!m_rootView.isValid) {
            fitFreshRoot();
            return;
        }
        auto* view = m_owner->m_mainView;
        view->setTransform(QTransform::fromScale(m_rootView.scale,m_rootView.scale));
        view->centerOn(m_rootView.center);
        return;
    }

    // Проверяем, есть ли сохраненное состояние для этого компонента
    if(m_viewStates.contains(componentName))
    {
        const UModernDiagramViewState& state = m_viewStates[componentName];
        if(state.isValid)
        {
            // Восстанавливаем масштаб
            m_owner->m_mainView->resetTransform();
            m_owner->m_mainView->scale(state.scale, state.scale);

            // Восстанавливаем центр
            m_owner->m_mainView->centerOn(state.center);

            // DEBUG: Commented out to reduce log flood - Logging for debugging viewport restoration
            // QTransform transform = m_owner->m_mainView->transform();
            // QString logMsg = QString("[UModernDiagramViewportManager::restoreViewState] Restored state for '%1': scale=%2, center=(%3, %4), transform.m11()=%5")
            //     .arg(componentName)
            //     .arg(state.scale)
            //     .arg(state.center.x()).arg(state.center.y())
            //     .arg(transform.m11());
            // MLog_LogMessageEx(RDK_GLOB_MESSAGE, RDK_EX_INFO, logMsg.toStdString().c_str(), 0);
            return;
        }
    }

    // Если сохраненного состояния нет, устанавливаем начальный масштаб
    QRectF bounds = m_owner->m_scene->itemsBoundingRect();
    if(!bounds.isNull())
    {
        QRectF padded = bounds.adjusted(-200, -200, 200, 200);
        m_owner->m_scene->setSceneRect(padded);

        // Устанавливаем начальный масштаб
        m_owner->m_mainView->resetTransform();
        m_owner->m_mainView->scale(DEFAULT_SCALE, DEFAULT_SCALE);

        // Центрируем на содержимом
        m_owner->m_mainView->centerOn(bounds.center());

        // Сохраняем это состояние
        UModernDiagramViewState state;
        state.scale = DEFAULT_SCALE;
        state.center = bounds.center();
        state.isValid = true;
        m_viewStates[componentName] = state;

        // DEBUG: Commented out to reduce log flood - Logging for debugging initial state setup
        // QTransform transform = m_owner->m_mainView->transform();
        // QString logMsg = QString("[UModernDiagramViewportManager::restoreViewState] Set initial state for '%1': bounds=(%2, %3, %4, %5), padded=(%6, %7, %8, %9), scale=%10, center=(%11, %12), transform.m11()=%13")
        //     .arg(componentName)
        //     .arg(bounds.x()).arg(bounds.y()).arg(bounds.width()).arg(bounds.height())
        //     .arg(padded.x()).arg(padded.y()).arg(padded.width()).arg(padded.height())
        //     .arg(DEFAULT_SCALE)
        //     .arg(state.center.x()).arg(state.center.y())
        //     .arg(transform.m11());
        // MLog_LogMessageEx(RDK_GLOB_MESSAGE, RDK_EX_INFO, logMsg.toStdString().c_str(), 0);
    }
}

void UModernDiagramViewportManager::resetZoom()
{
    if(!m_owner || !m_owner->m_mainView || !m_owner->m_scene || m_owner->m_scene->items().isEmpty())
        return;

    QRectF bounds = m_owner->m_scene->itemsBoundingRect();
    if(!bounds.isNull())
    {
        // Сбрасываем масштаб к начальному значению
        m_owner->m_mainView->resetTransform();
        m_owner->m_mainView->scale(DEFAULT_SCALE, DEFAULT_SCALE);

        // Центрируем на содержимом
        m_owner->m_mainView->centerOn(bounds.center());

        // Обновляем сохраненное состояние
        if(!m_owner->m_componentName.isEmpty())
        {
            UModernDiagramViewState state;
            state.scale = DEFAULT_SCALE;
            state.center = bounds.center();
            state.isValid = true;
            m_viewStates[m_owner->m_componentName] = state;
        }
    }
}

void UModernDiagramViewportManager::saveToSettings()
{
    if(!m_owner || !m_owner->m_application)
        return;

    // Сохраняем текущее состояние перед сохранением
    if(!m_owner->m_componentName.isEmpty())
    {
        saveCurrentViewState(m_owner->m_componentName);
    }

    RDK::writeProjectSettings(m_owner->m_application, [&](QSettings& settings) {
        settings.beginGroup("UModernDiagramWidget_ViewStates");

        // Сохраняем количество состояний
        settings.setValue("count", m_viewStates.size());

        // Сохраняем каждое состояние
        int index = 0;
        for(auto it = m_viewStates.begin(); it != m_viewStates.end(); ++it, ++index)
        {
            QString key = QString("component_%1").arg(index);
            settings.setValue(key + "_name", it.key());
            settings.setValue(key + "_scale", it.value().scale);
            settings.setValue(key + "_center_x", it.value().center.x());
            settings.setValue(key + "_center_y", it.value().center.y());
            settings.setValue(key + "_valid", it.value().isValid);
        }

        settings.endGroup();
    });
}

void UModernDiagramViewportManager::loadFromSettings()
{
    if(!m_owner || !m_owner->m_application)
        return;

    QSettings settings(QString::fromLocal8Bit(
                         m_owner->m_application->GetProjectPath().c_str())+"settings.qt",
                       QSettings::IniFormat);
    settings.beginGroup("UModernDiagramWidget_ViewStates");

    // Очищаем текущие состояния
    m_viewStates.clear();

    // Загружаем количество состояний
    int count = settings.value("count", 0).toInt();

    // Загружаем каждое состояние
    for(int i = 0; i < count; ++i)
    {
        QString key = QString("component_%1").arg(i);
        QString componentName = settings.value(key + "_name").toString();
        if(!componentName.isEmpty())
        {
            UModernDiagramViewState state;
            state.scale = settings.value(key + "_scale", DEFAULT_SCALE).toDouble();
            state.center.setX(settings.value(key + "_center_x", 0.0).toDouble());
            state.center.setY(settings.value(key + "_center_y", 0.0).toDouble());
            state.isValid = settings.value(key + "_valid", false).toBool();
            m_viewStates[componentName] = state;
        }
    }

    settings.endGroup();
}

QPushButton* UModernDiagramViewportManager::createProjectDescriptionButton(QWidget* parent)
{
    if(m_projectDescriptionButton)
        return m_projectDescriptionButton;

    m_projectDescriptionButton = new QPushButton(parent);
    UContextHelp::assign("designer.html#description", {m_projectDescriptionButton});
    QStyle* style = QApplication::style();
    if(style)
        m_projectDescriptionButton->setIcon(style->standardIcon(QStyle::SP_FileIcon));
    m_projectDescriptionButton->setIconSize(QSize(20, 20));
    m_projectDescriptionButton->setToolTip(QCoreApplication::translate("UModernDiagramViewportManager", "Project Description"));
    m_projectDescriptionButton->setFixedSize(32, 32);
    m_projectDescriptionButton->setEnabled(true);
    m_projectDescriptionButton->raise();

    if(m_owner)
    {
        QObject::connect(m_projectDescriptionButton, &QPushButton::clicked, m_owner, &UModernDiagramWidget::requestOpenProjectDescription);
    }

    updateOverlayButtonsStyle();

    QTimer::singleShot(0, parent, [this, parent]() {
        if((m_projectDescriptionButton || m_resetZoomButton) && parent)
            updateOverlayButtonsPosition(parent->width(), parent->height());
    });

    return m_projectDescriptionButton;
}

QPushButton* UModernDiagramViewportManager::createResetZoomButton(QWidget* parent)
{
    if(m_resetZoomButton)
        return m_resetZoomButton;

    m_resetZoomButton = new QPushButton(parent);
    UContextHelp::assign("modern-diagram.html#view", {m_resetZoomButton});
    QStyle* style = QApplication::style();
    if(style)
        m_resetZoomButton->setIcon(style->standardIcon(QStyle::SP_BrowserReload));
    m_resetZoomButton->setIconSize(QSize(20, 20));
    m_resetZoomButton->setToolTip(QCoreApplication::translate("UModernDiagramViewportManager", "Reset zoom"));
    m_resetZoomButton->setFixedSize(32, 32);
    updateOverlayButtonsStyle();
    m_resetZoomButton->raise();

    // Подключаем сигнал к слоту виджета
    if(m_owner)
    {
        QObject::connect(m_resetZoomButton, &QPushButton::clicked, m_owner, [this]() {
            resetZoom();
        });
    }

    // Позиционируем кнопки при первом создании
    QTimer::singleShot(0, parent, [this, parent]() {
        if(parent)
            updateOverlayButtonsPosition(parent->width(), parent->height());
    });

    return m_resetZoomButton;
}

QPushButton* UModernDiagramViewportManager::createClassesListButton(QWidget* parent)
{
    if(m_classesListButton)
        return m_classesListButton;

    m_classesListButton = new QPushButton(parent);
    UContextHelp::assign("modern-diagram.html#palette", {m_classesListButton});
    QStyle* style = QApplication::style();
    if(style)
        m_classesListButton->setIcon(style->standardIcon(QStyle::SP_FileDialogDetailedView));
    m_classesListButton->setIconSize(QSize(20, 20));
    m_classesListButton->setToolTip(QCoreApplication::translate("UModernDiagramViewportManager", "Component classes"));
    m_classesListButton->setFixedSize(32, 32);
    m_classesListButton->setCheckable(true);
    m_classesListButton->setChecked(false);
    m_classesListButton->raise();

    if(m_owner)
    {
        QObject::connect(m_classesListButton, &QPushButton::clicked, m_owner, &UModernDiagramWidget::requestToggleClassesList);
    }

    updateOverlayButtonsStyle();

    QTimer::singleShot(0, parent, [this, parent]() {
        if(parent)
            updateOverlayButtonsPosition(parent->width(), parent->height());
    });

    return m_classesListButton;
}

void UModernDiagramViewportManager::setClassesListButtonChecked(bool checked)
{
    if(m_classesListButton)
        m_classesListButton->setChecked(checked);
}

void UModernDiagramViewportManager::updateOverlayButtonsPosition(int width, int height)
{
    // Modern diagrams place the tools in the search row. Keep legacy overlays for other hosts.
    if(m_owner && m_owner->findChild<QWidget*>("diagramSearchLabel"))return;
    Q_UNUSED(height);
    const int margin = 10;
    const int buttonWidth = 32;   // ширина кнопки (горизонталь)
    const int buttonHeight = 32;  // высота кнопки (вертикаль)
    const int gap = 8;

    int x = width - margin - buttonWidth;
    int y = margin;
    // Сверху вниз: zoom, project description, classes
    if(m_resetZoomButton)
    {
        m_resetZoomButton->move(x, y);
        y += buttonHeight + gap;
    }
    if(m_projectDescriptionButton)
    {
        m_projectDescriptionButton->move(x, y);
        y += buttonHeight + gap;
    }
    if(m_classesListButton)
        m_classesListButton->move(x, y);
}

void UModernDiagramViewportManager::updateResetZoomButtonPosition(int width, int height)
{
    updateOverlayButtonsPosition(width, height);
}

void UModernDiagramViewportManager::updateOverlayButtonsStyle()
{
    UStyleManager* styleManager = UStyleManager::instance();
    QString themeName = styleManager->getThemeName();
    const int btn = qBound(26,UStyleManager::densitySpace(6),34);
    const int fontPx = qMax(14, UStyleManager::densitySpace(4));

    QString darkStyle =
            QStringLiteral(
            "QPushButton {"
            "    min-width: %1px; max-width: %1px; min-height: %1px; max-height: %1px;"
            "    padding: 0;"
            "    background-color: rgba(33, 37, 43, 220);"
            "    border: 1px solid #5C6370;"
            "    border-radius: 4px;"
            "    font-size: %2px;"
            "    color: #ABB2BF;"
            "}"
            "QPushButton:hover {"
            "    background-color: rgba(44, 49, 58, 240);"
            "    border-color: #61AFEF;"
            "    color: #61AFEF;"
            "}"
            "QPushButton:pressed {"
            "    background-color: rgba(30, 58, 95, 250);"
            "    border-color: #61AFEF;"
            "    color: #61AFEF;"
            "}").arg(btn).arg(fontPx);
    QString lightStyle =
            QStringLiteral(
            "QPushButton {"
            "    min-width: %1px; max-width: %1px; min-height: %1px; max-height: %1px;"
            "    padding: 0;"
            "    background-color: rgba(255, 255, 255, 200);"
            "    border: 1px solid #ccc;"
            "    border-radius: 4px;"
            "    font-size: %2px;"
            "    color: #374151;"
            "}"
            "QPushButton:hover {"
            "    background-color: rgba(240, 240, 240, 220);"
            "    border-color: #5B8DEF;"
            "    color: #1E40AF;"
            "}"
            "QPushButton:pressed {"
            "    background-color: rgba(220, 220, 220, 240);"
            "    border-color: #3B82F6;"
            "    color: #1E40AF;"
            "}").arg(btn).arg(fontPx);

    if(themeName == "Modern Dark" || themeName == "dark")
    {
        if(m_resetZoomButton)
            m_resetZoomButton->setStyleSheet(darkStyle);
        if(m_projectDescriptionButton)
            m_projectDescriptionButton->setStyleSheet(darkStyle);
        if(m_classesListButton)
            m_classesListButton->setStyleSheet(darkStyle);
    }
    else
    {
        if(m_resetZoomButton)
            m_resetZoomButton->setStyleSheet(lightStyle);
        if(m_projectDescriptionButton)
            m_projectDescriptionButton->setStyleSheet(lightStyle);
        if(m_classesListButton)
            m_classesListButton->setStyleSheet(lightStyle);
    }
}

void UModernDiagramViewportManager::updateResetZoomButtonStyle()
{
    updateOverlayButtonsStyle();
}
