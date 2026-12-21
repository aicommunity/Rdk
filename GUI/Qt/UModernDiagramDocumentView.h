#pragma once
#include "UModernDiagramView.h"
#include <QMap>
#include <QSet>
#include <QColor>
#include <functional>
class UModernDiagramNodeItem;
class UModernDiagramLinkItem;
class QTimer;

// Model-independent input to the modern diagram. Paths are absolute within
// the document. Positions use Rdk kernel coordinates, not screen pixels.
struct UDiagramDocument {
    struct Component {
        QString path, type;
        QPointF position;
        bool movable = true;
    };
    struct Connection {
        QString source, output, target, input;
    };
    QVector<Component> components;
    QVector<Connection> connections;
};
using UDiagramPositions = QMap<QString, QPointF>;

class UModernDiagramDocumentView final : public UModernDiagramView {
public:
    explicit UModernDiagramDocumentView(QWidget* parent);
    void loadLevel(const UDiagramDocument&, const QString& scope, const QSet<QString>& pinned);
    UDiagramPositions positions() const;
    UDiagramPositions arrange(bool collisionsOnly) const;
    void preview(const UDiagramPositions&);
    void mark(const QString& path, const QColor&, const QString& description);
    void selectPath(const QString& path, bool center = false);
    void fit(bool overview = false);
    void zoom(double factor);
    void restore(double scale, QPointF center);
    QRectF extent() const;
    QImage renderLevel() const;
    std::function<void(QString)> selected, opened;
    std::function<void(QString, QPoint)> contextRequested;
    std::function<void(const UDiagramPositions&)> moved;
    std::function<void()> zoomChanged, upRequested;
    QMap<QString, UModernDiagramNodeItem*> nodes;
    QList<UModernDiagramLinkItem*> edges;
    static QPointF vacant(QPointF origin, const QList<QRectF>& occupied, QSizeF size);
protected:
    void wheelEvent(QWheelEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void drawForeground(QPainter*,const QRectF&) override;
    bool viewportEvent(QEvent* e) override { return QGraphicsView::viewportEvent(e); }
private:
    QString current, level;
    QTimer* contextTimer = nullptr;
    QString pendingContextPath;
    QPoint pendingContextGlobal;
    QMap<QString, QGraphicsItem*> boundary;
    QMap<QString, QString> tips;
    QSet<QString> fixed;
    QRectF mapRect;
    QTransform mapTransform;
    UDiagramPositions start;
    void route();
    void highlight();
    QString pathAt(QPoint) const;
};
