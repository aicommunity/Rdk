#ifndef PLOT_DOCUMENT_H
#define PLOT_DOCUMENT_H

#include <QColor>
#include <QList>
#include <QString>
#include <QVector>
#include <string>
#include <typeinfo>

namespace RDK
{
class USerStorageXML;
}

namespace NMSDK
{
namespace Plot
{

enum class DataRoleKind
{
    Time = 0,
    Property = 1
};

enum class VizKind
{
    TimeSeries = 0,
    XYLine = 1,
    XYScatter = 2
};

/// How a PropertyRef addresses a matrix/vector property.
enum class SliceKind
{
    Cell = 0,   ///< single (jx, jy) — scalar reader / one cell
    Row = 1,    ///< entire row jx (jy ignored)
    Column = 2  ///< entire column jy (jx ignored)
};

enum class InteractionMode
{
    TrackLatest = 0,
    FrozenZoom = 1,
    Pan = 2
};

inline bool isXYFamily(VizKind kind)
{
    return kind == VizKind::XYLine || kind == VizKind::XYScatter;
}

inline bool sameVizFamily(VizKind a, VizKind b)
{
    return isXYFamily(a) == isXYFamily(b);
}

struct PropertyRef
{
    QString component;
    QString property;
    int jx = -1;
    int jy = -1;
    SliceKind slice = SliceKind::Cell;
};

inline bool isSliceBinding(const PropertyRef& prop)
{
    return prop.slice == SliceKind::Row || prop.slice == SliceKind::Column;
}

struct DataRole
{
    DataRoleKind kind = DataRoleKind::Time;
    PropertyRef prop;
};

// Only an explicit user choice may follow the current channel. A missing
// nonnegative address must never fall back to the currently selected model.
constexpr int FollowActiveChannel = -1;

struct DataBinding
{
    int channel = 0;
    DataRole x;
    DataRole y;
    int windowSize = 10000;
    /// XY only: min model-time gap between accepted points (ms). 0 = off.
    int xyMinIntervalMs = 0;
    /// XY only: skip candidate if Euclidean distance to any ring point is below this. 0 = off.
    double xyMinDistance = 0.0;
};

struct PlotSeriesVisual
{
    QString displayName;
    QColor color = Qt::blue;
    int width = 2;
    int penStyle = 1; // Qt::SolidLine
};

struct PlotSeries
{
    QString id;
    PlotSeriesVisual visual;
    double yOffset = 0.0;
    bool enabled = true;
    DataBinding binding;
};

struct PlotPanel
{
    QString id; ///< Stable UUID; persisted as PanelId (schema v3+).
    VizKind viz = VizKind::TimeSeries;
    QString title;
    QString axisXName = QStringLiteral("time, sec");
    QString axisYName = QStringLiteral("Output parameter");
    double axisYMin = -1.0;
    double axisYMax = 1.0;
    double axisXMin = 0.0;
    double axisXMax = 1.0;
    double axisXRange = 5.0;
    bool legendVisible = true;
    bool titleVisible = true;
    bool trackLatest = true;
    /// When false, panel stays in the document but is not placed in the grid.
    bool visible = true;
    /// Fixed Y/X range editing (inspector); Auto uses track/extents.
    bool fixedYRange = false;
    bool fixedXRange = false;
    InteractionMode interaction = InteractionMode::TrackLatest;
    int updateIntervalMs = 200;
    QVector<PlotSeries> series;
};

struct PlotDocument
{
    /// v3: stable PanelId/SerieId, PanelVisible; layout geometry ≠ composition.
    static constexpr int CurrentSchemaVersion = 3;

    int schemaVersion = CurrentSchemaVersion;
    int gridRows = 1;
    int gridCols = 1;
    /// Dense chrome (shared tool strip, compact titles) preferred for multi-panel.
    bool denseGrid = false;
    QList<int> colSplitterSizes;
    QVector<QList<int>> rowSplitterSizes;
    QVector<PlotPanel> panels;
};

/// Allocate a new stable panel/series id.
QString makePlotObjectId(const QString& prefix = QStringLiteral("panel"));

inline DataBinding makeTimeSeriesBinding(int channel,
                                         const QString& component,
                                         const QString& property,
                                         int jx,
                                         int jy)
{
    DataBinding b;
    b.channel = channel;
    b.x.kind = DataRoleKind::Time;
    b.y.kind = DataRoleKind::Property;
    b.y.prop.component = component;
    b.y.prop.property = property;
    b.y.prop.jx = jx;
    b.y.prop.jy = jy;
    return b;
}

inline DataBinding makeXYBinding(int channel,
                                 const PropertyRef& xProp,
                                 const PropertyRef& yProp,
                                 int windowSize = 2000,
                                 int xyMinIntervalMs = 0,
                                 double xyMinDistance = 0.0)
{
    DataBinding b;
    b.channel = channel;
    b.windowSize = windowSize;
    b.xyMinIntervalMs = xyMinIntervalMs;
    b.xyMinDistance = xyMinDistance;
    b.x.kind = DataRoleKind::Property;
    b.x.prop = xProp;
    b.y.kind = DataRoleKind::Property;
    b.y.prop = yProp;
    return b;
}

QString vizKindToString(VizKind kind);
VizKind vizKindFromString(const QString& s, VizKind fallback = VizKind::TimeSeries);

/// Watchable property types (double/int and MDMatrix/MDVector of those).
bool isWatchableLanguageType(const std::type_info& ti);
bool isScalarWatchableLanguageType(const std::type_info& ti);

/// Save PlotDocument layout into current XML node (UWatchTab node).
void savePlotDocument(RDK::USerStorageXML& xml, const PlotDocument& doc);

/// Load PlotDocument from current XML node. Supports schema v1 (no version) and v2+.
bool loadPlotDocument(RDK::USerStorageXML& xml, PlotDocument& doc);

} // namespace Plot
} // namespace NMSDK

#endif // PLOT_DOCUMENT_H
