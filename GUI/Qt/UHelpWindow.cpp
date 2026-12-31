#include "UHelpWindow.h"
#include "UStyleManager.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QWidget>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QLocale>
#include <QToolBar>
#include <QStatusBar>
#include <QUrl>
#include <QTextDocument>
#include <QDesktopServices>
#include <QStyle>
#include <QCompleter>
#include <QStringListModel>
#include <QShortcut>
#include <QKeyEvent>
#include <QTextDocumentFragment>
#include <QAbstractItemView>
#include <QScreen>
#include <QDialog>
#include <QLabel>
#include <QScrollArea>
#include <QApplication>
#include <QTextBlock>
#include <QTextImageFormat>
#include <QScrollBar>
#include <QTimer>
#include <QPushButton>
#include <QFontDatabase>
#include <QImageReader>
#include <QScopedValueRollback>
#include <QtMath>

namespace {
// QTextBrowser ignores CSS max-width. Set image dimensions in logical pixels
// and cache a smoothly sampled copy at the actual display resolution.
class GuideBrowser final : public QTextBrowser {
    QTimer resizing;
    bool fitting=false;
    void fitPictures(){
        if(fitting || !source().isLocalFile())return;
        QScopedValueRollback<bool> lock(fitting,true);
        const int available=qMax(80,viewport()->width()-2*qCeil(document()->documentMargin())-8);
        const qreal scale=viewport()->devicePixelRatioF();
        for(auto block=document()->begin();block.isValid();block=block.next()){
            for(auto it=block.begin();!it.atEnd();++it){
                const auto fragment=it.fragment();
                if(!fragment.charFormat().isImageFormat())continue;
                auto format=fragment.charFormat().toImageFormat();
                const auto url=source().resolved(QUrl(format.name()));
                if(!url.isLocalFile())continue;
                QImageReader reader(url.toLocalFile());
                const auto original=reader.size();
                if(original.isEmpty())continue;
                const int width=qMin(original.width(),available);
                const int pixels=qMin(original.width(),qRound(width*scale));
                if(format.width()==width && format.intProperty(QTextFormat::UserProperty)==pixels)continue;
                auto picture=reader.read();
                if(picture.isNull())continue;
                if(picture.width()!=pixels)picture=picture.scaledToWidth(pixels,Qt::SmoothTransformation);
                picture.setDevicePixelRatio(qreal(pixels)/width);
                document()->addResource(QTextDocument::ImageResource,url,picture);
                format.setWidth(width);
                format.setHeight(qreal(width)*original.height()/original.width());
                format.setProperty(QTextFormat::UserProperty,pixels);
                QTextCursor cursor(document());
                cursor.setPosition(fragment.position());
                cursor.setPosition(fragment.position()+fragment.length(),QTextCursor::KeepAnchor);
                cursor.setCharFormat(format);
                break; // The manual uses a separate paragraph for every screenshot.
            }
        }
        document()->setModified(false);
    }
public:
    explicit GuideBrowser(QWidget* parent):QTextBrowser(parent){
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        document()->setDocumentMargin(18);
        document()->setDefaultFont(QFontDatabase::systemFont(QFontDatabase::GeneralFont));
        resizing.setSingleShot(true);
        connect(&resizing,&QTimer::timeout,this,[this]{fitPictures();});
        connect(this,&QTextBrowser::sourceChanged,this,[this](const QUrl& url){
            fitPictures();
            if(url.hasFragment())scrollToAnchor(url.fragment());
        });
    }
protected:
    void resizeEvent(QResizeEvent* event) override {
        QTextBrowser::resizeEvent(event);
        resizing.start(60);
    }
    bool event(QEvent* e) override {
        if(e->type()==QEvent::ScreenChangeInternal)resizing.start(60);
        return QTextBrowser::event(e);
    }
};
// The list is already filtered by the full text of each document. Qt's
// default prefix search would filter the results again by title.
class ManualMatches final : public QCompleter
{
public:
    using QCompleter::QCompleter;
    QStringList splitPath(const QString&) const override { return {QString{}}; }
};
}
UHelpWindow::UHelpWindow(QWidget *parent, RDK::UApplication* app, const QString& home)
    : QMainWindow(parent)
    , m_textBrowser(nullptr)
    , m_searchEdit(nullptr)
    , m_homeButton(nullptr)
    , m_backButton(nullptr)
    , m_forwardButton(nullptr)
    , m_languageButton(nullptr)
    , m_currentTopic(QString())
    , m_application(app)
{
    setProperty("homeTopic",home);
    // Keep the initiating workspace even after following a link to another chapter.
    const auto page=home.section('#',0,0);
    if(page=="neuron-lab.html")m_commandTopic=QStringLiteral("neuron-lab.html#help");
    else if(page=="training.html")m_commandTopic=QStringLiteral("training-controls.html#navigation");
    else m_commandTopic=QStringLiteral("index.html#manual");
    setWindowTitle(tr("User Guide"));
    setMinimumSize(400, 290);
    resize(QSize(1280,860).boundedTo(QGuiApplication::primaryScreen()->availableSize()*0.9));
    
    setupUI();
    setupToolbar();

    // Inherit app stylesheet; refresh on theme switch without local QSS snapshot.
    connect(UStyleManager::instance(), &UStyleManager::themeChanged, this, [this]() {
        style()->unpolish(this);
        style()->polish(this);
        update();
    });
    
    // Load initial help content
    showHelp();
}

