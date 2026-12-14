#pragma once
#include <QPainterPath>
#include <QRectF>

namespace ModernDiagram {
// Ports face right at the source and left at the receiver. A direct cubic
// in the opposite direction enters both nodes and hides reciprocal links.
inline QPainterPath linkPath(const QPointF &start, const QPointF &end,
                             const QRectF &source, const QRectF &receiver)
{
    QPainterPath path(start);
    if(end.x() > start.x() || source.isEmpty() || receiver.isEmpty())
    {
        const QPointF handle((end.x()-start.x())*.4,0);
        path.cubicTo(start+handle,end-handle,end);
        return path;
    }
    const qreal gap=24;
    const qreal right=source.right()+gap;
    const qreal left=receiver.left()-gap;
    qreal y;
    if(source.bottom()+2*gap < receiver.top())
        y=(source.bottom()+receiver.top())/2;
    else if(receiver.bottom()+2*gap < source.top())
        y=(receiver.bottom()+source.top())/2;
    else if(start.y() < end.y())
        y=qMax(source.bottom(),receiver.bottom())+gap;
    else
        y=qMin(source.top(),receiver.top())-gap;

    const qreal r=gap/2;
    const qreal from=start.y()<y?r:-r;
    const qreal to=end.y()<y?r:-r;
    path.lineTo(right-r,start.y());
    path.quadTo(right,start.y(),right,start.y()+from);
    path.lineTo(right,y-from);
    path.quadTo(right,y,right-r,y);
    path.lineTo(left+r,y);
    path.quadTo(left,y,left,y-to);
    path.lineTo(left,end.y()+to);
    path.quadTo(left,end.y(),left+r,end.y());
    path.lineTo(end);
    return path;
}
}
