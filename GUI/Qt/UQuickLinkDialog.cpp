#include "UQuickLinkDialog.h"
#include "UContextHelp.h"
#include <QHeaderView>
#include <QHash>
#include "../../Deploy/Include/rdk_cpp_init.h"
#include "../../Core/Engine/UNet.h"
#include <QMessageBox>

UQuickLinkDialog::UQuickLinkDialog(QWidget *parent, const QString& componentName, RDK::UApplication *app)
    : QDialog(parent)
    , m_componentName(componentName)
    , m_application(app)
{
    setWindowTitle(tr("Quick Link - Create Connection"));
    resize(800,500);
    setMinimumSize(440,300);

    // Создаем основной layout
    QVBoxLayout* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(6, 6, 6, 6);
    mainLayout->setSpacing(4);

    // Заголовок
    QLabel* headerLabel = new QLabel(tr("Select output (source) and input (target) to create a link:"));
    headerLabel->setWordWrap(true);
    mainLayout->addWidget(headerLabel);

    // Splitter для двух деревьев
    QSplitter* splitter = new QSplitter(Qt::Horizontal);

    // Левая панель - выходы (источники)
    QWidget* outputPanel = new QWidget();
    QVBoxLayout* outputLayout = new QVBoxLayout(outputPanel);
    outputLayout->setContentsMargins(0, 0, 0, 0);

    QLabel* outputLabel = new QLabel(tr("Outputs (Sources):"));
    outputLayout->addWidget(outputLabel);

    m_outputFilter = new QLineEdit();
    m_outputFilter->setPlaceholderText(tr("Filter outputs..."));
    outputLayout->addWidget(m_outputFilter);

    m_outputTree = new QTreeWidget();
    m_outputTree->setHeaderLabels({tr("Component"), tr("Property"), tr("Alias"), tr("Type")});
    m_outputTree->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_outputTree->setSelectionMode(QAbstractItemView::SingleSelection);
    outputLayout->addWidget(m_outputTree);

    splitter->addWidget(outputPanel);

    // Правая панель - входы (приемники)
    QWidget* inputPanel = new QWidget();
    QVBoxLayout* inputLayout = new QVBoxLayout(inputPanel);
    inputLayout->setContentsMargins(0, 0, 0, 0);

    QLabel* inputLabel = new QLabel(tr("Inputs (Targets):"));
    inputLayout->addWidget(inputLabel);

    m_inputFilter = new QLineEdit();
    m_inputFilter->setPlaceholderText(tr("Filter inputs..."));
    inputLayout->addWidget(m_inputFilter);

    m_inputTree = new QTreeWidget();
    m_inputTree->setHeaderLabels({tr("Component"), tr("Property"), tr("Alias"), tr("Connected")});
    m_inputTree->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_inputTree->setSelectionMode(QAbstractItemView::SingleSelection);
    inputLayout->addWidget(m_inputTree);

    splitter->addWidget(inputPanel);

    mainLayout->addWidget(splitter);

    // Кнопки
    QHBoxLayout* buttonLayout = new QHBoxLayout();
    m_preview = new QLabel(this);
    m_preview->setTextFormat(Qt::PlainText);
    m_preview->setWordWrap(true);
    m_preview->setMinimumWidth(0);
    buttonLayout->addWidget(m_preview,1);

    m_createButton = new QPushButton(tr("Create Link"));
    m_createButton->setToolTip(tr("Создать связь между выбранными свойствами / Connect the selected properties"));
    m_createButton->setEnabled(false);
    buttonLayout->addWidget(m_createButton);

    m_cancelButton = new QPushButton(tr("Cancel"));
    buttonLayout->addWidget(m_cancelButton);

    mainLayout->addLayout(buttonLayout);
    for (auto* action : {m_createButton, m_cancelButton}) {
        action->ensurePolished();
        action->setMinimumHeight(qMax(action->fontMetrics().height() + 10, action->sizeHint().height() + 4));
    }

    // Подключаем сигналы
    connect(m_outputFilter, &QLineEdit::textChanged, this, &UQuickLinkDialog::onFilterChanged);
    connect(m_inputFilter, &QLineEdit::textChanged, this, &UQuickLinkDialog::onFilterChanged);
    for (auto* tree : {m_outputTree, m_inputTree})
    {
        connect(tree, &QTreeWidget::currentItemChanged, this, &UQuickLinkDialog::validateSelection);
        connect(tree, &QTreeWidget::itemSelectionChanged, this, &UQuickLinkDialog::validateSelection);
        connect(tree, &QTreeWidget::itemCollapsed, this, &UQuickLinkDialog::validateSelection);
        connect(tree, &QTreeWidget::itemExpanded, this, &UQuickLinkDialog::validateSelection);
    }
    connect(m_createButton, &QPushButton::clicked, this, &UQuickLinkDialog::accept);
    connect(m_cancelButton, &QPushButton::clicked, this, &QDialog::reject);
    UContextHelp::assign("component-links-widget.html#quick", {m_outputFilter, m_inputFilter, m_outputTree, m_inputTree});
    UContextHelp::assign("component-links-widget.html#preview", {m_createButton, m_cancelButton, m_preview});

    // Заполняем списки
    populateOutputs();
    populateInputs();
    annotatePorts();
}

