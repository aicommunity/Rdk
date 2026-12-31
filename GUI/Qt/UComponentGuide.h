#pragma once

#include <QDialog>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMap>
#include <QScreen>
#include <QSet>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextDocument>
#include <QVBoxLayout>

// Local, read-only catalogue. The join uses the registered name AND library,
// never an instance name, a C++ implementation name or a position in the file.
class UComponentGuide final : public QDialog
{
    using Key = QPair<QString,QString>;
    struct Entry {
        QJsonObject type;
        QMap<QString,QJsonObject> fields;
    };
    QMap<Key,Entry> entries;
    QStringList libraries;
    QJsonObject families;
    bool english;
    QLineEdit* search;
    QListWidget* types;
    QListWidget* fields;
    QTextBrowser* details;
    QString preview;

    QString label(const char* ru,const char* en) const
    {
        return QString::fromUtf8(english ? en : ru);
    }
    static Key key(const QJsonObject& row)
    {
        return {row.value("library").toString(),row.value("registered").toString()};
    }
    static QJsonObject readJson(const QDir& dir,const QString& name)
    {
        QFile file(dir.filePath(name));
        if(!file.open(QIODevice::ReadOnly) || file.size()>16*1024*1024)return {};
        return QJsonDocument::fromJson(file.readAll()).object();
    }
    bool load(const QDir& dir)
    {
        const auto guide=readJson(dir,"ComponentGuide.json");
        const auto dictionary=readJson(dir,"properties.json");
        if(guide.value("schema").toInt()!=1 || guide.value("locale")!="ru" ||
           dictionary.value("version").toInt()!=1 || dictionary.value("language")!="ru")
            return false;
        families=guide.value("families").toObject();
        const auto components=guide.value("components").toArray();
        const auto groups=dictionary.value("components").toArray();
        for(const auto& item:components){
            const auto row=item.toObject();
            const auto id=key(row);
            if(id.first.isEmpty() || id.second.isEmpty() || entries.contains(id) ||
               row.value("purpose").toString().trimmed().isEmpty() ||
               !row.value("windows").isBool() || !row.value("linux").isBool() ||
               !families.value(row.value("family").toString()).isObject())return false;
            entries[id].type=row;
            if(!libraries.contains(id.first))libraries.append(id.first);
        }
        int count=0;
        QSet<Key> seen;
        for(const auto& group:groups){
            const auto row=group.toObject();
            const auto id=key(row);
            if(!entries.contains(id) || seen.contains(id) || !row.value("properties").isArray())
                return false;
            seen.insert(id);
            auto& target=entries[id].fields;
            const auto properties=row.value("properties").toArray();
            for(const auto& item:properties){
                const auto field=item.toObject();
                const auto name=field.value("property").toString();
                const auto scope=field.value("scope").toString();
                if(name.isEmpty() || target.contains(name) || !field.value("unit").isString() ||
                   !field.value("limits").isString() || !field.value("meaning").isString() ||
                   (scope!="base" && scope!="family" && scope!="type" && scope!="gap") ||
                   (scope!="gap" && field.value("meaning").toString().trimmed().isEmpty()))return false;
                target.insert(name,field);
                ++count;
            }
        }
        // Reject incomplete packages rather than quietly dropping entries.
        return seen.size()==entries.size() && entries.size()==325 && count==9680;
    }
    Key selected() const
    {
        const auto* item=types->currentItem();
        if(!item)return {};
        return {item->data(Qt::UserRole).toString(),item->data(Qt::UserRole+1).toString()};
    }
    QStringList terms() const
    {
        auto text=search->text();
        text.replace('.',' ').replace('/',' ');
        return text.simplified().split(' ');
    }
    static bool matches(const QString& text,const QStringList& terms)
    {
        for(const auto& word:terms)
            if(!text.contains(word,Qt::CaseInsensitive))return false;
        return true;
    }
    static QString names(const Key& id,const Entry& entry)
    {
        return id.first+" "+id.second+" "+entry.type.value("cpp").toString();
    }
    void listTypes(const Key& requested={},const QString& field={})
    {
        const QSignalBlocker block(types);
        types->clear();
        const auto words=terms();
        int current=-1;
        for(auto it=entries.cbegin();it!=entries.cend();++it){
            const auto& id=it.key();
            // A full library name is a qualifier. In particular, BasicLib
            // should not also return the entries of CvBasicLib.
            bool otherLibrary=false;
            for(const auto& word:words)
                if(libraries.contains(word,Qt::CaseInsensitive) && word.compare(id.first,Qt::CaseInsensitive)!=0)
                    otherLibrary=true;
            if(otherLibrary)continue;
            const auto prefix=names(id,it.value());
            if(!matches(prefix,words)){
                bool found=false;
                const auto& properties=it->fields;
                for(auto p=properties.cbegin();p!=properties.cend();++p){
                    if(matches(prefix+" "+p.key(),words)){found=true;break;}
                }
                if(!found)continue;
            }
            if(id==requested)current=types->count();
            auto* item=new QListWidgetItem(id.second+"\n"+id.first,types);
            item->setData(Qt::UserRole,id.first);
            item->setData(Qt::UserRole+1,id.second);
            item->setToolTip(id.first+" / "+id.second);
        }
        if(current<0 && requested.first.isEmpty() && requested.second.isEmpty() && types->count())
            current=0;
        types->setCurrentRow(current);
        listFields(field);
        if(current<0 && types->count())
            details->setPlainText(label("Выбранного типа нет в справочнике. Выберите другой тип в списке.",
                                        "No exact catalogue entry for this selection. Choose a type from the list."));
    }
    void listFields(const QString& requested={})
    {
        const QSignalBlocker block(fields);
        fields->clear();
        const auto id=selected();
        const auto entry=entries.constFind(id);
        if(entry==entries.cend()){
            details->setPlainText(label("Ничего не найдено. Проверьте имена или очистите поиск.",
                                        "No matches. Check the names or clear the search."));
            return;
        }
        const auto prefix=names(id,entry.value());
        const auto words=terms();
        int current=-1;
        for(auto it=entry->fields.cbegin();it!=entry->fields.cend();++it){
            if(!matches(prefix+" "+it.key(),words))continue;
            if(it.key()==requested)current=fields->count();
            fields->addItem(it.key());
        }
        if(current<0 && requested.isEmpty() && fields->count() && !matches(prefix,words))
            current=0;
        fields->setCurrentRow(current);
        describe(current<0 && !requested.isEmpty());
    }
    void describe(bool missing=false)
    {
        const auto id=selected();
        const auto entry=entries.constFind(id);
        if(entry==entries.cend())return;
        const auto& type=entry->type;
        const auto family=families.value(type.value("family").toString()).toObject();
        const auto property=fields->currentItem() ? fields->currentItem()->text() : QString();
        const auto field=entry->fields.value(property);
        // No hyperlinks, application paths, markup or remote resources from the catalogue.
        QString html;
        const auto paragraph=[&](const QString& title,const QString& text){
            if(!text.isEmpty())html+="<p>"+(title.isEmpty()?QString():"<b>"+title.toHtmlEscaped()+"</b><br>")+
                                    text.toHtmlEscaped()+"</p>";
        };
        html+="<p>"+id.first.toHtmlEscaped()+"</p><h2>"+id.second.toHtmlEscaped()+"</h2>";
        if(missing)
            paragraph({},label("Это свойство не описано для выбранного типа.",
                               "The selected property is undocumented for this type."));
        if(!field.isEmpty()){
            html+="<h3>"+property.toHtmlEscaped()+"</h3>";
            const auto scope=field.value("scope").toString();
            if(scope=="gap")
                paragraph({},label("Назначение свойства пока не подтверждено.","The purpose of this property is unconfirmed."));
            else{
                paragraph({},field.value("meaning").toString());
                paragraph(label("Единица измерения","Unit"),field.value("unit").toString());
                paragraph(label("Условия и ограничения","Conditions and limits"),field.value("limits").toString());
                if(scope=="base")
                    paragraph({},label("Общее описание унаследованного свойства.",
                                       "Common description of an inherited property."));
                if(scope=="family")
                    paragraph({},label("Описание относится к семейству компонентов.",
                                       "Description at component family level."));
            }
            preview=html;
            html+="<hr>";
        }
        paragraph(label("Назначение компонента","Component purpose"),type.value("purpose").toString());
        paragraph(label("Особенности типа","Type-specific notes"),type.value("limit").toString());
        paragraph(family.value("title").toString(),family.value("purpose").toString());
        paragraph(label("Ограничения семейства","Family limitations"),family.value("limit").toString());
        QStringList platforms;
        if(type.value("windows").toBool())platforms<<"Windows";
        if(type.value("linux").toBool())platforms<<"Linux";
        paragraph(label("Регистрация в исходном коде","Source registration"),platforms.join(", "));
        paragraph({},label("Состав установленной версии может отличаться.",
                           "Your installed version may include a different set of types."));
        details->setHtml(html);
        details->moveCursor(QTextCursor::Start);
    }

public:
    UComponentGuide(QWidget* parent,const QDir& dir,bool en)
        :QDialog(parent),english(en)
    {
        setObjectName("componentGuide");
        setProperty("helpScope",true);
        setWindowTitle(label("Справочник компонентов","Component reference · Russian"));
        resize(QSize(950,680).boundedTo(QGuiApplication::primaryScreen()->availableSize()*0.9));
        auto* layout=new QVBoxLayout(this);
        auto* heading=new QLabel(label("Поиск по библиотеке, типу компонента и свойству",
                                      "Search by library, component type and property. Descriptions are in Russian."),this);
        heading->setWordWrap(true);
        layout->addWidget(heading);
        search=new QLineEdit(this);
        search->setObjectName("componentGuideSearch");
        search->setAccessibleName(heading->text());
        search->setClearButtonEnabled(true);
        search->setPlaceholderText("PulseLibrary NArticleNeuron Gain");
        layout->addWidget(search);
        auto* splitter=new QSplitter(Qt::Horizontal,this);
        splitter->setChildrenCollapsible(false);
        layout->addWidget(splitter,1);
        auto* side=new QWidget(splitter);
        auto* column=new QVBoxLayout(side);
        column->setContentsMargins(0,0,0,0);
        const auto addList=[&](const char* name,const QString& caption){
            auto* title=new QLabel(caption,side);
            auto* list=new QListWidget(side);
            list->setObjectName(name);
            list->setAccessibleName(caption);
            list->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
            list->setTextElideMode(Qt::ElideNone);
            title->setBuddy(list);
            column->addWidget(title);
            column->addWidget(list,1);
            return list;
        };
        types=addList("componentGuideTypes",label("Тип и библиотека","Type and library"));
        fields=addList("componentGuideFields",label("Свойства","Properties"));
        details=new QTextBrowser(splitter);
        details->setObjectName("componentGuideDetails");
        details->setAccessibleName(windowTitle());
        details->setOpenLinks(false);
        details->setOpenExternalLinks(false);
        details->document()->setDocumentMargin(15);
        splitter->setStretchFactor(1,1);
        splitter->setSizes({285,615});
        setTabOrder(search,types);
        setTabOrder(types,fields);
        setTabOrder(fields,details);
        if(!load(dir)){
            entries.clear();
            search->setEnabled(false);
            details->setPlainText(label("Справочник недоступен. Проверьте комплект русской справки.",
                                        "Reference unavailable. Check the Russian help package."));
            return;
        }
        connect(search,&QLineEdit::textChanged,this,[this]{listTypes();});
        connect(types,&QListWidget::currentRowChanged,this,[this]{listFields();});
        connect(fields,&QListWidget::currentRowChanged,this,[this]{describe();});
    }
    QString fieldPreview() const
    {
        return preview.isEmpty() ? details->toPlainText().toHtmlEscaped() : preview;
    }
    void selectEntry(const QString& library,const QString& type,const QString& property)
    {
        preview.clear();
        if(entries.isEmpty())return;
        const QSignalBlocker block(search);
        search->clear();
        listTypes({library,type},property);
        if(library.isEmpty() || type.isEmpty()){
            preview.clear();
            types->setCurrentRow(-1);
            details->setPlainText(label("Не удалось определить тип. Выберите его в списке или повторите вызов из инспектора.",
                                        "Type unavailable. Select it from the list or try again from the inspector."));
        }
    }
};