UHelpWindow::~UHelpWindow()
{
}

void UHelpWindow::setupUI()
{
    QWidget* centralWidget = new QWidget(this);
    setCentralWidget(centralWidget);
    
    QVBoxLayout* mainLayout = new QVBoxLayout(centralWidget);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);
    
    // Create text browser
    m_textBrowser = new GuideBrowser(this);
    QFile css(getHelpPath()+"/styles/help.css");
    if(css.open(QIODevice::ReadOnly))
        m_textBrowser->document()->setDefaultStyleSheet(QString::fromUtf8(css.readAll()));
    // Qt 5 does not evaluate prefers-color-scheme, and linked CSS overrides
    // the document defaults. Repaint links without reloading the current page.
    auto colourLinks=[this]{
        const bool dark=UStyleManager::instance()->getThemeName()=="Modern Dark";
        const QColor link(dark?"#8ac6ff":"#2164aa");
        auto* doc=m_textBrowser->document();
        QList<QTextEdit::ExtraSelection> links;
        for(auto block=doc->begin();block.isValid();block=block.next()){
            for(auto it=block.begin();!it.atEnd();++it){
                const auto part=it.fragment();
                if(part.charFormat().anchorHref().isEmpty() || part.charFormat().isImageFormat())continue;
                QTextEdit::ExtraSelection span;
                span.cursor=QTextCursor(doc);
                span.cursor.setPosition(part.position());
                span.cursor.setPosition(part.position()+part.length(),QTextCursor::KeepAnchor);
                span.format.setForeground(link);
                links.append(span);
            }
        }
        m_textBrowser->setExtraSelections(links);
    };
    connect(UStyleManager::instance(),&UStyleManager::themeChanged,this,colourLinks);
    connect(m_textBrowser,&QTextBrowser::sourceChanged,this,colourLinks);
    m_textBrowser->setOpenExternalLinks(false);
    m_textBrowser->setOpenLinks(false);
    
    connect(m_textBrowser,&QTextBrowser::sourceChanged,this,[this](const QUrl& url){
        if(!url.isLocalFile())return;
        QFileInfo file(url.toLocalFile());
        m_currentTopic=file.fileName();
        if(url.hasFragment())m_currentTopic+="#"+url.fragment();
        const auto lang=file.dir().dirName();
        if(lang=="en" || lang=="ru")m_currentLanguage=lang;
        updateLanguageButtonText();
        setWindowTitle(m_textBrowser->documentTitle()+" · NeuroModeler");
    });
    // Connect link clicked signal
    connect(m_textBrowser, &QTextBrowser::anchorClicked, this, &UHelpWindow::onLinkClicked);
    connect(m_textBrowser, &QTextBrowser::backwardAvailable, this, &UHelpWindow::updateNavigationButtons);
    connect(m_textBrowser, &QTextBrowser::forwardAvailable, this, &UHelpWindow::updateNavigationButtons);
    connect(m_textBrowser, &QTextBrowser::historyChanged, this, &UHelpWindow::updateNavigationButtons);
    
    mainLayout->addWidget(m_textBrowser);
    // Use application stylesheet (no local snapshot — see themeChanged handler).
}

void UHelpWindow::bindCommand(QWidget* control)
{
    control->setProperty("helpTopic",m_commandTopic);
    control->installEventFilter(this);
}

