#include "UModernDiagramDocumentView.h"
#include "UModernDiagramNodeItem.h"
#include "UModernDiagramLinkItem.h"
#include "UModernDiagramExternalSourceItem.h"
#include "UModernDiagramExternalSinkItem.h"
#include "UModernDiagramCoordinateManager.h"
#include <QtWidgets>
#include <cmath>

namespace {
using Node = UModernDiagramNodeItem;
using Edge = UModernDiagramLinkItem;
const UModernDiagramCoordinateManager coordinates(nullptr);

QString parentPath(const QString& path) {
    return path.section('.',0,-2);
}
QString localPath(const QString& path,const QString& scope) {
    if(scope.isEmpty()) return path.section('.',0,0);
    if(!path.startsWith(scope+".")) return {};
    return scope+"."+path.mid(scope.size()+1).section('.',0,0);
}
QRectF around(QPointF p,QSizeF size) {
    QRectF r(QPointF(),size);
    r.moveCenter(p);
    return r;
}
}

UModernDiagramDocumentView::UModernDiagramDocumentView(QWidget* parent)
    : UModernDiagramView(nullptr,new QGraphicsScene) {
    setParent(parent);
    scene()->setParent(this);
    setAcceptDrops(false);
    viewport()->setAcceptDrops(false);
    setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    setDragMode(ScrollHandDrag);
    setTransformationAnchor(AnchorUnderMouse);
    setResizeAnchor(AnchorViewCenter);
    setViewportUpdateMode(FullViewportUpdate);
    setMinimumSize(140,90);
    setFrameShape(QFrame::NoFrame);
    setCacheMode(QGraphicsView::CacheNone);
    contextTimer=new QTimer(this);
    contextTimer->setSingleShot(true);
    connect(contextTimer,&QTimer::timeout,this,[this]{
        if(contextRequested && !pendingContextPath.isEmpty())
            contextRequested(pendingContextPath,pendingContextGlobal);
    });
}

void UModernDiagramDocumentView::loadLevel(const UDiagramDocument& doc,const QString& scope,
                                           const QSet<QString>& pinned) {
    start.clear();
    mapRect={};
    level=scope;
    fixed=pinned;
    nodes.clear();
    edges.clear();
    boundary.clear();
    tips.clear();
    scene()->clear();
    QFont nameFont=font();
    nameFont.setWeight(QFont::DemiBold);
    QFontMetrics fm(nameFont);
    for(const auto& item:doc.components) {
        const auto& path=item.path;
        if(parentPath(path)!=scope) continue;
        auto n=new Node(nullptr,path.section('.',-1),item.type);
        n->setFlag(QGraphicsItem::ItemSendsGeometryChanges);
        if(!item.movable) fixed.insert(path);
        n->setFlag(QGraphicsItem::ItemIsMovable,!fixed.contains(path));
        n->setCursor(fixed.contains(path)?Qt::ArrowCursor:Qt::SizeAllCursor);
        // Keep the designer's shapes and port categories, including when a
        // larger system font requires more room for the name and class.
        auto w=qMax(180,32+qMax(fm.horizontalAdvance(n->nodeName),fm.horizontalAdvance("["+item.type+"]")));
        auto h=qMax(53,2*fm.height()+18);
        n->setRect(-w*.5,-h*.5,w,h);
        for(auto* ports:{&n->inputs,&n->outputs})
            for(auto& port:*ports) port.pos.setX(port.isInput?-w*.5:w*.5);
        n->m_portsCacheValid=n->m_cacheValid=true;
        n->setPos(coordinates.scenePosFromKernel(item.position));
        n->setData(0,path);
        auto lock=new QGraphicsSimpleTextItem(fixed.contains(path)?QStringLiteral("◆"):QString(),n);
        lock->setBrush(palette().highlight());
        lock->setPos(n->rect().right()-18,n->rect().top()+2);
        auto bar=new QGraphicsRectItem(n);
        bar->setRect(n->rect().left()+10,n->rect().bottom()-6,w-20,4);
        bar->setPen(Qt::NoPen);
        bar->setData(1,true);
        tips[path]=path+" ["+item.type+"]";
        n->setToolTip(tips[path]);
        scene()->addItem(n);
        nodes.insert(path,n);
    }
    QMap<QString,Edge*> combined;
    for(const auto& link:doc.connections) {
        auto a=localPath(link.source,scope), b=localPath(link.target,scope);
        auto src=nodes.value(a), dst=nodes.value(b);
        if(!src&&!dst) continue;
        if(src==dst && (link.source!=a || link.target!=b)) continue;
        const QString from=link.source+"."+link.output, to=link.target+"."+link.input;
        auto sc=a==link.source?PortCategory::Own:PortCategory::Child;
        auto dc=b==link.target?PortCategory::Own:PortCategory::Child;
        QString id=(src?a+QString::number(int(sc)):"<"+from)+"|"+(dst?b+QString::number(int(dc)):">"+to);
        auto tip=from+QStringLiteral(" → ")+to;
        if(auto existing=combined.value(id)){
            existing->incrementParallelCount();
            existing->setToolTip(existing->toolTip()+"\n"+tip);
            continue;
        }
        Edge* edge=nullptr;
        if(src&&dst) edge=new Edge(src,dst,sc,dc);
        else if(dst) {
            auto& pin=boundary["<"+from];
            if(!pin) pin=new UModernDiagramExternalSourceItem(nullptr,link.source,link.output);
            edge=new Edge(static_cast<UModernDiagramExternalSourceItem*>(pin),dst,dc,from);
        } else {
            auto& pin=boundary[">"+to];
            if(!pin) pin=new UModernDiagramExternalSinkItem(nullptr,link.target,link.input);
            edge=new Edge(src,static_cast<UModernDiagramExternalSinkItem*>(pin),sc,to);
        }
        if(src){
            src->m_connectedLinks<<edge;
            src->m_hasOutputPortsCache[sc]=src->m_hasConnectionsToOutputCache[sc]=true;
        }
        if(dst){
            dst->m_connectedLinks<<edge;
            dst->m_hasInputPortsCache[dc]=dst->m_hasConnectionsToInputCache[dc]=true;
        }
        edge->setToolTip(tip);
        edge->setAcceptedMouseButtons(Qt::NoButton);
        scene()->addItem(edge);
        edges<<edge;
        combined[id]=edge;
    }
    for(auto pin:boundary) {
        pin->setFlag(QGraphicsItem::ItemIsMovable,false);
        pin->setFlag(QGraphicsItem::ItemIsSelectable,false);
        pin->setCursor(Qt::ArrowCursor);
        scene()->addItem(pin);
    }
    route();
    selectPath(current);
}

