#include "Plot/PlotDataAdapter.h"
#include "Plot/TimeSeriesEnvelope.h"

#include <gtest/gtest.h>

TEST(PlotDecimation, EnvelopePreservesPeak)
{
    QVector<QPointF> src;
    src.reserve(1000);
    for (int i = 0; i < 1000; ++i)
        src.push_back(QPointF(static_cast<double>(i), i == 500 ? 100.0 : 0.0));

    const QVector<QPointF> out = NMSDK::Plot::decimatePointsEnvelope(src, 80);
    double maxY = -1e9;
    for (const QPointF& p : out)
        maxY = qMax(maxY, p.y());
    EXPECT_GE(maxY, 99.0);
}

TEST(PlotDecimation, RepeatedReaderUpdatesDoNotConsumeDrawBudget)
{
    std::list<double> times, values;
    for (int tick = 0; tick < 6000; ++tick)
    {
        times.insert(times.end(), 2, tick);
        values.insert(values.end(), 2, tick == 4121 ? 1.0 : 0.0);
    }
    const auto points = NMSDK::Plot::timeSeriesEnvelope(times, values, 0.125);
    ASSERT_EQ(points.size(), 6000);
    for (int tick = 0; tick < points.size(); ++tick)
    {
        EXPECT_DOUBLE_EQ(points[tick].x(), tick);
        EXPECT_DOUBLE_EQ(points[tick].y(), tick == 4121 ? 1.125 : 0.125);
    }
    const auto zoom = NMSDK::Plot::timeSeriesEnvelope(times, values, 0, 4120, 4122);
    ASSERT_EQ(zoom.size(), 5);
    EXPECT_EQ(zoom.first(), QPointF(4119, 0));
    EXPECT_EQ(zoom.last(), QPointF(4123, 0));
}

TEST(PlotDecimation, KeepsDistinctSamplesAtTheSameTime)
{
    const double next = std::nextafter(1.0, 2.0);
    const auto points = NMSDK::Plot::timeSeriesEnvelope(
        {0, 0, 0, 0, 0, 1, 1, 1}, {1, 1, next, 1, 1, 1, 3}, 0.0);
    ASSERT_EQ(points.size(), 5);
    EXPECT_EQ(points[1].y(), next);
    EXPECT_EQ(points[2], QPointF(0, 1));
    EXPECT_EQ(points[3], QPointF(1, 1));
    EXPECT_EQ(points[4], QPointF(1, 3));
}
