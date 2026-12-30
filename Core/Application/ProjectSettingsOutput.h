#pragma once
#include <functional>
#include <string>
#include <utility>

namespace RDK::project_files
{
// Controllers save their project-specific settings synchronously. Redirect
// only these writes; project paths used for user preferences must stay stable.
struct SettingsOutput
{
 inline static thread_local SettingsOutput* active = nullptr;
 SettingsOutput* previous = active;
 std::function<std::string(const std::string&)> file;
 bool failed = false;
 bool snapshot = false;
 static bool copying() {return active && active->snapshot;}
 static void fail() {if(active) active->failed=true;}

 explicit SettingsOutput(std::function<std::string(const std::string&)> resolve)
  : file(std::move(resolve)) {active=this;}
 ~SettingsOutput() { active=previous; }
 SettingsOutput(const SettingsOutput&)=delete;
 SettingsOutput& operator=(const SettingsOutput&)=delete;
};
}