void UModernDiagramDocumentView::route(){
    QRectF bounds;
    for(auto n:nodes) bounds|=n->sceneBoundingRect();
    // Sort boundary connectors by the row they reach. A name sort can put
    // the last stimulus next to the first synapse and cross the entire level.
    QMap<QGraphicsItem*,double> preferred;
    for(auto edge:edges){
        if(auto pin=edge->externalSource()) preferred[pin]=edge->dst()->pos().y();
        if(auto pin=edge->externalSink()) preferred[pin]=edge->src()->pos().y();
    }
    auto pins=boundary.keys();
    std::stable_sort(pins.begin(),pins.end(),[&](const QString& a,const QString& b){
        return preferred.value(boundary[a])<preferred.value(boundary[b]);
    });
    double yLeft=bounds.top(),yRight=bounds.top();
    for(const auto& key:pins){
        auto pin=boundary[key];
        auto r=pin->boundingRect();
        bool left=key.startsWith('<');
        auto& y=left?yLeft:yRight;
        y=qMax(y,preferred.value(pin)-r.height()/2);
        pin->setPos((left?bounds.left()-48-r.right():bounds.right()+48-r.left()),y-r.top());
        y+=r.height()+10;
    }
    int lane=0;
    for(auto link:edges) {
        if(link->isExternalIncoming()) link->setRouteParallelIndex((lane++)%6);
        link->updateGeometry();
    }
    auto r=extent();
    scene()->setSceneRect(r.adjusted(-1500,-1200,1500,1200));
}
UDiagramPositions UModernDiagramDocumentView::positions() const {
    UDiagramPositions result;
    for(auto i=nodes.cbegin();i!=nodes.cend();++i)
        result[i.key()]=coordinates.kernelPosFromScene(i.value()->pos());
    return result;
}

QPointF UModernDiagramDocumentView::vacant(QPointF origin,const QList<QRectF>& occupied,QSizeF size){
    // Search near the insertion point. Prefer a new row over a new column.
    QPointF p=origin;
    for(int pass=0;pass<=occupied.size();++pass) {
        QRectF test=around(p,size);
        qreal bottom=test.top();
        for(const auto& old:occupied) if(old.intersects(test)) bottom=qMax(bottom,old.bottom()+4);
        if(bottom==test.top()) return p;
        p.setY(bottom+size.height()/2);
    }
    return p;
}

