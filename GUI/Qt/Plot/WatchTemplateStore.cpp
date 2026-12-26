#include "WatchTemplateStore.h"

#include "../../Core/Serialize/USerStorageXML.h"
#include "../../Core/Application/UApplication.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QSaveFile>
#include <QXmlStreamReader>

namespace NMSDK
{
namespace Plot
{

namespace
{
constexpr char kTemplateRoot[] = "WatchTemplate";
}

QString watchTemplatesRoot(RDK::UApplication* app)
{
    if (!app)
        return {};
    QString path = QString::fromLocal8Bit(app->GetProjectPath().c_str());
    if (path.isEmpty())
        return {};
    if (!path.endsWith(QLatin1Char('/')) && !path.endsWith(QLatin1Char('\\')))
        path += QLatin1Char('/');
    path += QStringLiteral("WatchTemplates/");
    return path;
}

QString sharedWatchTemplatesRoot()
{
    // Prefer Bin/WatchTemplates next to Platform/<OS>/ binaries.
    const QString appDir = QCoreApplication::applicationDirPath();
    QDir d(appDir);
    // .../Bin/Platform/Linux -> .../Bin/WatchTemplates
    if (d.cdUp() && d.dirName().compare(QStringLiteral("Platform"), Qt::CaseInsensitive) == 0
        && d.cdUp())
    {
        const QString candidate = d.absoluteFilePath(QStringLiteral("WatchTemplates"));
        if (QDir(candidate).exists())
            return candidate + QLatin1Char('/');
    }
    // A standalone CMake build deploys the catalog next to the executable.
    // Looking up templates must not create directories above the build tree.
    const QString local = QDir(appDir).absoluteFilePath(QStringLiteral("WatchTemplates"));
    return QDir(local).exists() ? local + QLatin1Char('/') : QString();
}

QStringList listWatchTemplateNames(const QString& dir)
{
    QStringList out;
    if (dir.isEmpty())
        return out;
    QDir d(dir);
    if (!d.exists())
        return out;
    const QStringList files = d.entryList(QStringList() << QStringLiteral("*.watch.xml"),
                                          QDir::Files, QDir::Name);
    for (const QString& f : files)
    {
        QString name = f;
        if (name.endsWith(QStringLiteral(".watch.xml"), Qt::CaseInsensitive))
            name.chop(10);
        out.push_back(name);
    }
    return out;
}

bool saveWatchTemplateFile(const QString& filePath, const PlotDocument& doc, QString* errorOut)
{
    if (filePath.isEmpty())
    {
        if (errorOut)
            *errorOut = QStringLiteral("Empty path");
        return false;
    }
    QDir().mkpath(QFileInfo(filePath).absolutePath());
    RDK::USerStorageXML xml;
    if (!xml.Create(kTemplateRoot))
    {
        if (errorOut)
            *errorOut = QStringLiteral("Failed to create XML root");
        return false;
    }
    xml.SelectRoot();
    savePlotDocument(xml, doc);
    // RDK serializes the payload. Qt owns Unicode file names and commits
    // the complete document atomically, including when replacing a template.
    std::string bytes;
    QSaveFile file(filePath);
    if (!xml.Save(bytes) || bytes.empty() || !file.open(QIODevice::WriteOnly)
        || file.write(bytes.data(), qint64(bytes.size())) != qint64(bytes.size()) || !file.commit())
    {
        if (errorOut)
            *errorOut = QStringLiteral("Failed to write %1: %2").arg(filePath, file.errorString());
        return false;
    }
    return true;
}

bool loadWatchTemplateFile(const QString& filePath, PlotDocument& doc, QString* errorOut)
{
    if (filePath.isEmpty() || !QFileInfo::exists(filePath))
    {
        if (errorOut)
            *errorOut = QStringLiteral("File not found");
        return false;
    }
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
    {
        if (errorOut)
            *errorOut = file.errorString();
        return false;
    }
    const QByteArray bytes = file.readAll();
    QXmlStreamReader check(bytes);
    while (!check.atEnd())
        check.readNext();
    if (check.hasError() || file.error() != QFileDevice::NoError)
    {
        if (errorOut)
            *errorOut = check.hasError() ? check.errorString() : file.errorString();
        return false;
    }
    RDK::USerStorageXML xml;
    const auto text = bytes.toStdString();
    if (!xml.Load(text, kTemplateRoot))
    {
        // Fallback: try empty root / first node for hand-edited files.
        if (!xml.Load(text, ""))
        {
            if (errorOut)
                *errorOut = QStringLiteral("Failed to parse %1").arg(filePath);
            return false;
        }
    }
    xml.SelectRoot();
    if (!loadPlotDocument(xml, doc))
    {
        if (errorOut)
            *errorOut = QStringLiteral("Invalid Watch template content");
        return false;
    }
    return true;
}

void reassignPlotObjectIds(PlotDocument& doc)
{
    for (PlotPanel& panel : doc.panels)
    {
        panel.id = makePlotObjectId(QStringLiteral("panel"));
        for (PlotSeries& serie : panel.series)
            serie.id = makePlotObjectId(QStringLiteral("serie"));
    }
}

} // namespace Plot
} // namespace NMSDK
