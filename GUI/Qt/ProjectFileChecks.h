#pragma once

#include <QDir>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QObject>

namespace NMSDK { namespace Gui {

// Check actual project targets, including orphaned channel files. Other files
// in a research directory may be unrelated to the model and are left alone.
inline QString newProjectError(const QString& path)
{
    const QFileInfo target(path);
    const QDir folder=target.dir();
    QTemporaryFile test(folder.filePath(".nmsdk-check-XXXXXX"));
    if(path.trimmed().isEmpty() || !folder.exists() || !test.open())
        return QObject::tr("Choose a writable project folder.");
    const QStringList reserved{target.fileName(),"Model.xml","Model_*.xml","Parameters.xml",
        "Parameters_*.xml","Interface.xml","History.xml","settings.qt","README.md"};
    const auto conflicts=folder.entryList(reserved,QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot);
    if(!conflicts.isEmpty())
        return QObject::tr("The folder already contains %1. Choose another folder to keep existing files.")
            .arg(conflicts.first());
    return {};
}

}}