UDiagramPositions UModernDiagramDocumentView::arrange(bool collisionsOnly) const {
    // Layer forward paths starting from sources. Ignore return edges once a
    // vertex has been placed. Preserve row order inside each layer.
    auto keys=nodes.keys();
    std::stable_sort(keys.begin(),keys.end(),[&](const QString& a,const QString& b){
        auto x=nodes.value(a)->pos(),y=nodes.value(b)->pos();
        return x.x()==y.x()?x.y()<y.y():x.x()<y.x();
    });
    QMap<QString,QStringList> inputs;
    for(auto e:edges) if(e->src() && e->dst() && e->src()!=e->dst())
        inputs[e->dst()->data(0).toString()]<<e->src()->data(0).toString();
    QMap<QString,int> layer;
    while(layer.size()<keys.size()){
        QString next;
        int least=keys.size()+edges.size()+1;
        for(const auto& key:keys) if(!layer.contains(key)){
            int unknown=0;
            for(const auto& a:inputs.value(key)) if(!layer.contains(a)) ++unknown;
            if(unknown<least){least=unknown;next=key;}
        }
        int col=0;
        for(const auto& a:inputs.value(next)) if(layer.contains(a)) col=qMax(col,layer[a]+1);
        layer[next]=col;
    }
    auto result=positions();
    QList<QRectF> occupied;
    QMap<int,QStringList> columns;
    double width=0,height=0;
    for(const auto& key:keys){
        auto r=nodes[key]->sceneBoundingRect();
        width=qMax(width,r.width()+70);
        height=qMax(height,r.height()+24);
        if(fixed.contains(key)) occupied<<r.adjusted(-10,-5,10,5);
        else columns[layer[key]]<<key;
    }
    int xColumn=0;
    for(auto i=columns.cbegin();i!=columns.cend();++i){
        int row=0;
        // Split very long parallel banks into groups.
        const int rows=qMax(7,int(std::ceil(std::sqrt(double(i->size())*2))));
        for(const auto& key:i.value()){
            QPointF p=nodes[key]->pos();
            if(!collisionsOnly) p=QPointF((xColumn+row/rows)*width,
                (row%rows-.5*(qMin(rows,int(i->size()))-1))*height);
            auto size=nodes[key]->boundingRect().size()+QSizeF(20,10);
            p=vacant(p,occupied,size);
            occupied<<around(p,size);
            result[key]=coordinates.kernelPosFromScene(p);
            ++row;
        }
        xColumn+=(row+rows-1)/rows;
    }
    return result;
}

void UModernDiagramDocumentView::preview(const UDiagramPositions& values){
    for(auto it=values.cbegin();it!=values.cend();++it)
        if(auto n=nodes.value(it.key())) n->setPos(coordinates.scenePosFromKernel(it.value()));
    route();
}

void UModernDiagramDocumentView::mark(const QString& key,const QColor& color,const QString& text){
    auto n=nodes.value(key);
    if(!n) return;
    for(auto child:n->childItems()) if(child->data(1).toBool())
        static_cast<QGraphicsRectItem*>(child)->setBrush(color);
    n->setToolTip(tips.value(key)+"\n"+text);
}

