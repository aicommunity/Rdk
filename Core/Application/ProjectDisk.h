#pragma once

#include "../../Deploy/Include/initdll_defs.h"
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace RDK {
class UApplication;
namespace project_files {
// Read immediately after SaveProject, SaveProjectConfig or either operation
// below, on the application thread. A successful export never rebases the
// original. No paths or contents are exposed to remote clients.
RDK_LIB_TYPE std::string lastSaveStatus(const UApplication& app);
RDK_LIB_TYPE bool saveReadme(UApplication& app,const std::string& utf8);
RDK_LIB_TYPE bool saveSettings(UApplication& app,const std::function<void()>& write);

// Register portable, project-local *.json names before reading them. The
// registration belongs to this opening and is additive. Registering again
// checks the original bytes (or absence), without accepting external edits.
RDK_LIB_TYPE bool trackDocuments(UApplication& app,const std::vector<std::string>& names);
// Supply exactly the registered names. The caller owns JSON validation. The
// original project and all supplied bytes share one SaveProject transaction.
RDK_LIB_TYPE bool saveWithDocuments(UApplication& app,const std::map<std::string,std::string>& bytes);
}
}
