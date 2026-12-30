#pragma once

#include "../../Deploy/Include/initdll_defs.h"
#include <functional>
#include <string>

namespace RDK {
class UApplication;
namespace project_files {
// Read immediately after SaveProject, SaveProjectConfig or either operation
// below, on the application thread. A successful export never rebases the
// original. No paths or contents are exposed to remote clients.
RDK_LIB_TYPE std::string lastSaveStatus(const UApplication& app);
RDK_LIB_TYPE bool saveReadme(UApplication& app,const std::string& utf8);
RDK_LIB_TYPE bool saveSettings(UApplication& app,const std::function<void()>& write);
}
}
