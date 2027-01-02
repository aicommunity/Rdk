#pragma once

#include <QLocale>
#include <QObject>
#include "../../Core/Application/ProjectDisk.h"

namespace NMSDK::Gui
{
inline bool russianSaveMessages()
{
    const auto language = qEnvironmentVariable("NMSDK_TRAINING_LANGUAGE");
    return language == "ru" || (language.isEmpty() && QLocale().language() == QLocale::Russian);
}

inline QString projectSaveError(const RDK::UApplication& app)
{
    const auto status = RDK::project_files::lastSaveStatus(app);
    if(status == "disk_conflict")
        return russianSaveMessages()
            ? QStringLiteral("Файлы проекта на диске изменились. Сохранение отменено. Перед повторным открытием проекта сохраните свои изменения отдельно.")
            : QObject::tr("The project files changed on disk. Saving was cancelled. Keep a separate copy of your edits before reopening the project.");
    if(status == "busy")
        return russianSaveMessages()
            ? QStringLiteral("Каталог проекта занят. Дождитесь окончания записи и повторите сохранение.")
            : QObject::tr("The project directory is busy. Wait for the write to finish, then save again.");
    return russianSaveMessages()
        ? QStringLiteral("Не удалось подтвердить запись файлов проекта. Проверьте журнал и доступ к каталогу.")
        : QObject::tr("Could not verify the saved project files. Check the log and access to the project directory.");
}
}
