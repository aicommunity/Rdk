#pragma once
#include <QSettings>
#include <QApplication>
#include <QDir>
#include <QCryptographicHash>
#include <QSize>
class QMenu;
class QSplitter;
namespace NMSDK::Gui {
enum class UiDensity { Auto, Normal, Compact };
enum class PlotDensity { Auto, Detailed, Compact, Monitor };
struct UiMetrics {
    static bool compact(UiDensity mode,QSize area,int font,bool previous=false) {
        if(mode!=UiDensity::Auto)return mode==UiDensity::Compact;
        const int slack=previous?32:0;
        return area.width()<qMax(1380,75*font)+slack || area.height()<qMax(760,42*font)+slack;
    }
};
inline QSettings preferences() {
    const auto path=qApp->property("uiTestIni").toString();
    if(!path.isEmpty())return QSettings(path,QSettings::IniFormat);
    return QSettings("NeuroModeler",QCoreApplication::applicationName());
}
// Start the per-widget presentation group and import old keys once.
inline void beginWidgetPreferences(QSettings& user,const QString& file,const QString& id) {
    const bool legacy=!user.value("Ui/v1/IgnoreLegacy").toBool();
    user.beginGroup("Ui/v1/Components/"+id);
    if(legacy && user.childKeys().isEmpty() && !file.isEmpty() && !id.isEmpty()) {
        QSettings old(file,QSettings::IniFormat);
        old.beginGroup(id);
        for(const auto& key:old.childKeys())user.setValue(key,old.value(key));
    }
}
inline QString projectUiKey(const QString& path) {
    auto key=QDir(path).absolutePath();
#ifdef Q_OS_WIN
    key=key.toCaseFolded();
#endif
    return "Ui/v1/Projects/"+QCryptographicHash::hash(key.toUtf8(),QCryptographicHash::Sha256).toHex()+"/";
}
class UiDensityController final : public QObject {
public:
    static UiDensityController* instance();
    void addMenu(QMenu*,bool russian);
    void refresh();
    void setPlotMode(PlotDensity);
    PlotDensity plotMode() const { return plots; }
    UiDensity mode() const { return density; }
    void setMode(UiDensity);
    static void fit(QWidget*);
    static void rememberSplitter(QSplitter*,const QString& name);
private:
    explicit UiDensityController(QObject*);
    bool eventFilter(QObject*,QEvent*) override;
    void apply(QWidget*,bool force);
    void polish(QWidget*,bool);
    UiDensity density=UiDensity::Auto;
    PlotDensity plots=PlotDensity::Auto;
    bool updating=false;
};
}
