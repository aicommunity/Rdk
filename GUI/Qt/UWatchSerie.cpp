#include "UWatchSerie.h"
#include "Plot/PlotDataAdapter.h"
#include "../../Core/Engine/UController.h"
#include "../../Core/Engine/UEnvironment.h"
#include "rdk.h"
#include <rdk_application.h>
#include <QtGlobal>

UWatchSerie::UWatchSerie()
{
    isOnline = true;
    m_plotSeriesId = NMSDK::Plot::makePlotObjectId(QStringLiteral("serie"));
}

UWatchSerie::~UWatchSerie()
{
    releaseReaders();
}

void UWatchSerie::resetSamples()
{
    if (count())
        clear();
    xyRing.clear();
    xyLastXSimTime = xyLastYSimTime = xyLastAcceptSimTime = -1.0;
}

void UWatchSerie::releaseReaders()
{
    // An environment can disappear while a template or a panel is still
    // open. Never decrement the registration of an unrelated replacement.
    if (m_readerChannel >= 0 && (data_reader || x_data_reader))
    {
        auto env = RDK::GetEnvironmentLock(m_readerChannel);
        if (env)
        {
            const auto binding = toBinding();
            const auto release = [&](const NMSDK::Plot::PropertyRef& prop, RDK::UControllerDataReader* owned) {
                if (owned && NMSDK::Plot::getPropertyReader(env.Get(), prop) == owned)
                    env->UnRegisterDataReader(prop.component.toStdString(), prop.property.toStdString(),
                                              qMax(0, prop.jx), qMax(0, prop.jy));
            };
            release(binding.y.prop, data_reader);
            release(binding.x.prop, x_data_reader);
        }
    }
    data_reader = x_data_reader = nullptr;
    m_readerChannel = -1;
}

RDK::UELockPtr<RDK::UEnvironment> UWatchSerie::lockReaders(double timeInterval)
{
    using namespace NMSDK::Plot;
    const int channel = resolveWatchChannel(indexChannel);
    if (channel != m_readerChannel)
    {
        // Release the previous environment before taking another channel lock.
        releaseReaders();
        resetSamples();
        m_readerChannel = channel;
    }
    if (channel < 0 || isMatrixSliceXY())
    {
        setOnlineStatus(false);
        return RDK::UELockPtr<RDK::UEnvironment>(nullptr, nullptr);
    }
    auto env = RDK::GetEnvironmentLock(channel);
    if (!env)
    {
        data_reader = x_data_reader = nullptr;
        setOnlineStatus(false);
        return env;
    }

    const auto binding = toBinding();
    const bool xy = isXYFamily(vizKind);
    const auto bind = [&](const PropertyRef& prop, RDK::UControllerDataReader*& owned) {
        if (!watchCellFitsShape(env.Get(), prop))
        {
            if (owned && getPropertyReader(env.Get(), prop) == owned)
                env->UnRegisterDataReader(prop.component.toStdString(), prop.property.toStdString(),
                                          prop.jx, prop.jy);
            owned = nullptr;
            return;
        }
        // A registered reader can be invalidated by a new model or matrix size.
        // Compare, never dereference, the old address until it has been checked.
        if (owned && getPropertyReader(env.Get(), prop) == owned)
            return;
        if (owned)
            resetSamples();
        owned = nullptr;
        if (prop.component.isEmpty() || prop.property.isEmpty())
            return;
        auto* registered = env->RegisterDataReader(prop.component.toStdString(), prop.property.toStdString(),
                                                   qMax(0, prop.jx), qMax(0, prop.jy));
        if (registered && getPropertyReader(env.Get(), prop) == registered)
        {
            owned = registered;
            owned->SetTimeInterval(xy ? 0.0 : timeInterval);
            if (!xy && owned->NumPoints > 0)
                windowSize = qMax(windowSize, owned->NumPoints);
        }
    };
    bind(binding.y.prop, data_reader);
    if (xy)
        bind(binding.x.prop, x_data_reader);
    setOnlineStatus(data_reader && (!xy || x_data_reader));
    return env;
}

void UWatchSerie::setPlotSeriesId(const QString& id)
{
    m_plotSeriesId = id.isEmpty()
                         ? NMSDK::Plot::makePlotObjectId(QStringLiteral("serie"))
                         : id;
}

void UWatchSerie::setOnlineStatus(bool online)
{
    if (isOnline == online)
        return;
    isOnline = online;
    if (!online)
        resetSamples();
    setOpacity(online ? 1.0 : 0.45);
}

NMSDK::Plot::DataBinding UWatchSerie::toBinding() const
{
    using namespace NMSDK::Plot;
    if (vizKind == VizKind::XYLine || vizKind == VizKind::XYScatter)
    {
        PropertyRef xProp{xNameComponent, xNameProperty, xJx, xJy, xSlice};
        PropertyRef yProp{nameComponent, nameProperty, Jx, Jy, ySlice};
        return makeXYBinding(indexChannel, xProp, yProp, windowSize, xyMinIntervalMs, xyMinDistance);
    }
    DataBinding b = makeTimeSeriesBinding(indexChannel, nameComponent, nameProperty, Jx, Jy);
    // Preserve runtime window (synced from AxisXrange / reader NumPoints).
    if (windowSize > 0)
        b.windowSize = windowSize;
    return b;
}

void UWatchSerie::applyBinding(const NMSDK::Plot::DataBinding& binding, NMSDK::Plot::VizKind viz)
{
    using namespace NMSDK::Plot;
    releaseReaders();
    resetSamples();
    vizKind = viz;
    indexChannel = binding.channel;
    windowSize = binding.windowSize > 0 ? binding.windowSize : 10000;
    xyMinIntervalMs = qMax(0, binding.xyMinIntervalMs);
    xyMinDistance = binding.xyMinDistance > 0.0 ? binding.xyMinDistance : 0.0;

    if (binding.y.kind == DataRoleKind::Property)
    {
        nameComponent = binding.y.prop.component;
        nameProperty = binding.y.prop.property;
        Jx = binding.y.prop.jx;
        Jy = binding.y.prop.jy;
        ySlice = binding.y.prop.slice;
    }

    if (binding.x.kind == DataRoleKind::Property)
    {
        xNameComponent = binding.x.prop.component;
        xNameProperty = binding.x.prop.property;
        xJx = binding.x.prop.jx;
        xJy = binding.x.prop.jy;
        xSlice = binding.x.prop.slice;
    }
    else
    {
        xNameComponent.clear();
        xNameProperty.clear();
        xJx = -1;
        xJy = -1;
        xSlice = SliceKind::Cell;
        x_data_reader = nullptr;
        xyRing.clear();
        xyLastXSimTime = -1.0;
        xyLastYSimTime = -1.0;
        xyLastAcceptSimTime = -1.0;
    }
}

NMSDK::Plot::PlotSeries UWatchSerie::toPlotSeries() const
{
    NMSDK::Plot::PlotSeries s;
    s.id = m_plotSeriesId;
    s.visual.displayName = name();
    s.visual.color = color();
    s.visual.width = pen().width();
    s.visual.penStyle = static_cast<int>(pen().style());
    s.yOffset = YShift;
    // Availability is transient. A disconnected source must retain its
    // visibility when the same template is opened on a compatible model.
    s.enabled = isVisible();
    s.binding = toBinding();
    return s;
}
