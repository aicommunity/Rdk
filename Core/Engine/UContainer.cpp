/* ***********************************************************
@Copyright Alexsandr V. Bakhshiev, 2002.
E-mail:        alexab@ailab.ru
Url:           http://ailab.ru

This file is part of the project: RDK

File License:       New BSD License
Project License:    New BSD License
See file license.txt for more information
*********************************************************** */
#ifndef UAContainerCPP
#define UAContainerCPP

#include <algorithm>
#include <set>
#include <locale>
#include <string.h>
#include <cstdio>
#include "UContainer.h"
#include "UStorage.h"
#include "UConnector.h"
#include "UItem.h"
#include "UNet.h"
#include "../Serialize/Serialize.h"
#include "../Math/MUBinarySerialize.h"
#include "../Math/MUXMLSerialize.h"
#include "UStorage.h"
#include "UContainerDescription.h"
#include "UEnvironment.h"
#include "../../Deploy/Include/rdk_exceptions.h"
#include "UEnvException.h"
#include "../../Deploy/Include/rdk_cpp_init.h"

namespace RDK {
void UContainer::RecordSubtreeOperationFailure(const std::string& operation,const std::string& reason)
{
 std::set<UContainer*> seen;
 for(auto node=this;node && seen.insert(node).second;node=node->GetOwner().Get())
  node->RecordOperationFailure(operation,reason);
}



UIPointer::~UIPointer()
{

}


// --------------------------
// Конструкторы и деструкторы
// --------------------------
UPVariable::UPVariable(void)
{
 Id=ForbiddenId;
}

UPVariable::UPVariable(UId id, UEPtr<UIPointer> prop)
 : Id(id), Pointer(prop)
{

}

UPVariable::~UPVariable(void)
{

}
// --------------------------


/* *************************************************************************** */
// Class UContainer
/* *************************************************************************** */
// --------------------------
// Конструкторы и деструкторы
// --------------------------
UContainer::UContainer(void)
  : Name("Name", this, &UContainer::SetName)
  , Id("Id", this, &UContainer::SetId)
  , Activity("Activity", this, &UContainer::SetActivity)
  , TimeStep("TimeStep", this, &UContainer::SetTimeStep)
  , MaxCalculationDuration("MaxCalculationDuration", this, &UContainer::SetMaxCalculationDuration)
  , CalculationDurationThreshold("CalculationDurationThreshold", this, &UContainer::SetCalculationDurationThreshold)
  , Coord("Coord", this, &UContainer::SetCoord)
  , StepDuration("StepDuration", this)
  , DebugSysEventsMask("DebugSysEventsMask", this, &UContainer::SetDebugSysEventsMask)
  , PComponents(0), NumComponents(0), LastId(0)
  , CachedComponent(0), CachedComponentId(ForbiddenId), CachedComponentType(typeid(void))
  , ActiveComponentsCacheValid(false)
  , CachedTimeStepEqual(false)
  , CachedTimeStepLess(false), CachedTimeStepGreater(false)

{
 Id = 0;
 Activity = false;

 InitFlag=false;

 CalculationDurationThreshold= -1;
 MaxCalculationDuration = -1;
 MovingFlag=false;
}

UContainer::~UContainer(void)
{
 if(GetStaticFlag() && Owner)
  GetOwner()->DelStaticComponent(this);
 DelAllComponentsRaw();
 DelAllStaticComponents();


 UnLinkAllControllers();

 BreakOwner();

 if(Storage && !GetStaticFlag())
  Storage->PopObject(UEPtr<UContainer>(this));
}
// --------------------------

// --------------------------
// Методы доступа к свойствам
// --------------------------
// Возвращает владелца этого объекта
UEPtr<UContainer> UContainer::GetOwner(void) const
{
 return dynamic_pointer_cast<UContainer>(Owner);
}

// Возвращает указатель на главного владельца этим объектом
UEPtr<UContainer> UContainer::GetMainOwner(void) const
{
 return dynamic_pointer_cast<UContainer>(MainOwner);
}

// Возвращает хранилище компонент этого объекта
UEPtr<UStorage> const UContainer::GetStorage(void) const
{
 return Storage;
}

// Проверяет, является ли объект owner
// владельцем этого объекта на каком-либо уровне иерархии
bool UContainer::CheckOwner(UEPtr<UContainer> owner) const
{
 if(Owner == 0 && Owner != owner)
  return false;

 if(Owner == owner)
  return true;

 return GetOwner()->CheckOwner(owner);
}

// Возвращает полный Id объекта
// (включая Id всех владельцев).
ULongId& UContainer::GetFullId(ULongId &buffer) const
{
 if(Owner == 0)
  {
   buffer.Add(Id);
   return buffer;
  }

 GetOwner()->GetFullId(buffer);
 buffer.Add(Id);

 return buffer;
}

ULongId UContainer::GetFullId(void) const
{
 ULongId id;

 return GetFullId(id);
}


// Возвращает  'длинный' Id объекта
// (исключая имя владельца 'mainowner').
// Метод возвращает пустой вектор, если 'mainowner' - не является
// владельцем объекта ни на каком уровне иерархии.
ULongId& UContainer::GetLongId(UEPtr<UContainer> mainowner, ULongId &buffer) const
{
 if(Owner == 0 && Owner != mainowner)
  {
   buffer.Resize(0);
   return buffer;
  }

 if(Owner == mainowner)
  {
   buffer.Resize(0);
   buffer.Add(Id);
   return buffer;
  }

 if(GetOwner()->GetLongId(mainowner,buffer).GetSize() == 0)
  return buffer;

 buffer.Add(Id);

 return buffer;
}

ULongId UContainer::GetLongId(UEPtr<UContainer> mainowner) const
{
 ULongId id;

 return GetLongId(mainowner,id);
}


// Промежуточный вариант одноименного метода, возвращающего длинное имя
std::string& UContainer::GetLongId(UEPtr<UContainer> mainowner, std::string &buffer) const
{
 return GetLongName(mainowner,buffer);
}

// Возвращает true если передаваемый идентификатор объекта корректен, в противном случае возвращает false
bool UContainer::CheckLongId(const ULongId &id) const
{
 if(id.GetSize() == 0 || id[0] == ForbiddenId)
  return false;

 return true;
}

// Промежуточный вариант одноименного метода, обрабатывающего длинное имя
bool UContainer::CheckLongId(const std::string &id) const
{
 if(id.size() == 0)
  return false;

 return true;
}

// Управление средой выполнения этого объекта
bool UContainer::SetEnvironment(UEPtr<UEnvironment> environment)
{
 if(!UComponent::SetEnvironment(environment))
  return false;

 // Pooled roots can retain TimeStep visibility from a previous channel.
 // Environment owns this mode. Synchronize metadata once per node here;
 // do not alter numeric rates, Build, or physical dynamics during assignment.
 if(environment)
  ChangeLookupPropertyType("TimeStep",environment->GetUseIndTimeStepFlag()
   ? ptPubSysParameter : ptSysParameter);

 bool res=true;

 for(int i=0;i<NumComponents;i++)
  res&=PComponents[i]->SetEnvironment(environment);

 return res;
}

// Указатель на логгер
bool UContainer::SetLogger(UEPtr<UExceptionLogger> logger)
{
 if(!UComponent::SetLogger(logger))
  return false;

 bool res=true;

 for(int i=0;i<NumComponents;i++)
  res&=PComponents[i]->SetLogger(logger);

 return res;
}

// Вызов обработчика исключений среды
void UContainer::ProcessException(UException &exception)
{
 if(Logger)
  Logger->ProcessException(exception);
 else
  throw exception;
}


// Вызов обработчика исключений среды для простой записи данных в лог
void UContainer::LogMessage(int msg_level, const std::string &line, int error_event_number)
{
 if(Logger)
 {
  Logger->LogMessageEx(msg_level, GetFullName(), line, error_event_number);
 }
}

void UContainer::LogMessage(int msg_level, const std::string &method_name, const std::string &line, int error_event_number)
{
 if(Logger)
 {
  Logger->LogMessageEx(msg_level, GetFullName(), method_name, line, error_event_number);
 }
}

void UContainer::LogMessageEx(int msg_level, const std::string &line, int error_event_number)
{
 if(Logger)
 {
  std::string full_name;
  GetFullName(full_name);
  Logger->LogMessageEx(msg_level, full_name, full_name+std::string(" - ")+line, error_event_number);
 }
}

void UContainer::LogMessageEx(int msg_level, const std::string &method_name, const std::string &line, int error_event_number)
{
 if(Logger)
 {
  std::string full_name;
  GetFullName(full_name);
  Logger->LogMessageEx(msg_level, full_name, method_name, full_name+std::string(" - ")+line, error_event_number);
 }
}

void UContainer::LogMessageEx(int msg_level, const std::string &method_name, int line, int error_event_number)
{
 std::string str_line = sntoa(line);
 LogMessageEx(msg_level, method_name, str_line, error_event_number);
}

void UContainer::LogDebugSysMessage(unsigned long long debug_sys_msg_type, unsigned long long modifier)
{
 if(Logger && Logger->GetDebugMode() && (Logger->GetDebugSysEventsMask() & (debug_sys_msg_type & DebugSysEventsMask)))
 {
  std::string prefix;
  switch(debug_sys_msg_type)
  {
  case RDK_SYS_DEBUG_CALC:
   prefix="Calculate: ";
  break;

  case RDK_SYS_DEBUG_RESET:
   prefix="Reset: ";
  break;
  }

  std::string suffix;
  switch(modifier)
  {
  case RDK_SYS_MESSAGE_ENTER:
   suffix="Enter";
  break;

  case RDK_SYS_MESSAGE_EXIT_OK:
   suffix="Exit: OK";
  break;

  case RDK_SYS_MESSAGE_EXIT_ININIT_FAIL:
   suffix="Exit: InInit == false";
  break;

  case RDK_SYS_MESSAGE_NEW_CALC_ITERATION:
   suffix="<======== NEW ITERATION ========>";
  break;
  }

  LogMessageEx(RDK_EX_DEBUG, prefix+suffix);
 }
}

/// Логирует свойства при входе в расчет (входы, параметры, состояния)
void UContainer::LogPropertiesBeforeCalc(void)
{
 if(Logger && Logger->GetDebugMode() && (Logger->GetDebugSysEventsMask() & (RDK_SYS_DEBUG_PROPERTIES & DebugSysEventsMask)))
 {
  std::string log_message;

  if(PropertiesForDetailedLog.empty())
  {
   VariableMapCIteratorT I=PropertiesLookupTable.begin(),J=PropertiesLookupTable.end();
   for(; I != J; ++I)
   {
	if(I->second.GetPropertyType() & ptInput)
	 if(PreparePropertyLogString(I->second, ptInput, log_message))
	  LogMessageEx(RDK_EX_DEBUG, log_message);
   }

   I=PropertiesLookupTable.begin();
   for(; I != J; ++I)
   {
	if(I->second.GetPropertyGroup() != pgPublic)
	 continue;

	if(I->second.GetPropertyType() & ptParameter)
	 if(PreparePropertyLogString(I->second, ptParameter, log_message))
	  LogMessageEx(RDK_EX_DEBUG, log_message);
   }
  }
  else
  {
   for(size_t i=0;i<PropertiesForDetailedLog.size();i++)
   {
	VariableMapCIteratorT I=PropertiesLookupTable.find(PropertiesForDetailedLog[i]);
	if(PreparePropertyLogString(I->second, ptInput | ptParameter, log_message))
 	 LogMessageEx(RDK_EX_DEBUG, log_message);
   }
  }
 }
}

/// Логирует свойства при выходе из расчета (выходы)
void UContainer::LogPropertiesAfterCalc(void)
{
 if(Logger && Logger->GetDebugMode() && (Logger->GetDebugSysEventsMask() & (RDK_SYS_DEBUG_PROPERTIES & DebugSysEventsMask)))
 {
  std::string log_message;
  if(PropertiesForDetailedLog.empty())
  {
   VariableMapCIteratorT I=PropertiesLookupTable.begin(),J=PropertiesLookupTable.end();
   for(; I != J; ++I)
   {
	if(I->second.GetPropertyType() & ptOutput)
	 if(PreparePropertyLogString(I->second, ptOutput, log_message))
	  LogMessageEx(RDK_EX_DEBUG, log_message);
   }

   I=PropertiesLookupTable.begin();
   for(; I != J; ++I)
   {
	if(I->second.GetPropertyGroup() != pgPublic)
	 continue;

	if(I->second.GetPropertyType() & ptState && !(I->second.GetPropertyType() & ptOutput)  && !(I->second.GetPropertyType() & ptInput))
	 if(PreparePropertyLogString(I->second, ptState, log_message))
	  LogMessageEx(RDK_EX_DEBUG, log_message);
   }

  }
  else
  {
   for(size_t i=0;i<PropertiesForDetailedLog.size();i++)
   {
	VariableMapCIteratorT I=PropertiesLookupTable.find(PropertiesForDetailedLog[i]);
	if(PreparePropertyLogString(I->second, ptOutput | ptState, log_message))
	 LogMessageEx(RDK_EX_DEBUG, log_message);
   }
  }
 }
}

/// Возвращает состояние флага режима отладки
bool UContainer::CheckDebugMode(void) const
{
 if(Logger)
 {
  return Logger->GetDebugMode();
 }
 return false;
}


/// Формирует список свйоств для детального лога из строки
/// Разделитель - запятая
void UContainer::SetPropertiesForDetailedLog(const std::string &str)
{
 PropertiesForDetailedLog.clear();
 RDK::separatestring(str, PropertiesForDetailedLog, ',');
}
// --------------------------

// --------------------------
// Методы управления свойствами
// --------------------------
// Координата компонента в пространстве сети
const RDK::MVector<double,3>& UContainer::GetCoord(void) const
{
 return Coord.GetData();
}

bool UContainer::SetCoord(const RDK::MVector<double,3> &value)
{
 if(Coord.GetData() == value)
  return true;

 Coord.SetDataDirect(value);

 return true;
}


// Время, затраченное на обработку объекта
// (без учета времени обсчета дочерних объектов) (мс)
unsigned long long UContainer::GetStepDuration(void) const
{
 unsigned long long res=0;
 for(int i=0;i<NumComponents;i++)
  res+=PComponents[i]->GetFullStepDuration();

 return StepDuration-res;
}

// Время, затраченное на обработку объекта
// (вместе со времени обсчета дочерних объектов) (мс)
unsigned long long UContainer::GetFullStepDuration(void) const
{
 return StepDuration;
}

// Время, прошедшее между двумя последними итерациями счета
unsigned long long UContainer::GetInterstepsInterval(void) const
{
 return InterstepsInterval;
}

// Возвращает мгновенное быстродействие, равное отношению
// полного затраченного времени к ожидаемому времени шага счета
double UContainer::GetInstantPerformance(void) const
{
 return ((GetFullStepDuration()*TimeStep)/1000.0);
}

// Удаляет владельца объекта
void UContainer::BreakOwner(void)
{
 UEPtr<UContainer> owner=GetOwner();
 if(owner)
  owner->DelComponent(this,false);
}

// Устанавливает указатель на главного владельца этим объектом
// Указатель устанавливается на число уровней дочерних компонент
// 'levels'. Если levels < 0 то устанавливается компонентам на всех уровнях
void UContainer::SetMainOwner(UEPtr<UComponent> mainowner)
{
 UComponent::SetMainOwner(mainowner);
}

void UContainer::SetMainOwner(UEPtr<UComponent> mainowner, int levels)
{
 if(MainOwner == mainowner && !levels)
  return;

 MainOwner=mainowner;

 if(!levels)
  return;

 UEPtr<UContainer>* comps=PComponents;
 for(int i=0;i<NumComponents;i++, comps++)
 {
  // Устанавливаем главного владельца только тем дочерним компонентам
  // у которых он еще не задан
  if((*comps)->GetMainOwner() == 0)
  {
   if(levels<0)
    (*comps)->SetMainOwner(MainOwner,levels);
   else
    (*comps)->SetMainOwner(MainOwner,levels-1);
  }
 }
}

// Проверяет предлагаемый Id 'id' на уникальность в рамках данного, объекта.
bool UContainer::CheckId(const UId &id)
{
 auto I=CompsLookupTable.begin();
 for(;I != CompsLookupTable.end(); I++)
  if(I->second == id)
   return false;
 return true;
}

bool UContainer::CheckComponent(const NameT &name)
{
  return !CheckName(name);
}

bool UContainer::CheckComponentL(const NameT &name)
{
 if(GetComponentL(name,true) != 0)
  return true;
 return false;
}

// Проверяет предлагаемое имя 'name' на уникальность в рамках
// данного объекта.
bool UContainer::CheckName(const NameT &name)
{
 if(CompsLookupTable.find(name) == CompsLookupTable.end())
  return true;

 return false;
}

// Проверяет предлагаемое имя 'name' на синтаксическую корректность
bool UContainer::ValidateName(const NameT &name)
{
 if(name.empty())
  return false;
 if(name.find_first_of(" ") != std::string::npos)
  return false;
 std::locale loc = std::locale::classic();
 if(!std::isalpha(*name.begin(),loc))
  return false;
 for (std::string::const_iterator it=name.begin(); it!=name.end(); ++it)
  {
	if (!std::isalnum(*it,loc) && *it != '_' && *it != '-')
	 return false;
  }
 return true;
}

// Генерирует уникальный Id.
UId UContainer::GenerateId(void)
{
 return ++LastId;
}

#ifdef __BORLANDC__
#pragma warning (disable : 4996)
#endif
// Генерирует имя уникальное в компонентах этого объекта
NameT& UContainer::GenerateName(const NameT &prefix, NameT &namebuffer)
{
 int k=2;
 //char buffer[20];

 while(true)
  {
   std::stringstream stream;
   stream<<k;

//   std::sprintf(buffer,"%i",k);
   //stream.str();
   if(prefix.size()>0)
    namebuffer=prefix+stream.str();
   else
    namebuffer=NameT("n")+stream.str();
   if(CheckName(namebuffer))
    break;

   k++;

   if(k == 0) // Заглушка!! Должно быть исключение - ресурсы исчерпаны
    return namebuffer;
  }

 return namebuffer;
}
#ifdef __BORLANDC__
#pragma warning (default : 4996)
#endif

// Устанавливает имя объекта.
const NameT& UContainer::GetName(void) const
{
 return Name.GetData();
}

bool UContainer::SetName(const NameT &name)
{
 if(Name.GetData() == name)
  return true;

 if(name.empty())
  return false;

 if(!ValidateName(name))
  RDK_THROW(EComponentNameInvalid(name));

  if(GetOwner() != 0)
  {
   if(!GetOwner()->CheckName(name))
	RDK_THROW(EComponentNameAlreadyExist(name));

   GetOwner()->ModifyLookupComponent(Name, name);
  }
 Name.SetDataDirect(name);
 return true;
}

// Возвращает полное имя объекта
// (включая имена всех владельцев).
NameT& UContainer::GetFullName(NameT &buffer) const
{
 if(!GetOwner())
  {
   buffer+=Name;
   return buffer;
  }

 GetOwner()->GetFullName(buffer);
 buffer+='.';
 buffer+=Name;

 return buffer;
}

NameT UContainer::GetFullName(void) const
{
 std::string buf;
 return GetFullName(buf);
}

// Возвращает  'длинное' имени объекта
// (исключая имя владельца 'mainowner').
// Метод возвращает пустую строку, если 'mainowner' - не является
// владельцем объекта ни на каком уровне иерархии.
NameT& UContainer::GetLongName(const UEPtr<UContainer> &mainowner, NameT &buffer) const
{
 if(!GetOwner() && GetOwner() != mainowner)
  {
   buffer.clear();
   return buffer;
  }

 if(GetOwner() == mainowner)
  {
   buffer=Name;
   return buffer;
  }

 if(GetOwner()->GetLongName(mainowner,buffer) == ForbiddenName)
  {
   buffer.clear();
   return buffer;
  }

 buffer+='.';
 buffer+=Name;

 return buffer;
}

NameT UContainer::GetLongName(const UEPtr<UContainer> &mainowner) const
{
 std::string buf;
 return GetLongName(mainowner,buf);
}
// --------------------------

// --------------------------
// Методы доступа к таблицам соотвествий
// --------------------------
// Возвращает имя дочернего компонента по его Id
const NameT& UContainer::GetComponentName(const UId &id) const
{
 auto I=CompsLookupTable.begin();
 auto J=CompsLookupTable.end();
 for(; I!=J; ++I)
 {
  if(I->second == id)
   break;
 }

 if(I ==J)
  RDK_THROW(EComponentIdNotExist(id));

 return I->first;
}

// Возвращает Id компонента компонента по его имени
const UId& UContainer::GetComponentId(const NameT &name, bool no_throw) const
{
 auto I=CompsLookupTable.find(name);
 if(I == CompsLookupTable.end())
 {
  if(no_throw)
   return ForbiddenId;
  RDK_THROW(EComponentNameNotExist(name));
 }

 return I->second;
}

// Возвращает имя указателя компонента по его Id
const NameT& UContainer::GetPointerName(const UId &id) const
{
 PointerMapCIteratorT I,J;
 for(I=PointerLookupTable.begin(), J=PointerLookupTable.end(); I!=J; ++I)
 {
  if(I->second.Id == id)
   break;
 }

 if(I == J)
  RDK_THROW(EPointerIdNotExist(id));

 return I->first;
}

// Возвращает Id указателя компонента по его имени
const UId& UContainer::GetPointerId(const NameT &name) const
{
 PointerMapCIteratorT I=PointerLookupTable.find(name);
 if(I == PointerLookupTable.end())
  RDK_THROW(EPointerNameNotExist(name));

 return I->second.Id;
}

// и возвращает вектор длинных имен компонент либо пустой вектор
// false - искать в текущей компоненте
// true -  искать в текущей компоненте и глубже
// true -  искать в текущей компоненте и глубже
const vector<UEPtr<UContainer> >& UContainer::GetComponentsByClassName(const NameT &name, vector<UEPtr<UContainer> > &buffer, bool find_all)
{
 int numComp=GetNumComponents();
 UEPtr<UContainer> comp;

 switch(find_all)
 {
  case false:
   for(int i=0; i<numComp; i++)
   {
	comp=GetComponentByIndex(i);
	if( comp->GetCompClassName() == name )
	{
	 buffer.push_back(comp);
	}
   }
   break;

  case true:
   for(int i=0; i<numComp; i++)
   {
	comp=GetComponentByIndex(i);
	comp->GetComponentsByClassName(name, buffer, true);
	if( comp->GetCompClassName() == name )
	{
	 buffer.push_back(comp);
	}
   }
   break;
 }

 return buffer;
}

// и возвращает вектор длинных имен компонент либо пустой вектор
// false - искать в текущей компоненте
// true -  искать в текущей компоненте и глубже
// true -  искать в текущей компоненте и глубже
const vector<NameT>& UContainer::GetComponentsNameByClassName(const NameT &name, vector<NameT> &buffer, bool find_all)
{
 vector<UEPtr<UContainer> > components;
 string compName;
 GetComponentsByClassName(name, components, find_all);
 size_t numComp=components.size();

 for(size_t i=0; i<numComp; i++)
 {
  compName=components[i]->GetLongName(this, compName);
  buffer.push_back(compName);
 }

 return buffer;
}
// --------------------------

// Методы управления общедоступными свойствами
// --------------------------
// Устанавливает величину шага интегрирования
// Устанавливает величину шага интегрирования
const UTime& UContainer::GetTimeStep(void) const
{
 return TimeStep.GetData();
}

bool UContainer::SetTimeStep(const UTime &timestep)
{
 if(timestep <= 0)
  return false;

 TimeStep.SetDataDirect(timestep);

 if(Owner)
  OwnerTimeStep=GetOwner()->TimeStep;
 else
  OwnerTimeStep=timestep;

 // Инвалидируем кэш проверок TimeStep
 CachedTimeStepEqual = false;
 CachedTimeStepLess = false;
 CachedTimeStepGreater = false;

 // Указатель на все дочерние компоненты
 UEPtr<UContainer>* comps=PComponents;
 for(int i=0;i<NumComponents;i++,comps++)
  (*comps)->OwnerTimeStep=timestep;

 return true;
}

/// Предназначено только для вызова из UEnvironment
/// Предназначено только для вызова из UEnvironment
void UContainer::ChangeUseIndTimeStepMode(bool value)
{
 if(value)
  ChangeLookupPropertyType("TimeStep",ptPubSysParameter);
 else
  ChangeLookupPropertyType("TimeStep",ptSysParameter);

 // Указатель на все дочерние компоненты
 UEPtr<UContainer>* comps=PComponents;
 for(int i=0;i<NumComponents;i++,comps++)
  (*comps)->ChangeUseIndTimeStepMode(value);
}

// Устанавливает величину шага интегрирования компонента в лог для всех дочерних компонентов
bool UContainer::SetGlobalTimeStep(UTime timestep)
{
 if(!SetTimeStep(timestep))
  return false;

 // Указатель на все дочерние компоненты
 UEPtr<UContainer>* comps=PComponents;
 for(int i=0;i<NumComponents;i++,comps++)
  if(!(*comps)->SetGlobalTimeStep(timestep))
   return false;

 return true;
}



// Устанавливает флаг активности компонента
// GetActivity() реализация перенесена в заголовочный файл как inline

bool UContainer::SetActivity(const bool &activity)
{
//  return true;
//  return true;

 Activity.SetDataDirect(true);
 UEPtr<UContainer>* comps=PComponents;
 for(int i=0;i<NumComponents;i++,comps++)
  (*comps)->Activity.SetDataDirect(activity);

//  return Reset(); // !!! Заглушка. Возможно это не нужно!
//  return Reset(); // !!! Заглушка. Возможно это не нужно!

 Activity.SetDataDirect(activity);
 StepDuration=0;
 InterstepsInterval=0;

 if(!Activity)
  return Reset();

 return true;
}

// Id компонента
UId UContainer::GetId(void) const
{
 return Id.GetData();
}

bool UContainer::SetId(const UId &id)
{
 if(id == ForbiddenId)
  return true;// Заглушка!! Не трогать! throwEForbiddenId(id);

 if(id < 0)
  RDK_THROW(EInvalidId(id));


 if(Owner != 0)
  {
   if(!GetOwner()->CheckId(id))
    RDK_THROW(EComponentIdAlreadyExist(id));

   GetOwner()->SetLookupComponent(Name, id);
  }
 Id.SetDataDirect(id);
 return true;
}

/// в миллисекундах.
/// Если время расчета превышено, то расчет последующих дочерних компонент
/// не выполняется
/// Если значение параметра <0, то нет ограничений
/// Если значение параметра <0, то нет ограничений
const long long& UContainer::GetMaxCalculationDuration(void) const
{
 return MaxCalculationDuration.GetData();
}

bool UContainer::SetMaxCalculationDuration(const long long &value)
{
 MaxCalculationDuration.SetDataDirect(value);
 return true;
}

/// в миллисекундах, по превышении которого выдается предупреждающее сообщение в лог.
/// Если значение параметра <0, то нет ограничений
/// Если значение параметра <0, то нет ограничений
const long long& UContainer::GetCalculationDurationThreshold(void) const
{
 return CalculationDurationThreshold.GetData();
}

bool UContainer::SetCalculationDurationThreshold(const long long& value)
{
 CalculationDurationThreshold.SetDataDirect(value);
 return true;
}


/// Маска системных событий для отладки компонента компонента компонента компонента
const unsigned int& UContainer::GetDebugSysEventsMask(void) const
{
 return DebugSysEventsMask.GetData();
}

bool UContainer::SetDebugSysEventsMask(const unsigned int &value)
{
 DebugSysEventsMask.SetDataDirect(value);
 return true;
}

/// Может быть отрицательрным если память освобождалась.
/// Актуально если включен флаг MemoryMonitor
/// Актуально если включен флаг MemoryMonitor
long long UContainer::GetMemoryUsageDiff(void) const
{
 return MemoryUsageDiff;
}

/// Может быть отрицательрным если кусок увеличился.
/// Актуально если включен флаг MemoryMonitor
/// Актуально если включен флаг MemoryMonitor
long long UContainer::GetMaxMemoryBlockDiff(void) const
{
 return MaxMemoryBlockDiff;
}
// --------------------------

// Системные методы управления объектом
// --------------------------
// Создает копию этого объекта с сохранением всех компонент
// и значений параметров.
// Если 'stor' == 0, то создание объектов осуществляется
// в том же хранилище где располагается этот объект
// в том же хранилище где располагается этот объект
UEPtr<UContainer> UContainer::Alloc(UEPtr<UStorage> stor, bool copystate)
{
 UEPtr<UContainer> copy;
 UEPtr<UStorage> storage=(stor!=0)?stor:GetStorage();

 if(storage)
 {
  copy=dynamic_pointer_cast<UContainer>(storage->TakeObject(Class,this));
 }
 else
 {
  copy=New();
  Copy(copy,stor,copystate);
 }

 return copy;
}

// и значений параметров
// и значений параметров
bool UContainer::Copy(UEPtr<UContainer> target, UEPtr<UStorage> stor, bool copystate) const
{
 // The destination's initialized state belongs to its previous graph. Copy
 // replaces that graph; keep native Init/Build responsible for the new one.
 target->UnInit();
 // Connected destinations ignore SetData. Detach the previous incoming graph
 // before copying parameter/state values into this replacement object.
 target->DisconnectPropertyDataSources();
 // КРИТИЧНО: Сохраняем ClassId объекта-получателя перед копированием
 // чтобы он не был перезаписан неправильным значением из источника
 UId target_class_id = target->GetClass();
 
 CopyProperties(target, ptParameter);
 target->Build();

 if(copystate)
  CopyProperties(target, ptState);

 CopyComponents(target,stor);
 target->Ready=false;
 
 // КРИТИЧНО: Восстанавливаем ClassId объекта-получателя после копирования
 // чтобы он не был изменен операциями копирования
 if(target_class_id != ForbiddenId)
 {
  target->SetClass(target_class_id);
 }
 
 return true;
}

// или вызов деструктора, если Storage == 0
// или вызов деструктора, если Storage == 0
void UContainer::DisconnectPropertyDataSources(void)
{
 if(auto connector=dynamic_cast<UConnector*>(this))connector->DisconnectAllItems();
 for(const auto& entry:GetPropertiesList())
  if(auto input=dynamic_cast<UIPropertyInput*>(entry.second.Property.Get()))
   input->ResetPointer(-1,nullptr);
}

void UContainer::Free(void)
{
 AdvanceIdentityObservation();
 while(NumComponents)
 {
  ComponentsIdIndex.erase(PComponents[0]->Id);
  // Invalidate cache if freeing cached component
  if(CachedComponent == PComponents[0])
  {
   CachedComponent = UEPtr<UContainer>(0);
   CachedComponentId = ForbiddenId;
  }
  PComponents[0]->Free();
 }

 if(Storage)
 {
  BreakOwner();
  if(!StaticFlag)
   GetStorage()->ReturnObject(this);
 }
 else
  UComponent::Free();
}

