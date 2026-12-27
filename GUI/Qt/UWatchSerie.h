#ifndef UWATCHSERIE_H
#define UWATCHSERIE_H

#include "NmsdkQtCompat.h"
#include "Plot/PlotDocument.h"
#include <QtCharts/QLineSeries>
#include <QPointF>
#include <QString>
#include <QVector>

namespace RDK
{
struct UControllerDataReader;
class UEnvironment;
template<typename T> class UELockPtr;
}

class UWatchSerie: public NMSDK_QT_CHARTS_BASE(QLineSeries)
{
public:
    UWatchSerie();
    ~UWatchSerie() override;

    /// Stable identity persisted in PlotDocument and retained across capture/restore.
    const QString& plotSeriesId() const { return m_plotSeriesId; }
    void setPlotSeriesId(const QString& id);

    // Y (and TimeSeries) source
    int indexChannel = 0;
    QString nameComponent;
    QString nameProperty;
    double YShift = 0.0;
    RDK::UControllerDataReader * data_reader = nullptr;
    int Jx = -1;
    int Jy = -1;
    NMSDK::Plot::SliceKind ySlice = NMSDK::Plot::SliceKind::Cell;

    // X source for XY viz (Property role)
    QString xNameComponent;
    QString xNameProperty;
    int xJx = -1;
    int xJy = -1;
    NMSDK::Plot::SliceKind xSlice = NMSDK::Plot::SliceKind::Cell;
    RDK::UControllerDataReader * x_data_reader = nullptr;

    NMSDK::Plot::VizKind vizKind = NMSDK::Plot::VizKind::TimeSeries;
    int windowSize = 10000;
    int xyMinIntervalMs = 0;
    double xyMinDistance = 0.0;

    // XY ring buffer runtime state (gate on reader sim-time, not FIFO size)
    QVector<QPointF> xyRing;
    double xyLastXSimTime = -1.0;
    double xyLastYSimTime = -1.0;
    double xyLastAcceptSimTime = -1.0;

    bool isOnline = true;

    bool isMatrixSliceXY() const
    {
        return NMSDK::Plot::isXYFamily(vizKind)
               && (NMSDK::Plot::isSliceBinding(
                       NMSDK::Plot::PropertyRef{xNameComponent, xNameProperty, xJx, xJy, xSlice})
                   || NMSDK::Plot::isSliceBinding(
                       NMSDK::Plot::PropertyRef{nameComponent, nameProperty, Jx, Jy, ySlice}));
    }

    void setOnlineStatus(bool online);
    // The returned lock covers validation and the subsequent buffer read.
    RDK::UELockPtr<RDK::UEnvironment> lockReaders(double timeInterval);

    NMSDK::Plot::DataBinding toBinding() const;
    void applyBinding(const NMSDK::Plot::DataBinding& binding, NMSDK::Plot::VizKind viz);
    NMSDK::Plot::PlotSeries toPlotSeries() const;

private:
    void releaseReaders();
    void resetSamples();
    int m_readerChannel = -1;
    QString m_plotSeriesId;
};

#endif // UWATCHSERIE_H
