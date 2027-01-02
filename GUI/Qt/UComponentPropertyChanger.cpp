#include "UComponentPropertyChanger.h"
#include "UComponentPropertySelectionWidget.h"
#include "UComponentGuide.h"
#include "UContextHelp.h"
#include "ui_UComponentPropertyChanger.h"
#include <QLocale>
#include <QToolTip>
#include <QSettings>

namespace {
QPair<QString,QString> guideKey(int channel,const QString& component)
{
  if(channel<0)return {};
  auto model=RDK::GetModelLockTimeout(channel,50);
  if(!model)return {};
  const auto selected=component.isEmpty() ? RDK::UEPtr<RDK::UContainer>(model.Get()) :
      model->GetComponentL(component.toLocal8Bit().constData(),true);
  if(!selected)return {};
  auto storage=RDK::GetStorageLock(channel);
  if(!storage)return {};
  const auto name=storage->FindClassName(selected->GetClass());
  const auto library=storage->FindCollection(name);
  if(!library)return {};
  return {QString::fromStdString(library->GetName()),QString::fromStdString(name)};
}
}

UComponentPropertyChanger::UComponentPropertyChanger(QWidget *parent, RDK::UApplication *app) :
  UVisualControllerWidget(parent, app),
  ui(new Ui::UComponentPropertyChanger)
{
  ui->setupUi(this);

  UpdateInterval = 0;
  setAccessibleName("UComponentPropertyChanger");
  propertyXML = NULL;

  componentsList = new UComponentsListWidgetModern(this, application);
  componentsList->setAccessibleName(accessibleName() + "_componentsList");
  ui->verticalLayoutComponentsList->addWidget(componentsList);

  // Тулбар внизу: отдельные действия без кнопки Set (значение правится в дереве)
  ui->toolBarControll->addAction(ui->actionSetGlobal);
  ui->toolBarControll->addAction(ui->actionSetGlobalOwner);
  ui->toolBarControll->addAction(ui->actionReload);
  ui->toolBarControll->addAction(ui->actionShowXML);
  UContextHelp::assign("component-property-editor.html", {this});
  UContextHelp::assign("component-property-editor.html#global", {ui->actionSetGlobal, ui->actionSetGlobalOwner});
  UContextHelp::assign("component-property-editor.html#reload", {ui->actionReload});
  UContextHelp::assign("component-property-editor.html#xml", {ui->actionShowXML});
  connect(ui->actionReload, SIGNAL(triggered()), componentsList, SLOT(reloadPropertys()));
  connect(ui->actionSetGlobal, SIGNAL(triggered()), this, SLOT(actionSetGlobal()));
  connect(ui->actionSetGlobalOwner, SIGNAL(triggered()), this, SLOT(actionSetGlobalOwner()));
  connect(ui->actionShowXML, SIGNAL(triggered()), this, SLOT(actionShowXML()));

  connect(componentsList, SIGNAL(selectedPropertyValue(QString)), this, SLOT(updateCurrentPropertyValue(QString)));

  auto language=qEnvironmentVariable("NMSDK_TRAINING_LANGUAGE");
  if(language.isEmpty())
    language=QSettings("NeuroModeler","NeuroModeler").value("Startup/Language").toString();
  if(language!="en" && language!="ru")
    language=QLocale::system().language()==QLocale::Russian ? "ru" : "en";
  const bool en=language=="en";
  auto* reference=new QToolButton(this);
  reference->setObjectName("componentGuideButton");
  reference->setText("F1");
  reference->setFocusPolicy(Qt::NoFocus);
  reference->setToolTip(en ? QStringLiteral("Component and property reference (Russian)") :
                         QStringLiteral("Справочник компонентов и свойств"));
  reference->setAccessibleName(reference->toolTip());
  ui->horizontalLayoutToolbar->insertWidget(0,reference);
  auto* context=new UContextHelp(this,application,"index.html",language);
  context->fieldHelp=[this,reference,en,view=QPointer<UComponentGuide>()](QWidget* target) mutable {
    QTreeWidget* tree=nullptr;
    bool inside=false;
    for(auto* w=target;w && w!=this;w=w->parentWidget()){
      if(w==componentsList)inside=true;
      if(!tree)tree=qobject_cast<QTreeWidget*>(w);
    }
    if(target!=reference && (!tree || !inside ||
       !tree->currentItem() || !tree->currentItem()->isSelected()))return false;

    // Favorites can belong to a nested component. A component tree row, on
    // the other hand, must never inherit the last selected property.
    const bool typeOnly=qobject_cast<UComponentListTreeWidgetModern*>(tree)!=nullptr;
    const auto path=typeOnly ? tree->currentItem()->data(0,Qt::UserRole).toString() :
                              componentsList->getSelectedComponentLongName();
    const auto field=typeOnly ? QString() : componentsList->getSelectedPropertyName();
    const auto id=componentsList->hasSelectedComponent() ?
        guideKey(componentsList->getWorkChannelIndex(),path) : QPair<QString,QString>();
    if(typeOnly && tree->window()->windowType()==Qt::Popup)tree->window()->hide();
    if(!view){
      const auto root=UHelpWindow::manualRoot(application);
      view=new UComponentGuide(this,QDir(root+"/ru/components"),en);
    }
    view->selectEntry(id.first,id.second,field);
    // Losing focus normally commits a property delegate. F1 must not do so.
    auto* line=qobject_cast<QLineEdit*>(QApplication::focusWidget());
    if(auto* edit=qobject_cast<QLineEdit*>(target))line=edit;
    if(line && componentsList->isAncestorOf(line)){
      // Showing even a non-activating dialog can commit a delegate on Qt.
      // Keep the focus in the editor and display just this property's text.
      QToolTip::showText(line->mapToGlobal(line->rect().bottomLeft()),
                         "<qt>"+view->fieldPreview()+"</qt>",line,QRect(),30000);
      return true;
    }
    view->show();
    view->raise();
    view->activateWindow();
    return true;
  };
  connect(reference,&QToolButton::clicked,this,[context,reference]{context->fieldHelp(reference);});

  ALoadParameters();
}

