#pragma once
#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QPushButton>
#include <QVBoxLayout>

namespace NMSDK::Gui {
inline QDialogButtonBox::StandardButton projectDecision(QWidget* editor,const QString& prefix,
    const QString& title,const QString& message,QDialogButtonBox::StandardButtons options,
    QDialogButtonBox::StandardButton fallback)
{
    using Buttons=QDialogButtonBox;
    // A hidden window may be asked to save by a different active scenario.
    const auto isScenario=[&](QWidget* top){
        return top && top->isVisible() && (top==editor ||
            (qobject_cast<QMainWindow*>(top) && top->findChild<QMenu*>("scenarioMenu")));
    };
    QWidget* host=QApplication::activeWindow();
    if(!isScenario(host)){
        host=editor->isVisible()?editor:nullptr;
        if(!host)for(auto* top:QApplication::topLevelWidgets()){
            if(isScenario(top)){host=top;break;}
        }
    }
    QDialog panel(host);
    panel.setObjectName(prefix+(options==Buttons::Ok?"SaveWarning":"SaveQuestion"));
    panel.setWindowTitle(title);
    panel.setWindowFlag(Qt::WindowContextHelpButtonHint,false);
    auto* layout=new QVBoxLayout(&panel);
    layout->setContentsMargins(18,16,18,16);
    layout->setSpacing(18);
    auto* text=new QLabel(&panel);
    text->setTextFormat(Qt::PlainText);
    text->setWordWrap(true);
    text->setMinimumWidth(390);
    text->setText(message);
    layout->addWidget(text);
    auto* buttons=new Buttons(options,&panel);
    layout->addWidget(buttons);
    for(auto* button:buttons->buttons())
        if(auto* push=qobject_cast<QPushButton*>(button))push->setAutoDefault(false);
    auto* back=buttons->button(fallback);
    back->setDefault(true);
    back->setFocus();
    auto result=Buttons::NoButton;
    QObject::connect(buttons,&Buttons::clicked,&panel,[&](QAbstractButton* chosen){
        result=buttons->standardButton(chosen);
        panel.accept();
    });
    return panel.exec()==QDialog::Accepted?result:Buttons::NoButton;
}
} // namespace NMSDK::Gui
