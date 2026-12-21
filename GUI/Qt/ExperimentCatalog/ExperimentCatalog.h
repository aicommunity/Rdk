#pragma once
#include <QtWidgets>
#include <functional>

namespace NMSDK::experiments {
// The host supplies data and actions. No project engine is required to browse.
struct IExperimentCatalogProvider {
    virtual QJsonObject catalogue() const = 0;
    virtual QString descriptionPath(const QJsonObject& entry) const = 0;
    virtual ~IExperimentCatalogProvider() = default;
};
struct IExperimentLauncher {
    virtual void launch(const QJsonObject& entry, QString topic, QString publication) = 0;
    virtual void openStudy(QString path) = 0;
    virtual ~IExperimentLauncher() = default;
};
enum class ArchiveKind { Unknown, Neuron, Training };
ArchiveKind archiveKind(const QJsonObject&);

class ExperimentCatalogModel {
    QHash<QString,QJsonObject> cards;
public:
    QJsonObject data;
    void assign(const QJsonObject&);
    QJsonObject findCard(QString key) const {return cards.value(key);}
    QJsonObject byId(QString collection, QString id) const;
};
class ExperimentArticleWidget : public QTextBrowser {
public:
    ExperimentArticleWidget();
    void showMarkdown(const QString& path);
};
class ExperimentReferenceWidget : public ExperimentArticleWidget {
public:
    void display(const QJsonObject& entry, bool russian);
};
class ExperimentHistoryWidget : public QListWidget {
public:
    void addStudy(QString caption, QString path);
};

class ExperimentCatalogWidget : public QWidget, public ExperimentCatalogModel {
    QSettings* settings=nullptr;
    const IExperimentCatalogProvider* source=nullptr;
    IExperimentLauncher* launcher=nullptr;
    bool ru=true;
    QStringList favourites()const {return settings->value("favorites").toStringList();}
    void selectPaper();
    void selectTopic();
    void preview();
    void guard(const std::function<void()>& f);
protected:
    QString textFor(const char* a,const char* b)const {return QString::fromUtf8(ru?a:b);}
    void buildBrowser(QVBoxLayout*, QSettings&, const IExperimentCatalogProvider&, IExperimentLauncher&, bool);
    QPushButton* button(QLayout*,QString,std::function<void()>,QString id={});
public:
    using ExperimentCatalogModel::data;
    std::function<void(QString)> notify, error;
    ExperimentReferenceWidget* references=nullptr;
    QComboBox* modelFilter=nullptr;
    void refreshCatalog();
    void openEntry();

    QComboBox *filter,*variant;
    QTabBar* kind;
    QSplitter *split,*papers;
    QWidget *metadata,*historyPane=nullptr;
    QLabel *heading,*paperTitle,*variantTitle;
    QCheckBox* showAllVariants=nullptr;
    QListWidget *list; ExperimentHistoryWidget *history;
    QTableWidget *configs,*experiments;
    QTabWidget* details=nullptr;
    ExperimentArticleWidget *detail,*readme,*abstractText;
    QPushButton *copy,*explore,*favourite,*recentButton;
    QLineEdit* search;
    int lastNonHistoryTab=0;
    void openHistoryTab(bool on);


};

class ExperimentHomeWidget : public ExperimentCatalogWidget {
public:
    void resizeEvent(QResizeEvent*) override;
    QHBoxLayout *commands, *shortcuts, *header;
    QLabel* titleLabel;
    void setup(QString title, QSettings&, const IExperimentCatalogProvider&, IExperimentLauncher&, bool russian);
};
}
