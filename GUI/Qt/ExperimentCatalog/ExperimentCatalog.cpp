#include "ExperimentCatalog.h"
#include <algorithm>
#include <cmath>
namespace NMSDK::experiments {
ArchiveKind archiveKind(const QJsonObject& o){
    if(o["schema"]=="pulse.experiment/1")return ArchiveKind::Training;
    if(o["format"]=="NeuronLab/1")return ArchiveKind::Neuron;
    return ArchiveKind::Unknown;
}
void ExperimentCatalogModel::assign(const QJsonObject& input){
    data=input;cards.clear();
    auto papers=input["publications"].toArray().toVariantList();
    // Preserve the editorial order within each publication year.
    std::stable_sort(papers.begin(),papers.end(),[](const QVariant& a,const QVariant& b){
        return a.toMap().value("year").toInt()>b.toMap().value("year").toInt();
    });
    data["publications"]=QJsonArray::fromVariantList(papers);
    for(auto c:data["projects"].toArray())cards.insert(c.toObject()["name"].toString(),c.toObject());
}
QJsonObject ExperimentCatalogModel::byId(QString collection,QString id)const{
    for(auto c:data[collection].toArray())if(c.toObject()["id"].toString()==id)return c.toObject();
    return {};
}
ExperimentArticleWidget::ExperimentArticleWidget(){
    setOpenExternalLinks(true);
    document()->setDocumentMargin(9);
    setMinimumSize(100,65);
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
}
void ExperimentArticleWidget::showMarkdown(const QString& path){
    QFile file(path);
    if(!file.open(QFile::ReadOnly)){setPlainText(file.errorString());return;}
    document()->setBaseUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()+"/"));
    QString md=QString::fromUtf8(file.readAll());
    md.remove(QRegularExpression("<!--.*?-->",QRegularExpression::DotMatchesEverythingOption));
    setMarkdown(md);
}
void ExperimentHistoryWidget::addStudy(QString label,QString path){
    auto item=new QListWidgetItem(label,this);item->setData(Qt::UserRole,path);item->setToolTip(path);
    if(!QFileInfo::exists(path))item->setFlags(Qt::NoItemFlags);
}
void ExperimentCatalogWidget::guard(const std::function<void()>& f){
    try{ f(); }catch(const std::exception& e){if(error)error(QString::fromUtf8(e.what()));}
}
namespace {
// A splitter may offer less than the horizontal size hint after a font
// change. Measure the two groups independently of the current direction.
class AdaptiveBar final : public QWidget {
    void arrange(){
        if(row->count()!=2)return;
        auto left=row->itemAt(0)->widget(),right=row->itemAt(1)->widget();
        int required=left->sizeHint().width()+row->spacing();
        if(qobject_cast<QTabBar*>(left))
            required+=right->minimumSizeHint().width()+fontMetrics().horizontalAdvance("0000000000");
        else required+=right->sizeHint().width();
        const auto direction=width()<required?QBoxLayout::TopToBottom:QBoxLayout::LeftToRight;
        if(row->direction()!=direction){
            row->setDirection(direction);
            updateGeometry();
        }
    }
protected:
    void resizeEvent(QResizeEvent* ev)override{QWidget::resizeEvent(ev);arrange();}
    void showEvent(QShowEvent* ev)override{QWidget::showEvent(ev);arrange();}
    void changeEvent(QEvent* ev)override{
        QWidget::changeEvent(ev);
        if(ev->type()==QEvent::FontChange || ev->type()==QEvent::StyleChange)
            QTimer::singleShot(0,this,[this]{arrange();});
    }
public:
    QHBoxLayout* row;
    explicit AdaptiveBar(QVBoxLayout* owner):row(new QHBoxLayout(this)){
        row->setContentsMargins(0,0,0,0);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        owner->addWidget(this);
    }
};

QIcon starIcon(bool filled,const QPalette& pal){
    QIcon icon;
    const QColor stroke=filled?QColor("#d48a10"):pal.color(QPalette::ButtonText);
    const QColor fill=filled?QColor("#e8a825"):Qt::transparent;
    for(int px:{16,32}){
        QPixmap pm(px,px);pm.fill(Qt::transparent);
        QPainter p(&pm);p.setRenderHint(QPainter::Antialiasing);
        QPolygonF star;
        const double cx=px*.5,cy=px*.5,rOut=px*.42,rIn=px*.19;
        for(int i=0;i<10;++i){
            const double angle=-3.14159265358979323846/2.+i*3.14159265358979323846/5.;
            const double r=(i%2)?rIn:rOut;
            star<<QPointF(cx+r*std::cos(angle),cy+r*std::sin(angle));
        }
        p.setPen(QPen(stroke,px/12.,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.setBrush(fill);p.drawPolygon(star);
        icon.addPixmap(pm);
    }
    return icon;
}

class CatalogCommand final : public QPushButton {
    const QString original;
public:
    explicit CatalogCommand(const QString& caption):QPushButton(caption),original(caption){}
    QSize sizeHint()const override{
        auto size=QPushButton::sizeHint();
        int caption=fontMetrics().horizontalAdvance(original);
        if(objectName()=="favourite"){
            caption=qMax(caption,fontMetrics().horizontalAdvance(original.endsWith("Favourite")?
                QString::fromUtf8("Favourite"):QString::fromUtf8("В избранное")));
            caption=qMax(caption,fontMetrics().horizontalAdvance(original.endsWith("Favourite")?
                QString::fromUtf8("In favourites"):QString::fromUtf8("В избранном")));
        }
        int iconPad=icon().isNull()?0:(iconSize().width()+6);
        return size.expandedTo(QSize(caption+26+iconPad,fontMetrics().height()+10));
    }
    QSize minimumSizeHint()const override{return sizeHint();}
};
}
QPushButton* ExperimentCatalogWidget::button(QLayout* l,QString title,std::function<void()> f,QString id){
    auto b=new CatalogCommand(title);b->setObjectName(id);
    b->setSizePolicy(QSizePolicy::Minimum,QSizePolicy::Fixed);
    connect(b,&QPushButton::clicked,this,[this,f]{guard(f);});l->addWidget(b);return b;
}
namespace {
enum CatalogPage { Papers, Topics, Configs, Favourites, History };
bool isSeriesVariant(const QJsonObject& config){
    const auto n=config["name"].toString();
    static const QSet<QString> exemplars{
        "Equal-22-A","Equal-22-B","Equal-22-C","Mixed-22-A","Audit-22-A","RC-22-2",
        "learner-22","trainer-22","replay-stage-06"};
    if(exemplars.contains(n))return false;
    static const QRegularExpression trainSeries("^(Equal|Mixed|Audit|RC|learner|trainer|replay-stage|replay-lag)-");
    static const QRegularExpression labSeries("_ver\\d+|_II_|_short_dx|_NSPNeuronBio2|_CSNM_N");
    return trainSeries.match(n).hasMatch() || labSeries.match(n).hasMatch();
}
QString esc(const QJsonObject& o,const char* key){return o[key].toString().toHtmlEscaped();}
QStringList strings(QJsonValue v){return v.toVariant().toStringList();}
QString link(const QString& url,const QString& caption){
    return "<a href=\""+url.toHtmlEscaped()+"\">"+caption.toHtmlEscaped()+"</a>";
}
QString styleFor(QWidget* w){
    const QString accent=w->palette().base().color().lightness()>140?"#126494":"#81d6ed";
    return "<style>a {color:"+accent+";} p {margin: 6px 0 11px;} h3 {margin: 3px 0 9px;} </style>";
}
QJsonObject currentItem(const QListWidget* list){
    return list->currentItem()?QJsonObject::fromVariantMap(list->currentItem()->data(Qt::UserRole).toMap()):QJsonObject{};
}
QJsonObject topicFor(const ExperimentCatalogWidget& c,QString id){
    for(auto v:c.data["articles"].toArray())if(v.toObject()["id"].toString()==id)return v.toObject();
    return {};
}
QJsonObject selectedTopic(const ExperimentCatalogWidget& c){
    if(c.kind->currentIndex()==Topics)return currentItem(c.list);
    if(c.kind->currentIndex()==Papers){
        auto item=c.experiments->item(c.experiments->currentRow(),0);
        if(item)return topicFor(c,item->data(Qt::UserRole).toString());
    }
    return {};
}
QString selectedName(const ExperimentCatalogWidget& c){
    if(c.kind->currentIndex()<=Topics)return c.variant->currentData().toString();
    auto item=c.configs->item(c.configs->currentRow(),2);
    return item?item->text():QString{};
}
inline QComboBox* combo(QStringList values={}){
    auto box=new QComboBox;box->addItems(values);box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    box->setMinimumContentsLength(5);box->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    return box;
}
inline QTableWidget* grid(QStringList labels){
    struct Table final : QTableWidget {
        using QTableWidget::QTableWidget;
        void resizeEvent(QResizeEvent* ev)override{
            QTableWidget::resizeEvent(ev);
            if(columnCount()!=5)return;
            int available=viewport()->width();
            for(int i:{0,2,3,4})available-=columnWidth(i);
            setColumnWidth(1,qMax(available,fontMetrics().horizontalAdvance(QString(23,'0'))));
        }
    };
    auto t=new Table(0,labels.size());t->setHorizontalHeaderLabels(labels);t->setAlternatingRowColors(false);
    t->verticalHeader()->setVisible(false);t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);t->horizontalHeader()->setStretchLastSection(true);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);return t;
}
inline void row(QTableWidget* table,QStringList data){
    int i=table->rowCount();table->insertRow(i);
    for(int k=0;k<data.size();++k){auto cell=new QTableWidgetItem(data[k]);cell->setToolTip(data[k]);table->setItem(i,k,cell);}
}
inline QHBoxLayout* line(QVBoxLayout* l){auto h=new QHBoxLayout;l->addLayout(h);return h;}
QString indexed(const QJsonObject& card){
    return QString("%1").arg(card["number"].toInt(),2,10,QChar('0'));
}
QString searchText(const QJsonObject& o){
    QStringList classes;for(auto val:o["classes"].toObject())classes.append(val.toString());
    return o["name"].toString()+" "+o["title"].toString()+" "+o["authors"].toString()+" "+
        o["citation"].toString()+" "+o["abstract"].toString()+" "+o["text"].toString()+" "+
        o["task"].toString()+" "+o["variant"].toString()+" "+o["path"].toString()+" "+
        o["classes"].toObject().keys().join(" ")+" "+classes.join(" ");
}
bool containsQuery(QString text,QString term){
    auto normalize=[](QString s){
        return s.toLower().replace(QChar(0x451),QChar(0x435)).replace("рисунок","рис.").replace("рис. ","рис.").simplified();
    };
    return normalize(text).contains(normalize(term));
}
// Qt's default item layout may elide the second line of a wrapped title.
// Measure and paint with the same width, including identifiers without spaces.
class CatalogueText final : public QStyledItemDelegate {
    QAbstractItemView* host;
    QTableWidget* table;
    int content(QPainter* painter,const QModelIndex& idx,const QStyleOptionViewItem& opt) const {
        const int width=table?table->columnWidth(idx.column()):host->viewport()->width()-6;
        int y=5;
        auto text=idx.data().toString();
        if(table && idx.column()==2)text.replace("_",QString("_")+QChar(0x200b));
        const auto lines=text.split('\n');
        for(int i=0;i<lines.size();++i){
            QFont f=opt.font;
            if(!table && lines.size()>1){
                if(!i)f.setWeight(QFont::DemiBold);
                else if(f.pointSizeF()>0)f.setPointSizeF(qMax(8.,f.pointSizeF()-.75));
            }
            QTextLayout layout(lines[i],f);
            QTextOption option;option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
            layout.setTextOption(option);
            layout.beginLayout();
            while(true){
                auto line=layout.createLine();if(!line.isValid())break;
                line.setLineWidth(qMax(20,width-18));line.setPosition({8.,qreal(y)});
                y+=qCeil(line.height());
            }
            layout.endLayout();
            if(painter)layout.draw(painter,opt.rect.topLeft());
            if(!table)y+=2;
        }
        return y+5;
    }
public:
    explicit CatalogueText(QAbstractItemView* view):QStyledItemDelegate(view),host(view),table(qobject_cast<QTableWidget*>(view)){}
    QSize sizeHint(const QStyleOptionViewItem& opt,const QModelIndex& idx) const override {
        int width=host->viewport()->width()-6;
        if(table)width=idx.column()?table->columnWidth(idx.column()):opt.fontMetrics.horizontalAdvance("000")+18;
        return {qMax(1,width),content(nullptr,idx,opt)};
    }
    void paint(QPainter* p,const QStyleOptionViewItem& opt,const QModelIndex& idx) const override {
        auto style=opt;initStyleOption(&style,idx);
        style.text.clear();
        p->save();p->setClipRect(opt.rect);
        host->style()->drawControl(QStyle::CE_ItemViewItem,&style,p,host);
        QColor penColor=style.palette.color(style.state&QStyle::State_Selected?QPalette::HighlightedText:QPalette::Text);
        if(table && idx.column()==2 && !(style.state&QStyle::State_Selected) && table->columnCount()==3){
            const auto t=idx.data().toString();
            const bool dark=style.palette.base().color().lightness()<128;
            if(t.contains("Табл.")||t.contains("Рис.")||t.contains("Table")||t.contains("Fig."))
                penColor=dark?QColor("#7dd4c8"):QColor("#0a6d6b");
            else if(t.contains("Связан")||t.contains("Контекст")||t.contains("мотивам")||t.contains("Related")||t.contains("Context"))
                penColor=dark?QColor("#9aa8b8"):QColor("#5b6b7c");
        }
        p->setPen(penColor);
        content(p,idx,opt);p->restore();
    }
};
void setupTable(QTableWidget* table,int endWidth){
    table->setItemDelegate(new CatalogueText(table));
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    table->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    table->setWordWrap(true);
    table->setShowGrid(false);
    table->horizontalHeader()->setStretchLastSection(false);
    table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Stretch);
    table->setColumnWidth(2,endWidth);
    table->setMinimumSize(100,76);
    auto refresh=new QTimer(table);
    refresh->setSingleShot(true);
    QObject::connect(refresh,&QTimer::timeout,table,[table]{table->resizeRowsToContents();});
    QObject::connect(table->horizontalHeader(),&QHeaderView::sectionResized,table,[refresh](int,int,int){refresh->start(30);});
}
void finishTable(QTableWidget* table,int index){
    if(table->rowCount()){
        table->setCurrentCell(qMax(0,index),1);
        table->resizeRowsToContents();
        table->scrollToItem(table->currentItem());
    }
}
}

