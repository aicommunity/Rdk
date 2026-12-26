#pragma once
#include <QSettings>
#include "../../Core/Application/ProjectSettingsOutput.h"

namespace RDK
{
class ProjectSettingsWriter final : public QSettings
{
 using Output = project_files::SettingsOutput;
 static QString destination(const QString& path)
 {
  if(!Output::active) return path;
  try
  {
   return QString::fromLocal8Bit(Output::active->file(path.toLocal8Bit().constData()).c_str());
  }
  catch(...)
  {
   // A widget can handle exceptions before the storage sees them.
   Output::active->failed=true;
   throw;
  }
 }
public:
 const QString projectFile;
 ProjectSettingsWriter(const QString& path, Format format)
  : QSettings(destination(path),format),projectFile(path) {}
 ~ProjectSettingsWriter() override
 {
  if(Output::active)
  {
   sync();
   if(status()!=NoError) Output::active->failed=true;
  }
 }
};
}