	  /*
// Указатель на все объекты в хранилище
UEPtr<UInstancesStorageElement> UContainer::GetObjectIterator(void)
{
 return ObjectIterator;
}

void UContainer::SetObjectIterator(UEPtr<UInstancesStorageElement> value)
{
 if(ObjectIterator == value)
  return;
 ObjectIterator=value;
}       */

/// Обновляет внутренние данные компонента компонента, соответствующие для обновления
void UContainer::AUpdateInternalData(void)
{
 std::map<UEPtr<UContainer>, NameT>::iterator I=StaticComponents.begin();
 for(;I!=StaticComponents.end();++I)
 {
  UpdateStaticComponent(I->second,I->first);
 }
}
// --------------------------

// Методы доступа к компонентам
// --------------------------
// Возвращает число дочерних компонент
// Возвращает число дочерних компонент
int UContainer::GetNumComponents(void) const
{
 return NumComponents;
}


// (включая все компоненты дочерних компонент)
// (включая все компоненты дочерних компонент)
int UContainer::GetNumAllComponents(void) const
{
 int res=NumComponents;

 UEPtr<UContainer>* comps=PComponents;
 for(int i=0;i<NumComponents;i++,comps++)
  res+=(*comps)->GetNumAllComponents();

 return res;
}


// в качестве компоненты данного объекта
// Метод возвращает 'true' в случае допустимости
// и 'false' в случае некорректного типа
// и 'false' в случае некорректного типа
bool UContainer::CheckComponentType(UEPtr<UContainer> comp) const
{
 return false;
}

// объекте по короткому Id 'id'
// Если id == ForbiddenId то возвращает указатель на этот компонент
// Если id == ForbiddenId то возвращает указатель на этот компонент
UEPtr<UContainer> UContainer::GetComponent(const UId &id, bool no_throw) const
{
 if(id == ForbiddenId)
 {
  if(no_throw)
   return 0;
  RDK_THROW(EComponentIdNotExist(id));
 }

 // Use index map for O(1) lookup
 auto it = ComponentsIdIndex.find(id);
 if(it != ComponentsIdIndex.end())
 {
  size_t index = it->second;
  if(index < size_t(NumComponents) && PComponents[index]->Id == id)
   return PComponents[index];
 }

 // Обращение ко всем компонентам объекта
 UEPtr<UContainer>* comps=PComponents;
 for(int i=0;i<NumComponents;i++,comps++)
  if(id == (*comps)->Id)
   return *comps;

 if(!no_throw)
  RDK_THROW(EComponentIdNotExist(id));
 return 0;
}

// объекте по короткому имени 'name'
// объекте по короткому имени 'name'
UEPtr<UContainer> UContainer::GetComponent(const NameT &name, bool no_throw) const
{
 return GetComponent(GetComponentId(name,no_throw),no_throw);
}

// объекте по ДЛИННОМУ Id 'id'.
// Если id[0] == ForbiddenId или Id имеет нулевой размер,
// то возвращает указатель на этот компонент
// то возвращает указатель на этот компонент
UEPtr<UContainer> UContainer::GetComponentL(const ULongId &id, bool no_throw) const
{
 UEPtr<UContainer> comp;

 if(id.GetSize() == 0)
  return 0;

 comp=GetComponent(id[0],no_throw);
 for(int i=1;i<id.GetSize();i++)
  {
   if(!comp)
	return 0;
   comp=comp->GetComponent(id[i],no_throw);
  }
 return comp;
}


// объекте по ДЛИННОМУ имени 'name'
// объекте по ДЛИННОМУ имени 'name'
UEPtr<UContainer> UContainer::GetComponentL(const NameT &name, bool no_throw) const
{
 UEPtr<UContainer> comp;
 NameT::size_type pi,pj;

 pi=name.find_first_of('.');
 if(pi == NameT::npos)
  return GetComponent(name,no_throw);

 comp=GetComponent(name.substr(0,pi),no_throw);
 while(pi != name.size())
  {
   if(!comp)
	return 0;
   pj=pi+1;
   pi=name.find_first_of('.',pj);
   if(pi == NameT::npos)
	pi=name.size();
   comp=comp->GetComponent(name.substr(pj,pi-pj),no_throw);
  }
 return comp;
}

// объекте по порядковому индеку в списке компонент
// Метод возвращает 0, если индекс выходит за границы массива
// Метод возвращает 0, если индекс выходит за границы массива
UEPtr<UContainer> UContainer::GetComponentByIndex(int index) const
{
 return Components[index];
}

// Возвращает его Id или ForbiddenId если добавление неудачно
// Может быть передан указатель на локальную переменную
// Может быть передан указатель на локальную переменную
void UContainer::BeforeAddComponent(UEPtr<UContainer> comp, UEPtr<UIPointer> pointer)
{
 ABeforeAddComponent(comp,pointer);
}

void UContainer::AfterAddComponent(UEPtr<UContainer> comp, UEPtr<UIPointer> pointer)
{
 AAfterAddComponent(comp,pointer);
}

UId UContainer::AddComponent(UEPtr<UContainer> comp, UEPtr<UIPointer> pointer)
{
 if(comp->GetOwner() == this)
  return comp->Id;

 if(comp->GetOwner())
  RDK_THROW(EAddComponentAlreadyHaveOwner(comp->Id));

 if(!CheckComponentType(comp))
  RDK_THROW(EAddComponentHaveInvalidType(comp->Id));

 BeforeAddComponent(comp,pointer);

 NameT namebuffer;

 if(!CheckName(comp->Name))
  comp->Name = GenerateName(comp->Name,namebuffer);
 UId id=GenerateId();

 bool res=true;
 int i=0;
 for(i=0;i<NumComponents;i++)
  if(PComponents[i]->Id == id)
  {
   res=false;
   break;
  }

 if(!res)
  RDK_THROW(EComponentIdAlreadyExist(id));

 comp->SetLogger(Logger);
 comp->Id = id;
 comp->SetOwner(this);

 // Устанавливает компонент в таблицу соответствия компонентов
 SetLookupComponent(comp->Name, comp->Id);

 // Добавляет в таблицу компонентов
 AddComponentTable(comp,pointer);

 comp->OwnerTimeStep=TimeStep;

 if(MainOwner)
  comp->SetMainOwner(MainOwner);

 comp->SetEnvironment(Environment);

 // Global-rate mode applies to future children as well as the existing
 // tree. Detached storage images have no Environment: preserve their
 // individual physics while copying/registering them. This is a structural
 // boundary; native Init/Reset refreshes time-dependent coefficients later.
 if(Environment && !Environment->GetUseIndTimeStepFlag())
  comp->SetGlobalTimeStep(GetTimeStep());

 const UEPtr<UIProperty> prop_ts=FindProperty("TimeStep");
 unsigned int time_step_prop_type=prop_ts->GetType();
 if((time_step_prop_type & ptPubParameter) == ptPubParameter)
  comp->ChangeUseIndTimeStepMode(true);
 else
  comp->ChangeUseIndTimeStepMode(false);

 try{
  AAddComponent(comp,pointer);
  comp->SharesInit();
  AfterAddComponent(comp,pointer);
 }
 catch(UException &)
 {
  // Удаление
  BeforeDelComponent(comp);
  comp->SharesUnInit();
  // Удаляет компонент из таблицы соответствия компонентов
  DelLookupComponent(comp->Name);

  // Удаляет из таблицы компонентов
  DelComponentTable(comp);

  comp->SetOwner(0);
  throw;
 }

 return comp->Id;
}

// Удаляемый компонент должен содержаться именно в этом объекте.
// Таким образом 'id' - должно быть коротким Id
// удаляемого объекта
// Если 'canfree' == true - предпринимается попытка вернуть объект в хранилище
// или удалить его. Иначе объект сохраняется в хранилище в состоянии занят
// либо повисает, если хранилище не установлено
// либо повисает, если хранилище не установлено
/*void UContainer::DelComponent(const UId &id, bool canfree)
{
 UEPtr<UContainer> comp=GetComponent(id);

 DelComponent(comp, canfree);
} */

// Удаляемый компонент должен содержаться именно в этом объекте.
// Если 'canfree' == true - предпринимается попытка вернуть объект в хранилище
// или удалить его. Иначе объект сохраняется в хранилище в состоянии занят
// либо повисает, если хранилище не установлено
// либо повисает, если хранилище не установлено
void UContainer::DelComponent(const NameT &name, bool canfree)
{
 UEPtr<UContainer> comp=GetComponentL(name,true);
 if(comp && comp->GetOwner())
  comp->GetOwner()->DelComponent(comp,canfree);
}

// Устанавливает удаление для всех дочерних компонентов
void UContainer::DelAllComponents(void)
{
 DelAllComponentsRaw();
 UpdateInternalData();
}

void UContainer::DelAllComponentsRaw(void)
{
 while(NumComponents)
  DelComponent(PComponents[NumComponents-1],true);
}

/// и имя 'name'
/// � ��� 'name'
void UContainer::AddStaticComponent(const NameT &classname, const NameT &name, UEPtr<UContainer> comp)
{
 comp->SetStaticFlag(true);
 comp->Name = name;
 StaticComponents[comp]=classname;

 const UEPtr<UIProperty> prop_ts=FindProperty("TimeStep");
 unsigned int time_step_prop_type=prop_ts->GetType();
 if((time_step_prop_type & ptPubParameter) == ptPubParameter)
  comp->ChangeUseIndTimeStepMode(true);
 else
  comp->ChangeUseIndTimeStepMode(false);
}

/// Удаляет компонент для статических компонентов
void UContainer::DelStaticComponent(UEPtr<UContainer> comp)
{
 std::map<UEPtr<UContainer>, NameT>::iterator I=StaticComponents.find(comp);
 if(I != StaticComponents.end())
  StaticComponents.erase(I);
}

/// Удаляет компонент для статических компонентов
void UContainer::DelAllStaticComponents(void)
{
 StaticComponents.clear();
}

/// с классом 'classname' и именем 'name'
/// с классом 'classname' и именем 'name'
UEPtr<UContainer> UContainer::FindStaticComponent(const NameT &classname, const NameT &name) const
{
 std::map<UEPtr<UContainer>, NameT>::const_iterator I=StaticComponents.begin();
 for(;I!=StaticComponents.end();++I)
 {
  if(I->second == classname && I->first->GetName() == name)
   return I->first;
 }

 return 0;
}

/// Если comp не принадлежит этому компоненту, или target имеет отличный от
/// этого компонента storage, или target не может принять в себя компонент
/// то возвращает false и не делает ничего
/// то возвращает false и не делает ничего
bool UContainer::MoveComponent(UEPtr<UContainer> comp, UEPtr<UContainer> target)
{
 if(!comp || !target)
  return false;

 if(comp->GetOwner() != this)
  return false;

 if(target->GetStorage() != GetStorage())
  return false;

 if(!target->CheckComponentType(comp))
  return false;

 comp->MovingFlag=true;
 try
 {
  DelComponent(comp,false);
  if(target->AddComponent(comp) == ForbiddenId)
   return false;
 }
 catch(...)
 {
  comp->MovingFlag=false;
  throw;
 }

 return true;
}

// в этом объекте
// Память должна быть выделена
// Память должна быть выделена
void UContainer::GetComponentsList(std::vector<UId> &buffer) const
{
 UEPtr<UContainer> *pcomps=PComponents;
 buffer.resize(0);
 buffer.reserve(NumComponents);
 for(int i=0;i<NumComponents;i++,pcomps++)
  buffer.push_back((*pcomps)->Id);
}

void UContainer::GetComponentsList(vector<NameT> &buffer) const
{
 UEPtr<UContainer> *pcomps=PComponents;
 buffer.resize(0);
 buffer.reserve(NumComponents);
 for(int i=0;i<NumComponents;i++,pcomps++)
  buffer.push_back((*pcomps)->Name);
}

// Копирует для копирования все компоненты в компонент 'comp', если нужно.
void UContainer::CopyComponents(UEPtr<UContainer> comp, UEPtr<UStorage> stor) const
{
 UEPtr<UContainer> bufcomp;

 // Удаляет все компоненты из 'comp'
 comp->DelAllComponents();


 UEPtr<UContainer> * pcomponents=0;
 PointerMapCIteratorT I;
 PointerMapIteratorT J;
 if(NumComponents>0)
  pcomponents=&PComponents[0];

 for(int i=0;i<NumComponents;i++,pcomponents++)
  {
   if((*pcomponents)->GetStaticFlag())
    continue;
   bufcomp=(*pcomponents)->Alloc(stor);
   UEPtr<UIPointer> pointer=0;
   I=FindLookupPointer(*pcomponents);
   if(I != PointerLookupTable.end())
   {
    J=comp->PointerLookupTable.find(I->first);
    if(J != comp->PointerLookupTable.end())
     pointer=J->second.Pointer;
   }

   comp->AddComponent(bufcomp,pointer);
   bufcomp->Id = (*pcomponents)->Id.GetData();
   comp->SetLookupComponent(bufcomp->GetName(), bufcomp->GetId());
  }
 /*
 // Удаляет все компоненты из 'comp'
 for(int i=0;i<comp->GetNumComponents();i++)
 {
  bufcomp=comp->GetComponentByIndex(i);
  if(!GetComponent(bufcomp->Id))
   if(!comp->DelComponent(bufcomp,true))
    return false;
 }

 for(int i=0;i<NumComponents;i++)
  {
   bufcomp=comp->GetComponent(PComponents[i]->Id());
   if(bufcomp)
	if(!comp->DelComponent(bufcomp->Id()))
     return false;

   bufcomp=PComponents[i]->Alloc(PComponents[i]->Name(),stor);
   UIPointer *pointer=0;
   auto I=FindLookupPointer(PComponents[i]);
   if(I != PointerLookupTable.end())
   {
    auto J=comp->PointerLookupTable.find(I->first);
    if(J != comp->PointerLookupTable.end())
     pointer=J->second;
   }

   if(comp->AddComponent(bufcomp,pointer) == ForbiddenId)
    return false;

   bufcomp->Id=PComponents[i]->Id;
   comp->SetLookupComponent(bufcomp->Name(), bufcomp->Id());
  }
 return true;    */
}


// вниз по списку на заданное число элементов
// Применяется для изменения порядка расчета компонент
// Если значение 'step' выводит за границы массива, то компонент устанавливается
// на эту границу
// на эту границу
bool UContainer::ChangeComponentPosition(int index, int step)
{
 if(index<0 || index >= NumComponents)
  return false;

 if(step == 0)
  return true;

 // Clamp the mathematical destination before narrowing. A valid index plus
 // an arbitrary int step can overflow int even though the final position is
 // always inside the child vector.
 const long long destination=static_cast<long long>(index)+step;
 const int result=destination<0?0:(destination>=NumComponents?NumComponents-1:static_cast<int>(destination));

 UEPtr<UContainer> comp=PComponents[index];
 if(result>index)
 {
  for(int i=index;i<result;i++)
   PComponents[i]=PComponents[i+1];
  PComponents[result]=comp;
 }
 else
 {
  for(int i=index;i>result;i--)
   PComponents[i]=PComponents[i-1];
  PComponents[result]=comp;
 }

 // Reorder invalidates calc-order cache and id→index map (UpdateComputationOrder path).
 InvalidateActiveComponentsCache();
 RebuildComponentsIdIndex();
 return true;
}

bool UContainer::ChangeComponentPosition(const NameT &name, int step)
{
 for(int i=0;i<NumComponents;i++)
  if(PComponents[i]->GetName() == name)
   return ChangeComponentPosition(i,step);

 return false;
}

// заданную позицию
// Применяется для изменения порядка расчета компонент
// Применяется для изменения порядка расчета компонент
bool UContainer::SetComponentPosition(int index, int new_position)
{
 if(index<0 || index>=NumComponents)
  return false;
 // Saturate the absolute position first; INT_MIN-index must not overflow.
 if(new_position<0)new_position=0;
 if(new_position>=NumComponents)new_position=NumComponents-1;
 const int step=new_position-index;
 return ChangeComponentPosition(index, step);
}

bool UContainer::SetComponentPosition(const NameT &name, int new_position)
{
 for(int i=0;i<NumComponents;i++)
  if(PComponents[i]->GetName() == name)
   return SetComponentPosition(i,new_position);

 return false;
}

/// Флаг, соответствующий на флаг перемещения компонентов
bool UContainer::IsMoving(void) const
{
 return MovingFlag;
}
// --------------------------


// Методы управления коммуникационными компонентами
// ----------------------
// Возвращает список длинных идентификаторов всех коннекторов сети.
// 'sublevel' опеределяет число уровней вложенности подсетей для которых
// коннекторы будут добавлены в список.
// если 'sublevel' == -2, то возвращает идентификаторы всех элементов включая
// все вложенные сети и сам опрашиваемый компонент.
// если 'sublevel' == -1, то возвращает идентификаторы всех коннекторов включая
// все вложенные сети.
// если 'sublevel' == 0, то возвращает идентификаторы коннекторов только этой сети
// Предварительная очистка буфера не производится.
// Предварительная очистка буфера не производится.
ULongIdVector& UContainer::GetConnectorsList(ULongIdVector &buffer,
							int sublevel, UEPtr<UContainer> ownerlevel)
{
 ULongId id;

 if(sublevel == -2)
 {
  id.Resize(0);
  this->GetLongId((ownerlevel)?ownerlevel:UEPtr<UContainer>(this),id);
  buffer.Add(id);
 }

 for(int i=0;i<NumComponents;i++)
 {
  UEPtr<UContainer> cont=GetComponentByIndex(i);
  UEPtr<UConnector> temp;
  temp=dynamic_pointer_cast<UConnector>(cont);
  if(temp)
  {
   id.Resize(0);
   cont->GetLongId((ownerlevel)?ownerlevel:UEPtr<UContainer>(this),id);
   buffer.Add(id);
  }

  if(sublevel != 0)
   cont->GetConnectorsList(buffer,(sublevel<0)?-1:sublevel-1,ownerlevel);
 }

 return buffer;
}

// 'sublevel' опеределяет число уровней вложенности подсетей для которых
// элементы будут добавлены в список.
// если 'sublevel' == -2, то возвращает идентификаторы всех элементов включая
// все вложенные сети и сам опрашиваемый компонент.
// если 'sublevel' == -1, то возвращает идентификаторы всех элементов включая
// все вложенные сети.
// если 'sublevel' == 0, то возвращает идентификаторы элементов только этой сети
// Предварительная очистка буфера не производится.
// Предварительная очистка буфера не производится.
ULongIdVector& UContainer::GetItemsList(ULongIdVector &buffer,
                            int sublevel, UEPtr<UContainer> ownerlevel)

{
 ULongId id;

 if(sublevel == -2)
 {
  id.Resize(0);
  this->GetLongId((ownerlevel)?ownerlevel:UEPtr<UContainer>(this),id);
  buffer.Add(id);
 }

 for(int i=0;i<NumComponents;i++)
 {
  UEPtr<UContainer> cont=GetComponentByIndex(i);
  UEPtr<UItem> temp;
  temp=dynamic_pointer_cast<UItem>(cont);
  if(temp)
//  if(dynamic_cast<UItem*>(cont))
  {
   id.Resize(0);
   cont->GetLongId((ownerlevel)?ownerlevel:UEPtr<UContainer>(this),id);
   buffer.Add(id);
  }

  if(sublevel != 0)
   cont->GetItemsList(buffer,(sublevel<0)?-1:sublevel-1,ownerlevel);
 }

 return buffer;
}

// 'sublevel' опеределяет число уровней вложенности подсетей для которых
// подсети будут добавлены в список.
// если 'sublevel' == -2, то возвращает идентификаторы всех элементов включая
// все вложенные сети и сам опрашиваемый компонент.
// если 'sublevel' == -1, то возвращает идентификаторы всех подсетей включая
// все вложенные сети.
// если 'sublevel' == 0, то возвращает идентификаторы подсетей только этой сети
// Предварительная очистка буфера не производится.
// Предварительная очистка буфера не производится.
ULongIdVector& UContainer::GetNetsList(ULongIdVector &buffer,
                            int sublevel, UEPtr<UContainer> ownerlevel)
{
 ULongId id;

 if(sublevel == -2)
 {
  id.Resize(0);
  this->GetLongId((ownerlevel)?ownerlevel:UEPtr<UContainer>(this),id);
  buffer.Add(id);
 }

 for(int i=0;i<NumComponents;i++)
 {
  UEPtr<UContainer> cont=GetComponentByIndex(i);
  UEPtr<UNet> temp;
  temp=dynamic_pointer_cast<UNet>(cont);
  if(temp)
//  if(dynamic_cast<UNet*>(cont))
  {
   id.Resize(0);
   cont->GetLongId((ownerlevel)?ownerlevel:UEPtr<UContainer>(this),id);
   buffer.Add(id);
  }

  if(sublevel != 0)
   cont->GetNetsList(buffer,(sublevel<0)?-1:sublevel-1,ownerlevel);
 }

 return buffer;
}
// ----------------------


// Методы управления локальными указателями
// --------------------------
// Устанавливает дочерний компонент 'id' в качестве заданного класса локальных указателей
// --------------------------
// Методы управления локальными указателями
// --------------------------
// Устанавливает дочерний компонент 'id' в качестве заданного класса локальных указателей
// 'pointerid'
bool UContainer::SetComponentAs(const UId &id, const UId &pointerid)
{
 UEPtr<UContainer> cont=GetComponent(id);

 PointerMapIteratorT K=PointerLookupTable.end();
 PointerMapIteratorT J=PointerLookupTable.begin();

 while(J != PointerLookupTable.end())
 {
  if(J->second.Pointer && J->second.Pointer->Find(cont)>=0)
  {
   if(J->second.Id == pointerid)
    return true;
  }

  if(J->second.Id == pointerid)
   K=J;

  ++J;
 }

 if(K != PointerLookupTable.end() && K->second.Pointer)
 {
  K->second.Pointer->Set(cont);
  return true;
 }

 return false;
}

// Устанавливает дочерний компонент 'name' в качестве заданного класса локальных указателей
// 'pointername'
bool UContainer::SetComponentAs(const NameT &name,const NameT &pointername)
{
 UEPtr<UContainer> cont=GetComponent(name);

 PointerMapIteratorT K=PointerLookupTable.end();;
 PointerMapIteratorT J=PointerLookupTable.begin();

 while(J != PointerLookupTable.end())
 {
  if(J->second.Pointer && J->second.Pointer->Find(cont)>=0)
  {
   if(J->first == pointername)
    return true;
  }

  if(J->first == pointername)
   K=J;

  ++J;
 }

 if(K != PointerLookupTable.end() && K->second.Pointer)
 {
  K->second.Pointer->Set(cont);
  return true;
 }

 return false;
}

// Сбрасывает отношение дочерниего компонента 'id' к заданному классу локальных указателей
// 'pointerid'
bool UContainer::ResetComponentAs(const UId &id, const UId &pointerid)
{
 UEPtr<UContainer> cont=GetComponent(id);

 PointerMapIteratorT J=PointerLookupTable.begin();

 while(J != PointerLookupTable.end())
 {
  if(J->second.Id == pointerid && J->second.Pointer && J->second.Pointer->Find(cont)>=0)
  {
   J->second.Pointer->Del(cont);
   return true;
  }

  ++J;
 }

 return true;
}

// Сбрасывает отношение дочерниего компонента 'name' к заданному классу локальных указателей
// 'pointername'
bool UContainer::ResetComponentAs(const NameT &name,const NameT &pointername)
{
 UEPtr<UContainer> cont=GetComponent(name);

 PointerMapIteratorT J=PointerLookupTable.begin();

 while(J != PointerLookupTable.end())
 {
  if(J->first == pointername && J->second.Pointer && J->second.Pointer->Find(cont)>=0)
  {
   J->second.Pointer->Del(cont);
   return true;
  }

  ++J;
 }

 return true;
}

// Возвращает указатель компонента компонента компонента 'id' на все указатели компонента компонента компонента
bool UContainer::ResetComponentAll(const UId &id)
{
 UEPtr<UContainer> cont=GetComponent(id);

 PointerMapIteratorT J=PointerLookupTable.begin();

 while(J != PointerLookupTable.end())
 {
  if(J->second.Pointer && J->second.Pointer->Find(cont)>=0)
  {
   J->second.Pointer->Del(cont);
  }

  ++J;
 }

 return true;
}

// Возвращает указатель компонента компонента компонента 'name' на все указатели компонента компонента компонента
bool UContainer::ResetComponentAll(const NameT &name)
{
 UEPtr<UContainer> cont=GetComponent(name);

 PointerMapIteratorT J=PointerLookupTable.begin();

 while(J != PointerLookupTable.end())
 {
  if(J->second.Pointer && J->second.Pointer->Find(cont)>=0)
  {
   J->second.Pointer->Del(cont);
  }

  ++J;
 }

 return true;
}

// Удаляет для удаления компонентов в компоненте таблицы компонента компонента компонента
void UContainer::DelAllComponentsAs(const NameT &pointername, bool canfree)
{
 PointerMapIteratorT J=PointerLookupTable.find(pointername);

 if(J != PointerLookupTable.end())
 {
  UEPtr<UContainer> cont=J->second.Pointer->Get();

  while(cont)
  {
   DelComponent(cont,canfree);
   cont=J->second.Pointer->Get();
  }
 }
}
// --------------------------


// Методы управления общими (shared) переменными
// --------------------------
// Метод инициализации общих переменных. Вызывается автоматически при добавлении
// объекта владельцу
// Инициализирует шары
void UContainer::SharesInit(void)
{
 if(!ShareLookupTable.empty())
 {
  ShareMapIteratorT I=ShareLookupTable.begin();
  ShareMapIteratorT J=ShareLookupTable.end();
  for(;I != J;++I)
   I->second->Init(MainOwner);
 }
 ASharesInit();
}

// объекта из владельца
// Деинициализирует шары
void UContainer::SharesUnInit(void)
{
 ASharesUnInit();
 if(!ShareLookupTable.empty())
 {
  ShareMapIteratorT I=ShareLookupTable.begin();
  ShareMapIteratorT J=ShareLookupTable.end();
  for(;I != J;++I)
   I->second->UnInit();
 }
}
// --------------------------

// Методы управления счетом
// --------------------------
// Восстановление настроек по умолчанию и сброс процесса счета
// Восстановление настроек по умолчанию и сброс процесса счета
bool UContainer::Default(void)
{
 bool default_success = false;
 RDK_SYS_TRY
 {
  try
  {
   BeforeDefault();
   Ready=false;
   for(int i=0;i<NumComponents;i++)
	PComponents[i]->Default();

   // из прообраза
   // отмена фичи - рефакторин ядра на абстрактную фаьбрику
   /*UEPtr<UContainer> original; // Оригинал класс - оригинал класс на оригинальном компоненте
   if(Storage)
 original=dynamic_pointer_cast<UContainer>(GetStorage()->GetClass(Class));*/

   SetTimeStep(2000);
   SetMaxCalculationDuration(-1);
   SetCalculationDurationThreshold(-1);
   SetDebugSysEventsMask(0xFFFFFFFF);


   /*if(original && original != this)
   {
	NameT name=Name;
	bool activity=Activity;
	original->CopyProperties(this,ptParameter);
	SetName(name);
	SetActivity(activity);
			}*/

   if(!ADefault())
	return false;
   AfterDefault();
   default_success = true;
  }
  catch(UException &exception)
  {
   RecordSubtreeOperationFailure("Default",GetFullName()+std::string(": ")+exception.what());
   // Расширенное логирование: добавляем тип исключения и его числовые коды
   std::string full_name;
   GetFullName(full_name);

   // Формируем сообщение один раз (what() уже включает CreateLogMessage)
   const char* what_str = nullptr;
   try
   {
    what_str = exception.what();
   }
   catch(...)
   {
    what_str = "unknown UException";
   }

   std::string log_line = full_name + " throws exception: " + (what_str ? what_str : "");
   log_line += std::string(" [ex_type=") + sntoa(exception.GetType())
            + std::string(", ex_number=") + sntoa(exception.GetNumber())
            + std::string(", ex_rtti=") + typeid(exception).name() + "]";

   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, log_line);

   // Дополнительная диагностика для EIdError с Id=0 (ForbiddenId)
   try
   {
    const EIdError* id_error = dynamic_cast<const EIdError*>(&exception);
    if(id_error && id_error->Id == 0)
    {
     Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, 
      full_name + std::string(": EIdError with ForbiddenId (0) detected in Default(). Component may not be properly initialized."));
    }
   }
   catch(...)
   {
    // Ignore dynamic_cast failures
   }

   // Дополнительное целевое логирование для ADC / Neuron‑классов,
   // чтобы их ошибки было легче диагностировать в GUI‑логе.
   // Не меняет поведение, только добавляет отдельную строку.
   if(full_name == "ADC"
      || full_name.find("ADC.") != std::string::npos
      || full_name.find("Neuron") != std::string::npos
      || full_name.find("NPNeuron") != std::string::npos)
   {
    std::string short_detail = std::string("Default detail for ")
                             + full_name
                             + ": type=" + sntoa(exception.GetType())
                             + ", number=" + sntoa(exception.GetNumber())
                             + ", rtti=" + typeid(exception).name();
    Logger->LogMessageEx(RDK_EX_INFO, "DefaultDetail", short_detail);
   }
   default_success = false;
//   throw;
  }
  catch(std::exception &exception)
  {
   RecordSubtreeOperationFailure("Default",GetFullName()+std::string(": ")+exception.what());
   std::string full_name;
   GetFullName(full_name);
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, full_name+std::string(" throws exception: ")+exception.what());
   default_success = false;
//   RDK_THROW(UExceptionWrapperStd(exception));
  }
  #ifdef __BORLANDC__
  catch(System::Sysutils::Exception &exception)
  {
   RecordSubtreeOperationFailure("Default",GetFullName()+std::string(": ")+AnsiString(exception.Message).c_str());
   std::string full_name;
   GetFullName(full_name);
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, full_name+std::string(" throws exception: ")+AnsiString(exception.Message).c_str());
   default_success = false;