UQuickLinkDialog::~UQuickLinkDialog()
{
}

QString UQuickLinkDialog::getSelectedOutput() const
{
    if(m_selectedSourceComponent.isEmpty())
        return m_selectedSourceProperty;
    return getSourceComponent() + "." + m_selectedSourceProperty;
}

QString UQuickLinkDialog::getSourceComponent() const
{
    return m_componentName.isEmpty() || m_selectedSourceComponent.isEmpty()
        ?m_selectedSourceComponent:m_componentName+"."+m_selectedSourceComponent;
}

QString UQuickLinkDialog::getSourceProperty() const
{
    return m_selectedSourceProperty;
}

QString UQuickLinkDialog::getSelectedInput() const
{
    if(m_selectedTargetComponent.isEmpty())
        return m_selectedTargetProperty;
    return getTargetComponent() + "." + m_selectedTargetProperty;
}

QString UQuickLinkDialog::getTargetComponent() const
{
    return m_componentName.isEmpty() || m_selectedTargetComponent.isEmpty()
        ?m_selectedTargetComponent:m_componentName+"."+m_selectedTargetComponent;
}

QString UQuickLinkDialog::getTargetProperty() const
{
    return m_selectedTargetProperty;
}

void UQuickLinkDialog::onFilterChanged(const QString& text)
{
    QLineEdit* sender = qobject_cast<QLineEdit*>(QObject::sender());
    if(sender == m_outputFilter)
    {
        filterTree(m_outputTree, text);
    }
    else if(sender == m_inputFilter)
    {
        filterTree(m_inputTree, text);
    }
}

void UQuickLinkDialog::validateSelection()
{
    auto endpoint = [](QTreeWidget* tree, QString& component, QString& property) {
        component.clear();
        property.clear();
        auto* item = tree->currentItem();
        if (!item || !item->parent() || !item->isSelected() || item->isHidden() ||
            item->parent()->isHidden() || !item->parent()->isExpanded())
            return;
        component = item->data(0, Qt::UserRole).toString();
        property = item->data(1, Qt::UserRole).toString();
    };
    endpoint(m_outputTree, m_selectedSourceComponent, m_selectedSourceProperty);
    endpoint(m_inputTree, m_selectedTargetComponent, m_selectedTargetProperty);
    bool ready = !m_selectedSourceProperty.isEmpty() && !m_selectedTargetProperty.isEmpty();
    QString summary;
    if(ready)
    {
        summary=getSelectedOutput()+QStringLiteral(" → ")+getSelectedInput();
        try
        {
            // Use the same input/output and element-type checks as UConnector::ConnectToItem.
            auto model=RDK::GetModelLock(Core_GetSelectedChannelIndex());
            auto source=model->GetComponentL<RDK::UContainer>(getSourceComponent().toLocal8Bit().constData(),true);
            auto target=model->GetComponentL<RDK::UContainer>(getTargetComponent().toLocal8Bit().constData(),true);
            if(!source || !target)ready=false;
            else{
                auto output=RDK::dynamic_pointer_cast<RDK::UIPropertyOutput>(
                    source->FindProperty(m_selectedSourceProperty.toLocal8Bit().constData()));
                auto input=RDK::dynamic_pointer_cast<RDK::UIPropertyInput>(
                    target->FindProperty(m_selectedTargetProperty.toLocal8Bit().constData()));
                if(!input || !output)ready=false;
                else if(!input->CompareElemLanguageType(*output)){
                    summary+="\n"+tr("The input and output element types are incompatible.");
                    m_createButton->setEnabled(false);
                    m_preview->setText(summary);
                    return;
                }
                else if(auto matrix=RDK::dynamic_pointer_cast<RDK::UVBaseDataProperty<RDK::MDMatrix<double>>>(output)){
                    // Runtime shape can change. Do not prohibit connections on the basis of a snapshot.
                    try {
                        const auto& data=matrix->GetData();
                        if(data.GetRows()>0 && data.GetCols()>0)
                            summary+=tr("\nРазмер выхода / Output size %1 × %2").arg(data.GetRows()).arg(data.GetCols());
                    }catch(...){/* A lazy output may be unavailable before the first step. */}
                }
            }
        }
        catch(...){ready=false;}
        if(!ready)summary+="\n"+tr("The selected input or output is unavailable.");
    }
    m_createButton->setEnabled(ready);
    m_preview->setText(summary);
}

