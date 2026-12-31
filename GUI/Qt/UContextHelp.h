#pragma once
#include "UHelpWindow.h"
#include <QApplication>
#include <QGraphicsProxyWidget>
#include <QGraphicsView>
#include <QKeyEvent>
#include <QMenu>
#include <QMenuBar>
#include <QPointer>
#include <QToolButton>
#include <functional>
#include <initializer_list>

// A scope owns only F1 events originating in its own widget tree. A nearer
// scope (e.g. an embedded editor) gets priority over the surrounding window.
class UContextHelp final : public QObject
{
    QWidget* root;
    RDK::UApplication* app;
    QString home,language;
public:
    // A nested editor may supply a more precise reference for the current
    // field. Return false to keep normal topic handling, including menus.
    std::function<bool(QWidget*)> fieldHelp;
    UContextHelp(QWidget* widget,RDK::UApplication* application,QString start,QString lang)
        :QObject(widget),root(widget),app(application),home(start),language(lang)
    {
        root->setProperty("helpScope",true);
        qApp->installEventFilter(this);
    }
    static void assign(const char* topic,std::initializer_list<QObject*> objects)
    {
        const auto address=QString::fromLatin1(topic);
        for(auto* object:objects)if(object)object->setProperty("helpTopic",address);
    }
    void open(QString topic={},QWidget* modal=nullptr)
    {
        QWidget* host=modal?modal:root->window();
        auto* window=host->findChild<UHelpWindow*>("contextManual",Qt::FindDirectChildrenOnly);
        if(!window){
            window=new UHelpWindow(host,app,home);
            window->setObjectName("contextManual");
            window->setLanguage(language);
        }
        window->showHelp(topic.isEmpty()?home:topic);
        window->show();window->raise();window->activateWindow();
    }
private:
    // A widget embedded in a scene has no QWidget parent above its proxy.
    // The mini-map shares the scene. Only a single opted-in view may own F1.
    static QWidget* helpParent(QWidget* widget)
    {
        if(auto* parent=widget->parentWidget())return parent;
        auto* proxy=widget->graphicsProxyWidget();
        if(!proxy || !proxy->isVisible() || !proxy->scene())return nullptr;
        QGraphicsView* owner=nullptr;
        for(auto* view:proxy->scene()->views()){
            if(!view->property("helpProxyHost").toBool() || !view->isVisible() || !view->isInteractive())continue;
            if(owner)return nullptr;
            owner=view;
        }
        return owner;
    }
    static QString focusedTopic(QWidget* widget)
    {
        // The application filter also sees keys addressed to the view before
        // QGraphicsScene can pass them to its focused proxy.
        auto* view=qobject_cast<QGraphicsView*>(widget);
        if(!view || !view->property("helpProxyHost").toBool() || !view->scene())return {};
        auto* proxy=qgraphicsitem_cast<QGraphicsProxyWidget*>(view->scene()->focusItem());
        if(!proxy || !proxy->widget() || helpParent(proxy->widget())!=view)return {};
        return proxy->widget()->property("helpTopic").toString();
    }
protected:
    bool eventFilter(QObject* obj,QEvent* ev) override
    {
        if(ev->type()!=QEvent::KeyPress && ev->type()!=QEvent::ShortcutOverride)return false;
        const auto* key=static_cast<QKeyEvent*>(ev);
        if(key->key()!=Qt::Key_F1 || key->modifiers()!=Qt::NoModifier)return false;
        // Menus and tool buttons receive the event on behalf of an action.
        // Look up that action before walking towards the owning help scope.
        auto* target=qobject_cast<QWidget*>(obj);
        auto* menu=qobject_cast<QMenu*>(target);
        auto* bar=qobject_cast<QMenuBar*>(target);
        auto* button=qobject_cast<QToolButton*>(target);
        const auto* action=menu?menu->activeAction():bar?bar->activeAction():
                           button?button->defaultAction():nullptr;
        QString topic;
        if(action && action->isVisible() && !action->isSeparator())
            topic=action->property("helpTopic").toString();
        for(auto* w=target;w;w=helpParent(w)){
            if(qobject_cast<UHelpWindow*>(w))return false;
            if(topic.isEmpty())topic=focusedTopic(w);
            if(topic.isEmpty())topic=w->property("helpTopic").toString();
            if(w==root){
                ev->accept();
                if(ev->type()==QEvent::KeyPress && !key->isAutoRepeat()){
                    QPointer<UContextHelp> scope(this);
                    if(!menu && !bar && fieldHelp && fieldHelp(target))return true;
                    if(menu){
                        // Closing the outer popup dismisses the entire cascade
                        // without activating the highlighted command.
                        while(auto* parent=qobject_cast<QMenu*>(menu->parentWidget()))
                            menu=parent;
                        menu->hide();
                    } else if(bar)bar->setActiveAction(nullptr);
                    if(scope)scope->open(topic,QApplication::activeModalWidget());
                }
                return true;
            }
            if(w->property("helpScope").toBool())return false;
        }
        return false;
    }
};
