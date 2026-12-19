#pragma once
#include "UHelpWindow.h"
#include <QApplication>
#include <QKeyEvent>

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
        QString topic;
        for(auto* w=qobject_cast<QWidget*>(obj);w;w=w->parentWidget()){
            if(qobject_cast<UHelpWindow*>(w))return false;
            if(topic.isEmpty())topic=w->property("helpTopic").toString();
            if(w==root){
                if(ev->type()==QEvent::KeyPress)open(topic,QApplication::activeModalWidget());
                ev->accept();
                return true;
            }
            if(w->property("helpScope").toBool())return false;
        }
        return false;
    }
};
