#pragma once

#include <QDebug>
#include <QSettings>
#include <rdk_application.h>
#include "../../Core/Application/ProjectDisk.h"
#include "../../Core/Application/ProjectSettingsOutput.h"

namespace RDK
{
// SaveProject and SaveProjectAs share a staged file among controllers.
// Independent writes (e.g. a diagram timer) need their own checked transaction.
inline bool writeProjectSettings(UApplication* app, const std::function<void(QSettings&)>& edit)
{
    using Output = project_files::SettingsOutput;
    if(!app || !app->GetProjectOpenFlag() || app->GetProjectPath().empty())
        return false; // LoadParameters may run while the opening lock is held.

    const auto write = [&] {
        auto* output = Output::active;
        if(!output || output->failed) return;
        try
        {
            const auto path = output->file(app->GetProjectPath() + "settings.qt");
            if(path.empty()) {output->failed = true; return;}
            QSettings settings(QString::fromLocal8Bit(path.c_str()), QSettings::IniFormat);
            edit(settings);
            settings.sync();
            if(settings.status() != QSettings::NoError) output->failed = true;
        }
        catch(...)
        {
            // The controller may otherwise swallow the error before commit.
            output->failed = true;
        }
    };
    if(Output::active)
    {
        write();
        return !Output::active->failed;
    }
    if(project_files::saveSettings(*app, write)) return true;
    qWarning() << "Could not save settings.qt:" << project_files::lastSaveStatus(*app).c_str();
    return false;
}
}
