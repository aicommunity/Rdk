#pragma once
#include "../../Deploy/Include/initdll_defs.h"
#include <cstdint>

namespace RDK {
// An RDK process owns one active application project. These counters only
// invalidate observations. They are never project IDs or persisted metadata.
namespace ProjectRevision {
RDK_LIB_TYPE std::uint64_t opening();
RDK_LIB_TYPE std::uint64_t edits();
RDK_LIB_TYPE void newOpening();
RDK_LIB_TYPE void changed();
}
}
