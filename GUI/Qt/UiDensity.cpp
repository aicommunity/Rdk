#include "UiDensity.h"
#include "WindowWorkArea.h"
#include <QActionGroup>
#include <QDialog>
#include <QMainWindow>
#include <QMenu>
#include <QScreen>
#include <QWindow>
#include <QTableView>
#include <QHeaderView>
#include <QToolBar>
#include <QTimer>
#include <QSplitter>
#include <QBoxLayout>
#include <QGridLayout>
#include <QFormLayout>
#include <QScopedValueRollback>
#include <QPointer>
#include <QPushButton>
#include <QStyle>
#include <QTreeView>
#include <QLineEdit>

namespace NMSDK::Gui {
UiDensityController* UiDensityController::instance() {
    static QPointer<UiDensityController> controller;
    if(!controller)controller=new UiDensityController(qApp);
    return controller;
}
UiDensityController::UiDensityController(QObject* app):QObject(app) {
    auto settings=preferences();
    int d=settings.value("Ui/v1/Density").toInt(), p=settings.value("Ui/v1/Plots").toInt();
    if(d>=0 && d<=2)density=UiDensity(d);
    if(p>=0 && p<=3)plots=PlotDensity(p);
    app->installEventFilter(this);
    auto watch=[this](QScreen* screen){
        connect(screen,&QScreen::availableGeometryChanged,this,[this]{refresh();});
        connect(screen,&QScreen::logicalDotsPerInchChanged,this,[this]{refresh();});
    };
    for(auto* s:qApp->screens())watch(s);
    connect(qApp,&QGuiApplication::screenAdded,this,watch);
    connect(qApp,&QGuiApplication::screenRemoved,this,[this]{QTimer::singleShot(0,this,[this]{refresh();});});
}
void UiDensityController::setMode(UiDensity mode) {
    density=mode;
    preferences().setValue("Ui/v1/Density",int(mode));
    refresh();
}
void UiDensityController::setPlotMode(PlotDensity mode) {
    plots=mode;
    preferences().setValue("Ui/v1/Plots",int(mode));
    refresh();
}
void UiDensityController::addMenu(QMenu* view,bool ru) {
    // Both laboratories supply a topic before constructing the submenus.
    const auto ownerTopic=view->menuAction()->property("helpTopic").toString();
    const auto topic=ownerTopic.isEmpty()?QStringLiteral("index.html#mode"):ownerTopic;
    auto choices=[this,view,topic](QString title,QStringList labels,bool plot){
        auto* menu=view->addMenu(title);
        menu->menuAction()->setProperty("helpTopic",topic);
        auto* group=new QActionGroup(menu);
        for(int i=0;i<labels.size();++i) {
            auto* action=menu->addAction(labels[i]);
            action->setProperty("helpTopic",topic);
            group->addAction(action);action->setCheckable(true);
            action->setObjectName(QString(plot?"plotDensity%1":"uiDensity%1").arg(i));
            connect(menu,&QMenu::aboutToShow,action,[=]{action->setChecked(i==(plot?int(plots):int(density)));});
            connect(action,&QAction::triggered,this,[=]{
                if(plot)setPlotMode(PlotDensity(i));else setMode(UiDensity(i));
            });
        }
    };
    choices(ru?"Плотность интерфейса":"Interface density",ru?QStringList{"Автоматически","Обычный","Компактный"}:
        QStringList{"Automatic","Normal","Compact"},false);
    choices(ru?"Вид графиков":"Chart display",ru?QStringList{"Автоматически","Подробный","Компактный","Мониторинг"}:
        QStringList{"Automatic","Detailed","Compact","Monitoring"},true);
}
void UiDensityController::rememberSplitter(QSplitter* split,const QString& name) {
    const auto key="Ui/v1/Components/Splitters/"+name;
    auto user=preferences();
    if(user.contains(key))split->restoreState(user.value(key).toByteArray());
    split->setOpaqueResize(false);
    connect(split,&QSplitter::splitterMoved,split,[split,key]{
        preferences().setValue(key,split->saveState());
    });
}
void UiDensityController::fit(QWidget* w) {
    if(!w->isWindow() || !w->windowHandle() || w->isMaximized() || w->isFullScreen() || w->isMinimized())return;
    auto* screen=w->windowHandle()->screen();
    if(!screen)return;
    const auto frame=w->frameGeometry();
    const auto target=fitWindowFrameToWorkArea(frame,screen->availableGeometry());
    if(target==frame)return;
    if(target.size()!=frame.size())w->resize(target.size()-(frame.size()-w->size()));
    w->move(target.topLeft());
}
void UiDensityController::polish(QWidget* w,bool compact) {
    if(w->property("uiOwnMetrics").toBool())return;
    if(qobject_cast<QTreeView*>(w) || qobject_cast<QLineEdit*>(w) || qobject_cast<QToolBar*>(w)) {
        if(w->property("uiTight").toBool()!=compact){
            w->setProperty("uiTight",compact);
            w->style()->unpolish(w);
            w->style()->polish(w);
            w->updateGeometry();
        }
    }
    if(auto* bar=qobject_cast<QToolBar*>(w)) {
        if(bar->iconSize().width()>1) {
            int side=qMax(compact?16:20,w->fontMetrics().height()-2);
            bar->setIconSize(QSize(side,side));
        }
    }
    if(auto* form=qobject_cast<QFormLayout*>(w->layout())) {
        if(!form->property("uiWrap").isValid())form->setProperty("uiWrap",int(form->rowWrapPolicy()));
        auto policy=QFormLayout::RowWrapPolicy(form->property("uiWrap").toInt());
        form->setRowWrapPolicy(compact && policy==QFormLayout::DontWrapRows?QFormLayout::WrapLongRows:policy);
    }
    if(auto* table=qobject_cast<QTableView*>(w)) {
        auto* h=table->verticalHeader();
        if(h && (!h->count() || h->sectionResizeMode(0)!=QHeaderView::ResizeToContents)) {
            h->setMinimumSectionSize(w->fontMetrics().height()+4);
            h->setDefaultSectionSize(qMax(compact?22:28,w->fontMetrics().height()+(compact?5:9)));
        }
    }
    if(auto* button=qobject_cast<QPushButton*>(w)) {
        if(button->maximumHeight()==QWIDGETSIZE_MAX && !button->text().isEmpty()) {
            auto min=button->property("uiMinHeight");
            if(!min.isValid())button->setProperty("uiMinHeight",min=button->minimumHeight());
            button->setMinimumHeight(qMax(min.toInt(),qMax(compact?24:30,button->fontMetrics().height()+6)));
        }
    }
    if(auto* l=w->layout();l && (qobject_cast<QBoxLayout*>(l)||qobject_cast<QGridLayout*>(l)||qobject_cast<QFormLayout*>(l))) {
        if(!l->property("uiMargins").isValid()) {
            const auto m=l->contentsMargins();
            l->setProperty("uiMargins",QRect(m.left(),m.top(),m.right(),m.bottom()));
            l->setProperty("uiGap",l->spacing());
        }
        const QRect m=l->property("uiMargins").toRect();
        auto cap=[compact](int n){return compact && n<=12?qMin(n,5):n;};
        l->setContentsMargins(cap(m.x()),cap(m.y()),cap(m.width()),cap(m.height()));
        const int gap=l->property("uiGap").toInt();
        if(gap>=0 && gap<=12)l->setSpacing(compact?qMin(gap,4):gap);
    }
}
void UiDensityController::apply(QWidget* root,bool force) {
    if(updating)return;
    QScopedValueRollback<bool> lock(updating,true);
    auto before=root->property("uiCompact");
    const auto key=QString("Ui/v1/Auto/")+root->metaObject()->className();
    if(!before.isValid() && density==UiDensity::Auto)before=preferences().value(key);
    QSize available=root->size();
    if(root->windowHandle() && root->windowHandle()->screen())
        available=available.boundedTo(root->windowHandle()->screen()->availableGeometry().size());
    bool compact=UiMetrics::compact(density,available,root->fontMetrics().height(),before.toBool());
    if(!force && root->property("uiCompact").isValid() && compact==before.toBool())return;
    if(density==UiDensity::Auto && (!before.isValid() || compact!=before.toBool()))
        preferences().setValue(key,compact);
    root->setProperty("uiCompact",compact);
    polish(root,compact);
    for(auto* w:root->findChildren<QWidget*>()) {
        if(w->window()!=root)continue;
        if(w->inherits("UWatchTab"))QMetaObject::invokeMethod(w,"refreshPresentation",Qt::QueuedConnection);
        if(w->isVisibleTo(root))polish(w,compact);
    }
}
void UiDensityController::refresh() {
    for(auto* w:QApplication::topLevelWidgets())if(w->isVisible() && (qobject_cast<QMainWindow*>(w)||qobject_cast<QDialog*>(w))) {
        apply(w,true);
        fit(w);
    }
}
bool UiDensityController::eventFilter(QObject* obj,QEvent* ev) {
    const auto type=ev->type();
    if(updating || (type!=QEvent::Show && type!=QEvent::Resize && type!=QEvent::FontChange &&
        type!=QEvent::ScreenChangeInternal))return false;
    auto* w=qobject_cast<QWidget*>(obj);
    if(!w)return false;
    if(!w->isWindow()) {
        if(type==QEvent::Show && w->inherits("UWatchTab"))
            QMetaObject::invokeMethod(w,"refreshPresentation",Qt::QueuedConnection);
        if(type==QEvent::Show && w->window()->property("uiCompact").isValid())
            polish(w,w->window()->property("uiCompact").toBool());
        return false;
    }
    if(!qobject_cast<QMainWindow*>(w) && !qobject_cast<QDialog*>(w))return false;
    if(type==QEvent::Resize && !w->isVisible())return false;
    if(type==QEvent::Show && w->windowHandle() && !w->windowHandle()->property("densityScreenHook").toBool()){
        w->windowHandle()->setProperty("densityScreenHook",true);
        connect(w->windowHandle(),&QWindow::screenChanged,w,[this,w]{
            QTimer::singleShot(0,w,[this,w]{if(w->isVisible()){apply(w,true);fit(w);}});
        });
    }
    apply(w,type!=QEvent::Resize);
    if(type!=QEvent::Resize)QTimer::singleShot(0,w,[w]{if(w->isVisible())fit(w);});
    return false;
}
}