bool UHelpWindow::eventFilter(QObject* object,QEvent* event)
{
    // Only the toolbar controls and the four picture buttons are registered.
    // F1 on the document itself must leave its current page intact.
    if(event->type()==QEvent::KeyPress || event->type()==QEvent::ShortcutOverride){
        const auto* key=static_cast<QKeyEvent*>(event);
        auto* button=qobject_cast<QWidget*>(object);
        if(button && button->property("helpTopic").toString()==m_commandTopic &&
           key->key()==Qt::Key_F1 && key->modifiers()==Qt::NoModifier){
            event->accept();
            if(event->type()==QEvent::KeyPress && !key->isAutoRepeat()){
                auto* picture=button->window();
                if(picture!=this && picture->objectName()=="manualPicture")picture->close();
                m_searchEdit->completer()->popup()->hide();
                if(m_currentTopic!=m_commandTopic)showHelp(m_commandTopic);
                raise();
                activateWindow();
                m_textBrowser->setFocus(Qt::ShortcutFocusReason);
            }
            return true;
        }
    }
    return QMainWindow::eventFilter(object,event);
}

void UHelpWindow::setupToolbar()
{
    QToolBar* toolbar = addToolBar(tr("Navigation"));
    toolbar->setMovable(false);
    
    // Home button
    m_homeButton = new QPushButton(tr("Home"), this);
    m_homeButton->setToolTip(tr("Go to main page"));
    connect(m_homeButton, &QPushButton::clicked, this, &UHelpWindow::onHomeClicked);
    toolbar->addWidget(m_homeButton);
    
    toolbar->addSeparator();
    
    // Back button
    m_backButton = new QPushButton(tr("Back"), this);
    m_backButton->setToolTip(tr("Go back"));
    m_backButton->setEnabled(false);
    connect(m_backButton, &QPushButton::clicked, this, &UHelpWindow::onBackClicked);
    toolbar->addWidget(m_backButton);
    
    // Forward button
    m_forwardButton = new QPushButton(tr("Forward"), this);
    m_forwardButton->setToolTip(tr("Go forward"));
    m_forwardButton->setEnabled(false);
    connect(m_forwardButton, &QPushButton::clicked, this, &UHelpWindow::onForwardClicked);
    toolbar->addWidget(m_forwardButton);
    
    toolbar->addSeparator();
    
    // Language switcher button
    m_languageButton = new QPushButton(this);
    updateLanguageButtonText();
    m_languageButton->setToolTip(tr("Switch language / Переключить язык"));
    connect(m_languageButton, &QPushButton::clicked, this, &UHelpWindow::onLanguageChanged);
    toolbar->addWidget(m_languageButton);
    
    toolbar->addSeparator();
    
    // Search the local manual including pages that have not been opened yet.
    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText(tr("Search..."));
    m_searchEdit->setMaximumWidth(200);
    m_searchEdit->setObjectName("manualSearch");
    auto* finder=new ManualMatches(new QStringListModel(this),this);
    finder->setCompletionMode(QCompleter::PopupCompletion);
    finder->setMaxVisibleItems(12);
    m_searchEdit->setCompleter(finder);
    connect(finder,qOverload<const QString&>(&QCompleter::activated),this,[this](QString title){
        const auto token=title.section("  ·  ",-1);
        auto query=m_searchEdit->property("query").toString();
        if(!token.endsWith(".html"))return;
        showHelp(token);
        m_searchEdit->setText(query);
        m_textBrowser->moveCursor(QTextCursor::Start);
        m_textBrowser->find(query);
        m_textBrowser->setFocus();
    });
    auto* find=new QShortcut(QKeySequence::Find,this);
    find->setProperty("helpTopic",m_commandTopic);
    connect(find,&QShortcut::activated,this,[this]{
        m_searchEdit->setFocus();m_searchEdit->selectAll();
    });
    connect(m_searchEdit, &QLineEdit::textEdited, this, &UHelpWindow::onSearchTextChanged);
    toolbar->addWidget(m_searchEdit);
    for(auto* button:{m_homeButton,m_backButton,m_forwardButton,m_languageButton})bindCommand(button);
    bindCommand(m_searchEdit);
    
    updateNavigationButtons();
}

void UHelpWindow::showHelp(const QString& topic)
{
    statusBar()->clearMessage();
    loadHelpContent(topic);
}

void UHelpWindow::setLanguage(const QString& langCode)
{
    if(langCode == "en" || langCode == "ru")
    {
        m_currentLanguage = langCode;
        updateLanguageButtonText();
        // Reload current page with new language
        loadHelpContent(m_currentTopic);
    }
}