//   RDK_THROW(UExceptionWrapperBcb(GET_BCB_SYSTEM_EXCEPTION_DATA));
  }
  #endif
  #ifdef BOOST_VERSION
  catch(boost::exception &exception)
  {
   RecordSubtreeOperationFailure("Default",GetFullName()+std::string(": ")+exception.what());
   std::string full_name;
   GetFullName(full_name);
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, full_name+std::string(" throws exception: ")+exception.what());
   default_success = false;
//   RDK_THROW(UExceptionWrapperBoost(exception.what()));
  }
  #endif
  #ifdef CV_VERSION
  catch(cv::exception &exception)
  {
   RecordSubtreeOperationFailure("Default",GetFullName()+std::string(": ")+exception.what());
   std::string full_name;
   GetFullName(full_name);
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, full_name+std::string(" throws exception: ")+exception.what());
   default_success = false;
//   RDK_THROW(UExceptionWrapperOpenCv(exception.what()));
  }
  #endif
 }
 RDK_SYS_CATCH
 {
  RecordSubtreeOperationFailure("Default",GetFullName()+std::string(": ")+GET_SYSTEM_EXCEPTION_DATA);
  std::string full_name;
  GetFullName(full_name);
  Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, full_name+std::string(" throw system exception: ")+GET_SYSTEM_EXCEPTION_DATA);
  default_success = false;
