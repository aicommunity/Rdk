#pragma once

#include "UComponent.h"
#include "../Serialize/USerStorageXML.h"
#include "../../Deploy/Include/rdk_error_codes.h"

namespace RDK {
namespace detail {

// Used by both the legacy void setter and the editor API, which can report failure.
inline int ApplyPropertyText(UComponent& component, const NameT& name,
                             const std::string& value)
{
 UEPtr<UIProperty> property=component.FindProperty(name);
 if(!property) return RDK_E_MODEL_PROPERTY_NOT_FOUND;
 USerStorageXML data;
 if(!value.empty() && value.front()=='<')
 {
  if(!data.Load(value,"")) return RDK_E_MODEL_LOAD_COMPONENT_PROPERTIES_FAIL;
  data.RenameNode(property->GetName());
 }
 else
 {
  if(!property->Save(&data,true)) return RDK_E_MODEL_LOAD_COMPONENT_PROPERTIES_FAIL;
  data.SetNodeText(value);
 }
 return property->Load(&data,true) ? RDK_SUCCESS : RDK_E_MODEL_LOAD_COMPONENT_PROPERTIES_FAIL;
}

}
}
