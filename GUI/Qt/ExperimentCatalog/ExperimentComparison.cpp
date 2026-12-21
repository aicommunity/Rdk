#include "ExperimentComparison.h"
#include <QSvgRenderer>

#include <cmath>

namespace NMSDK::experiments {
namespace {
QString chartSvg(const ComparisonPlot& plot,int width,int height,int fontSize,
                 QColor bg=QColor("#f6f9fc"),QColor ink=QColor("#263952"),QColor grid=QColor("#d3dde6")){
    const auto& series=plot.series;
    const auto& names=plot.names;
    width=qMax(width,320);height=qMax(height,88);
    fontSize=qBound(12,fontSize,qMin(20,height/6));
    int length=0;
    double lo=0,hi=0;
    for(const auto& line:series){
        length=qMax(length,int(line.size()));
        for(double y:line)if(std::isfinite(y)){lo=qMin(lo,y);hi=qMax(hi,y);}
    }
    if(!length)return {};
    if(hi==lo)hi=lo+1;
    auto s=QString("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 %1 %2' width='%1' height='%2'>"
                   "<rect width='%1' height='%2' rx='4' fill='%4'/><g font-family='sans-serif' font-size='%3' fill='%5'>")
                   .arg(width).arg(height).arg(fontSize).arg(bg.name(),ink.name());
    QFont font("sans-serif");font.setPixelSize(fontSize);
    QFontMetrics fm(font);
    auto label=[&](int x,int y,QString text){
        s+=QString("<text x='%1' y='%2'>%3</text>").arg(x).arg(y).arg(text.toHtmlEscaped());};
    const int top=2*fontSize+3,bottom=height-fontSize-11;
    const int rows=bottom-top>=6*fontSize?4:2;
    const int left=fm.horizontalAdvance("-0.0000")+15,right=width-fm.horizontalAdvance(QString::number(length))/2-8;
    for(int i=0;i<=rows;++i){
        auto y=top+(bottom-top)*i/rows;
        label(4,y+fontSize/3,QString::number(hi-(hi-lo)*i/rows,'g',4));
        s+=QString("<path stroke='%4' d='M%1 %2H%3'/>").arg(left).arg(y).arg(right).arg(grid.name());
    }
    auto x=[&](int i){return left+2.+(right-left-4.)*i/qMax(1,length-1);};
    const int ticks=qMax(2,(right-left)/(fm.horizontalAdvance(QString::number(length))+20));
    for(int i=0;i<length;i+=qMax(1,(length+ticks-1)/ticks)){
        auto value=QString::number(i+1);
        label(int(x(i))-fm.horizontalAdvance(value)/2,height-5,value);
    }
    const bool dark=bg.lightness()<128;
    QStringList colors=dark?QStringList{"#56b4e9","#f09336","#4ec9a0","#c586d8","#f06b8b","#9db2c4"}:
                            QStringList{"#11669e","#bd5400","#008065","#8c44a6","#b2284f","#2b4453"};
    for(int i=0;i<series.size();++i){
        QString path;
        bool start=true;
        const auto color=colors[i%colors.size()];
        const int slot=(width-left)/int(series.size()),offset=left+slot*i;
        s+=QString("<rect x='%1' y='4' width='%2' height='%2' fill='%3'/>").arg(offset).arg(fontSize).arg(color);
        label(offset+fontSize+4,fontSize+3,fm.elidedText(names.value(i),Qt::ElideRight,slot-fontSize-7));
        int j=0;
        for(double y:series[i]){
            double px=x(j++),py=top+(bottom-top)*(hi-y)/(hi-lo);
            if(!std::isfinite(y)){start=true;continue;}
            path+=QString(start?"M%1 %2":"L%1 %2").arg(px,0,'f',2).arg(py,0,'f',2);
            if(length<60)s+=QString("<circle cx='%1' cy='%2' r='3' fill='%3'/>").arg(px).arg(py).arg(color);
            start=false;
        }
        s+="<path d='"+path+"' stroke='"+color+"' stroke-width='2' fill='none'/>";
    }
    return s+"</g></svg>";
}
}
QString ComparisonPlot::svg() const {
    return chartSvg(*this,760,194,13);
}
QString ComparisonData::html() const {
    QString r="<p>"+note.toHtmlEscaped()+"</p><table>";
    auto line=[&](const QStringList& items,QString tag){
        r+="<tr>";for(auto& x:items)r+="<"+tag+">"+x.toHtmlEscaped()+"</"+tag+">";r+="</tr>";
    };
    line(columns,"th");for(auto& row:rows)line(row,"td");r+="</table>";
    for(const auto& plot:plots)r+="<h3>"+plot.title.toHtmlEscaped()+"</h3>"+plot.svg();
    return r;
}
QByteArray ComparisonData::csv() const {
    QByteArray out("\xef\xbb\xbf");
    auto write=[&](const QStringList& items){
        QStringList fields;
        for(QString v:items){
            bool numeric=false;v.toDouble(&numeric);
            if(!numeric && !v.isEmpty() && QString("=+-@").contains(v.front()))v.prepend('\'');
            fields.append("\""+v.replace("\"","\"\"")+"\"");
        }
        out+=fields.join(',').toUtf8()+"\r\n";
    };
    write(columns);for(auto& row:rows)write(row);
    return out;
}
QByteArray ComparisonData::excel() const {
    QString xml="<?xml version='1.0' encoding='utf-8'?><?mso-application progid='Excel.Sheet'?>"
                "<Workbook xmlns='urn:schemas-microsoft-com:office:spreadsheet' xmlns:ss='urn:schemas-microsoft-com:office:spreadsheet'>"
                "<Worksheet ss:Name='Comparison'><Table>";
    for(int i=0;i<columns.size();++i)xml+=QString("<Column ss:Width='%1'/>").arg(i==0?225:148);
    auto write=[&](const QStringList& items){
        xml+="<Row>";
        for(const auto& v:items){
            bool numeric=false;v.toDouble(&numeric);
            xml+=QString("<Cell><Data ss:Type='%1'>%2</Data></Cell>").arg(numeric?"Number":"String",v.toHtmlEscaped());
        }
        xml+="</Row>";
    };
    write(columns);for(auto& row:rows)write(row);
    write({note});xml+="</Table></Worksheet>";
    int i=0;
    for(const auto& plot:plots){
        xml+=QString("<Worksheet ss:Name='Data %1'><Table>").arg(++i);
        write({plot.title});write(QStringList{"#"}+plot.names);
        int n=0;for(auto& values:plot.series)n=qMax(n,int(values.size()));
        for(int j=0;j<n;++j){
            QStringList row{QString::number(j+1)};
            for(auto& values:plot.series)row<<(j<values.size() && std::isfinite(values[j])?QString::number(values[j],'g',16):QString());
            write(row);
        }
        xml+="</Table></Worksheet>";
    }
    return (xml+"</Workbook>").toUtf8();
}
ExperimentComparisonWidget::ExperimentComparisonWidget(bool russian):ru(russian){
    auto layout=new QVBoxLayout(this);layout->setContentsMargins(2,2,2,2);
    controls=new QVBoxLayout;layout->addLayout(controls);
    note=new QLabel;note->setTextFormat(Qt::PlainText);note->setWordWrap(true);
    note->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    layout->addWidget(note);
    auto tools=new QHBoxLayout;layout->addLayout(tools);
    selector=new QComboBox;selector->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    tools->addWidget(selector,1);
    for(bool excel:{false,true}){
        auto save=new QPushButton(excel?"Excel XML":"CSV");tools->addWidget(save);
        connect(save,&QPushButton::clicked,this,[this,excel]{
            auto path=QFileDialog::getSaveFileName(this,ru?"Сравнение":"Comparison",excel?"comparison.xml":"comparison.csv",
                excel?"Excel XML (*.xml)":"CSV (*.csv)");
            if(path.isEmpty())return;
            auto data=excel?values.excel():values.csv();
            QSaveFile file(path);
            if(!file.open(QFile::WriteOnly)||file.write(data)!=data.size()||!file.commit())
                QMessageBox::warning(this,"NeuroModeler",file.errorString());
        });
    }
    panes=new QSplitter(Qt::Vertical);layout->addWidget(panes,1);
    table=new QTableWidget;table->setObjectName("comparisonRows");
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setMinimumSize(120,72);table->verticalHeader()->hide();
    table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    chart=new QLabel;chart->setMinimumSize(110,80);chart->setAlignment(Qt::AlignCenter);
    chart->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    panes->addWidget(table);panes->addWidget(chart);panes->setSizes({235,190});
    chart->installEventFilter(this);
    chart->setCursor(Qt::PointingHandCursor);
    chart->setToolTip(ru?"Увеличить график":"Enlarge chart");
    auto enlarge=new QPushButton(ru?"Увеличить":"Enlarge");
    tools->addWidget(enlarge);
    auto zoom=[this]{
        const int i=selector->currentIndex();
        if(i<0||i>=values.plots.size())return;
        QDialog dialog(this);
        dialog.setWindowTitle(values.plots[i].title);
        auto box=new QVBoxLayout(&dialog);
        struct Canvas final : QWidget {
            ComparisonPlot plot;
            void paintEvent(QPaintEvent*) override {
                QPainter painter(this);
                const auto bg=palette().base().color();
                const auto ink=palette().text().color();
                const auto grid=bg.lightness()<128?bg.lighter(145):QColor("#d3dde6");
                QSvgRenderer graph(chartSvg(plot,width(),height(),fontMetrics().height(),bg,ink,grid).toUtf8());
                graph.render(&painter,rect());
            }
        };
        auto graphic=new Canvas;
        graphic->plot=values.plots[i];
        box->addWidget(graphic);
        dialog.resize(qMin(1300,window()->width()-48),qMax(250,window()->height()/2));
        dialog.exec();
    };
    connect(enlarge,&QPushButton::clicked,this,zoom);
    enlarge->setObjectName("enlargeComparison");
    connect(selector,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{draw();});
}
void ExperimentComparisonWidget::display(const ComparisonData& next){
    values=next;note->setText(next.note);note->setToolTip(next.note);
    table->clear();table->setColumnCount(next.columns.size());table->setHorizontalHeaderLabels(next.columns);
    table->setRowCount(next.rows.size());
    for(int i=0;i<next.rows.size();++i)for(int j=0;j<next.rows[i].size();++j){
        auto item=new QTableWidgetItem(next.rows[i][j]);item->setToolTip(item->text());table->setItem(i,j,item);
    }
    table->resizeColumnsToContents();table->horizontalHeader()->setStretchLastSection(true);
    for(int i=0;i<table->columnCount();++i)table->setColumnWidth(i,qBound(86,table->columnWidth(i)+10,310));
    table->resizeRowsToContents();
    QSignalBlocker block(selector);
    auto previous=selector->currentText();selector->clear();for(auto& plot:values.plots)selector->addItem(plot.title);
    selector->setCurrentIndex(qMax(0,selector->findText(previous)));
    findChild<QPushButton*>("enlargeComparison")->setEnabled(!next.plots.empty());
    chart->setVisible(!next.plots.empty());draw();
}
bool ExperimentComparisonWidget::eventFilter(QObject* obj,QEvent* ev){
    if(obj==chart && ev->type()==QEvent::MouseButtonRelease){
        findChild<QPushButton*>("enlargeComparison")->click();return true;
    }
    if(obj==chart && (ev->type()==QEvent::Resize || ev->type()==QEvent::Show))draw();
    return QWidget::eventFilter(obj,ev);
}
void ExperimentComparisonWidget::changeEvent(QEvent* ev){
    QWidget::changeEvent(ev);
    if(ev->type()==QEvent::PaletteChange || ev->type()==QEvent::StyleChange)draw();
}
void ExperimentComparisonWidget::draw(){
    int i=selector->currentIndex();
    if(i<0||i>=values.plots.size())return;
    auto dims=chart->size();
    if(dims.isEmpty())return;
    const auto bg=palette().base().color();
    const auto ink=palette().text().color();
    const auto grid=bg.lightness()<128?bg.lighter(145):QColor("#d3dde6");
    QSvgRenderer svg(chartSvg(values.plots[i],dims.width(),dims.height(),chart->fontMetrics().height(),bg,ink,grid).toUtf8());
    QPixmap pm(dims*devicePixelRatioF());pm.setDevicePixelRatio(devicePixelRatioF());pm.fill(Qt::transparent);
    QPainter painter(&pm);svg.render(&painter,QRectF(QPointF(),dims));painter.end();chart->setPixmap(pm);
}
}