//  RDK_THROW(UExceptionWrapperSEH(GET_SYSTEM_EXCEPTION_DATA));
 }
 return default_success;
}

/// Если subcomps == true то также сбрасывает параметры всех дочерних компонент
/// Если subcomps == true то также сбрасывает параметры всех дочерних компонент
bool UContainer::DefaultAll(UContainer* cont, bool subcomps)
{
 if(!cont)
  return false;

 RDK_SYS_TRY
 {
  try
  {
   if(!cont->Default())
	return false;

   bool res=true;
   if(subcomps)
   {
	for(int i=0;i<cont->GetNumComponents();i++)
	 res &= DefaultAll(cont->GetComponentByIndex(i),subcomps);
   }
  }
  catch(UException &exception)
  {
   // Расширенное логирование: добавляем тип исключения и его числовые коды
   std::string full_name;
   GetFullName(full_name);

   const char* what_str = nullptr;
   try
   {
    what_str = exception.what();
   }
   catch(...)
   {
    what_str = "unknown UException";
   }

   std::string log_line = full_name + " throws exception: " + (what_str ? what_str : "");
   log_line += std::string(" [ex_type=") + sntoa(exception.GetType())
            + std::string(", ex_number=") + sntoa(exception.GetNumber())
            + std::string(", ex_rtti=") + typeid(exception).name() + "]";

   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, log_line);

   // Дополнительная диагностика для EIdError с Id=0 (ForbiddenId)
   try
   {
    const EIdError* id_error = dynamic_cast<const EIdError*>(&exception);
    if(id_error && id_error->Id == 0)
    {
     Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, 
      full_name + std::string(": EIdError with ForbiddenId (0) detected in DefaultAll(). Component may not be properly initialized."));
    }
   }
   catch(...)
   {
    // Ignore dynamic_cast failures
   }
//   throw;
  }
  catch(std::exception &exception)
  {
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throws exception: ")+exception.what());
//   RDK_THROW(UExceptionWrapperStd(exception));
  }
  #ifdef __BORLANDC__
  catch(System::Sysutils::Exception &exception)
  {
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throws exception: ")+AnsiString(exception.Message).c_str());
//   RDK_THROW(UExceptionWrapperBcb(GET_BCB_SYSTEM_EXCEPTION_DATA));
  }
  #endif
  #ifdef BOOST_VERSION
  catch(boost::exception &exception)
  {
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throws exception: ")+exception.what());
//   RDK_THROW(UExceptionWrapperBoost(exception.what()));
  }
  #endif
  #ifdef CV_VERSION
  catch(cv::exception &exception)
  {
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throws exception: ")+exception.what());
//   RDK_THROW(UExceptionWrapperOpenCv(exception.what()));
  }
  #endif
  }
 RDK_SYS_CATCH
 {
  Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw system exception: ")+GET_SYSTEM_EXCEPTION_DATA);
//  RDK_THROW(UExceptionWrapperSEH(GET_SYSTEM_EXCEPTION_DATA));
 }
 return true;
}

