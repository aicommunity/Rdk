#ifndef UWATCH_H
#define UWATCH_H

#include <QMainWindow>
#include <QVector>
#include <QMessageBox>
#include <QDir>
#include <QDateTime>
#include <QPointer>

#include "NmsdkQtCompat.h"
#include "UWatchTab.h"
#include "Plot/WatchTemplateStore.h"
#include "UVisualControllerMainWidget.h"


QT_BEGIN_NAMESPACE
namespace Ui { class UWatch; }
QT_END_NAMESPACE

NMSDK_QT_CHARTS_USE_NS

class QScreen;

//////////////////////////////////////////////////////////////////////////////
// Отдельное окно для отображения графиков по заданному источнику данных
//////////////////////////////////////////////////////////////////////////////


class UWatch : public UVisualControllerMainWidget
{
    Q_OBJECT

public:
    UWatch(QWidget *parent = nullptr, RDK::UApplication* app = NULL);
    ~UWatch();
    UWatchTab *getCurrentTab();
    /// Create first tab if empty (LLM / host helpers).
    UWatchTab *ensureCurrentTab();
    int watchTabCount() const;
    UWatchTab *watchTabAt(int index) const;
    QString watchTabTitle(int index) const;
    int indexOfWatchTab(const UWatchTab *tab) const;
    bool movePanelBetweenTabs(UWatchTab *source, int panelIndex, int destinationTabIndex);
    void scheduleScreenFit();

    // Обновление интерфейса
    virtual void AUpdateInterface(void);

    // Возврат интерфейса в исходное состояние
    virtual void AClearInterface(void);

    // Метод, вызываемый после загрузки проекта
    virtual void AAfterLoadProject(void);

    // Метод, вызываемый перед закрытием проекта
    virtual void ABeforeCloseProject(void);

    // Метод, вызываемый перед сбросом модели
    virtual void ABeforeReset(void);

    // Метод, вызываемый после сброса модели
    virtual void AAfterReset(void);

    // Метод, вызываемый перед шагом расчета
    virtual void ABeforeCalculate(void);

    // Метод, вызываемый после шага расчета
    virtual void AAfterCalculate(void);

    // Сохраняет параметры интерфейса в xml
    virtual void ASaveParameters(RDK::USerStorageXML &xml);

    // Загружает параметры интерфейса из xml
    void LoadParameters(RDK::USerStorageXML &xml) override;
    void LoadFormPosition(RDK::USerStorageXML &xml) override;
    virtual void ALoadParameters(RDK::USerStorageXML &xml);
    
    // Обновление темы - применяет стили ко всем табам и графикам
    void updateTheme();

protected:
    bool event(QEvent* event) override;

private slots:
    void on_actionCreate_tab_triggered();
    void on_actionLayout_settings_triggered();
    void on_actionChart_settings_triggered();
    void on_actionSeries_settings_triggered();
    void on_actionSave_chart_triggered();
    void on_actionSave_all_charts_triggered();
    void on_actionQuick_save_triggered();
    void on_actionSave_watch_template_triggered();
    void on_actionLoad_watch_template_triggered();
    void on_tabWidget_tabCloseRequested(int index);


    void on_tabWidget_currentChanged(int index);

private:
    // Список табов с графиками
    QVector <UWatchTab*> tab;

    void createTab();
    void deleteTab(int index);
    void syncInspectorActions();
    void updateLegacyAction();
    void recoverLegacySeries();
    QAction* m_legacyAction = nullptr;
    QVector<NMSDK::Plot::LegacyWatchRow> m_legacyRows;
    bool m_russian = false;
    void fitToScreen();

    QPointer<QScreen> m_fitScreen;
    QMetaObject::Connection m_screenChanged;
    QMetaObject::Connection m_workAreaChanged;
    QMetaObject::Connection m_dpiChanged;
    bool m_screenFitScheduled = false;
    bool m_positionAfterTabs = false;

    Ui::UWatch *ui;
};
#endif // UWATCH_H
