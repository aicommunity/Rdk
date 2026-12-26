#ifndef UIVisualController_CPP
#define UIVisualController_CPP

#include <algorithm>
#include <set>
#include <typeinfo>
#include "UIVisualController.h"
#include "ProjectSettingsOutput.h"
#include "../../Core/Utilities/USupport.h"
#include "../../Core/System/rdk_system.h"
#include "../../Deploy/Include/rdk_cpp_initdll.h"

#ifdef WIN32
#undef GetClassName
#endif

namespace RDK {

// Класс хранилище-визуальных интерфейсов
// Список обработчиков, которые должны быть вызваны после расчета
std::vector<RDK::UIVisualController*> UIVisualControllerStorage::InterfaceUpdaters;

/// Общее время обновления интерфейса
unsigned long long UIVisualControllerStorage::UpdateTime=0;

// Добавляет обработчик в список
void UIVisualControllerStorage::AddInterface(RDK::UIVisualController *value)
{
 std::vector<RDK::UIVisualController*>::iterator I=find(InterfaceUpdaters.begin(),InterfaceUpdaters.end(),value);
 if(I == InterfaceUpdaters.end())
  InterfaceUpdaters.push_back(value);
}

// Удаляет обработчик из списка
void UIVisualControllerStorage::DelInterface(RDK::UIVisualController *value)
{
 std::vector<RDK::UIVisualController*>::iterator I=std::find(InterfaceUpdaters.begin(),InterfaceUpdaters.end(),value);
 if(I != InterfaceUpdaters.end())
  InterfaceUpdaters.erase(I);
}

// Метод, вызываемый после загрузки проекта
void UIVisualControllerStorage::AfterLoadProject(void)
{
 for(size_t i=0;i<InterfaceUpdaters.size();i++)
  if(InterfaceUpdaters[i])
  {
   try
   {
	InterfaceUpdaters[i]->AfterLoadProject();
   }
   catch(RDK::UException &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::AfterLoadProject - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::AfterLoadProject - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(...)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::AfterLoadProject - unhandled exception")+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
  }
}



// Метод, вызываемый перед закрытием проекта
void UIVisualControllerStorage::BeforeCloseProject(void)
{
 for(size_t i=0;i<InterfaceUpdaters.size();i++)
  if(InterfaceUpdaters[i])
  {
   try
   {
    InterfaceUpdaters[i]->BeforeCloseProject();
   }
   catch(RDK::UException &ex)
   {
    RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::AfterLoadProject - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
    RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::AfterLoadProject - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(...)
   {
    RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::AfterLoadProject - unhandled exception")+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
  }
}


// Метод, вызываемый перед сбросом модели
void UIVisualControllerStorage::BeforeReset(void)
{
 for(size_t i=0;i<InterfaceUpdaters.size();i++)
  if(InterfaceUpdaters[i])
  {
   try
   {
	InterfaceUpdaters[i]->BeforeReset();
   }
   catch(RDK::UException &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::BeforeReset - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::BeforeReset - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(...)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::BeforeReset - unhandled exception")+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
  }
}

// Метод, вызываемый после сброса модели
void UIVisualControllerStorage::AfterReset(void)
{
 for(size_t i=0;i<InterfaceUpdaters.size();i++)
  if(InterfaceUpdaters[i])
  {
   try
   {
	InterfaceUpdaters[i]->AfterReset();
   }
   catch(RDK::UException &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::AfterReset - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::AfterReset - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(...)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::AfterReset - unhandled exception")+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
  }
}

// Метод, вызываемый перед шагом расчета
void UIVisualControllerStorage::BeforeCalculate(void)
{
 for(size_t i=0;i<InterfaceUpdaters.size();i++)
 {
  if(InterfaceUpdaters[i])
  {
   try
   {
	InterfaceUpdaters[i]->ResetCalculationStepUpdatedFlag();
    InterfaceUpdaters[i]->BeforeCalculate();
   }
   catch(RDK::UException &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::BeforeCalculate - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::BeforeCalculate - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(...)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::BeforeCalculate - unhandled exception")+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
  }
 }
}

// Метод, вызываемый после шага расчета
void UIVisualControllerStorage::AfterCalculate(void)
{
 for(size_t i=0;i<InterfaceUpdaters.size();i++)
  if(InterfaceUpdaters[i])
  {
   try
   {
	InterfaceUpdaters[i]->AfterCalculate();
   }
   catch(RDK::UException &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::AfterCalculate - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::AfterCalculate - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(...)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::AfterCalculate - unhandled exception")+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
  }
}

// Обновление интерфейса
void UIVisualControllerStorage::UpdateInterface(bool force_update)
{
 unsigned long long begin_time=RDK::GetCurrentStartupTime();
 for(size_t i=0;i<InterfaceUpdaters.size();i++)
  if(InterfaceUpdaters[i])
  {
   try
   {
	InterfaceUpdaters[i]->UpdateInterface(force_update);
   }
   catch(RDK::UException &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::UpdateInterface - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::UpdateInterface - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(...)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::UpdateInterface - unhandled exception")+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
  }
 UpdateTime=RDK::CalcDiffTime(RDK::GetCurrentStartupTime(),begin_time);
}

// Возврат интерфейса в исходное состояние
void UIVisualControllerStorage::ClearInterface(void)
{
 for(size_t i=0;i<InterfaceUpdaters.size();i++)
  if(InterfaceUpdaters[i])
  {
   try
   {
	InterfaceUpdaters[i]->ClearInterface();
   }
   catch(RDK::UException &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::ClearInterface - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::ClearInterface - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(...)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::ClearInterface - unhandled exception")+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
  }
}

// Сохраняет параметры интерфейса в xml
void UIVisualControllerStorage::SaveParameters(RDK::USerStorageXML &xml)
{
 // Снимок: во время SaveParameters список обычно стабилен, но защита
 // от удаления контроллера из чужого ASaveParameters полезна.
 std::vector<RDK::UIVisualController*> snapshot = InterfaceUpdaters;
 for(size_t i=0;i<snapshot.size();i++)
 {
  RDK::UIVisualController* ctrl = snapshot[i];
  if(!ctrl)
   continue;
  if(std::find(InterfaceUpdaters.begin(), InterfaceUpdaters.end(), ctrl) == InterfaceUpdaters.end())
   continue;
  try
  {
	ctrl->SaveParameters(xml);
  }
  catch(RDK::UException &ex)
  {
	if(RDK::project_files::SettingsOutput::active) RDK::project_files::SettingsOutput::active->failed=true;
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::SaveParameters - ")+ex.what()+std::string(" in ")+ctrl->GetName()).c_str());
  }
  catch(std::exception &ex)
  {
	if(RDK::project_files::SettingsOutput::active) RDK::project_files::SettingsOutput::active->failed=true;
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::SaveParameters - ")+ex.what()+std::string(" in ")+ctrl->GetName()).c_str());
  }
  catch(...)
  {
	if(RDK::project_files::SettingsOutput::active) RDK::project_files::SettingsOutput::active->failed=true;
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::SaveParameters - unhandled exception")+std::string(" in ")+ctrl->GetName()).c_str());
  }
 }
}

// Загружает параметры интерфейса из xml
void UIVisualControllerStorage::LoadParameters(RDK::USerStorageXML &xml)
{
 // ALoadParameters часто пересоздаёт дочерние контроллеры (UWatch tabs,
 // MDI Watches/Images): AddInterface/DelInterface меняет InterfaceUpdaters
 // прямо во время обхода. Один for по живому вектору пропускает новых и
 // может дёргать уже удалённых. Штатный контракт: каждый зарегистрированный
 // контроллер должен получить LoadParameters ровно один раз (пока жив).
 std::set<RDK::UIVisualController*> loaded;
 for(;;)
 {
  std::vector<RDK::UIVisualController*> pending;
  pending.reserve(InterfaceUpdaters.size());
  for(size_t i=0;i<InterfaceUpdaters.size();i++)
  {
   RDK::UIVisualController* ctrl = InterfaceUpdaters[i];
   if(ctrl && loaded.find(ctrl) == loaded.end())
	pending.push_back(ctrl);
  }
  if(pending.empty())
   break;

  for(size_t i=0;i<pending.size();i++)
  {
   RDK::UIVisualController* ctrl = pending[i];
   if(!ctrl)
	continue;
   // Уже уничтожен родителем в этой же итерации
   if(std::find(InterfaceUpdaters.begin(), InterfaceUpdaters.end(), ctrl) == InterfaceUpdaters.end())
   {
	loaded.insert(ctrl);
	continue;
   }
   try
   {
	ctrl->LoadParameters(xml);
   }
   catch(RDK::UException &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::LoadParameters - ")+ex.what()+std::string(" in ")+ctrl->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::LoadParameters - ")+ex.what()+std::string(" in ")+ctrl->GetName()).c_str());
   }
   catch(...)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::LoadParameters - unhandled exception")+std::string(" in ")+ctrl->GetName()).c_str());
   }
   loaded.insert(ctrl);
  }
 }
}

// Служебные методы управления интерфейсом
/// Сбрасывает флаг прошедшей перерисовки в этой итерации счета
void UIVisualControllerStorage::ResetCalculationStepUpdatedFlag(void)
{
 for(size_t i=0;i<InterfaceUpdaters.size();i++)
  if(InterfaceUpdaters[i])
  {
   try
   {
	InterfaceUpdaters[i]->ResetCalculationStepUpdatedFlag();
   }
   catch(RDK::UException &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::ResetCalculationStepUpdatedFlag - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::ResetCalculationStepUpdatedFlag - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(...)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::ResetCalculationStepUpdatedFlag - unhandled exception")+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
  }
}

/// Выставляет флаг прошедшей перерисовки в этой итерации счета
void UIVisualControllerStorage::SetCalculationStepUpdatedFlag(void)
{
 for(size_t i=0;i<InterfaceUpdaters.size();i++)
  if(InterfaceUpdaters[i])
  {
   try
   {
	InterfaceUpdaters[i]->SetCalculationStepUpdatedFlag();
   }
   catch(RDK::UException &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::SetCalculationStepUpdatedFlag - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::SetCalculationStepUpdatedFlag - ")+ex.what()+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
   catch(...)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIVisualControllerStorage::SetCalculationStepUpdatedFlag - unhandled exception")+std::string(" in ")+InterfaceUpdaters[i]->GetName()).c_str());
   }
  }
}

/// Возвращает время обновления интерфейса (мс)
unsigned long long UIVisualControllerStorage::GetUpdateTime(void)
{
 return UpdateTime;
}


// Класс-хранилище внутренних модулей
// Список обработчиков, которые должны быть вызваны после расчета
//std::vector<RDK::UIController*> UIControllerStorage::Controllers;

std::vector<RDK::UIController*>& UIControllerStorage::GetControllers(void)
{
 // Список обработчиков, которые должны быть вызваны после расчета
 static std::vector<RDK::UIController*> Controllers;

 return Controllers;
}

// Добавляет обработчик в список
void UIControllerStorage::AddController(RDK::UIController *value)
{
 std::vector<RDK::UIController*>::iterator I=find(GetControllers().begin(),GetControllers().end(),value);
 if(I == GetControllers().end())
  GetControllers().push_back(value);
}

// Удаляет обработчик из списка
void UIControllerStorage::DelController(RDK::UIController *value)
{
 std::vector<RDK::UIController*>::iterator I=std::find(GetControllers().begin(),GetControllers().end(),value);
 if(I != GetControllers().end())
  GetControllers().erase(I);
}

// Метод, вызываемый после загрузки проекта
void UIControllerStorage::AfterLoadProject(int channel_index)
{
 for(size_t i=0;i<GetControllers().size();i++)
  if(GetControllers()[i])
  {
   try
   {
    GetControllers()[i]->AfterLoadProject();
   }
   catch(RDK::UException &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::AfterLoadProject - ")+ex.what()+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::AfterLoadProject - ")+ex.what()+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
   catch(...)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::AfterLoadProject - unhandled exception")+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
  }
}

// Метод, вызываемый перед закрытием проекта
void UIControllerStorage::BeforeCloseProject(int channel_index)
{
 for(size_t i=0;i<GetControllers().size();i++)
  if(GetControllers()[i])
  {
   try
   {
    GetControllers()[i]->BeforeCloseProject();
   }
   catch(RDK::UException &ex)
   {
    RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::AfterLoadProject - ")+ex.what()+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
    RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::AfterLoadProject - ")+ex.what()+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
   catch(...)
   {
    RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::AfterLoadProject - unhandled exception")+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
  }
}

// Метод, вызываемый перед сбросом модели
void UIControllerStorage::BeforeReset(int channel_index)
{
 for(size_t i=0;i<GetControllers().size();i++)
  if(GetControllers()[i])
  {
   try
   {
	GetControllers()[i]->BeforeReset();
   }
   catch(RDK::UException &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::BeforeReset - ")+ex.what()+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::BeforeReset - ")+ex.what()+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
   catch(...)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::BeforeReset - unhandled exception")+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
  }
}

// Метод, вызываемый после сброса модели
void UIControllerStorage::AfterReset(int channel_index)
{
 for(size_t i=0;i<GetControllers().size();i++)
  if(GetControllers()[i])
  {
   try
   {
	GetControllers()[i]->AfterReset();
   }
   catch(RDK::UException &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::AfterReset - ")+ex.what()+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::AfterReset - ")+ex.what()+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
   catch(...)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::AfterReset - unhandled exception")+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
  }
}

// Метод, вызываемый перед шагом расчета
void UIControllerStorage::BeforeCalculate(int channel_index)
{
 for(size_t i=0;i<GetControllers().size();i++)
 {
  if(GetControllers()[i])
  {
   try
   {
	GetControllers()[i]->BeforeCalculate();
   }
   catch(RDK::UException &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::BeforeCalculate - ")+ex.what()+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::BeforeCalculate - ")+ex.what()+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
   catch(...)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::BeforeCalculate - unhandled exception")+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
  }
 }
}

// Метод, вызываемый после шага расчета
void UIControllerStorage::AfterCalculate(int channel_index)
{
 for(size_t i=0;i<GetControllers().size();i++)
  if(GetControllers()[i])
  {
   try
   {
	GetControllers()[i]->AfterCalculate();
   }
   catch(RDK::UException &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::AfterCalculate - ")+ex.what()+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::AfterCalculate - ")+ex.what()+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
   catch(...)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::AfterCalculate - unhandled exception")+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
  }
}

// Сохраняет параметры интерфейса в xml
void UIControllerStorage::SaveParameters(RDK::USerStorageXML &xml)
{
 for(size_t i=0;i<GetControllers().size();i++)
  if(GetControllers()[i])
  {
   try
   {
    GetControllers()[i]->SaveParameters(xml);
   }
   catch(RDK::UException &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::SaveParameters - ")+ex.what()+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::SaveParameters - ")+ex.what()+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
   catch(...)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::SaveParameters - unhandled exception")+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
  }
}

// Загружает параметры интерфейса из xml
void UIControllerStorage::LoadParameters(RDK::USerStorageXML &xml)
{
 for(size_t i=0;i<GetControllers().size();i++)
  if(GetControllers()[i])
  {
   try
   {
	GetControllers()[i]->LoadParameters(xml);
   }
   catch(RDK::UException &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::LoadParameters - ")+ex.what()+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
   catch(std::exception &ex)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::LoadParameters - ")+ex.what()+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
   catch(...)
   {
	RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UIControllerStorage::LoadParameters - unhandled exception")+std::string(" in ")+GetControllers()[i]->GetName()).c_str());
   }
  }
}


UAppController::UAppController(void)
{
 UIControllerStorage::AddController(this);
}

UAppController::~UAppController(void)
{
 UIControllerStorage::DelController(this);
}

// Класс дефолтный прототип интерфейсов
// Метод, вызываемый после загрузки проекта
void UAppController::AfterLoadProject(void)
{

}


// Метод, вызываемый перед закрытием проекта
void UAppController::BeforeCloseProject(void)
{

}

// Метод, вызываемый перед сбросом модели
void UAppController::BeforeReset(void)
{

}

// Метод, вызываемый после сброса модели
void UAppController::AfterReset(void)
{

}

// Метод, вызываемый перед шагом расчета
void UAppController::BeforeCalculate(void)
{

}

// Метод, вызываемый после шага расчета
void UAppController::AfterCalculate(void)
{

}

// Возвращает уникальное имя интерфейса
std::string UAppController::GetName(void)
{
 return Name;
}

// Возвращает полное уникальное имя интерфейса
std::string UAppController::CalcFullName(void)
{
 return Name; // TODO: не вычислить полное имя
}

// Возвращает имя класса интерфейса
std::string UAppController::GetClassName(void)
{
 return typeid(*this).name();
}

// Сохраняет параметры интерфейса в xml
void UAppController::SaveParameters(RDK::USerStorageXML &xml)
{

}

// Загружает параметры интерфейса из xml
void UAppController::LoadParameters(RDK::USerStorageXML &xml)
{

}

}

#endif