// после настройки параметров
// Автоматически вызывает метод Reset() и выставляет Ready в true
// в случае успешной сборки
// в случае успешной сборки
bool UContainer::Build(void)
{
 if(Ready)
  return true;

 if(!Storage) // TODO: Заглушка в случае если хранилище не установлено.
  return true;

 RDK_SYS_TRY
 {
  try
  {
   BeforeBuild();

   // Use cached active components for optimized Build() loop
   // Build static components first if needed, then active components
   for(int i=0;i<NumComponents;i++)
   {
	if(PComponents[i]->GetStaticFlag())
	 PComponents[i]->Build();
   }
   
   // Build active (non-static) components using cache
   if(!ActiveComponentsCacheValid)
   {
	UpdateActiveComponentsCache();
   }
   
   size_t active_size = ActiveComponents.size();
   for(size_t idx = 0; idx < active_size; idx++)
   {
	ActiveComponents[idx]->Build();
   }

   ABuild();
   Ready=true;
// Reset();

   AfterBuild();
   UpdateComputationOrder();
   // Defense in depth: UCO reorders PComponents; ActiveComponents must not stay stale.
   InvalidateActiveComponentsCache();
  }
  catch(UException &exception)
  {
   RecordSubtreeOperationFailure("Build",GetFullName()+std::string(": ")+exception.what());
   // Расширенное логирование: добавляем тип исключения и его числовые коды
   std::string full_name;
   GetFullName(full_name);

   const char* what_str = nullptr;
   try
   {
    what_str = exception.what();
   }
   catch(...)
   {
    what_str = "unknown UException";
   }

   std::string log_line = full_name + " throws exception: " + (what_str ? what_str : "");
   log_line += std::string(" [ex_type=") + sntoa(exception.GetType())
            + std::string(", ex_number=") + sntoa(exception.GetNumber())
            + std::string(", ex_rtti=") + typeid(exception).name() + "]";

   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, log_line);

   // Дополнительная диагностика для EIdError с Id=0 (ForbiddenId)
   try
   {
    const EIdError* id_error = dynamic_cast<const EIdError*>(&exception);
    if(id_error && id_error->Id == 0)
    {
     Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, 
      full_name + std::string(": EIdError with ForbiddenId (0) detected. Component may not be properly initialized."));
    }
   }
   catch(...)
   {
    // Ignore dynamic_cast failures
   }

   Ready = false;
//   throw;
  }
  catch(std::exception &exception)
  {
   RecordSubtreeOperationFailure("Build",GetFullName()+std::string(": ")+exception.what());
   std::string full_name;
   GetFullName(full_name);
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, full_name+std::string(" throws exception: ")+exception.what());
   Ready = false;
//   RDK_THROW(UExceptionWrapperStd(exception));
  }
  #ifdef __BORLANDC__
  catch(System::Sysutils::Exception &exception)
  {
   RecordSubtreeOperationFailure("Build",GetFullName()+std::string(": ")+AnsiString(exception.Message).c_str());
   std::string full_name;
   GetFullName(full_name);
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, full_name+std::string(" throws exception: ")+AnsiString(exception.Message).c_str());
   Ready = false;