void UHelpWindow::updateLanguageButtonText()
{
    if(m_languageButton)
    {
        QString currentLang = getCurrentLanguage();
        const bool ru=currentLang=="ru";
        m_homeButton->setText(ru?QStringLiteral("Начало"):QStringLiteral("Home"));
        m_backButton->setText(ru?QStringLiteral("Назад"):QStringLiteral("Back"));
        m_forwardButton->setText(ru?QStringLiteral("Вперёд"):QStringLiteral("Forward"));
        m_homeButton->setToolTip(ru?QStringLiteral("Оглавление руководства"):QStringLiteral("Contents"));
        m_backButton->setToolTip(ru?QStringLiteral("Предыдущая страница"):QStringLiteral("Previous page"));
        m_forwardButton->setToolTip(ru?QStringLiteral("Следующая страница"):QStringLiteral("Next page"));
        if(m_searchEdit){
            m_searchEdit->setPlaceholderText(ru?QStringLiteral("Поиск  Ctrl+F"):QStringLiteral("Search  Ctrl+F"));
            m_searchEdit->setToolTip(ru?QStringLiteral("Поиск по тексту всех разделов"):QStringLiteral("Search all sections"));
        }
        if(currentLang == "ru")
        {
            m_languageButton->setText("EN");
            m_languageButton->setToolTip(tr("Switch to English / Переключить на английский"));
        }
        else
        {
            m_languageButton->setText("RU");
            m_languageButton->setToolTip(tr("Switch to Russian / Переключить на русский"));
        }
    }
}

void UHelpWindow::onLanguageChanged()
{
    QString currentLang = getCurrentLanguage();
    QString newLang = (currentLang == "ru") ? "en" : "ru";
    setLanguage(newLang);
}

QString UHelpWindow::getHelpPath() const
{
    return manualRoot(m_application);
}

QString UHelpWindow::manualRoot(RDK::UApplication* application)
{
    QString helpPath;
    const auto testDir=qApp->property("localManualRoot").toString();
    if(!testDir.isEmpty())return testDir;
    
    // Primary: use work directory from application (relative path from work dir)
    // Work directory is typically Bin/Platform/Linux, so ../../Help gives Bin/Help
    if(application)
    {
        QString workDir = QString::fromStdString(application->GetWorkDirectory());
        if(!workDir.isEmpty())
        {
            QDir workDirObj(workDir);
            
            // From Bin/Platform/Linux, ../../Help gives Bin/Help
            helpPath = workDirObj.absoluteFilePath("../../Help");
            QDir helpDir(helpPath);
            QString canonical = helpDir.canonicalPath();
            if(!canonical.isEmpty() && helpDir.exists())
            {
                return canonical;
            }
            
            // Try ../Bin/Help (if workDir is Bin/Platform/Linux)
            helpPath = workDirObj.absoluteFilePath("../Bin/Help");
            helpDir = QDir(helpPath);
            canonical = helpDir.canonicalPath();
            if(!canonical.isEmpty() && helpDir.exists())
            {
                return canonical;
            }
            
            // Try Bin/Help relative to work directory (if workDir is project root)
            helpPath = workDirObj.absoluteFilePath("Bin/Help");
            helpDir = QDir(helpPath);
            canonical = helpDir.canonicalPath();
            if(!canonical.isEmpty() && helpDir.exists())
            {
                return canonical;
            }
        }
    }
    
    // Fallback: relative to application directory (executable location)
    QString appDir = QCoreApplication::applicationDirPath();
    QDir appDirObj(appDir);
    
    // Try ../../Help (from Bin/Platform/Linux to Bin/Help)
    helpPath = appDirObj.absoluteFilePath("../../Help");
    QDir helpDir(helpPath);
    QString canonicalPath = helpDir.canonicalPath();
    if(!canonicalPath.isEmpty() && helpDir.exists())
    {
        return canonicalPath;
    }
    
    // Try ../Bin/Help (if app is in Bin/Platform/Linux)
    helpPath = appDirObj.absoluteFilePath("../Bin/Help");
    helpDir = QDir(helpPath);
    canonicalPath = helpDir.canonicalPath();
    if(!canonicalPath.isEmpty() && helpDir.exists())
    {
        return canonicalPath;
    }
    
    // Try ../Help (if app is in Bin subdirectory)
    helpPath = appDirObj.absoluteFilePath("../Help");
    helpDir = QDir(helpPath);
    canonicalPath = helpDir.canonicalPath();
    if(!canonicalPath.isEmpty() && helpDir.exists())
    {
        return canonicalPath;
    }
    
    // Try ../Bin/Help (if app is in Bin subdirectory)
    helpPath = appDirObj.absoluteFilePath("../Bin/Help");
    helpDir = QDir(helpPath);
    canonicalPath = helpDir.canonicalPath();
    if(!canonicalPath.isEmpty() && helpDir.exists())
    {
        return canonicalPath;
    }
    
    // Try Bin/Help (if app is in project root)
    helpPath = appDirObj.absoluteFilePath("Bin/Help");
    helpDir = QDir(helpPath);
    canonicalPath = helpDir.canonicalPath();
    if(!canonicalPath.isEmpty() && helpDir.exists())
    {
        return canonicalPath;
    }
    
    // Last fallback: try Docs/Help
    if(application)
    {
        QString workDir = QString::fromStdString(application->GetWorkDirectory());
        if(!workDir.isEmpty())
        {
            QDir workDirObj(workDir);
            helpPath = workDirObj.absoluteFilePath("../Docs/Help");
            helpDir = QDir(helpPath);
            canonicalPath = helpDir.canonicalPath();
            if(!canonicalPath.isEmpty() && helpDir.exists())
            {
                return canonicalPath;
            }
        }
    }
    
    // Return normalized path even if it doesn't exist (for error message)
    helpPath = appDirObj.absoluteFilePath("../../Help");
    helpDir = QDir(helpPath);
    canonicalPath = helpDir.canonicalPath();
    return canonicalPath.isEmpty() ? helpDir.absolutePath() : canonicalPath;
}

