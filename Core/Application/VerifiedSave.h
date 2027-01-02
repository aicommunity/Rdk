#pragma once
#include "../../Deploy/Include/initdll_defs.h"
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace RDK {
class UApplication;
struct TProjectConfig;

namespace project_files {
// The callback runs synchronously on the application thread under FileSet's
// locks, before the undo journal is retired. The first path is the project
// configuration. A false result rolls the transaction back. A receipt must
// not be exposed until the outer operation itself has returned true.
using SaveReview = std::function<bool(const TProjectConfig&,const std::vector<std::filesystem::path>&)>;
RDK_LIB_TYPE bool saveVerified(UApplication& app,const SaveReview& review);
RDK_LIB_TYPE bool copyVerified(UApplication& app,const std::string& destination,const SaveReview& review);
}
}