//   RDK_THROW(UExceptionWrapperBcb(GET_BCB_SYSTEM_EXCEPTION_DATA));
  }
  #endif
  #ifdef BOOST_VERSION
  catch(boost::exception &exception)
  {
   RecordSubtreeOperationFailure("Build",GetFullName()+std::string(": ")+exception.what());
   std::string full_name;
   GetFullName(full_name);
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, full_name+std::string(" throws exception: ")+exception.what());
   Ready = false;
//   RDK_THROW(UExceptionWrapperBoost(exception.what()));
  }
  #endif
  #ifdef CV_VERSION
  catch(cv::exception &exception)
  {
   RecordSubtreeOperationFailure("Build",GetFullName()+std::string(": ")+exception.what());
   std::string full_name;
   GetFullName(full_name);
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, full_name+std::string(" throws exception: ")+exception.what());
   Ready = false;
//   RDK_THROW(UExceptionWrapperOpenCv(exception.what()));
  }
  #endif
  }
 RDK_SYS_CATCH
 {
  RecordSubtreeOperationFailure("Build",GetFullName()+std::string(": ")+GET_SYSTEM_EXCEPTION_DATA);
  std::string full_name;
  GetFullName(full_name);
  Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, full_name+std::string(" throw system exception: ")+GET_SYSTEM_EXCEPTION_DATA);
  Ready = false;
//  RDK_THROW(UExceptionWrapperSEH(GET_SYSTEM_EXCEPTION_DATA));
 }
 // Lifecycle bools are interface artifacts. Ready and the operation ledger
 // retain the failure; callers must not use this return as an error channel.
 return true;
}

// Метод сброса компонента.
bool UContainer::Reset(void)
{
 RDK_SYS_TRY
 {
  try
  {
   LogDebugSysMessage(RDK_SYS_DEBUG_RESET, RDK_SYS_MESSAGE_ENTER);
   Build();
   SharesInit(); // шары остаются не инициализированных. возможно причина в статических дочерних компонентах в них
   // шары остаются не инициализированных. возможно причина в статических дочерних компонентах в них

   // Init(); // Заглушка
   BeforeReset();

   if(!IsInit())
   {
	LogDebugSysMessage(RDK_SYS_DEBUG_RESET, RDK_SYS_MESSAGE_EXIT_ININIT_FAIL);
	return true; // TODO //false;
   }

   // Use cached active components for optimized Reset() loop
   // Reset static components first if needed, then active components
   for(int i=0;i<NumComponents;i++)
   {
	if(PComponents[i]->GetStaticFlag())
	 PComponents[i]->Reset();
   }
   
   // Reset active (non-static) components using cache
   if(!ActiveComponentsCacheValid)
   {
	UpdateActiveComponentsCache();
   }
   
   size_t active_size = ActiveComponents.size();
   for(size_t idx = 0; idx < active_size; idx++)
   {
	ActiveComponents[idx]->Reset();
   }

   AReset();


   MemoryUsageDiff=0;
   MaxMemoryBlockDiff=0;

   CalcCounter=0;
   SkipComponentCalculation=false;
   ComponentReCalculation=false;
   LastCalcTime=0;
   InterstepsInterval=0;
   StepDuration=0;
   AfterReset();
   LogDebugSysMessage(RDK_SYS_DEBUG_RESET, RDK_SYS_MESSAGE_EXIT_OK);
  }
  catch(UException &exception)
  {
   RecordSubtreeOperationFailure("Reset",GetFullName()+std::string(": ")+exception.what());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throws exception: ")+exception.what());
//   throw;
  }
  catch(std::exception &exception)
  {
   RecordSubtreeOperationFailure("Reset",GetFullName()+std::string(": ")+exception.what());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throws exception: ")+exception.what());
 //  RDK_THROW(UExceptionWrapperStd(exception));
  }
  #ifdef __BORLANDC__
  catch(System::Sysutils::Exception &exception)
  {
   RecordSubtreeOperationFailure("Reset",GetFullName()+std::string(": ")+AnsiString(exception.Message).c_str());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throws exception: ")+AnsiString(exception.Message).c_str());
//   RDK_THROW(UExceptionWrapperBcb(GET_BCB_SYSTEM_EXCEPTION_DATA));
  }
  #endif
  #ifdef BOOST_VERSION
  catch(boost::exception &exception)
  {
   RecordSubtreeOperationFailure("Reset",GetFullName()+std::string(": ")+exception.what());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throws exception: ")+exception.what());
//   RDK_THROW(UExceptionWrapperBoost(exception.what()));
  }
  #endif
  #ifdef CV_VERSION
  catch(cv::exception &exception)
  {
   RecordSubtreeOperationFailure("Reset",GetFullName()+std::string(": ")+exception.what());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throws exception: ")+exception.what());
//   RDK_THROW(UExceptionWrapperOpenCv(exception.what()));
  }
  #endif
 }
 RDK_SYS_CATCH
 {
  RecordSubtreeOperationFailure("Reset",GetFullName()+std::string(": ")+GET_SYSTEM_EXCEPTION_DATA);
  Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw system exception: ")+GET_SYSTEM_EXCEPTION_DATA);
//  RDK_THROW(UExceptionWrapperSEH(GET_SYSTEM_EXCEPTION_DATA));
 }
 return true;
}

// Выполняет расчет компонента компонента
bool UContainer::Calculate(void)
{
 if(!Activity)
  return true;
 RDK_SYS_TRY
 {
  try
  {
   // Оптимизация: убрали избыточный вызов Init() - проверка InitFlag выполняется ниже

   #ifdef RDK_ENABLE_CALC_LOGGING
   if(!Owner)
   {
	LogDebugSysMessage(RDK_SYS_DEBUG_CALC, RDK_SYS_MESSAGE_NEW_CALC_ITERATION);
   }

   LogDebugSysMessage(RDK_SYS_DEBUG_CALC, RDK_SYS_MESSAGE_ENTER);
   #endif
   // Inline check for InitFlag (hot path optimization)
   if(!InitFlag)
   {
	#ifdef RDK_ENABLE_CALC_LOGGING
	LogDebugSysMessage(RDK_SYS_DEBUG_CALC, RDK_SYS_MESSAGE_EXIT_ININIT_FAIL);
	#endif
	// Keep the native skip: no implicit Build/Init or child calculation.
	// Lifecycle bool is not an error channel; observe InitFlag/diagnostics.
	return true;
   }

   // Оптимизация: кэшируем GetCurrentStartupTime() для уменьшения системных вызовов
   unsigned long long start_time = GetCurrentStartupTime();
   unsigned long long tempstepduration=StartCalcTime=start_time;
   InterstepsInterval=(LastCalcTime>0)?CalcDiffTime(tempstepduration,LastCalcTime):0;
   LastCalcTime=tempstepduration;

   // Only call Build() if not ready - avoid redundant calls in hot path
   if(!IsReady())
   {
	Build();
   }

//   unsigned long long largest_free_block_before(0);
//   unsigned long long largest_free_block_before(0);

   BeforeCalculate();

   // Use cached active components for optimized loop
   if(!ActiveComponentsCacheValid)
   {
    UpdateActiveComponentsCache();
   }
   
   // Cache time check flags to avoid repeated property access
   #ifdef RDK_ENABLE_CALC_TIME_CHECKS
   bool check_max_duration = (MaxCalculationDuration >= 0);
   bool check_duration_threshold = (CalculationDurationThreshold >= 0);
   #endif
   
   size_t active_size = ActiveComponents.size();
   size_t active_idx = 0;
   
   while((active_idx < active_size) && !SkipComponentCalculation)
   {
	UEPtr<UContainer> comp = ActiveComponents[active_idx];
	comp->Calculate();
	if(ComponentReCalculation)
	{
	 ComponentReCalculation=false;
	 #ifdef RDK_ENABLE_CALC_LOGGING
	 std::string temp;
	 LogMessage(RDK_EX_DEBUG, string("Components recaltulation after ")+comp->GetFullName(temp));
	 #endif
	 // Invalidate cache and rebuild
	 ActiveComponentsCacheValid = false;
	 UpdateActiveComponentsCache();
	 active_size = ActiveComponents.size();
	 active_idx = 0;
	}
	else
	{
	 #ifdef RDK_ENABLE_CALC_TIME_CHECKS
	 if(check_max_duration)
	 {
	  // Используем актуальное время для проверки длительности
	  unsigned long long current_time = GetCurrentStartupTime();
	  unsigned long long calc_duration=CalcDiffTime(current_time,StartCalcTime);
	  if(calc_duration > ULongTime(MaxCalculationDuration))
	 {
	   ForceSkipComponentCalculation();
	   #ifdef RDK_ENABLE_CALC_LOGGING
	   std::string temp;
       LogMessage(RDK_EX_WARNING, string("CalcTime[")+sntoa(calc_duration)+std::string("]>MaxCalculationDuration[")+sntoa(MaxCalculationDuration.GetData())+("] after ")+comp->GetFullName(temp));
	   #endif
	  }
	 }
	 #endif
	 ++active_idx;
	}
   }

   SkipComponentCalculation=false;
   ComponentReCalculation=false;

   // Оптимизация: кэшируем флаг логирования для избежания повторных проверок
   bool should_log_properties = (Logger && Logger->GetDebugMode() && 
								 (Logger->GetDebugSysEventsMask() & (RDK_SYS_DEBUG_PROPERTIES & DebugSysEventsMask)));
   if(should_log_properties)
	LogPropertiesBeforeCalc();

   #ifdef RDK_ENABLE_CALC_TIME_CHECKS
   // Используем актуальное время для начала измерения ACalculate
   unsigned long long acalc_start_time=GetCurrentStartupTime();
   bool check_acalc_duration = check_max_duration;
   #endif
   
   // Оптимизация: кэшируем проверки TimeStep для избежания повторных вычислений
   if(!Owner)
   {
	ACalculate();
   }
   else
   {
	// Обновляем OwnerTimeStep если нужно
	if(OwnerTimeStep == 0 || OwnerTimeStep != GetOwner()->TimeStep)
	{
	 OwnerTimeStep = GetOwner()->TimeStep;
	 // Инвалидируем кэш при изменении OwnerTimeStep
	 CachedTimeStepEqual = false;
	 CachedTimeStepLess = false;
	 CachedTimeStepGreater = false;
	}
	
	// Вычисляем сравнения TimeStep лениво
	if(!CachedTimeStepEqual && !CachedTimeStepLess && !CachedTimeStepGreater)
	{
	 if(TimeStep == OwnerTimeStep)
	  CachedTimeStepEqual = true;
	 else if(TimeStep < OwnerTimeStep)
	  CachedTimeStepLess = true;
	 else
	  CachedTimeStepGreater = true;
	}
	
	if(CachedTimeStepEqual)
	{
	 ACalculate();
	}
	else if(CachedTimeStepLess)
	{
	 --CalcCounter;
	 if(CalcCounter <= 0)
	 {
	  CalcCounter=OwnerTimeStep/TimeStep;
	  ACalculate();
	 }
	}
	else if(CachedTimeStepGreater)
	{
	 for(int calc_iter=int(TimeStep/OwnerTimeStep);calc_iter>=0;--calc_iter)
	  ACalculate();
	}
   }
   #ifdef RDK_ENABLE_CALC_TIME_CHECKS
   if(check_acalc_duration)
   {
	unsigned long long calc_duration=CalcDiffTime(GetCurrentStartupTime(),acalc_start_time);
	if(calc_duration > ULongTime(MaxCalculationDuration))
	{
	 if(Owner)
	 {
	  GetOwner()->ForceSkipComponentCalculation();
	 }
     LogMessage(RDK_EX_WARNING, string("ACalculate CalcTime[")+sntoa(calc_duration)+std::string("]>MaxCalculationDuration[")+sntoa(MaxCalculationDuration.GetData())+"]");
	}
   }
   #endif

   // Используем тот же кэшированный флаг для логирования после расчета
   if(should_log_properties)
	LogPropertiesAfterCalc();

   // Оптимизация: вызываем UpdateMainOwner() только если MainOwner установлен
   if(MainOwner)
	UpdateMainOwner();
   InterstepsInterval-=StepDuration;

   // Используем актуальное время для финального расчета StepDuration
   unsigned long long end_time = GetCurrentStartupTime();
   StepDuration=CalcDiffTime(end_time,tempstepduration);

   #ifdef RDK_ENABLE_CALC_TIME_CHECKS
   if(check_duration_threshold && (StepDuration > ULongTime(CalculationDurationThreshold)))
   {
    LogMessageEx(RDK_EX_WARNING, string("Performance warning: StepDuration>")+RDK::sntoa(CalculationDurationThreshold.GetData())+" ms");
   }
   #endif

   // Инициализирует контроллеры
   // Optimized loop using iterators instead of indices
   if(!Controllers.empty())
   {
	for(auto it = Controllers.begin(); it != Controllers.end(); ++it)
	{
	 (*it)->Update();
	}
   }
   AfterCalculate();
   #ifdef RDK_ENABLE_CALC_LOGGING
   LogDebugSysMessage(RDK_SYS_DEBUG_CALC, RDK_SYS_MESSAGE_EXIT_OK);
   #endif
  }
  catch(UException &exception)
  {
   RecordSubtreeOperationFailure("Calculate",GetFullName()+std::string(": ")+exception.what());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw exception: ")+exception.what());
//   throw;
  }
  catch(std::exception &exception)
  {
   RecordSubtreeOperationFailure("Calculate",GetFullName()+std::string(": ")+exception.what());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw exception: ")+exception.what());
//   RDK_THROW(UExceptionWrapperStd(exception));
  }
  #ifdef __BORLANDC__
  catch(System::Sysutils::Exception &exception)
  {
   RecordSubtreeOperationFailure("Calculate",GetFullName()+std::string(": ")+AnsiString(exception.Message).c_str());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw exception: ")+AnsiString(exception.Message).c_str());
//   RDK_THROW(UExceptionWrapperBcb(GET_BCB_SYSTEM_EXCEPTION_DATA));
  }
  #endif
  #ifdef BOOST_VERSION
  catch(boost::exception &exception)
  {
   RecordSubtreeOperationFailure("Calculate",GetFullName()+std::string(": ")+exception.what());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw exception: ")+exception.what());
//   RDK_THROW(UExceptionWrapperBoost(exception.what()));
  }
  #endif
  #ifdef CV_VERSION
  catch(cv::exception &exception)
  {
   RecordSubtreeOperationFailure("Calculate",GetFullName()+std::string(": ")+exception.what());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw exception: ")+exception.what());
//   RDK_THROW(UExceptionWrapperOpenCv(exception.what()));
  }
  #endif
 }
 RDK_SYS_CATCH
 {
  RecordSubtreeOperationFailure("Calculate",GetFullName()+std::string(": ")+GET_SYSTEM_EXCEPTION_DATA);
  Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw system exception: ")+GET_SYSTEM_EXCEPTION_DATA);
//  RDK_THROW(UExceptionWrapperSEH(GET_SYSTEM_EXCEPTION_DATA));
 }

 return true;
}