QString UHelpWindow::getCurrentLanguage() const
{
    if(!m_currentLanguage.isEmpty())
    {
        return m_currentLanguage;
    }
    
    QLocale locale = QLocale::system();
    QString lang = (locale.language() == QLocale::Russian) ? "ru" : "en";
    
    // Check if help files exist for this language
    QString helpPath = getHelpPath();
    QString indexPath = helpPath + "/" + lang + "/index.html";
    
    if(!QFile::exists(indexPath))
    {
        lang = "en"; // Fallback to English
    }
    
    return lang;
}

void UHelpWindow::loadHelpContent(const QString& topic)
{
    QString lang = getCurrentLanguage();
    QString helpPath = getHelpPath();
    QDir dir(QDir(helpPath).filePath(lang));
    const auto hash=topic.indexOf('#');
    QString name=QFileInfo(topic.section('#',0,0)).fileName();
    if(name.isEmpty())name="index.html";
    QFileInfo file(dir.filePath(name));
    if(!file.isFile() || file.suffix()!="html" || file.canonicalPath()!=dir.canonicalPath()){
        statusBar()->showMessage(tr("Topic unavailable • ")+topic,8000);
        if(name!="index.html"){loadHelpContent("index.html");return;}
        m_textBrowser->setPlainText(tr("Help not found • ")+file.absoluteFilePath());
        return;
    }
    QUrl address=QUrl::fromLocalFile(file.absoluteFilePath());
    if(hash>=0)address.setFragment(topic.mid(hash+1));
    m_textBrowser->setSource(address);
    if(address.hasFragment())m_textBrowser->scrollToAnchor(address.fragment());
    updateLanguageButtonText();
}

void UHelpWindow::onHomeClicked()
{
    showHelp(property("homeTopic").toString());
}

void UHelpWindow::onBackClicked()
{
    m_textBrowser->backward();
}

void UHelpWindow::onForwardClicked()
{
    m_textBrowser->forward();
}

