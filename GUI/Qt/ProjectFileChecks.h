#pragma once

#include <QDir>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QObject>
#include "../../Core/Application/ProjectFileSet.h"

namespace NMSDK { namespace Gui {

// Handle an interrupted first save too. Its project.ini may not exist yet,
// or an incomplete generation might fail the normal GUI preflight.
inline QString recoverPendingSave(const QString& path)
{
    if(!QFileInfo::exists(QFileInfo(path).dir().filePath(".rdk-save.pending"))) return {};
    try
    {
        RDK::project_files::FileSet recovery(path.toLocal8Bit().constData());
        return {};
    }
    catch(const std::exception& error)
    {
        return QObject::tr("Cannot recover the project in %1. %2")
            .arg(QFileInfo(path).absolutePath(),QString::fromLocal8Bit(error.what()));
    }
}

// Check actual project targets, including orphaned channel files. Other files
// in a research directory may be unrelated to the model and are left alone.
inline QString newProjectError(const QString& path)
{
    const QFileInfo target(path);
    const QDir folder=target.dir();
    QTemporaryFile test(folder.filePath(".nmsdk-check-XXXXXX"));
    if(path.trimmed().isEmpty() || !folder.exists() || !test.open())
        return QObject::tr("Choose a writable project folder.");
    const auto issue=recoverPendingSave(path);
    if(!issue.isEmpty()) return issue;
    const QStringList reserved{target.fileName(),"Model.xml","Model_*.xml","Parameters.xml",
        "Parameters_*.xml","Interface.xml","History.xml","settings.qt","README.md"};
    const auto conflicts=folder.entryList(reserved,QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot);
    if(!conflicts.isEmpty())
        return QObject::tr("The folder already contains %1. Choose another folder to keep existing files.")
            .arg(conflicts.first());
    return {};
}

}}