// Инициализирует компонент компонента компонента компонента
void UContainer::Init(void)
{
 if(!Activity)
  return;

 RDK_SYS_TRY
 {
  try
  {
   if(IsInit())
	return;

   AdvanceLifecycleObservation();
   for(int i=0;i<NumComponents;i++)
	PComponents[i]->Init();

   AInit();
   InitFlag=true;
   Reset();
  }
  catch(UException &exception)
  {
   RecordSubtreeOperationFailure("Init",GetFullName()+std::string(": ")+exception.what());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw exception: ")+exception.what());
//   throw;
  }
  catch(std::exception &exception)
  {
   RecordSubtreeOperationFailure("Init",GetFullName()+std::string(": ")+exception.what());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw exception: ")+exception.what());
//   RDK_THROW(UExceptionWrapperStd(exception));
  }
  #ifdef __BORLANDC__
  catch(System::Sysutils::Exception &exception)
  {
   RecordSubtreeOperationFailure("Init",GetFullName()+std::string(": ")+AnsiString(exception.Message).c_str());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw exception: ")+AnsiString(exception.Message).c_str());
//   RDK_THROW(UExceptionWrapperBcb(GET_BCB_SYSTEM_EXCEPTION_DATA));
  }
  #endif
  #ifdef BOOST_VERSION
  catch(boost::exception &exception)
  {
   RecordSubtreeOperationFailure("Init",GetFullName()+std::string(": ")+exception.what());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw exception: ")+exception.what());
//   RDK_THROW(UExceptionWrapperBoost(exception.what()));
  }
  #endif
  #ifdef CV_VERSION
  catch(cv::exception &exception)
  {
   RecordSubtreeOperationFailure("Init",GetFullName()+std::string(": ")+exception.what());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw exception: ")+exception.what());
//   RDK_THROW(UExceptionWrapperOpenCv(exception.what()));
  }
  #endif
 }
 RDK_SYS_CATCH
 {
  RecordSubtreeOperationFailure("Init",GetFullName()+std::string(": ")+GET_SYSTEM_EXCEPTION_DATA);
  Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw system exception: ")+GET_SYSTEM_EXCEPTION_DATA);
//  RDK_THROW(UExceptionWrapperSEH(GET_SYSTEM_EXCEPTION_DATA));
 }
}

// Деинициализирует компонент компонента компонента компонента
void UContainer::UnInit(void)
{
 if(!IsInit())
  return;

 AdvanceIdentityObservation();
 AdvanceLifecycleObservation();
 RDK_SYS_TRY
 {
  try
  {
   AUnInit();

   for(int i=0;i<NumComponents;i++)
	PComponents[i]->UnInit();
  }
  catch(UException &exception)
  {
   RecordSubtreeOperationFailure("UnInit",GetFullName()+std::string(": ")+exception.what());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw exception: ")+exception.what());
//   throw;
  }
  catch(std::exception &exception)
  {
   RecordSubtreeOperationFailure("UnInit",GetFullName()+std::string(": ")+exception.what());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw exception: ")+exception.what());
//   RDK_THROW(UExceptionWrapperStd(exception));
  }
  #ifdef __BORLANDC__
  catch(System::Sysutils::Exception &exception)
  {
   RecordSubtreeOperationFailure("UnInit",GetFullName()+std::string(": ")+AnsiString(exception.Message).c_str());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw exception: ")+AnsiString(exception.Message).c_str());
//   RDK_THROW(UExceptionWrapperBcb(GET_BCB_SYSTEM_EXCEPTION_DATA));
  }
  #endif
  #ifdef BOOST_VERSION
  catch(boost::exception &exception)
  {
   RecordSubtreeOperationFailure("UnInit",GetFullName()+std::string(": ")+exception.what());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw exception: ")+exception.what());
//   RDK_THROW(UExceptionWrapperBoost(exception.what()));
  }
  #endif
  #ifdef CV_VERSION
  catch(cv::exception &exception)
  {
   RecordSubtreeOperationFailure("UnInit",GetFullName()+std::string(": ")+exception.what());
   Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw exception: ")+exception.what());
//   RDK_THROW(UExceptionWrapperOpenCv(exception.what()));
  }
  #endif
 }
 RDK_SYS_CATCH
 {
  RecordSubtreeOperationFailure("UnInit",GetFullName()+std::string(": ")+GET_SYSTEM_EXCEPTION_DATA);
  Logger->LogMessageEx(RDK_EX_ERROR, __FUNCTION__, GetFullName()+std::string(" throw system exception: ")+GET_SYSTEM_EXCEPTION_DATA);
//  RDK_THROW(UExceptionWrapperSEH(GET_SYSTEM_EXCEPTION_DATA));
 }
 InitFlag=false;
}
// Обновляет указатель MainOwner компонента компонента компонента компонента
void UContainer::UpdateMainOwner(void)
{
 if(!MainOwner)
  return;

 return AUpdateMainOwner();
}

// компонент на этом шаге счета
// компонент на этом шаге счета
void UContainer::ForceSkipComponentCalculation(void)
{
 SkipComponentCalculation=true;
}

// компонент на этом шаге счета сначала
// компонент на этом шаге счета сначала
void UContainer::ForceComponentReCalculation(void)
{
 ComponentReCalculation=true;
}

/// и если она превышает MaxCalculationDuration и MaxCalculationDuration>=0
/// то прерывает обсчет остальной цепочки дочерних компонент
/// то прерывает обсчет остальной цепочки дочерних компонент
bool UContainer::CheckDurationAndSkipComponentCalculation(void)
{
 if((MaxCalculationDuration >= 0) && (CalcDiffTime(GetCurrentStartupTime(),StartCalcTime) > ULongTime(MaxCalculationDuration)))
 {
  GetOwner()->ForceSkipComponentCalculation();
  return true;
 }
 return false;
}

// Устанавливает порядок компонента в компоненте таблицы компонента
void UContainer::UpdateComputationOrder(void)
{

}
// --------------------------

// Скрытые методы управления счетом
// --------------------------
// --------------------------
void UContainer::AInit(void)
{
}

void UContainer::AUnInit(void)
{
}
// --------------------------

// Скрытые методы управления таблицей соответсвий компонент
// --------------------------
// Обновляет таблицу соответствий компонент заменяя 'oldname'
// имя компонента на 'newname'
// имя компонента на 'newname'
void UContainer::ModifyLookupComponent(const NameT &oldname,
                                        const NameT &newname)
{
 UId id;

 auto I=CompsLookupTable.find(oldname);
 if(I == CompsLookupTable.end())
  RDK_THROW(EComponentNameNotExist(oldname));

 id=I->second;
 CompsLookupTable.erase(I);
 CompsLookupTable[newname]=id;
}

// для компонента с именем 'name'
// для компонента с именем 'name'
void UContainer::SetLookupComponent(const NameT &name, const UId &id)
{
 CompsLookupTable[name]=id;
 if(LastId<id)
  LastId=id;
}

// компонента с именем 'name'
// компонента с именем 'name'
void UContainer::DelLookupComponent(const NameT &name)
{
 auto I=CompsLookupTable.find(name);

 if(I == CompsLookupTable.end())
  RDK_THROW(EComponentNameNotExist(name));
 CompsLookupTable.erase(I);
}
// --------------------------

// Методы управления контроллерами интерфейса
// Удаление контроллеров лежит на вызывающем модуле
// --------------------------
// Добавляет новый контроллер
// Добавляет новый контроллер
void UContainer::AddController(UEPtr<UController> controller, bool forchilds)
{
 if(CheckController(controller))
  return;

 Controllers.push_back(controller);
 if(forchilds)
 {
  UEPtr<UContainer>* comps=PComponents;
  for(int i=0;i<NumComponents;i++,comps++)
   (*comps)->AddController(controller,forchilds);
 }
}

// Удаляет контроллер из таблицы
void UContainer::DelController(UEPtr<UController> controller, bool forchilds)
{
 vector<UEPtr<UController> >::iterator I=find(Controllers.begin(),Controllers.end(),controller);

 if(I != Controllers.end())
  Controllers.erase(I);

 if(forchilds)
 {
  UEPtr<UContainer>* comps=PComponents;
  for(int i=0;i<NumComponents;i++,comps++)
   (*comps)->DelController(controller,forchilds);
 }
}

// Удаляет для удаления
void UContainer::DelAllControllers(bool forchilds)
{
 Controllers.clear();
 if(forchilds)
 {
  UEPtr<UContainer>* comps=PComponents;
  for(int i=0;i<NumComponents;i++,comps++)
   (*comps)->DelAllControllers(forchilds);
 }
}

// Возвращает указатель контроллеров всех контроллеров
void UContainer::UnLinkAllControllers(bool forchilds)
{
 while(Controllers.begin() != Controllers.end())
  Controllers.front()->UnLink(forchilds);

 if(forchilds)
 {
  UEPtr<UContainer>* comps=PComponents;
  for(int i=0;i<NumComponents;i++,comps++)
   (*comps)->UnLinkAllControllers(forchilds);
 }
}


// Проверяет, существует ли контроллер в таблице
bool UContainer::CheckController(UEPtr<UController> controller) const
{
 if(find(Controllers.begin(),Controllers.end(),controller) != Controllers.end())
  return true;
 return false;
}

// Возвращает число контроллеров
size_t UContainer::GetNumControllers(void) const
{
 return Controllers.size();
}

// Возвращает указатель на индекс
UEPtr<UController> UContainer::GetController(int index)
{
 return Controllers[index];
}
// --------------------------

// Скрытые методы управления локальными указателями
// --------------------------
// Добавляет указатель в таблицу соотвествий
// Должна вызываться в конструкторах классов
// Должна вызываться в конструкторах классов
UId UContainer::AddLookupPointer(const NameT &name, UEPtr<UIPointer> pointer)
{
 UPVariable P(1,pointer);

 if(PointerLookupTable.find(name) != PointerLookupTable.end())
  RDK_THROW(EPointerNameAlreadyExist(name));

 for(PointerMapIteratorT I=PointerLookupTable.begin(),
                      J=PointerLookupTable.end(); I!=J; ++I)
 {
  if(P.Id <= I->second.Id)
   P.Id=I->second.Id+1;
 }

 PointerLookupTable.insert(make_pair(name,P));
 return P.Id;
}

// Удаляет указатель с ID 'id' из таблицы соответствия
void UContainer::DelLookupPointer(const NameT &name)
{
 PointerMapIteratorT I=PointerLookupTable.find(name);

 if(I == PointerLookupTable.end())
  RDK_THROW(EPointerNameNotExist(name));

 delete I->second.Pointer;
 PointerLookupTable.erase(I);
}
/*
// Возвращает строку для указателя для компонента RDK, в формате '*'
NameT UContainer::GetPointerLongName(const UIPointer &pointer) const
{

 NameT name=pointer.GetOwnerName();

 int i=name.find("RDK::");
 if(i == NameT::npos)
  i=0;
 else
  i=7;

 int j=name.find_last_of("*");
 if(j == NameT::npos)
  j=name.size()-i;
 else
  j-=i+1;

 return name.substr(i,j);
 return "";
}                        */

// Возвращает строку в таблице указателей, соответствующую указателю компонента
UContainer::PointerMapCIteratorT UContainer::FindLookupPointer(UEPtr<UContainer> source) const
{
 for(PointerMapCIteratorT I=PointerLookupTable.begin(),
                      J=PointerLookupTable.end(); I!=J; ++I)
 {
   if(I->second.Pointer && I->second.Pointer->Find(source)>=0)
    return I;
 }

 return PointerLookupTable.end();
}
// --------------------------

// Скрытые методы управления общими (shared) переменными
// --------------------------
// Метод инициализации общих переменных. Вызывается автоматически при добавлении
// объекта владельцу
// Инициализирует шары
void UContainer::ASharesInit(void)
{
}

// объекта из владельца
// Деинициализирует шары
void UContainer::ASharesUnInit(void)
{
}
// --------------------------

// Скрытые методы управления таблицей компонент
// Updates cache of active (non-static) components for optimized Calculate() loop
void UContainer::UpdateActiveComponentsCache(void)
{
 ActiveComponents.clear();
 ActiveComponents.reserve(NumComponents);
 
 UEPtr<UContainer>* comps = PComponents;
 for(int i = 0; i < NumComponents; i++, comps++)
 {
  if(!(*comps)->GetStaticFlag())
  {
   ActiveComponents.push_back(*comps);
  }
 }
 
 ActiveComponentsCacheValid = true;
}

