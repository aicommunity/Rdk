#include "PlotDataAdapter.h"
#include "TimeSeriesEnvelope.h"

#include "../../Core/Engine/UController.h"
#include "../../Core/Engine/UEnvironment.h"
#include "../../Core/Math/MDMatrix.h"
#include "../../Core/Math/MDVector.h"
#include "../../Core/Math/UWatchablePropertyTypes.h"
#include "../../Core/Engine/UStorage.h"
#include <QObject>
#include <QLocale>
#include <QSettings>

#include "rdk.h"
#include <rdk_application.h>
#include <rdk_init.h>

#include <algorithm>
#include <cmath>
#include <list>
#include <QtGlobal>

namespace NMSDK
{
namespace Plot
{

int resolveWatchChannel(int channel)
{
    const int resolved = channel == FollowActiveChannel ? Core_GetSelectedChannelIndex() : channel;
    return resolved >= 0 && resolved < Core_GetNumChannels() ? resolved : -1;
}

bool watchUsesRussian()
{
    auto language = qEnvironmentVariable("NMSDK_TRAINING_LANGUAGE");
    if (language.isEmpty())
        language = QSettings("NeuroModeler", "NeuroModeler").value("Startup/Language").toString();
    return language == "ru" || (language.isEmpty() && QLocale().language() == QLocale::Russian);
}

static bool fitsPropertyShape(const std::type_info& type, const PropertyRef& ref)
{
    // The core samples scalar values regardless of both coordinates, and
    // vector values regardless of the column. Watch must keep exact addresses.
    if (RDK::isScalarWatchableLanguageType(type))
        return ref.jx == 0 && ref.jy == 0;
    if (type == typeid(RDK::MDVector<double>) || type == typeid(RDK::MDVector<int>))
        return ref.jx >= 0 && ref.jy == 0;
    return ref.jx >= 0 && ref.jy >= 0;
}

bool watchCellFitsShape(RDK::UEnvironment* env, const PropertyRef& ref)
{
    if (!env || ref.jx < 0 || ref.jy < 0)
        return false;
    if (ref.jx == 0 && ref.jy == 0)
        return true; // GetDataReader still checks existence and physical bounds.
    const auto model = env->GetModel();
    if (!model)
        return false;
    const auto component = model->GetComponentL(ref.component.toStdString(), true);
    const auto property = component ? component->FindProperty(ref.property.toStdString())
                                    : RDK::UEPtr<RDK::UIProperty>();
    return property && fitsPropertyShape(property->GetLanguageType(), ref);
}

QString watchCellIssue(int channel, const PropertyRef& ref)
{
    const bool ru = watchUsesRussian();
    if (channel < 0 || resolveWatchChannel(channel) < 0)
        return (ru ? QObject::tr("Канал %1 недоступен.") : QObject::tr("Channel %1 is unavailable.")).arg(channel);
    const auto model = RDK::GetModelLock<RDK::UContainer>(channel);
    if (!model || ref.component.isEmpty() || ref.property.isEmpty())
        return ru ? QObject::tr("Выберите компонент и свойство.") : QObject::tr("Choose a component and a property.");
    const auto component = model->GetComponentL(ref.component.toStdString(), true);
    const auto property = component ? component->FindProperty(ref.property.toStdString())
                                    : RDK::UEPtr<RDK::UIProperty>();
    RDK::UControllerDataReader probe;
    if (!property || !probe.Configure(component, property))
        return (ru ? QObject::tr("Источник %1.%2 недоступен.") : QObject::tr("Source %1.%2 is unavailable."))
            .arg(ref.component, ref.property);
    if (fitsPropertyShape(property->GetLanguageType(), ref))
    {
        probe.SetMatrixCoord(ref.jx, ref.jy);
        if (probe.Update())
            return {};
    }
    return (ru ? QObject::tr("Источник %1.%2 (%3, %4) недоступен.")
               : QObject::tr("Source %1.%2 (%3, %4) is unavailable."))
        .arg(ref.component, ref.property).arg(ref.jx).arg(ref.jy);
}

RDK::UControllerDataReader* getPropertyReader(RDK::UEnvironment* env, const PropertyRef& prop)
{
    if (!env || prop.component.isEmpty() || prop.property.isEmpty())
        return nullptr;
    return env->GetDataReader(prop.component.toStdString(),
                              prop.property.toStdString(),
                              prop.jx < 0 ? 0 : prop.jx,
                              prop.jy < 0 ? 0 : prop.jy);
}

bool latestReaderValue(RDK::UControllerDataReader* reader, double& outValue)
{
    if (!reader || reader->YData.empty())
        return false;
    outValue = reader->YData.back();
    return true;
}

static bool latestReaderSimTime(RDK::UControllerDataReader* reader, double& outTime)
{
    if (!reader || reader->XData.empty())
        return false;
    outTime = reader->XData.back();
    return true;
}

static QVector<QPointF> sortedByAscendingX(const QVector<QPointF>& ring)
{
    QVector<QPointF> out = ring;
    std::stable_sort(out.begin(), out.end(),
                     [](const QPointF& a, const QPointF& b) { return a.x() < b.x(); });
    return out;
}

QVector<QPointF> sampleTimeSeries(RDK::UEnvironment* env,
                                  const PlotSeries& series,
                                  double yOffset,
                                  double viewMin,
                                  double viewMax)
{
    RDK::UControllerDataReader* reader = getPropertyReader(env, series.binding.y.prop);
    if (!reader)
        return {};
    return timeSeriesEnvelope(reader->XData, reader->YData, yOffset, viewMin, viewMax);
}

QVector<QPointF> decimatePointsEnvelope(const QVector<QPointF>& src, int drawBudget)
{
    const int n = src.size();
    if (n <= drawBudget || drawBudget < 2)
        return src;

    QVector<QPointF> points;
    points.reserve(drawBudget + 2);
    const int bucketCount = qMax(1, drawBudget / 2);
    const int bucketSize = (n + bucketCount - 1) / bucketCount;
    for (int b = 0; b < bucketCount; ++b)
    {
        const int start = b * bucketSize;
        if (start >= n)
            break;
        const int end = qMin(n, start + bucketSize);
        int minIdx = start;
        int maxIdx = start;
        for (int i = start + 1; i < end; ++i)
        {
            if (src[i].y() < src[minIdx].y())
                minIdx = i;
            if (src[i].y() > src[maxIdx].y())
                maxIdx = i;
        }
        if (minIdx <= maxIdx)
        {
            points.push_back(src[minIdx]);
            if (maxIdx != minIdx)
                points.push_back(src[maxIdx]);
        }
        else
        {
            points.push_back(src[maxIdx]);
            if (maxIdx != minIdx)
                points.push_back(src[minIdx]);
        }
    }
    const QPointF last = src.last();
    if (points.isEmpty() || points.last() != last)
        points.push_back(last);
    return points;
}

QVector<QPointF> samplePropertyPair(RDK::UEnvironment* env,
                                    const PlotSeries& series,
                                    double yOffset,
                                    QVector<QPointF>& ring,
                                    double& lastXSimTime,
                                    double& lastYSimTime,
                                    double& lastAcceptSimTime)
{
    RDK::UControllerDataReader* xReader = getPropertyReader(env, series.binding.x.prop);
    RDK::UControllerDataReader* yReader = getPropertyReader(env, series.binding.y.prop);
    // Gate on sim-time (XData.back), not FIFO size — size stays fixed once full.
    double xSim = 0.0;
    double ySim = 0.0;
    const bool haveXSim = latestReaderSimTime(xReader, xSim);
    const bool haveYSim = latestReaderSimTime(yReader, ySim);
    // Reset clears the same readers in place. A refresh may also miss that
    // empty interval and encounter the first points of a new run instead.
    const bool empty = !xReader || !yReader || xReader->YData.empty() || yReader->YData.empty()
                       || (!haveXSim && !haveYSim);
    if (empty || (haveXSim && xSim < lastXSimTime) || (haveYSim && ySim < lastYSimTime))
    {
        ring.clear();
        lastXSimTime = lastYSimTime = lastAcceptSimTime = -1.0;
        if (empty)
            return {};
    }

    const bool xChanged = haveXSim && (lastXSimTime < 0.0 || xSim != lastXSimTime);
    const bool yChanged = haveYSim && (lastYSimTime < 0.0 || ySim != lastYSimTime);
    if (!xChanged && !yChanged)
        return sortedByAscendingX(ring);

    double xv = 0.0;
    double yv = 0.0;
    if (!latestReaderValue(xReader, xv) || !latestReaderValue(yReader, yv))
    {
        if (haveXSim)
            lastXSimTime = xSim;
        if (haveYSim)
            lastYSimTime = ySim;
        return sortedByAscendingX(ring);
    }

    const QPointF candidate(xv, yv + yOffset);

    double simTime = 0.0;
    bool haveSim = false;
    if (haveYSim)
    {
        simTime = ySim;
        haveSim = true;
    }
    else if (haveXSim)
    {
        simTime = xSim;
        haveSim = true;
    }

    // Same-X dwell: update existing X anywhere in the ring (Y(x) is a function of X).
    constexpr double kSameXRel = 1e-9;
    constexpr double kSameXAbs = 1e-12;
    for (int i = 0; i < ring.size(); ++i)
    {
        const QPointF& pt = ring.at(i);
        const double tol = qMax(kSameXAbs, kSameXRel * qMax(qAbs(pt.x()), qAbs(candidate.x())));
        if (qAbs(pt.x() - candidate.x()) <= tol)
        {
            ring[i] = candidate;
            if (haveSim)
                lastAcceptSimTime = simTime;
            if (haveXSim)
                lastXSimTime = xSim;
            if (haveYSim)
                lastYSimTime = ySim;
            return sortedByAscendingX(ring);
        }
    }

    bool accept = true;
    if (accept && series.binding.xyMinIntervalMs > 0 && haveSim
        && lastAcceptSimTime >= 0.0)
    {
        const double minGapSec = series.binding.xyMinIntervalMs / 1000.0;
        if ((simTime - lastAcceptSimTime) < minGapSec)
            accept = false;
    }

    // Near-duplicate: reject when close on BOTH axes to any existing point.
    if (accept && series.binding.xyMinDistance > 0.0 && !ring.isEmpty())
    {
        const double minD = series.binding.xyMinDistance;
        for (const QPointF& pt : ring)
        {
            const double dx = qAbs(pt.x() - candidate.x());
            const double dy = qAbs(pt.y() - candidate.y());
            if (dx < minD && dy < minD)
            {
                accept = false;
                break;
            }
        }
    }

    if (accept)
    {
        ring.push_back(candidate);
        if (haveSim)
            lastAcceptSimTime = simTime;
        const int maxPoints =
            series.binding.windowSize > 0 ? series.binding.windowSize : 2000;
        // Chronological FIFO: drop oldest samples (ring stays time-ordered).
        while (ring.size() > maxPoints)
            ring.remove(0);
    }

    if (haveXSim)
        lastXSimTime = xSim;
    if (haveYSim)
        lastYSimTime = ySim;
    return sortedByAscendingX(ring);
}

namespace {

bool readSliceVector(RDK::UEngine* engine, const PropertyRef& prop, QVector<double>& out)
{
    out.clear();
    if (prop.component.isEmpty() || prop.property.isEmpty())
        return false;

    const std::string comp = prop.component.toStdString();
    const std::string name = prop.property.toStdString();

    // Try matrix double
    try
    {
        RDK::MDMatrix<double> m =
            engine->Model_GetComponentPropertyData<RDK::MDMatrix<double>>(comp.c_str(), name.c_str());
        const int rows = m.GetRows();
        const int cols = m.GetCols();
        if (prop.slice == SliceKind::Row)
        {
            const int r = prop.jx < 0 ? 0 : prop.jx;
            if (r < 0 || r >= rows)
                return false;
            out.reserve(cols);
            for (int c = 0; c < cols; ++c)
                out.push_back(m(r, c));
            return !out.isEmpty();
        }
        if (prop.slice == SliceKind::Column)
        {
            const int c = prop.jy < 0 ? 0 : prop.jy;
            if (c < 0 || c >= cols)
                return false;
            out.reserve(rows);
            for (int r = 0; r < rows; ++r)
                out.push_back(m(r, c));
            return !out.isEmpty();
        }
        // Cell: single value
        const int r = prop.jx < 0 ? 0 : prop.jx;
        const int c = prop.jy < 0 ? 0 : prop.jy;
        if (r >= 0 && r < rows && c >= 0 && c < cols)
        {
            out.push_back(m(r, c));
            return true;
        }
        return false;
    }
    catch (...)
    {
    }

    try
    {
        RDK::MDMatrix<int> m =
            engine->Model_GetComponentPropertyData<RDK::MDMatrix<int>>(comp.c_str(), name.c_str());
        const int rows = m.GetRows();
        const int cols = m.GetCols();
        if (prop.slice == SliceKind::Row)
        {
            const int r = prop.jx < 0 ? 0 : prop.jx;
            if (r < 0 || r >= rows)
                return false;
            out.reserve(cols);
            for (int c = 0; c < cols; ++c)
                out.push_back(static_cast<double>(m(r, c)));
            return !out.isEmpty();
        }
        if (prop.slice == SliceKind::Column)
        {
            const int c = prop.jy < 0 ? 0 : prop.jy;
            if (c < 0 || c >= cols)
                return false;
            out.reserve(rows);
            for (int r = 0; r < rows; ++r)
                out.push_back(static_cast<double>(m(r, c)));
            return !out.isEmpty();
        }
        const int r = prop.jx < 0 ? 0 : prop.jx;
        const int c = prop.jy < 0 ? 0 : prop.jy;
        if (r >= 0 && r < rows && c >= 0 && c < cols)
        {
            out.push_back(static_cast<double>(m(r, c)));
            return true;
        }
        return false;
    }
    catch (...)
    {
    }

    try
    {
        RDK::MDVector<double> v =
            engine->Model_GetComponentPropertyData<RDK::MDVector<double>>(comp.c_str(), name.c_str());
        const int n = v.GetRows() > 0 ? v.GetRows() : v.GetCols();
        out.reserve(n);
        for (int i = 0; i < n; ++i)
            out.push_back(v(i));
        return !out.isEmpty();
    }
    catch (...)
    {
    }

    try
    {
        RDK::MDVector<int> v =
            engine->Model_GetComponentPropertyData<RDK::MDVector<int>>(comp.c_str(), name.c_str());
        const int n = v.GetRows() > 0 ? v.GetRows() : v.GetCols();
        out.reserve(n);
        for (int i = 0; i < n; ++i)
            out.push_back(static_cast<double>(v(i)));
        return !out.isEmpty();
    }
    catch (...)
    {
    }

    return false;
}

} // namespace

QVector<QPointF> sampleMatrixSlicePair(const PlotSeries& series, double yOffset)
{
    const int channel = resolveWatchChannel(series.binding.channel);
    if (channel < 0)
        return {};
    // Both axes must see one model under a single lock.
    auto engine = RDK::GetEngineLock(channel);
    if (!engine)
        return {};
    QVector<double> xs;
    QVector<double> ys;
    if (!readSliceVector(engine.Get(), series.binding.x.prop, xs)
        || !readSliceVector(engine.Get(), series.binding.y.prop, ys))
        return {};

    const int n = qMin(xs.size(), ys.size());
    QVector<QPointF> points;
    points.reserve(n);
    for (int i = 0; i < n; ++i)
        points.push_back(QPointF(xs.at(i), ys.at(i) + yOffset));
    return sortedByAscendingX(points);
}

} // namespace Plot
} // namespace NMSDK
