#pragma once
#include "UHelpWindow.h"
#include <QApplication>
#include <QKeyEvent>
#include <QMenu>
#include <QMenuBar>
#include <QPointer>
#include <QToolButton>
#include <initializer_list>

// A scope owns only F1 events originating in its own widget tree. A nearer
// scope (e.g. an embedded editor) gets priority over the surrounding window.
class UContextHelp final : public QObject
{
    QWidget* root;
    RDK::UApplication* app;
    QString home,language;
public:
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
            window=new UHelpWindow(host,app);
            window->setObjectName("contextManual");
            window->setProperty("homeTopic",home);
            window->setLanguage(language);
        }
        window->showHelp(topic.isEmpty()?home:topic);
        window->show();window->raise();window->activateWindow();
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
        for(auto* w=target;w;w=w->parentWidget()){
            if(qobject_cast<UHelpWindow*>(w))return false;
            if(topic.isEmpty())topic=w->property("helpTopic").toString();
            if(w==root){
                ev->accept();
                if(ev->type()==QEvent::KeyPress && !key->isAutoRepeat()){
                    QPointer<UContextHelp> scope(this);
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