void UHelpWindow::onSearchTextChanged(const QString& text)
{
    const auto query=text.trimmed();
    auto* finder=m_searchEdit->completer();
    auto* list=qobject_cast<QStringListModel*>(finder->model());
    if(query.isEmpty()){list->setStringList({});statusBar()->clearMessage();return;}
    m_searchEdit->setProperty("query",query);
    const auto lang=getCurrentLanguage();
    const auto key=QString("manualIndex_")+lang;
    auto index=m_searchEdit->property(key.toLatin1().constData()).toMap();
    if(index.isEmpty()){
        QDir dir(getHelpPath()+"/"+lang);
        for(auto name:dir.entryList({"*.html"},QDir::Files|QDir::NoSymLinks)){
            QFile file(dir.filePath(name));
            if(!file.open(QFile::ReadOnly))continue;
            QTextDocument doc;
            doc.setHtml(QString::fromUtf8(file.readAll()));
            auto title=doc.metaInformation(QTextDocument::DocumentTitle);
            index.insert(title+"  ·  "+name,doc.toPlainText().simplified());
        }
        m_searchEdit->setProperty(key.toLatin1().constData(),index);
    }
    QStringList matches;
    for(auto it=index.cbegin();it!=index.cend();++it){
        if(it.key().contains(query,Qt::CaseInsensitive))matches.prepend(it.key());
        else if(it.value().toString().contains(query,Qt::CaseInsensitive))matches.append(it.key());
    }
    list->setStringList(matches);
    finder->setCompletionPrefix({});
    finder->popup()->setMinimumWidth(qMin(520,width()-30));
    if(!matches.isEmpty())finder->complete();
    else finder->popup()->hide();
    statusBar()->showMessage((lang=="ru"?QStringLiteral("Найдено страниц • "):QStringLiteral("Matching pages • "))+QString::number(matches.size()),4000);
}

void UHelpWindow::onLinkClicked(const QUrl& url)
{
    if(url.scheme()=="http" || url.scheme()=="https"){QDesktopServices::openUrl(url);return;}
    if(!url.isLocalFile() && !url.isRelative())return;
    if(url.isLocalFile() && url.path().endsWith(".png")){
        const QFileInfo file(url.toLocalFile());
        const auto dir=QDir(getHelpPath()+"/"+getCurrentLanguage()).canonicalPath();
        if(dir.isEmpty() || !file.canonicalFilePath().startsWith(dir+"/"))return;
        const QPixmap picture(file.absoluteFilePath());
        if(picture.isNull())return;
        auto* dialog=new QDialog(this);
        dialog->setObjectName("manualPicture");
        dialog->setWindowTitle(m_textBrowser->documentTitle());
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        auto* area=new QScrollArea;
        auto* label=new QLabel;
        area->setWidget(label);
        area->setAlignment(Qt::AlignCenter);
        auto* layout=new QVBoxLayout(dialog);
        auto* controls=new QHBoxLayout;
        auto* fit=new QPushButton(getCurrentLanguage()=="ru"?"Вписать":"Fit");
        auto* normal=new QPushButton("100%");
        auto* smaller=new QPushButton("−");
        auto* larger=new QPushButton("+");
        auto* percent=new QLabel;
        for(auto* button:{fit,normal,smaller,larger}){
            bindCommand(button);
            controls->addWidget(button);
        }
        controls->addWidget(percent);controls->addStretch();
        layout->addLayout(controls);layout->addWidget(area);
        auto zoom=[area,picture,label,percent](double factor){
            factor=qBound(0.05,factor,2.0);
            auto scaled=picture.scaledToWidth(qMax(1,qRound(picture.width()*factor)),Qt::SmoothTransformation);
            scaled.setDevicePixelRatio(area->devicePixelRatioF());
            label->setPixmap(scaled);label->adjustSize();
            percent->setText(QString::number(qRound(factor*100))+"%");
            label->setProperty("zoom",factor);
        };
        auto fitImage=[area,picture,zoom]{
            const auto room=area->viewport()->size()-QSize(4,4);
            zoom(qMin(1.,area->devicePixelRatioF()*qMin(double(room.width())/picture.width(),double(room.height())/picture.height())));
        };
        connect(fit,&QPushButton::clicked,dialog,fitImage);
        connect(normal,&QPushButton::clicked,dialog,[zoom]{zoom(1);});
        connect(smaller,&QPushButton::clicked,dialog,[zoom,label]{zoom(label->property("zoom").toDouble()/1.25);});
        connect(larger,&QPushButton::clicked,dialog,[zoom,label]{zoom(label->property("zoom").toDouble()*1.25);});
        QTimer::singleShot(0,dialog,fitImage);
        dialog->resize((picture.size()+QSize(46,46)).boundedTo(QGuiApplication::primaryScreen()->availableSize()*0.9));
        dialog->show();return;
    }
    const auto path=url.path().isEmpty()?m_currentTopic.section('#',0,0):url.fileName();
    loadHelpContent(path+(url.hasFragment()?"#"+url.fragment():QString{}));
}

void UHelpWindow::updateNavigationButtons()
{
    if(m_backButton)
    {
        m_backButton->setEnabled(m_textBrowser->isBackwardAvailable());
    }
    if(m_forwardButton)
    {
        m_forwardButton->setEnabled(m_textBrowser->isForwardAvailable());
    }
}