void UQuickLinkDialog::accept()
{
    validateSelection();
    if (m_createButton->isEnabled())
        QDialog::accept();
}

void UQuickLinkDialog::annotatePorts()
{
    QHash<QString,QStringList> sources, aliases;
    bool available=false;
    try
    {
        auto model=RDK::GetModelLock(Core_GetSelectedChannelIndex());
        auto net=m_componentName.isEmpty()
            ?RDK::dynamic_pointer_cast<RDK::UNet>(RDK::UEPtr<RDK::UContainer>(model.Get()))
            :model->GetComponentL<RDK::UNet>(m_componentName.toLocal8Bit().constData(),true);
        if(net){
            RDK::UStringLinksList links;
            net->GetLinks(links,net);
            for(int i=0;i<links.size();++i){
                const auto& link=links.GetData()[i];
                const auto output=QString::fromLocal8Bit((link.Item.Id+"."+link.Item.Name).c_str());
                for(const auto& input:link.Connector)
                    sources[QString::fromLocal8Bit((input.Id+"."+input.Name).c_str())].append(output);
            }
            for(const auto& pair:net->GetPropertyAliases()){
                const auto& alias=pair.second;
                aliases[QString::fromLocal8Bit((alias.ComponentPath+"."+alias.PropertyName).c_str())]
                    .append(QString::fromLocal8Bit(alias.AliasName.c_str()));
            }
            available=true;
        }
    }
    catch(...){available=false;}
    for(auto* tree:{m_inputTree,m_outputTree}){
        bool hasAlias=false;
        for(QTreeWidgetItemIterator it(tree);*it;++it){
            auto* item=*it;
            if(!item->parent())continue;
            const auto key=item->text(0)+"."+item->text(1);
            const auto full=m_componentName.isEmpty()?key:m_componentName+"."+key;
            const auto alias=aliases.value(key).join(", ");
            hasAlias|=!alias.isEmpty();
            item->setText(2,alias);
            QString tip=full;
            if(tree==m_inputTree){
                const auto names=sources.value(key,sources.value(full));
                const auto state=!available?tr("Unknown"):names.isEmpty()?tr("Free"):names.join(", ");
                item->setText(3,state);
                tip+="\n"+state;
            }
            for(int i=0;i<4;++i)item->setToolTip(i,tip);
        }
        tree->setColumnHidden(2,!hasAlias);
    }
}

void UQuickLinkDialog::populateOutputs()
{
    m_outputTree->clear();

    if(!m_application)
        return;

    // Получаем список компонентов
    std::string componentList = Model_GetComponentsNameList(m_componentName.toStdString().c_str());
    QStringList components = QString::fromStdString(componentList).split(",", Qt::SkipEmptyParts);

    // Добавляем компоненты и их выходы
    for(const QString& compName : components)
    {
        QString fullCompName = m_componentName.isEmpty() ? compName : m_componentName + "." + compName;

        // Получаем свойства компонента (выходы)
        std::string propsXml = Model_GetComponentProperties(fullCompName.toStdString().c_str(), ptPubOutput | ptOutput);

        // Парсим XML и добавляем свойства
        // Упрощенный вариант - создаем группу для компонента
        QTreeWidgetItem* compItem = new QTreeWidgetItem(m_outputTree);
        compItem->setText(0, compName);
        compItem->setExpanded(true);

        // Получаем список свойств
        std::string propsList = Model_GetComponentPropertiesLookupList(fullCompName.toStdString().c_str(), ptPubOutput | ptOutput);
        QStringList props = QString::fromStdString(propsList).split(",", Qt::SkipEmptyParts);

        for(const QString& prop : props)
        {
            QStringList parts = prop.split(":");
            if(parts.size() >= 1)
            {
                QString propName = parts[0].trimmed();

                QTreeWidgetItem* propItem = new QTreeWidgetItem(compItem);
                propItem->setText(0, compName);
                propItem->setText(1, propName);
                propItem->setText(2, ""); // Alias
                propItem->setText(3, "Output");

                // Сохраняем данные для использования при создании связи
                propItem->setData(0, Qt::UserRole, compName);
                propItem->setData(1, Qt::UserRole, propName);
            }
        }

        // Если у компонента нет выходов, удаляем его из дерева
        if(compItem->childCount() == 0)
        {
            delete compItem;
        }
    }
}