void ExperimentReferenceWidget::display(const QJsonObject& entry,bool russian){
    QString html=styleFor(this);
    for(auto v:entry["references"].toArray()){
        auto ref=v.toObject();
        html+="<h3>"+esc(ref,"source")+"</h3><p>"+esc(ref,"note")+"</p><table cellspacing='4'>";
        for(auto metric:ref["values"].toArray()){
            auto m=metric.toObject();
            html+="<tr><td>"+esc(m,"label")+"</td><td>"+esc(m,"display")+"</td></tr>";
        }
        html+="</table>";
    }
    if(entry["references"].toArray().isEmpty())html+=russian?"Для этой конфигурации нет численной опоры.":"No numerical reference for this configuration.";
    setHtml(html);
}
void ExperimentHomeWidget::setup(QString title,QSettings& prefs,const IExperimentCatalogProvider& provider,IExperimentLauncher& target,bool russian){
    auto l=new QVBoxLayout(this);l->setContentsMargins(12,7,12,8);
    auto label=titleLabel=new QLabel(title);label->setObjectName("catalogTitle");
    label->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    auto font=label->font();font.setBold(true);font.setPointSizeF(qMax(15.,font.pointSizeF()*1.55));label->setFont(font);
    header=line(l);header->addWidget(label);
    auto nav=new QWidget;commands=new QHBoxLayout(nav);commands->setContentsMargins(0,0,0,0);
    header->addWidget(nav);shortcuts=line(l);
    buildBrowser(l,prefs,provider,target,russian);
}
void ExperimentHomeWidget::resizeEvent(QResizeEvent* ev){
    QWidget::resizeEvent(ev);
    const int needed=titleLabel->fontMetrics().horizontalAdvance(titleLabel->text())+commands->minimumSize().width()+48;
    bool wrap=width()<needed;
    header->setDirection(wrap?QBoxLayout::TopToBottom:QBoxLayout::LeftToRight);
    header->setStretch(0,wrap?0:1);
    titleLabel->setWordWrap(wrap);

}
void ExperimentCatalogWidget::buildBrowser(QVBoxLayout* l,QSettings& prefs,const IExperimentCatalogProvider& provider,IExperimentLauncher& target,bool russian){
    settings=&prefs;ru=russian;source=&provider;launcher=&target;
    auto& c=*this;
    guard([&]{assign(source->catalogue());});
    c.recentButton=nullptr;
    c.kind=new QTabBar;
    c.kind->setUsesScrollButtons(true);c.kind->setExpanding(false);c.kind->setDrawBase(false);
    for(auto label:{textFor("Статьи","Articles"),textFor("Темы","Topics"),textFor("Конфигурации","Configurations"),textFor("Избранное","Favourites"),textFor("Мои исследования","My research")})c.kind->addTab(label);
    c.kind->setAccessibleName(textFor("Раздел каталога","Catalogue page"));
    c.filter=combo({textFor("Все разделы","All topics")});
    c.filter->setMinimumWidth(fontMetrics().horizontalAdvance(textFor("Все разделы","All topics"))+42);
    c.search=new QLineEdit;c.search->setClearButtonEnabled(true);
    bool hasAuthors=false;
    for(auto item:c.data["publications"].toArray())
        if(!item.toObject()["authors"].toString().trimmed().isEmpty()){hasAuthors=true;break;}
    c.search->setPlaceholderText(hasAuthors?
        textFor("Поиск по названию, автору, модели или рисунку","Search by title, author, model or figure"):
        textFor("Поиск по названию, модели или рисунку","Search by title, model or figure"));
    c.search->setToolTip(c.search->placeholderText());
    auto filters=new AdaptiveBar(l);
    filters->row->addWidget(c.kind);
    auto tools=new QWidget;
    auto find=new QHBoxLayout(tools);find->setContentsMargins(0,0,0,0);
    filters->row->addWidget(tools);
    find->addWidget(c.filter,2);
    if(!data["models"].toArray().isEmpty()){
        modelFilter=combo({textFor("Все модели","All models")});
        modelFilter->addItems(strings(data["models"]));modelFilter->setMinimumWidth(qMax(118,fontMetrics().horizontalAdvance(modelFilter->itemText(0))+42));
        connect(modelFilter,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{refreshCatalog();});
        find->addWidget(modelFilter,2);
    }
    find->addWidget(c.search,3);
    split=new QSplitter;split->setChildrenCollapsible(false);
    auto left=new QWidget;auto ll=new QVBoxLayout(left);ll->setContentsMargins(0,0,0,0);
    auto headRow=line(ll);
    c.heading=new QLabel;c.heading->setTextFormat(Qt::PlainText);headRow->addWidget(c.heading,1);
    c.showAllVariants=new QCheckBox(textFor("Все серии","All series"));
    c.showAllVariants->setObjectName("showAllVariants");
    c.showAllVariants->setToolTip(textFor("Показать все технические серии и архивные варианты каталога","Show all technical series and archived variants"));
    c.showAllVariants->hide();
    connect(c.showAllVariants,&QCheckBox::toggled,this,[this]{refreshCatalog();});
    headRow->addWidget(c.showAllVariants);
    c.list=new QListWidget;c.list->setItemDelegate(new CatalogueText(c.list));
    c.list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    c.list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    c.list->setResizeMode(QListView::Adjust);c.list->setWordWrap(true);c.list->setTextElideMode(Qt::ElideNone);
    c.list->setMinimumSize(100,65);c.list->setSpacing(1);
    c.list->setAccessibleName(textFor("Публикации и темы","Publications and topics"));
    papers=new QSplitter(Qt::Vertical);papers->setChildrenCollapsible(false);papers->addWidget(c.list);
    metadata=new QWidget;auto ml=new QVBoxLayout(metadata);ml->setContentsMargins(0,0,0,0);
    c.abstractText=new ExperimentArticleWidget;ml->addWidget(c.abstractText,1);
    c.copy=button(ml,textFor("Копировать для цитирования","Copy citation"),[this]{
        auto paper=currentItem(this->list);
        if(paper.isEmpty())return;
        auto citation=paper["citation"].toString();
        const bool linkOnly=paper["authors"].toString().isEmpty() && !paper["url"].toString().isEmpty();
        if(linkOnly)citation=paper["url"].toString();
        else if(!citation.contains("DOI"))citation+=" "+paper["url"].toString();
        QApplication::clipboard()->setText(citation);
        if(notify)notify(linkOnly?textFor("Ссылка скопирована","Link copied"):textFor("Ссылка скопирована","Citation copied"));
    },"copyCitation");
    papers->addWidget(metadata);papers->setSizes({265,240});ll->addWidget(papers,1);
    c.configs=grid({"№",textFor("Эксперимент","Experiment"),textFor("Конфигурация","Configuration")});
    setupTable(c.configs,fontMetrics().horizontalAdvance(QString(qBound(14,data["identifierWidth"].toInt(27),30), QChar('0')))+28);
    c.configs->setAccessibleName(textFor("Конфигурации","Configurations"));
    if(modelFilter){
        c.configs->setColumnCount(5);
        c.configs->setHorizontalHeaderItem(3,new QTableWidgetItem(textFor("Модель","Model")));
        c.configs->setHorizontalHeaderItem(4,new QTableWidgetItem(textFor("Вариант","Variant")));
        c.configs->horizontalHeader()->moveSection(2,4);
        c.configs->setColumnWidth(3,fontMetrics().horizontalAdvance("NSpikeClassifier")+20);
        c.configs->setColumnWidth(4,fontMetrics().horizontalAdvance(textFor("Дообучение","Continuation"))+22);
        c.configs->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Interactive);
        c.configs->setColumnWidth(1,fontMetrics().horizontalAdvance(QString(26,'0'))+22);
    }
    ll->addWidget(c.configs,1);
    c.historyPane=new QWidget;auto hl=new QVBoxLayout(c.historyPane);hl->setContentsMargins(0,0,0,0);
    c.history=new ExperimentHistoryWidget;c.history->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    hl->addWidget(c.history,1);
    auto openHist=button(hl,textFor("Открыть выбранное исследование","Open selected study"),[this]{
        if(auto* item=this->history->currentItem()){
            if(item->flags()&Qt::ItemIsEnabled)launcher->openStudy(item->data(Qt::UserRole).toString());
        }
    },"openSelectedStudy");
    c.historyPane->hide();
    ll->addWidget(c.historyPane,1);
    auto rightPane=new QWidget;auto rl=new QVBoxLayout(rightPane);rl->setContentsMargins(4,0,0,0);
    c.paperTitle=new QLabel(textFor("Эксперименты по статье","Experiments for this paper"));rl->addWidget(c.paperTitle);
    c.experiments=grid({"№",textFor("Эксперимент","Experiment"),textFor("В статье","In paper")});
    setupTable(c.experiments,fontMetrics().horizontalAdvance(textFor("Связанная модель","Related model"))+24);
    c.experiments->setAccessibleName(c.paperTitle->text());
    rl->addWidget(c.experiments,2);
    auto variants=line(rl);
    c.variantTitle=new QLabel(textFor("Конфигурация","Configuration"));variants->addWidget(c.variantTitle);
    c.variant=combo();c.variantTitle->setBuddy(c.variant);variants->addWidget(c.variant,1);
    c.variant->setMaxVisibleItems(12);c.variant->setMinimumContentsLength(1);
    c.details=new QTabWidget;c.details->setUsesScrollButtons(true);
    c.detail=new ExperimentArticleWidget;c.readme=new ExperimentArticleWidget;
    const bool withResults=data["withResults"].toBool();
    c.details->addTab(c.detail,withResults?textFor("Обзор","Overview"):textFor("Об эксперименте","Overview"));
    c.details->addTab(c.readme,withResults?textFor("Условия","Setup"):textFor("Описание конфигурации","Configuration details"));
    c.details->setTabToolTip(1,textFor("Описание конфигурации","Configuration details"));
    if(data["withResults"].toBool()){
        references=new ExperimentReferenceWidget;
        details->addTab(references,textFor("Результаты","Results"));
    }
    // Keep the tab captions and either individual action reachable when
    // the user narrows the preview using its splitter.
    if(withResults){
        c.details->tabBar()->setUsesScrollButtons(false);
        c.details->tabBar()->setElideMode(Qt::ElideNone);
    }
    rl->addWidget(c.details,4);
    auto choice=(new AdaptiveBar(rl))->row;
    c.explore=button(choice,textFor("Открыть эксперимент","Open experiment"),[this]{openEntry();},"explore");
    c.explore->setDefault(true);
    c.favourite=button(choice,textFor("В избранное","Favourite"),[this]{
        auto key=selectedName(*this);if(key.isEmpty())return;
        auto fav=favourites();if(!fav.removeAll(key))fav.append(key);
        settings->setValue("favorites",fav);if(this->kind->currentIndex()==Favourites)refreshCatalog();else preview();
    },"favourite");
    // Only the training home has this id, set before setup(). The lab embeds its catalogue.
    const auto topic=objectName()=="trainingHome"?QStringLiteral("training.html#catalog")
                                                 :QStringLiteral("neuron-lab.html#catalog");
    for(auto* command:{c.copy,openHist,c.explore,c.favourite})command->setProperty("helpTopic",topic);
    c.favourite->setIcon(starIcon(false,palette()));
    c.favourite->setSizePolicy(QSizePolicy::Minimum,QSizePolicy::Fixed);
    choice->parentWidget()->setMinimumWidth(qMax(c.explore->sizeHint().width(),c.favourite->sizeHint().width()));
    split->addWidget(left);split->addWidget(rightPane);l->addWidget(split,1);
    connect(c.history,&QListWidget::itemActivated,this,[this](auto item){
        const auto path=item?item->data(Qt::UserRole).toString():QString();
        if(!path.isEmpty() && (item->flags()&Qt::ItemIsEnabled))guard([&]{launcher->openStudy(path);});
    });
    connect(c.list,&QListWidget::currentRowChanged,this,[this]{selectPaper();});
    connect(c.list,&QListWidget::itemActivated,this,[this]{if(this->kind->currentIndex()==Papers)this->experiments->setFocus();else guard([this]{openEntry();});});
    connect(c.configs,&QTableWidget::currentCellChanged,this,[this]{preview();});
    connect(c.experiments,&QTableWidget::currentCellChanged,this,[this]{selectTopic();});
    for(auto table:{c.experiments,c.configs})connect(table,&QTableWidget::cellActivated,this,[this]{guard([this]{openEntry();});});
    connect(c.variant,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{preview();});
    connect(c.search,&QLineEdit::textChanged,this,[this]{refreshCatalog();});
    connect(c.search,&QLineEdit::returnPressed,this,[this]{
        if(this->kind->currentIndex()==History){
            auto* item=this->history->currentItem();
            if(!item || item->isHidden() || !(item->flags()&Qt::ItemIsEnabled)){
                item=nullptr;
                for(int i=0;i<this->history->count();++i){
                    auto* cand=this->history->item(i);
                    if(!cand->isHidden() && (cand->flags()&Qt::ItemIsEnabled)){item=cand;break;}
                }
            }
            if(item){
                const auto path=item->data(Qt::UserRole).toString();
                if(!path.isEmpty())guard([&]{launcher->openStudy(path);});
            }
            return;
        }
        guard([this]{openEntry();});
    });
    connect(c.filter,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{refreshCatalog();});
    connect(c.kind,&QTabBar::currentChanged,this,[this]{
        auto& c=*this;
        const int idx=c.kind->currentIndex();
        if(idx!=History)lastNonHistoryTab=idx;
        if(c.recentButton){QSignalBlocker sb(c.recentButton);c.recentButton->setChecked(idx==History);}
        if(idx!=History){
            auto scope=idx>=Configs?"layout/configs":"layout/papers";
            if(!c.split->restoreState(settings->value(scope).toByteArray()))
                c.split->setSizes(idx>=Configs?QList<int>{modelFilter?760:610,485}:QList<int>{420,670});
        }
        c.details->setCurrentIndex(0);refreshCatalog();
    });
    connect(c.details,&QTabWidget::currentChanged,this,[this]{preview();});

    c.filter->addItems(strings(data["sections"]));
    connect(split,&QSplitter::splitterMoved,this,[this]{
        if(kind->currentIndex()!=History)
            settings->setValue(kind->currentIndex()>=Configs?"layout/configs":"layout/papers",split->saveState());
    });
    connect(papers,&QSplitter::splitterMoved,this,[this]{settings->setValue("layout/abstract",papers->saveState());});
    if(!split->restoreState(settings->value("layout/papers").toByteArray()))split->setSizes({420,670});
    papers->restoreState(settings->value("layout/abstract").toByteArray());refreshCatalog();
}
void ExperimentCatalogWidget::openHistoryTab(bool on){
    if(on){
        if(kind->currentIndex()!=History)lastNonHistoryTab=kind->currentIndex();
        kind->setCurrentIndex(History);
        if(history->count()){history->setCurrentRow(0);history->setFocus();}
    }else if(kind->currentIndex()==History){
        kind->setCurrentIndex(qBound(0,lastNonHistoryTab,int(Favourites)));
    }
}
void ExperimentCatalogWidget::refreshCatalog(){
    auto& c=*this;
    const int mode=c.kind->currentIndex();
    const bool isHistory=mode==History;
    QSignalBlocker listBlock(c.list),configBlock(c.configs);
    const auto old=currentItem(c.list)["id"].toString(), oldName=selectedName(c);
    c.list->clear();c.configs->setRowCount(0);
    c.configs->setVisible(mode==Configs||mode==Favourites);
    c.papers->setVisible(mode<Configs);
    c.historyPane->setVisible(isHistory);
    split->widget(1)->setVisible(!isHistory);
    c.metadata->setVisible(mode==Papers);
    c.paperTitle->setVisible(mode==Papers);c.experiments->setVisible(mode==Papers);
    c.variant->setVisible(mode<Configs);c.variantTitle->setVisible(mode<Configs);
    const auto query=c.search->text().trimmed();
    const int section=c.filter->currentIndex()-1;
    auto fav=favourites();
    auto matches=[&](const QJsonObject& config){
        return !modelFilter || modelFilter->currentIndex()==0 || config["model"].toString()==modelFilter->currentText();
    };
    int bulkHidden=0,totalConfigs=0;
    if(isHistory){
        c.showAllVariants->hide();
        int visibleHistory=0;
        for(int i=0;i<c.history->count();++i){
            auto* item=c.history->item(i);
            const bool show=query.isEmpty()||containsQuery(item->text()+" "+item->toolTip(),query);
            item->setHidden(!show);
            if(show && (item->flags()&Qt::ItemIsEnabled))++visibleHistory;
        }
        c.heading->setText(c.kind->tabText(mode)+"   ·   "+QString::number(visibleHistory));
        return;
    }
    int selected=-1;
    if(mode>=Configs){
        const bool includeAll=mode==Favourites || !query.isEmpty() || c.showAllVariants->isChecked();
        for(auto v:c.data["projects"].toArray()){
            auto config=v.toObject();const auto key=config["name"].toString();
            if(!matches(config)||(mode==Favourites&&!fav.contains(key)))continue;
            bool group=section<0 || (config["topics"].toArray().isEmpty() && config["group"].toInt()==section);
            QString keywords=searchText(config)+" "+indexed(config);
            for(auto id:strings(config["topics"])){
                auto topic=topicFor(c,id);
                if(topic["group"].toInt()==section)group=true;
                keywords+=" "+topic["title"].toString();
                for(auto paper:c.data["publications"].toArray()){
                    const auto item=paper.toObject();
                    auto refs=item["experiments"].toObject();
                    if(refs.contains(id))keywords+=" "+item["citation"].toString()+" "+refs[id].toString();
                }
            }
            if(!group||!containsQuery(keywords,query))continue;
            ++totalConfigs;
            if(!includeAll && isSeriesVariant(config)){++bulkHidden;continue;}
            if(key==oldName)selected=c.configs->rowCount();
            QStringList record{indexed(config),config["title"].toString(),key};
            if(modelFilter)record<<config["model"].toString()<<config["actionTitle"].toString();
            row(c.configs,record);
        }
        c.showAllVariants->setVisible(mode==Configs && (bulkHidden>0 || c.showAllVariants->isChecked()));
        c.showAllVariants->setText(textFor("Все серии (%1)","All series (%1)").arg(totalConfigs));
        finishTable(c.configs,selected);
    }else{
        c.showAllVariants->hide();
        const auto all=c.data["articles"].toArray();
        for(auto v:c.data[mode==Papers?"publications":"articles"].toArray()){
            auto obj=v.toObject();auto id=obj["id"].toString();
            auto refs=obj["experiments"].toObject();
            QJsonArray filtered;
            for(auto tv:all){
                auto topic=tv.toObject();auto tid=topic["id"].toString();
                if(mode==Papers?!refs.contains(tid):tid!=id)continue;
                if(section>=0&&topic["group"].toInt()!=section)continue;
                QString common=searchText(obj)+" "+searchText(topic)+" "+tid+" "+refs[tid].toString();
                QStringList names;
                for(auto key:strings(topic["models"])){
                    auto config=findCard(key);
                    if(matches(config)&&containsQuery(common+" "+searchText(config)+" "+indexed(config),query))names.append(key);
                }
                if(names.isEmpty())continue;
                topic["models"]=QJsonArray::fromStringList(names);
                topic["relation"]=refs[tid].toString();filtered.append(topic);
            }
            if(filtered.isEmpty())continue;
            if(id==old)selected=c.list->count();
            if(mode==Papers)obj["filtered"]=filtered;
            else obj=filtered.first().toObject();
            auto label=obj["title"].toString();
            if(mode==Papers){
                const auto authors=obj["authors"].toString().trimmed();
                const auto venue=obj["issue"].toString().section(',',0,0).trimmed();
                label+="\n";
                if(!authors.isEmpty())label+=authors+"  ·  ";
                else if(!venue.isEmpty())label+=venue+"  ·  ";
                label+=QString::number(obj["year"].toInt());
            }
            auto item=new QListWidgetItem(label,c.list);
            item->setData(Qt::UserRole,obj.toVariantMap());item->setToolTip(label);
        }
        if(c.list->count())c.list->setCurrentRow(qMax(0,selected));
    }
    const auto shown=mode>=Configs?c.configs->rowCount():c.list->count();
    c.heading->setText(mode==Configs && bulkHidden>0
        ? c.kind->tabText(mode)+"   ·   "+QString::number(shown)+" / "+QString::number(totalConfigs)
        : c.kind->tabText(mode)+"   ·   "+QString::number(shown));
    if(mode<Configs)selectPaper();else preview();
}
void ExperimentCatalogWidget::selectPaper(){
    auto& c=*this;
    QSignalBlocker blocker(c.experiments);
    auto paper=currentItem(c.list);c.experiments->setRowCount(0);
    c.copy->setEnabled(!paper.isEmpty());
    c.abstractText->clear();
    if(c.kind->currentIndex()==Papers&&!paper.isEmpty()){
        auto caption=paper["related"].toString();
        const bool linkOnly=paper["authors"].toString().isEmpty() && !paper["url"].toString().isEmpty();
        c.copy->setText(linkOnly?textFor("Копировать ссылку","Copy link"):textFor("Копировать для цитирования","Copy citation"));
        c.abstractText->setHtml(styleFor(this)+"<b>"+textFor("Аннотация","Abstract")+"</b><p>"+esc(paper,"abstract")+
            "</p><b>"+(linkOnly?textFor("Выходные данные","Publication details"):textFor("Для цитирования","Citation"))+
            "</b><p>"+esc(paper,"citation")+"</p>"+
            link(paper["url"].toString(),caption.isEmpty()?textFor("Открыть публикацию","Open publication"):caption));
        int n=0;
        for(auto v:paper["filtered"].toArray()){
            auto topic=v.toObject();
            row(c.experiments,{QString::number(++n),topic["title"].toString(),topic["relation"].toString()});
            c.experiments->item(n-1,0)->setData(Qt::UserRole,topic["id"].toString());
        }
        finishTable(c.experiments,0);
    }
    selectTopic();
}
void ExperimentCatalogWidget::selectTopic(){
    auto& c=*this;
    QSignalBlocker guard(c.variant);c.variant->clear();
    auto topic=selectedTopic(c);
    if(c.kind->currentIndex()==Papers){
        auto rows=currentItem(c.list)["filtered"].toArray();auto i=c.experiments->currentRow();
        if(i>=0&&i<rows.size())topic=rows[i].toObject();
    }
    for(auto key:strings(topic["models"])){
        auto config=findCard(key);
        auto option=config["choice"].toString();
        QString label=indexed(config)+"  ·  "+key+(strings(topic["models"]).size()>1?"  ·  "+(option.isEmpty()?config["title"].toString():option):QString{});
        c.variant->addItem(label,key);c.variant->setItemData(c.variant->count()-1,label,Qt::ToolTipRole);
    }
    c.variant->setEnabled(c.variant->count()>0);
    c.variant->view()->setMinimumWidth(qMin(600,qMax(c.variant->width(),c.variant->view()->sizeHintForColumn(0)+40)));
    preview();
}
void ExperimentCatalogWidget::preview(){
    auto& c=*this;auto key=selectedName(c);auto config=findCard(key);
    bool active=!config.isEmpty();
    c.explore->setEnabled(active);c.favourite->setEnabled(active);
    const bool isFav=favourites().contains(key);
    c.favourite->setIcon(starIcon(isFav,palette()));
    c.favourite->setText(isFav?textFor("В избранном","In favourites"):textFor("В избранное","Favourite"));
    c.variant->setToolTip(c.variant->currentText());
    c.readme->clear();c.detail->clear();
    c.details->setTabEnabled(1,active);
    if(references){references->clear();if(active)references->display(config,ru);details->setTabEnabled(2,active);}
    if(!active){
        c.detail->setPlainText(c.kind->currentIndex()==Favourites && favourites().isEmpty()?
            textFor("Здесь появятся конфигурации, отмеченные звёздочкой.","Star a configuration to see it here."):
            textFor("Нет совпадений. Можно изменить запрос или раздел.","No matches. Try another section or search term."));
        return;
    }
    auto topic=selectedTopic(c);
    if(topic.isEmpty())topic=topicFor(c,strings(config["topics"]).value(0));
    QString html=styleFor(this)+"<h3>"+esc(config,"title")+"</h3>";
    if(!topic.isEmpty() && !config["variantOnly"].toBool())html+="<p>"+esc(topic,"text")+"</p>";
    if(!config["topicOnly"].toArray().contains(topic["id"]))html+="<p>"+esc(config,"variant")+"</p>";
    auto suggestion=topic.isEmpty()?esc(config,"suggestion"):esc(topic,"task");
    html+="<b>"+textFor("Возможности исследования","Further exploration")+"</b><p>"+suggestion+"</p>";
    if(config["reconstruction"].toBool())html+="<p>"+textFor("Рабочая реконструкция. Изменения описаны на вкладке конфигурации.","Working reconstruction. See the configuration details for changes.")+"</p>";
    if(!topic["url"].toString().isEmpty())html+=link(topic["url"].toString(),textFor("Материал на NeuroModeler.ru","Read on NeuroModeler.ru"));
    if(c.kind->currentIndex()>=Configs)html+="<p>"+textFor("Конфигурация","Configuration")+" "+indexed(config)+" · "+key.toHtmlEscaped()+"</p>";
    if(!config["image"].toString().isEmpty()){
        auto dir=QFileInfo(source->descriptionPath(config)).absolutePath();
        c.detail->document()->setBaseUrl(QUrl::fromLocalFile(dir+"/"));
        html+="<p><img width='300' src='"+esc(config,"image")+"'></p>";
    }
    c.detail->setHtml(html);
    if(c.details->currentIndex()==1){
        c.readme->showMarkdown(source->descriptionPath(config));
    }
}
void ExperimentCatalogWidget::openEntry(){
    auto entry=findCard(selectedName(*this));
    if(entry.isEmpty())return;
    launcher->launch(entry,selectedTopic(*this)["id"].toString(),
        kind->currentIndex()==Papers?currentItem(list)["id"].toString():QString{});
}
}