UComponentPropertyChanger::~UComponentPropertyChanger()
{
  delete ui;
}

void UComponentPropertyChanger::ASaveParameters()
{
  if(!application) return;

  if(componentsList)
    componentsList->ASaveParameters();
}

void UComponentPropertyChanger::ALoadParameters()
{
  if(!application) return;

  if(componentsList)
    componentsList->ALoadParameters();
}

void UComponentPropertyChanger::actionSetGlobal()
{
  if(emptySeletion())
    return;

  UComponentPropertySelectionWidget dialog(this, 3, application);
  UContextHelp::assign("component-property-editor.html#global", {&dialog});
  QString selected_component_name;
  dialog.setModal(true);
  if (dialog.exec())
  {
       selected_component_name = dialog.componentsList->getSelectedComponentLongName();
  }
  else
   return;

  const char *className = Model_GetComponentClassName(componentName.toLocal8Bit());

  Model_SetGlobalComponentPropertyValue(
              selected_component_name.toLocal8Bit(),
              className,
              propertyName.toLocal8Bit(),
              m_currentPropertyValue.toLocal8Bit());

  Engine_FreeBufString(className);

  componentsList->reloadPropertys();
}

void UComponentPropertyChanger::actionSetGlobalOwner()
{
  if(emptySeletion())
    return;

  UComponentPropertySelectionWidget dialog(this, 3, application);
  UContextHelp::assign("component-property-editor.html#global", {&dialog});
  QString selected_component_name;
  dialog.setModal(true);
  if (dialog.exec())
  {
       selected_component_name = dialog.componentsList->getSelectedComponentLongName();
  }
  else
   return;


  const char *pClassName = Model_GetComponentClassName(componentName.toLocal8Bit());
  std::string className = pClassName;
  Engine_FreeBufString(pClassName);

  QStringList list = componentName.split(".");
  list.pop_back();
  QString ownerComponentName = list.join(".");

  const char *pOwnerClassName = Model_GetComponentClassName(ownerComponentName.toLocal8Bit());
  std::string ownerClassName = pOwnerClassName;
  Engine_FreeBufString(pOwnerClassName);


  Model_SetGlobalOwnerComponentPropertyValue(
              selected_component_name.toLocal8Bit(),
              className.c_str(),
              ownerClassName.c_str(),
              propertyName.toLocal8Bit(),
              m_currentPropertyValue.toLocal8Bit());



  componentsList->reloadPropertys();
}

void UComponentPropertyChanger::actionShowXML()
{
  componentName = componentsList->getSelectedComponentLongName();

  if(componentName.isEmpty())
    return;

  if(!propertyXML)
  {
    propertyXML = new UPropertyXMLWidget(this);
    UContextHelp::assign("component-property-editor.html#xml", {propertyXML});
    connect(propertyXML, &UPropertyXMLWidget::propertiesApplied, this, [this]() {
      if(componentsList)
        componentsList->reloadPropertys(true);
    });
  }
  propertyXML->initWidget(componentName, componentsList->currentPropertyXmlMask());
  propertyXML->show();
}

void UComponentPropertyChanger::updateCurrentPropertyValue(QString value)
{
  m_currentPropertyValue = value;
}

bool UComponentPropertyChanger::emptySeletion()
{
  componentName = componentsList->getSelectedComponentLongName();
  propertyName = componentsList->getSelectedPropertyName();

  if(propertyName.isEmpty())
    return true;

  return false;
}