// Invalidates active components cache (called when component static flag changes)
void UContainer::InvalidateActiveComponentsCache(void)
{
 ActiveComponentsCacheValid = false;
}

// Adds component to active cache (incremental update)
void UContainer::AddToActiveCache(UEPtr<UContainer> comp)
{
 if(!comp || comp->GetStaticFlag())
  return;
 
 // Check if already in cache
 for(size_t i = 0; i < ActiveComponents.size(); i++)
 {
  if(ActiveComponents[i] == comp)
   return;
 }
 
 ActiveComponents.push_back(comp);
}

// Removes component from active cache (incremental update)
void UContainer::RemoveFromActiveCache(UEPtr<UContainer> comp)
{
 if(!comp)
  return;
 
 // Remove from cache if present; erase (not swap-with-last) to preserve calc order.
 for(size_t i = 0; i < ActiveComponents.size(); i++)
 {
  if(ActiveComponents[i] == comp)
  {
   ActiveComponents.erase(ActiveComponents.begin() + static_cast<std::ptrdiff_t>(i));
   return;
  }
 }
}

void UContainer::RebuildComponentsIdIndex(void)
{
 ComponentsIdIndex.clear();
 for(int i = 0; i < NumComponents; ++i)
  ComponentsIdIndex[PComponents[i]->Id] = static_cast<size_t>(i);
}

// Скрытые методы управления таблицей компонент
// --------------------------
// Добавляет компонент 'comp' в таблицу компонент
// Добавляет компонент 'comp' в таблицу компонент
void UContainer::AddComponentTable(UEPtr<UContainer> comp, UEPtr<UIPointer> pointer)
{
 Components.push_back(comp);
 PComponents=&Components[0];
 NumComponents=int(Components.size());
 // Update index map
 ComponentsIdIndex[comp->Id] = NumComponents - 1;

 // Incrementally update active components cache
 if(ActiveComponentsCacheValid && !comp->GetStaticFlag())
 {
  AddToActiveCache(comp);
 }
 else
 {
  // Invalidate cache if not valid or component is static
  ActiveComponentsCacheValid = false;
 }

 if(pointer)
  pointer->Set(comp);
 else
 {
  PointerMapCIteratorT I=FindLookupPointer(comp);
  if(I != PointerLookupTable.end())
  {
   I->second.Pointer->Del(comp);
  }
 }
}

void UContainer::DelComponentTable(UEPtr<UContainer> comp)
{
 int i;

 if(NumComponents)
 {
  // Remove from index map
  ComponentsIdIndex.erase(comp->Id);
  
  // Invalidate cache if removing cached component
  if(CachedComponent == comp)
  {
   CachedComponent = UEPtr<UContainer>(0);
   CachedComponentId = ForbiddenId;
  }
  
  // Incrementally update active components cache
  if(ActiveComponentsCacheValid)
  {
   RemoveFromActiveCache(comp);
  }
  else
  {
   // Cache is invalid, will be rebuilt when needed
   ActiveComponentsCacheValid = false;
  }
  
  if(PComponents[NumComponents-1]==comp)
   {
   Components.resize(NumComponents-1);
   }
  else
   {
   for(i=0;i<NumComponents;i++)
    if(PComponents[i] == comp)
     break;

   if(i>=NumComponents)
    return;

   // Update index map for remaining components
   for(int j=i+1;j<NumComponents;j++)
    ComponentsIdIndex[PComponents[j]->Id] = j-1;
   memmove(PComponents+i,PComponents+i+1,(NumComponents-i-1)*sizeof(UEPtr<UContainer>));
   Components.resize(NumComponents-1);
  }
 }

 NumComponents=int(Components.size());
 if(NumComponents>0)
  PComponents=&Components[0];
 else
  PComponents=0;

 PointerMapCIteratorT I=FindLookupPointer(comp);
 if(I != PointerLookupTable.end())
 {
  I->second.Pointer->Del(comp);
 }
}
// --------------------------

// Скрытые методы управления компонентами
// --------------------------
/// Производит необходимые операции по добавлению статического компонента
/// Производит необходимые операции по добавлению статического компонента
UId UContainer::UpdateStaticComponent(const NameT &classname, UEPtr<UContainer> comp)
{
 comp->SetLogger(GetLogger());
 comp->SetStorage(GetStorage());
 comp->SetEnvironment(GetEnvironment());
 if(GetStorage())
 {
  comp->SetClass(GetStorage()->FindClassId(classname));

  for(int i=0;i<NumComponents;i++)
   if(PComponents[i] == comp)
	return PComponents[i]->GetId();
  return AddComponent(comp);
 }
 return ForbiddenId;
}

// Метод предполагает, что компонент принадлежит объекту
// Метод предполагает, что компонент принадлежит объекту
void UContainer::BeforeDelComponent(UEPtr<UContainer> comp, bool canfree)
{
 ABeforeDelComponent(comp,canfree);
}

void UContainer::AfterDelComponent(UEPtr<UContainer> comp, bool canfree)
{
 AAfterDelComponent(comp,canfree);
}

void UContainer::DelComponent(UEPtr<UContainer> comp, bool canfree)
{
 // Revoke authority before deletion hooks can expose a detached/reused object.
 comp->AdvanceIdentityObservation();
 BeforeDelComponent(comp,canfree);
 SharesUnInit();
 ADelComponent(comp);

 comp->SetEnvironment(0);

 //if(comp->GetMainOwner() == MainOwner)
 comp->SetMainOwner(0);

 // Удаляем компонент из таблицы соответствий владельца
 // Удаляет компонент из таблицы соответствия компонентов
 DelLookupComponent(comp->Name);

 // Удаляет из таблицы компонентов
 DelComponentTable(comp);

 comp->SetOwner(0);

 AfterDelComponent(comp,canfree);

 if(canfree)
  comp->Free();

 if(!NumComponents)
  LastId=0;
 comp->SetLogger(0);
}


// при добавлении дочернего компонента в этот объект
// Метод будет вызван только если comp был
// успешно добавлен в список компонент
// успешно добавлен в список компонент
void UContainer::ABeforeAddComponent(UEPtr<UContainer> comp, UEPtr<UIPointer> pointer)
{

}

void UContainer::AAfterAddComponent(UEPtr<UContainer> comp, UEPtr<UIPointer> pointer)
{

}

bool UContainer::AAddComponent(UEPtr<UContainer> comp, UEPtr<UIPointer> pointer)
{
 return true;
}

// при удалении дочернего компонента из этого объекта
// Метод будет вызван только если comp
// существует в списке компонент
// существует в списке компонент
void UContainer::ABeforeDelComponent(UEPtr<UContainer> comp, bool canfree)
{

}

void UContainer::AAfterDelComponent(UEPtr<UContainer> comp, bool canfree)
{

}

bool UContainer::ADelComponent(UEPtr<UContainer> comp)
{
 return true;
}
// --------------------------

// Скрытые методы управления счетом
// --------------------------
// Обновляет состояние MainOwner после расчета этого объекта
// Обновляет указатель MainOwner компонента компонента компонента компонента
void UContainer::AUpdateMainOwner(void)
{
}
// --------------------------

/* Классы исключений */
// class EIContainer

// --------------------------
// Конструкторы и деструкторы
// --------------------------
// --------------------------
UContainer::EIContainer::EIContainer(void)
{
}

UContainer::EIContainer::EIContainer(const UContainer *cont)
{
 if(!cont)
  return;

 // Копирует имя компонента в таблицу соответствия компонентов
 Name=cont->GetName();

 // Копирует идентификатор компонента в таблицу соответствия компонентов
 Id=cont->GetId();

 // Устанавливает для родительского компонента в таблицу соответствия компонентов
 if(cont->GetOwner())
 {
  cont->GetOwner()->GetFullName(OwnerName);

  // Устанавливает идентификатор родительского компонента в таблицу соответствия компонентов
  OwnerId=cont->GetOwner()->GetFullId();
 }

 if(cont->GetMainOwner())
 {
  // Устанавливает для главного владельца компонента в таблицу соответствия компонентов
  cont->GetMainOwner()->GetFullName(MainOwnerName);

  // Устанавливает идентификатор главного владельца компонента в таблицу соответствия компонентов
  MainOwnerId=cont->GetMainOwner()->GetFullId();
 }
}


UContainer::EIContainer::EIContainer(const EIContainer &copy)
{
 // Копирует имя компонента в таблицу соответствия компонентов
 Name=copy.Name;

 // Копирует идентификатор компонента в таблицу соответствия компонентов
 Id=copy.Id;

 // Устанавливает для родительского компонента в таблицу соответствия компонентов
 OwnerName=copy.OwnerName;

 // Устанавливает идентификатор родительского компонента в таблицу соответствия компонентов
 OwnerId=copy.OwnerId;

 // Устанавливает для главного владельца компонента в таблицу соответствия компонентов
 MainOwnerName=copy.MainOwnerName;

 // Устанавливает идентификатор главного владельца компонента в таблицу соответствия компонентов
 MainOwnerId=copy.MainOwnerId;
}

UContainer::EIContainer::~EIContainer(void)
{

}
// --------------------------


// Методы формирования лога
// --------------------------
// Формирует строку лога об исключении
// Создает строку сообщения для ошибки
std::string UContainer::EIContainer::CreateLogMessage(void) const
{
 string result;

 if(OwnerName.size()>0)
 {
  // Устанавливает для компонента в таблицу соответствия компонентов
  result+=" Component=";
  result+=OwnerName;
  result+=".";
  result+=Name;
 }
 else
 if(Name.size()>0)
 {
  // Копирует имя компонента в таблицу соответствия компонентов
  result+=" Component=";
  result+=Name;
 }
/*
 if(MainOwnerName != OwnerName && MainOwnerName.size()>0)
 {
  // Устанавливает для главного владельца компонента в таблицу соответствия компонентов
  result+=" MainOwnerName=";
  result+=MainOwnerName;
 }
  */
  //  result+=" MainOwnerId=";
//  result+=iexception->MainOwnerId;
//  result+=iexception->MainOwnerId;


 return result;
}
// --------------------------

//class EICalculateContainer: public EIContainer
// --------------------------
// Конструкторы и деструкторы
// --------------------------
// --------------------------
UContainer::EICalculateContainer::EICalculateContainer(void)
{

}

UContainer::EICalculateContainer::EICalculateContainer(const UContainer *cont, const UContainer *subcont)
: EIContainer(cont)
{
 if(!subcont)
  return;

 // Копирует имя компонента в таблицу соответствия компонентов
 SubName=subcont->GetName();

 // Копирует идентификатор компонента в таблицу соответствия компонентов
 SubId=subcont->GetId();
}

UContainer::EICalculateContainer::EICalculateContainer(const EICalculateContainer &copy)
 :EIContainer(copy)
{
 SubName=copy.Name;
 SubId=copy.SubId;
}

UContainer::EICalculateContainer::~EICalculateContainer(void)
{

}
 // --------------------------

// Методы формирования лога
// --------------------------
// Формирует строку лога об исключении
// Создает строку сообщения для ошибки
std::string UContainer::EICalculateContainer::CreateLogMessage(void) const
{
 string result=UContainer::EIContainer::CreateLogMessage();
 if(SubName.size()>0)
 {
  result+=" SubName=";
  result+=SubName;
 }
 return result;
}
// --------------------------


// Конструкторы и деструкторы
// --------------------------
// --------------------------
UContainer::EComponentSystemException::EComponentSystemException(void)
{

}

UContainer::EComponentSystemException::EComponentSystemException(const UContainer *cont, const UContainer *subcont, const std::string &info)
 : ESystemException(info), EICalculateContainer(cont,subcont)
{
}


UContainer::EComponentSystemException::EComponentSystemException(const EComponentSystemException &copy)
 : ESystemException(copy), EICalculateContainer(copy)
{
}

UContainer::EComponentSystemException::~EComponentSystemException(void) throw()
{

}
// --------------------------

// Методы формирования лога
// --------------------------
// Формирует строку лога об исключении
// Создает строку сообщения для ошибки
std::string UContainer::EComponentSystemException::CreateLogMessage(void) const
{
 return ESystemException::CreateLogMessage()+EICalculateContainer::CreateLogMessage();
}
// --------------------------


/// Формирует форматированную строку для логирования
bool PreparePropertyLogString(const UVariable& variable, unsigned int expected_type, std::string &result)
{
 USerStorageXML xml;
 std::string str_type;
 unsigned int type=variable.GetPropertyType();

 if(!(type & expected_type))
  return false;

 if(type & ptInput)
  str_type="Input ";
 else
 if(type & ptOutput)
  str_type="Output ";
 else
 if(type & ptParameter)
  str_type="Parameter ";
 else
 if(type & ptState)
  str_type="State ";

 if((type & ptInput) && variable.Property->GetName().find("DataInput") != string::npos)
  return false;

 if((type & ptOutput) && variable.Property->GetName().find("DataOutput") != string::npos)
  return false;

 std::string line=str_type+variable.Property->GetName();
 result=line;

 if(type & ptInput && !dynamic_pointer_cast<UIPropertyInput>(variable.Property)->IsConnected())
 {
  result=line+"[<Disconnected>]";
 }
 else
 {
  if(type & ptInput)
  {
   //line+=std::string("[")+variable.Property->GetItemFullName()+std::string(":")+variable.Property->GetItemOutputName()+"]";

  }
  line+=" = ";

  try
  {
   variable.Property->Save(&xml,true);
   std::string str_data=xml.GetNodeText();
   if(str_data.empty())
   {
	xml.Save(str_data);
	line+="\n";
   }
   result=line+str_data;
  }
  catch(UIProperty::EPropertyZeroPtr &)
  {
   result=line+"[<Disconnected>]";
  }
 }
 return true;
}



}

#endif


