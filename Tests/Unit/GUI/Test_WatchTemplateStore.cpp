#include "Plot/WatchTemplateStore.h"
#include "Plot/PlotDocument.h"

#include <gtest/gtest.h>

#include <QFile>
#include <QTemporaryDir>

TEST(WatchTemplateStore, RoundTripEmptyPanels)
{
    NMSDK::Plot::PlotDocument doc;
    doc.schemaVersion = NMSDK::Plot::PlotDocument::CurrentSchemaVersion;
    doc.gridRows = 1;
    doc.gridCols = 2;
    doc.denseGrid = true;
    NMSDK::Plot::PlotPanel a;
    a.id = QStringLiteral("panel_a");
    a.title = QStringLiteral("A");
    NMSDK::Plot::PlotPanel b;
    b.id = QStringLiteral("panel_b");
    b.title = QStringLiteral("B");
    doc.panels = {a, b};

    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const QString path = tmp.filePath(QStringLiteral("sample.watch.xml"));
    QString err;
    ASSERT_TRUE(NMSDK::Plot::saveWatchTemplateFile(path, doc, &err)) << err.toStdString();

    NMSDK::Plot::PlotDocument loaded;
    ASSERT_TRUE(NMSDK::Plot::loadWatchTemplateFile(path, loaded, &err)) << err.toStdString();
    EXPECT_EQ(loaded.gridCols, 2);
    EXPECT_EQ(loaded.gridRows, 1);
    EXPECT_TRUE(loaded.denseGrid);
    ASSERT_EQ(loaded.panels.size(), 2);
    EXPECT_EQ(loaded.panels[0].title, QStringLiteral("A"));
    EXPECT_EQ(loaded.panels[1].title, QStringLiteral("B"));

    const QString oldId = loaded.panels[0].id;
    NMSDK::Plot::reassignPlotObjectIds(loaded);
    EXPECT_NE(loaded.panels[0].id, oldId);
}

TEST(WatchTemplateStore, RoundTripStableSeriesIds)
{
    NMSDK::Plot::PlotDocument doc;
    doc.schemaVersion = NMSDK::Plot::PlotDocument::CurrentSchemaVersion;
    doc.gridRows = 1;
    doc.gridCols = 1;
    NMSDK::Plot::PlotPanel panel;
    panel.id = QStringLiteral("panel_stable");
    NMSDK::Plot::PlotSeries serie;
    serie.id = QStringLiteral("serie_stable");
    serie.binding = NMSDK::Plot::makeTimeSeriesBinding(
        2, QStringLiteral("model/Neuron"), QStringLiteral("Output"), 1, 3);
    panel.series.push_back(serie);
    doc.panels.push_back(panel);

    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const QString path = tmp.filePath(QStringLiteral("stable.watch.xml"));
    QString err;
    ASSERT_TRUE(NMSDK::Plot::saveWatchTemplateFile(path, doc, &err)) << err.toStdString();

    NMSDK::Plot::PlotDocument loaded;
    ASSERT_TRUE(NMSDK::Plot::loadWatchTemplateFile(path, loaded, &err)) << err.toStdString();
    ASSERT_EQ(loaded.panels.size(), 1);
    ASSERT_EQ(loaded.panels.first().series.size(), 1);
    EXPECT_EQ(loaded.panels.first().series.first().id, QStringLiteral("serie_stable"));
}

TEST(WatchTemplateStore, RejectsIncompletePanelsWithoutChangingTheCurrentTab)
{
    using namespace NMSDK::Plot;
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const QString path = tmp.filePath(QStringLiteral("partial.watch.xml"));
    PlotDocument doc;
    doc.gridCols = 3;
    QString error;
    EXPECT_FALSE(loadWatchTemplateFile(path, doc, &error));
    EXPECT_FALSE(error.isEmpty());
    for (const QByteArray content : {
            QByteArray("<GraphCount>1</GraphCount>"),
            QByteArray("<GraphCount>1</GraphCount><graph_0><SeriesCount>1</SeriesCount></graph_0>"),
            QByteArray("<RowSplitterRowCount>-1</RowSplitterRowCount><GraphCount>1</GraphCount><graph_0/>")})
    {
        QFile f(path);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("<WatchTemplate>" + content + "</WatchTemplate>");
        f.close();
        error.clear();
        EXPECT_FALSE(loadWatchTemplateFile(path, doc, &error));
        EXPECT_FALSE(error.isEmpty());
        EXPECT_EQ(doc.gridCols, 3);
    }
}