void UQuickLinkDialog::populateInputs()
{
    m_inputTree->clear();

    if(!m_application)
        return;

    // Получаем список компонентов
    std::string componentList = Model_GetComponentsNameList(m_componentName.toStdString().c_str());
    QStringList components = QString::fromStdString(componentList).split(",", Qt::SkipEmptyParts);

    // Добавляем компоненты и их входы
    for(const QString& compName : components)
    {
        QString fullCompName = m_componentName.isEmpty() ? compName : m_componentName + "." + compName;

        // Получаем свойства компонента (входы)
        QTreeWidgetItem* compItem = new QTreeWidgetItem(m_inputTree);
        compItem->setText(0, compName);
        compItem->setExpanded(true);

        // Получаем список свойств
        std::string propsList = Model_GetComponentPropertiesLookupList(fullCompName.toStdString().c_str(), ptPubInput | ptInput);
        QStringList props = QString::fromStdString(propsList).split(",", Qt::SkipEmptyParts);

        for(const QString& prop : props)
        {
            QStringList parts = prop.split(":");
            if(parts.size() >= 1)
            {
                QString propName = parts[0].trimmed();

                QTreeWidgetItem* propItem = new QTreeWidgetItem(compItem);
                propItem->setText(0, compName);
                propItem->setText(1, propName);
                propItem->setText(2, ""); // Alias
                propItem->setText(3, ""); // Connected status

                // Сохраняем данные для использования при создании связи
                propItem->setData(0, Qt::UserRole, compName);
                propItem->setData(1, Qt::UserRole, propName);
            }
        }

        // Если у компонента нет входов, удаляем его из дерева
        if(compItem->childCount() == 0)
        {
            delete compItem;
        }
    }
}

void UQuickLinkDialog::filterTree(QTreeWidget* tree, const QString& filter)
{
    for(int i = 0; i < tree->topLevelItemCount(); ++i)
    {
        QTreeWidgetItem* topItem = tree->topLevelItem(i);
        bool hasVisibleChildren = false;

        for(int j = 0; j < topItem->childCount(); ++j)
        {
            QTreeWidgetItem* childItem = topItem->child(j);
            bool matches = filter.isEmpty() ||
                           childItem->text(0).contains(filter, Qt::CaseInsensitive) ||
                           childItem->text(1).contains(filter, Qt::CaseInsensitive) ||
                           childItem->text(2).contains(filter, Qt::CaseInsensitive);

            childItem->setHidden(!matches);
            if(matches)
                hasVisibleChildren = true;
        }

        topItem->setHidden(!hasVisibleChildren && !filter.isEmpty());
    }
    if (tree->currentItem() && tree->currentItem()->isHidden())
        tree->setCurrentItem(nullptr);
    validateSelection();
}

QTreeWidgetItem* UQuickLinkDialog::createPropertyItem(const QString& componentName,
                                                       const QString& propertyName,
                                                       const QString& aliasName,
                                                       unsigned int propertyType,
                                                       bool isConnected)
{
    QTreeWidgetItem* item = new QTreeWidgetItem();
    item->setText(0, componentName);
    item->setText(1, propertyName);
    item->setText(2, aliasName);

    if(propertyType & ptOutput)
        item->setText(3, "Output");
    else if(propertyType & ptInput)
        item->setText(3, isConnected ? "Connected" : "");

    item->setData(0, Qt::UserRole, componentName);
    item->setData(1, Qt::UserRole, propertyName);
    item->setData(2, Qt::UserRole, propertyType);

    return item;
}

bool UQuickLinkDialog::areTypesCompatible(unsigned int outputType, unsigned int inputType)
{
    // Базовая проверка совместимости - выход должен быть Output, вход - Input
    // В будущем можно добавить проверку типов данных
    return (outputType & ptOutput) && (inputType & ptInput);
}
