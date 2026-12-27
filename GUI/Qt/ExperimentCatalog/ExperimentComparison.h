#pragma once
#include <QtWidgets>

namespace NMSDK::experiments {
struct ComparisonPlot {
    QString title;
    QStringList names;
    QVector<QVector<double>> series;
    QString svg() const;
};
struct ComparisonData {
    QString note;
    QStringList columns;
    QList<QStringList> rows;
    QList<ComparisonPlot> plots;
    QString html() const;
    QByteArray csv() const;
    QByteArray excel() const;
};
class ExperimentComparisonWidget : public QWidget {
    ComparisonData values;
    QLabel* note;
    QComboBox* selector;
    QLabel* chart;
    QPushButton* enlarge;
    QSplitter* panes;
    bool ru;
    void draw();
    bool eventFilter(QObject*,QEvent*) override;
    void changeEvent(QEvent*) override;
public:
    explicit ExperimentComparisonWidget(bool russian);
    QVBoxLayout* controls;
    QTableWidget* table;
    void display(const ComparisonData&);
};
}