void UModernDiagramDocumentView::selectPath(const QString& path,bool center){
    current=path;
    scene()->clearSelection();
    if(auto n=nodes.value(localPath(path,level))){
        n->setSelected(true);
        if(center) centerOn(n->pos());
    }
    highlight();
}
void UModernDiagramDocumentView::highlight(){
    bool active=!scene()->selectedItems().isEmpty();
    for(auto edge:edges){
        bool direct=(edge->src()&&edge->src()->isSelected())||(edge->dst()&&edge->dst()->isSelected());
        edge->setOpacity(!active||direct?1.:.42);
        edge->setZValue(direct?-.5:-1);
    }
    for(auto node:nodes) node->setZValue(node->isSelected()?2:0);
}
QRectF UModernDiagramDocumentView::extent() const{
    return scene()->itemsBoundingRect().adjusted(-20,-20,20,20);
}
void UModernDiagramDocumentView::restore(double scale,QPointF center){
    // A click can arrive after Fit but before the next paint.
    mapRect={};
    setTransform(QTransform::fromScale(scale,scale));
    centerOn(center);
    if(zoomChanged) zoomChanged();
}
void UModernDiagramDocumentView::fit(bool overview){
    auto r=extent();
    double z=qMin((viewport()->width()-6.)/r.width(),(viewport()->height()-6.)/r.height());
    restore(qBound(overview?.01:.80,z,overview?2.:1.2),r.center());
    // First opening centres the structure, not the editor's default selection.
    // Focus a particular component only when explicitly requested.
}
void UModernDiagramDocumentView::zoom(double factor){
    double old=transform().m11();
    double change=qBound(.05,old*factor,5.)/old;
    mapRect={};
    scale(change,change);
    if(zoomChanged) zoomChanged();
}
void UModernDiagramDocumentView::wheelEvent(QWheelEvent* e){
    int delta=e->angleDelta().y();
    if(delta) zoom(std::pow(1.16,delta/120.));
    e->accept();
}
QString UModernDiagramDocumentView::pathAt(QPoint p) const{
    for(auto item:items(p)) if(auto n=dynamic_cast<Node*>(item)) return n->data(0).toString();
    return {};
}
void UModernDiagramDocumentView::mousePressEvent(QMouseEvent* e){
    // The first click of a right double-click must not select a component
    // (selection can switch the signal being inspected in the host).
    if(e->button()!=Qt::LeftButton || nodes.isEmpty()){e->accept();return;}
    if(mapRect.contains(e->pos()) && pathAt(e->pos()).isEmpty()){
        centerOn(mapTransform.inverted().map(QPointF(e->pos())));
        e->accept();return;
    }
    start=positions();
    QGraphicsView::mousePressEvent(e);
    highlight();
}
void UModernDiagramDocumentView::mouseMoveEvent(QMouseEvent* e){
    QGraphicsView::mouseMoveEvent(e);
}
void UModernDiagramDocumentView::mouseReleaseEvent(QMouseEvent* e){
    // A double-click can have replaced the entire level before button-up.
    // Only a matching press on this level may select or move a node.
    if(e->button()!=Qt::LeftButton || start.isEmpty()){e->accept();return;}
    QGraphicsView::mouseReleaseEvent(e);
    auto now=positions();
    bool dragged=now!=start;
    start.clear();
    if(dragged){
        route();
        if(moved) moved(now);
    }
    auto key=pathAt(e->pos());
    if(!key.isEmpty() && selected && !dragged) selected(key);
    highlight();
}
void UModernDiagramDocumentView::mouseDoubleClickEvent(QMouseEvent* e){
    e->accept();
    start.clear();
    if(contextTimer)contextTimer->stop();
    if(e->button()==Qt::RightButton){
        if(upRequested)upRequested();
        return;
    }
    if(e->button()!=Qt::LeftButton)return;
    const auto path=pathAt(e->pos());
    if(!path.isEmpty() && opened)opened(path);
}
void UModernDiagramDocumentView::contextMenuEvent(QContextMenuEvent* e){
    if(!contextRequested){UModernDiagramView::contextMenuEvent(e);return;}
    const auto path=pathAt(e->pos());
    if(path.isEmpty()){e->accept();return;}
    pendingContextPath=path;
    pendingContextGlobal=e->globalPos();
    // Defer slightly past double-click window so right double-click still goes up.
    contextTimer->start(QApplication::doubleClickInterval());
    e->accept();
}
void UModernDiagramDocumentView::drawForeground(QPainter* painter,const QRectF& rect){
    Q_UNUSED(rect);
    mapRect={};
    auto r=extent(),visible=mapToScene(viewport()->rect()).boundingRect();
    if(visible.contains(r)||viewport()->height()<200||viewport()->width()<400||nodes.isEmpty())return;
    // Keep a fixed anchor. In a split view the inset can otherwise cover
    // both the name and the clickable centre of a component.
    const QRect inset(viewport()->width()-144,10,134,82);
    const auto covered=mapToScene(inset.adjusted(-3,-3,3,3)).boundingRect();
    for(auto n:nodes)if(covered.intersects(n->sceneBoundingRect()))return;
    mapRect=inset;
    painter->save();
    painter->resetTransform();
    double s=qMin(124./r.width(),72./r.height());
    mapTransform=QTransform::fromTranslate(mapRect.center().x(),mapRect.center().y());
    mapTransform.scale(s,s).translate(-r.center().x(),-r.center().y());
    painter->setClipRect(mapRect);
    painter->fillRect(mapRect,palette().alternateBase());
    for(auto n:nodes) painter->fillRect(mapTransform.mapRect(n->sceneBoundingRect()),n->isSelected()?palette().highlight():palette().mid());
    painter->setPen(QPen(palette().highlight(),1.5));
    painter->drawRect(mapTransform.mapRect(visible).intersected(mapRect.adjusted(1,1,-1,-1)));
    painter->restore();
}
QImage UModernDiagramDocumentView::renderLevel() const{
    auto r=extent();
    double s=qMin(2.,qMin(4096./r.width(),3072./r.height()));
    QImage image((r.size()*s).toSize().expandedTo(QSize(1,1)),QImage::Format_ARGB32_Premultiplied);
    image.fill(palette().base().color());
    QPainter painter(&image);
    painter.setRenderHints(renderHints());
    scene()->render(&painter,QRectF(image.rect()),r);
    painter.end();
    return image;
}
