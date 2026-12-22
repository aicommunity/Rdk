/* ***********************************************************
@Copyright Alexsandr V. Bakhshiev, 2005.
E-mail:        alexab@ailab.ru
Url:           http://ailab.ru

This file is part of the project: RDK

File License:       New BSD License
Project License:    New BSD License
See file license.txt for more information
*********************************************************** */


#ifndef UPROPERTY_H
#define UPROPERTY_H

#include <string>
#include <sstream>
#include <typeinfo>
#include <iterator>
#include <type_traits>
#include "../Serialize/USerStorageXML.h"
#include "../Serialize/USerStorageBinary.h"
#include "../Serialize/UXMLStdSerialize.h"
#include "../Serialize/UBinaryStdSerialize.h"
#include "../Graphics/UGraphicsBinarySerialize.h"
#include "../Graphics/UGraphicsXMLSerialize.h"
#include "../Engine/UBinaryEnvSerialize.h"
#include "../Engine/UXMLEnvSerialize.h"
#include "../Math/MUXMLSerialize.h"
#include "../Math/MUBinarySerialize.h"
#include "UComponent.h"
#include "../System/rdk_system.h"

#ifdef _MSC_VER
#pragma warning(disable:4172)
#endif

namespace RDK {

namespace detail
{
 // Pass both operands by value. GCC 13 with UBSan can otherwise check the
 // property member access against the owner's vptr during construction.
 template<class Owner, class Setter, class Value>
 inline bool InvokePropertySetter(Owner* owner, Setter setter, const Value& value)
 {
  return (owner->*setter)(value);
 }

 // To allow ADL with custom begin/end
 using std::begin;
 using std::end;

 template <typename T>
 auto is_iterable_impl(int)
 -> decltype (
     begin(std::declval<T&>()) != end(std::declval<T&>()), // begin/end and operator !=
     void(), // Handle evil operator ,
     ++std::declval<decltype(begin(std::declval<T&>()))&>(), // operator ++
     void(*begin(std::declval<T&>())), // operator*
     std::true_type{});

 template <typename T>
 std::false_type is_iterable_impl(...);
}

template <typename T>
using is_iterable = decltype(detail::is_iterable_impl<T>(0));

template <typename T, typename = int>
struct has_resize : std::false_type { };

template <typename T>
struct has_resize <T, decltype( (void) std::declval<T>().resize(1), 0)> : std::true_type { };

using namespace std;

#ifdef __BORLANDC__
#pragma warning( disable : 4700)
#endif

// A failed numeric parse must not send a default-constructed value to the setter.
// Non-numeric types retain their existing stream operators.
template<class T>
bool ReadPropertyXml(USerStorageXML &storage, T &value)
{
 if constexpr (std::is_arithmetic_v<T>)
  return ParseXmlNumber(storage.GetNodeText(),value);
 else
 {
  operator >> (storage,value);
  return true;
 }
}

template<class T>
bool ReadPropertyXml(USerStorageXML &storage, std::vector<T> &value)
{
 if constexpr (std::is_arithmetic_v<T>)
 {
  const bool children=storage.GetNodeAttribute("Type")=="std::vector";
  int count=0;
  auto size=storage.GetNodeAttribute("Size");
  if(children && size.empty()) count=storage.GetNumNodes();
  else if(!ParseXmlNumber(size,count)) return false;
  if(children && count!=storage.GetNumNodes()) return false;
  std::vector<T> parsed;
  if(!ReadXmlNumbers(storage,count,parsed)) return false;
  value.swap(parsed);
  return true;
 }
 else
 {
  operator >> (storage,value);
  return true;
 }
}

// Класс - база для свойств
template<typename T>
class UVBaseDataProperty: public UIPropertyOutput
{
protected: // Данные
// Тип входа
int IoType;

protected: // Данные синхронизации
/// Мьютекс этого свойства
UGenericMutex *Mutex;

/// Время обновления свойства (мс)
mutable ULongTime UpdateTime;

public: // Методы
// --------------------------
// Конструкторы и деструкторы
// --------------------------
//Конструктор инициализации.
// Constructor with optional mutex creation
explicit UVBaseDataProperty(T * const pdata, bool needs_mutex = false)
 : IoType(static_cast<unsigned int>(ipSingle) | static_cast<unsigned int>(ipData)), Mutex(needs_mutex ? UCreateMutex() : nullptr), UpdateTime(0)
{
}

virtual ~UVBaseDataProperty(void)
{
 if(Mutex)
 {
  UDestroyMutex(Mutex);
  Mutex=0;
 }
}
// -----------------------------

// -----------------------------
// Функции доступа к данным
// Модифицирует данные
// Возвращает данные из свойства
virtual const T& GetData(void) const=0;

// Устанавливает данные
virtual void SetData(const T& data)=0;

// Возвращает тип данных для свойства свойства
virtual const type_info& GetLanguageType(void) const
{
 return typeid(T);
}

// Сравнивает тип для этого свойства в другом свойстве
virtual bool CompareLanguageType(const UIProperty &dt) const
{
 return GetLanguageType() == dt.GetLanguageType();
}

// Возвращает тип данных для свойства элемента для массива элементов
virtual const type_info& GetElemLanguageType(void) const
{
 return typeid(T);
}

// Сравнивает тип для этого элемента в другом свойстве (для массива элементов)
virtual bool CompareElemLanguageType(const UIProperty &dt) const
{
 return GetElemLanguageType() == dt.GetElemLanguageType();
}

// Метод сохранения значения свойства в поток
virtual bool Save(UEPtr<USerStorage>  storage, bool simplemode=false)
{
/*
 UEPtr<USerStorageBinary> binary=dynamic_pointer_cast<USerStorageBinary>(storage);
 if(binary)
 {
  *binary<<GetData();
  return true;
 }
 */
 UEPtr<USerStorageXML> xml=dynamic_pointer_cast<USerStorageXML>(storage);
 if(xml)
 {
  if(simplemode)
  {
   xml->Create(GetName());
   try
   {
    operator << (*xml,GetData());
   }
   catch(UIProperty::EPropertyZeroPtr &)
   {
   }
   xml->SelectUp();
   return true;
  }
  else
  {
   xml->AddNode(GetName());
   try
   {
    operator << (*xml,GetData());
   }
   catch(UIProperty::EPropertyZeroPtr &)
   {
   }
   xml->SelectUp();
   return true;
  }
 }

 return false;
}

// Method reads property value from stream
virtual bool Load(UEPtr<USerStorage>  storage, bool simplemode=false)
{
 UEPtr<USerStorageXML> xml=dynamic_pointer_cast<USerStorageXML>(storage);
 if(!xml) return false;
 if(simplemode)
 {
  xml->SelectRoot();
  if(xml->GetNodeName()!=GetName()) return false;
 }
 else if(!xml->SelectNode(GetName())) return false;

 T temp{};
 bool loaded=ReadPropertyXml(*xml,temp);
 if(loaded)
 {
  try { SetData(temp); }
  catch(...) { loaded=false; }
 }
 xml->SelectUp();
 return loaded;
}

// Метод возвращает указатель на область памяти, содержащую данные свойства
virtual const void* GetMemoryArea(void)
{
 return &GetData();
}

// Метод чтения значения свойства данных свойства из области памяти
// Читает данные из переданной области памяти для свойства свойства
// Возвращает успешность операции чтения и установки значения для свойства
bool ReadFromMemory(const void *buffer)
{
 if(!buffer)
  return false;

 const T* temp=(const T*)buffer;
 SetData(*temp);
 return true;
}
// --------------------------

// --------------------------
// Функции работы со временем
// --------------------------
// Тип
virtual int GetIoType(void) const
{
 return IoType;
}

virtual ULongTime GetUpdateTime(void) const
{
 if (this->Mutex)
 {
  UGenericMutexSharedLocker locker(this->Mutex);
  return UpdateTime;
 }
 return UpdateTime;
}

virtual void SetUpdateTime(ULongTime value)
{
 if (this->Mutex)
 {
  UGenericMutexExclusiveLocker locker(this->Mutex);
  UpdateTime=value;
  return;
 }
 UpdateTime=value;
}

/// Пометить свойство как обновлённое (вызывать после записи через GetMemoryArea/AccessPropertyData)
virtual void NotifyDataUpdated(void)
{
 SetUpdateTime(GetCurrentStartupTime());
}
// -----------------------------

// -----------------------------
// Функции времени обновления для свойства свойства
// -----------------------------
virtual bool AttachTo(UVBaseDataProperty<T>* prop)
{
 return false;
}

virtual void DetachFrom(void)
{
}
// Скрытые методы управления данными

protected:
// --------------------------
// Функции работы со временем обновления
// --------------------------
/// Обновляет время обновления свойства свойства
void RenewUpdateTime(void)
{
 UpdateTime=GetCurrentStartupTime();
}

/// Возвращает время обновления на ноль
void ResetUpdateTime(void)
{
 UpdateTime=0;
}
// Класс - база для свойств
};


// Данные
template<typename T,class OwnerT>
class UVBaseProperty: public UVBaseDataProperty<T>
{
protected: // Указатель на итератор-хранилище данных об этом свойстве в родительском компоненте
// Указатель на владельца
OwnerT* Owner;

// --------------------------
UComponent::VariableMapCIteratorT Variable;

public: //Конструктор инициализации.
// --------------------------
// Конструкторы и деструкторы
// --------------------------
//Конструктор инициализирует.
explicit UVBaseProperty(OwnerT * const owner) :
  UVBaseDataProperty<T>(0), Owner(owner)
{
 if(Owner)
  Variable=Owner->FindPropertyVariable(this);
}

UVBaseProperty(OwnerT * const owner, T * const pdata) :
  UVBaseDataProperty<T>(pdata), Owner(owner)
{
 if(Owner)
  Variable=Owner->FindPropertyVariable(this);
}
// -----------------------------

// свойстве в родительском компоненте
// Метод установки переменной
// -----------------------------
// Метод устанавливает значение свойства из итератора-хранилища данных на имя
// Устанавливает в соответствующее значение
virtual void SetVariable(UComponent::VariableMapCIteratorT &var)
{
 Variable=var;
}

// Метод возвращает указатель компонента-хранилища данных
virtual UContainer* GetOwner(void) const
{
 return dynamic_cast<UContainer*>(Owner);
}

// Метод возвращает указатель на имя свойства
virtual const std::string& GetName(void) const
{
 return Variable->first;
}

// Метод возвращает тип свойства
virtual unsigned int GetType(void) const
{
 return Variable->second.Type;
}

// Метод возвращает указатель на имя компонента-хранилища данных
virtual std::string GetOwnerName(void) const
{
 return (Owner)?Owner->GetName():std::string("");
}

// Метод возвращает указатель на имя класса-хранилища данных
virtual std::string GetOwnerClassName(void) const
{
 return typeid(Owner).name();
}
// Не содержит данного внутри себя
};

// Метод - дружественный класс
//friend class OwnerT;
template<typename T,class OwnerT>
class UVProperty: public UVBaseProperty<T, OwnerT>
{
//friend class OwnerT;
public: // Данные
typedef const T& (OwnerT::*GetterRT)(void) const;
typedef bool (OwnerT::*SetterRT)(const T&);

protected: // Указатель
// Указатель геттер-указатель
GetterRT GetterR;
SetterRT SetterR;

protected:
// --------------------------
UVBaseDataProperty<T>* ExternalDataSource;

protected:
/*Getter(0), Setter(0), */
bool IsConnectedFlag;

/// Указатель на подключенные выходы
std::vector<UIPropertyOutput*> ConnectedOutputs;

/*Getter(0), Setter(0), */
mutable UVBaseDataProperty<T>* CachedConnectedOutput;

protected: // Local storage (from UPropertyLocal)
// -----------------------------
bool CheckEqualsFlag;

// Привязка внешней ссылки как источника данных
mutable T v;

public: // Указатель
// --------------------------
// Конструкторы и деструкторы
// --------------------------
// Конструктор для свойств без регистрации в компоненте
UVProperty(OwnerT * const owner, SetterRT setmethod , GetterRT getmethod, bool thread_safe = false) :
  UVBaseProperty<T, OwnerT>(owner), GetterR(getmethod), SetterR(setmethod), ExternalDataSource(0),
  IsConnectedFlag(false), CachedConnectedOutput(0), CheckEqualsFlag(true), v()
{
 if (thread_safe && !this->Mutex)
  this->Mutex = UCreateMutex();
}

// Конструктор для свойств с внешними данными
UVProperty(OwnerT * const owner, T * const pdata, SetterRT setmethod=0, bool thread_safe = false) :
  UVBaseProperty<T, OwnerT>(owner, pdata), GetterR(0), SetterR(setmethod), ExternalDataSource(0),
  IsConnectedFlag(false), CachedConnectedOutput(0), CheckEqualsFlag(true), v()
{
 if (thread_safe && !this->Mutex)
  this->Mutex = UCreateMutex();
}

// Конструктор для свойств с регистрацией в компоненте (объединенная функциональность UPropertyLocal)
UVProperty(const string &name, OwnerT * const owner, unsigned int type, SetterRT setmethod=0, bool thread_safe = false) :
  UVBaseProperty<T, OwnerT>(owner), GetterR(0), SetterR(setmethod), ExternalDataSource(0),
  IsConnectedFlag(false), CachedConnectedOutput(0), CheckEqualsFlag(true), v()
{
 if (thread_safe && !this->Mutex)
  this->Mutex = UCreateMutex();
 dynamic_cast<UComponent* const>(owner)->AddLookupProperty(name,type,this,false);
}
// -----------------------------

// -----------------------------
//  
// -----------------------------
///  
virtual UItem* GetItem(int index=0);

/// Возвращает имя для подключенного выхода
virtual std::string GetItemOutputName(int index=0) const;

/// Возвращает имя для подключенного компонента
virtual std::string GetItemName(int index=0) const;

/// Возвращает строку для подключенного компонента
virtual std::string GetItemFullName(int index=0) const;

/// Обновляет время выхода в лог (optimized)
inline void ApplyOutputUpdateTime(void) const
{
 // Lazy update: only update if connected output's time is newer
 if (IsConnectedFlag && !ConnectedOutputs.empty())
 {
  ULongTime outputTime = ConnectedOutputs[0]->GetUpdateTime();
  if (outputTime > this->UpdateTime)
   this->UpdateTime = outputTime;
 }
}

/* ************************************************************************* */
bool IsConnected(void) const
{
 return IsConnectedFlag;
}

/// Возвращает true, если в подключенном выходе есть новые данные
virtual bool IsNewData(void) const
{
 return (!ConnectedOutputs.empty())?this->ConnectedOutputs[0]->GetUpdateTime()>this->UpdateTime:true;
}
//protected:


// -----------------------------
// Функции работы
// --------------------------
inline operator T (void) const
{
 ApplyOutputUpdateTime();
 return this->GetData();
}

const T& operator () (void) const
{
 ApplyOutputUpdateTime();
 return this->GetData();
}

inline T* operator -> (void)
{
 ApplyOutputUpdateTime();
 return const_cast<T*>(&this->GetData());
}

inline const T* operator -> (void) const
{
 ApplyOutputUpdateTime();
 return &this->GetData();
}

inline T& operator * (void)
{
 ApplyOutputUpdateTime();
 return const_cast<T&>(this->GetData());
}

inline const T& operator * (void) const
{
 ApplyOutputUpdateTime();
 return this->GetData();
}

// Оператор присваивания
inline UVProperty<T,OwnerT>& operator = (const T &value)
{
 this->SetData(value);
 return *this;
}
// -----------------------------

// -----------------------------
// Check equals flag methods (from UPropertyLocal)
// -----------------------------
/// Check if value equals check is enabled
bool IsCheckEquals(void) const
{
 return CheckEqualsFlag;
}

/// Set value equals check flag
void SetCheckEquals(bool value)
{
 CheckEqualsFlag=value;
}

/// Enable or disable thread safety for this property
/// If enabled, creates a mutex if it doesn't exist
/// If disabled, destroys the mutex if it exists
void EnableThreadSafety(bool enable)
{
 if (enable)
 {
  if (!this->Mutex)
   this->Mutex = UCreateMutex();
 }
 else
 {
  if (this->Mutex)
  {
   UDestroyMutex(this->Mutex);
   this->Mutex = nullptr;
  }
 }
}

/// Check if thread safety is enabled for this property
bool IsThreadSafe(void) const
{
 return (this->Mutex != nullptr);
}
// -----------------------------

// -----------------------------
// Data access methods (from UPropertyLocal)
// -----------------------------
/// Get data implementation (optimized with fast-path and thread-safety)
inline const T& GetData(void) const
{
 // Fast path for unconnected properties (most common case) - ~99% of calls
#ifndef _MSC_VER
 if (!IsConnectedFlag && !this->ExternalDataSource) [[likely]]
#else
 if (!IsConnectedFlag && !this->ExternalDataSource)
#endif
 {
  // Thread-safe fast path: use shared lock if mutex exists
  if (this->Mutex)
  {
   UGenericMutexSharedLocker locker(this->Mutex);
   return v;
  }
  return v;
 }

#ifndef _MSC_VER
 if (this->ExternalDataSource) [[unlikely]]
#else
 if (this->ExternalDataSource)
#endif
 {
  // External data source: delegate to it (it should handle its own thread safety)
  return this->ExternalDataSource->GetData();
 }

#ifndef _MSC_VER
 if (IsConnectedFlag) [[unlikely]]
#else
 if (IsConnectedFlag)
#endif
 {
  // Connected property: need to update from connected output
  if (this->Mutex)
  {
   // First, check if update is needed with shared lock
   ULongTime outputTime = 0;
   UVBaseDataProperty<T>* cachedOutput = nullptr;
   {
    UGenericMutexSharedLocker locker(this->Mutex);
    // Cache typed pointer on first access
    if (!CachedConnectedOutput && !ConnectedOutputs.empty())
     CachedConnectedOutput = dynamic_cast<UVBaseDataProperty<T>*>(ConnectedOutputs[0]);
    
    cachedOutput = CachedConnectedOutput;
    if (cachedOutput)
    {
     outputTime = cachedOutput->GetUpdateTime();
    }
   }
   
   // If update needed, acquire exclusive lock
   if (cachedOutput && outputTime > this->UpdateTime)
   {
    UGenericMutexExclusiveLocker exclusiveLocker(this->Mutex);
    // Re-check after acquiring exclusive lock (double-check pattern)
    outputTime = cachedOutput->GetUpdateTime();
    //if (outputTime > this->UpdateTime) // ToDo: its disables until direct access using .v used.
    {
     v = cachedOutput->GetData();
     this->UpdateTime = outputTime;
    }
   }
   
   // Return value with shared lock
   {
    UGenericMutexSharedLocker locker(this->Mutex);
    return v;
   }
  }
  else
  {
   // No mutex: original logic
   // Cache typed pointer on first access
   if (!CachedConnectedOutput && !ConnectedOutputs.empty())
    CachedConnectedOutput = dynamic_cast<UVBaseDataProperty<T>*>(ConnectedOutputs[0]);
   
   if (CachedConnectedOutput)
   {
    // Cache data with update time check to avoid unnecessary copies
    ULongTime outputTime = CachedConnectedOutput->GetUpdateTime();
    //if (outputTime > this->UpdateTime) // ToDo: its disables until direct access using .v used.
    {
     v = CachedConnectedOutput->GetData();
     this->UpdateTime = outputTime;
    }
   }
   return v;
  }
 }

 return v;
}

// Устанавливает указатель на данные входа (optimized with early exits and thread-safety)
virtual void SetData(const T &value)
{
 if (this->ExternalDataSource)
 {
  this->ExternalDataSource->SetData(value);
  return;
 }

 if (IsConnectedFlag)
  return;

 // Thread-safe path: use exclusive lock if mutex exists
 if (this->Mutex)
 {
  UGenericMutexExclusiveLocker locker(this->Mutex);
  
  if (CheckEqualsFlag && value == v)
   return;

  if (this->Owner)
  {
   if (this->SetterR && !detail::InvokePropertySetter(this->Owner, this->SetterR, value))
    throw UIProperty::EPropertySetterFail(this->GetOwnerName(),this->GetName());
  }

  v=value;
  this->RenewUpdateTime();
  return;
 }
 
 // No mutex: original logic
 if (CheckEqualsFlag && value == v)
  return;

 if (this->Owner)
 {
  if (this->SetterR && !detail::InvokePropertySetter(this->Owner, this->SetterR, value))
   throw UIProperty::EPropertySetterFail(this->GetOwnerName(),this->GetName());
 }

 v=value;
 this->RenewUpdateTime();
 return;
}

// Устанавливает значение напрямую, минуя сеттер (для использования в сеттерах для предотвращения рекурсии)
public:
void SetDataDirect(const T &value)
{
 if (this->ExternalDataSource)
 {
  this->ExternalDataSource->SetData(value);
  return;
 }

 if (IsConnectedFlag)
  return;

 // Thread-safe path: use exclusive lock if mutex exists
 if (this->Mutex)
 {
  UGenericMutexExclusiveLocker locker(this->Mutex);
  
  if (CheckEqualsFlag && value == v)
   return;

  v=value;
  this->RenewUpdateTime();
  return;
 }
 
 // No mutex: original logic
 if (CheckEqualsFlag && value == v)
  return;

 v=value;
 this->RenewUpdateTime();
 return;
}

public:
// -----------------------------
// Функции работы с подключенными выходами
// -----------------------------
bool AttachTo(UVBaseDataProperty<T>* prop)
{
 // Thread-safe path: use exclusive lock if mutex exists
 if (this->Mutex)
 {
  UGenericMutexExclusiveLocker locker(this->Mutex);
  bool res=UVBaseDataProperty<T>::AttachTo(prop);
  if(res)
  {
   IsConnectedFlag=true;
   // Cache typed pointer for optimization
   CachedConnectedOutput = prop;
  }
  return res;
 }
 
 // No mutex: original logic
 bool res=UVBaseDataProperty<T>::AttachTo(prop);
 if(res)
 {
  IsConnectedFlag=true;
  // Cache typed pointer for optimization
  CachedConnectedOutput = prop;
 }
 return res;
}

void DetachFrom(void)
{
 // Thread-safe path: use exclusive lock if mutex exists
 if (this->Mutex)
 {
  UGenericMutexExclusiveLocker locker(this->Mutex);
  IsConnectedFlag=false;
  CachedConnectedOutput = 0; // Clear cache
  ConnectedOutputs.clear();
  ExternalDataSource = nullptr;
  UVBaseDataProperty<T>::DetachFrom();
  return;
 }
 
 // No mutex: original logic
 IsConnectedFlag=false;
 CachedConnectedOutput = 0; // Clear cache
 ConnectedOutputs.clear();
 ExternalDataSource = nullptr;
 UVBaseDataProperty<T>::DetachFrom();
}

// Метод возвращает число указателей
bool CanInspectDataSources(void) const override { return true; }
bool UsesExternalDataSource(void) const override { return ExternalDataSource != nullptr; }
std::vector<const UIProperty*> GetDataSources(void) const override
{
 // Match GetData's precedence. Do not read data or populate the lazy cache.
 if(ExternalDataSource) return {ExternalDataSource};
 if(!IsConnectedFlag) return {};
 return std::vector<const UIProperty*>(ConnectedOutputs.begin(), ConnectedOutputs.end());
}

int GetNumPointers(void) const
{
 return int(ConnectedOutputs.size());
}

// Устанавливает указатель на указатель выход
bool SetPointer(int index, UIPropertyOutput* property)
{
 IsConnectedFlag=true;
 // Cache typed pointer for optimization
 CachedConnectedOutput = dynamic_cast<UVBaseDataProperty<T>*>(property);
 ConnectedOutputs.assign(1,property);
 this->ResetUpdateTime();
 return true;
}

/// Возвращает указатель на указатель
bool ResetPointer(int index, UIPropertyOutput* property)
{
 if(index==-1 && property==nullptr)
 {
  DetachFrom();
  return true;
 }
 if(!ConnectedOutputs.empty() && ConnectedOutputs[0] == property)
 {
  IsConnectedFlag=false;
  CachedConnectedOutput = 0; // Clear cache
  ConnectedOutputs.clear();
  return true;
 }
 return false;
}
// -----------------------------

/* ************************************************************************* */
};

class UItem;
class UConnector;
class UContainer;

/* ************************************************************************* */


/// Метод чтения значения свойства из подключенного выхода
/// https://stackoverflow.com/questions/60608588/specializing-a-template-for-a-container-of-type-t
template<typename T,class OwnerT, unsigned int type, bool = is_iterable<T>::value>
class UProperty;


template<typename T, typename OwnerT, unsigned int type>
class UProperty<T, OwnerT, type, false>: public UVProperty<T,OwnerT>
{
public:
// --------------------------
// Конструкторы и деструкторы
// --------------------------
//Конструктор инициализирует
UProperty(const string &name, OwnerT * const owner, typename UVProperty<T,OwnerT>::SetterRT setmethod=0, bool thread_safe = false)
    : UVProperty<T,OwnerT>(name, owner, type, setmethod, thread_safe)
{ }

protected:
UProperty(const UProperty<T,OwnerT,type> &v) {}
// -----------------------------

// -----------------------------
// Выход за границы массива C (container) property
// -----------------------------
public:
// Оператор присваивания
UProperty& operator = (const T &value)
{
 this->SetData(value);
 return *this;
}

UProperty& operator = (const UProperty<T,OwnerT, type> &v)
{
 this->SetData(v.GetData());
 return *this;
}

operator T (void) const
{
 return this->GetData();
}

const T& operator () (void) const
{
 return this->GetData();
}
// -----------------------------
};


/* ************************************************************************* */
// Метод - свойство-контейнер на подключенном выходе
/* ************************************************************************* */
template<typename T, typename OwnerT, unsigned int type>
class UProperty<T, OwnerT, type, true>: public UVProperty<T,OwnerT>
{
public: // Если свойство вектор-указатель
typedef typename T::value_type TV;
typedef bool (OwnerT::*VSetterRT)(const TV&);

protected: // Указатель
// Указатель вектор-указатель
VSetterRT VSetterR;

public:
// --------------------------
// Конструкторы и деструкторы
// --------------------------
public:
UProperty(const string &name, OwnerT * const owner, typename UVProperty<T,OwnerT>::SetterRT setmethod=0, bool thread_safe = false)
 : UVProperty<T,OwnerT>(name, owner, type, setmethod, thread_safe), VSetterR(0)
{
 this->IoType = static_cast<unsigned int>(ipRange) | static_cast<unsigned int>(ipData);
}

UProperty(const string &name, OwnerT * const owner, typename UProperty<T,OwnerT,type>::VSetterRT setmethod, bool thread_safe = false)
 : UVProperty<T,OwnerT>(name, owner, type, (typename UVProperty<T,OwnerT>::SetterRT)0, thread_safe), VSetterR(setmethod)
{
 this->IoType = static_cast<unsigned int>(ipRange) | static_cast<unsigned int>(ipData);
}
// -----------------------------

// -----------------------------
// Функции доступа
// -----------------------------
// Функции доступа
virtual const T& GetData(void) const
{
 if(this->ExternalDataSource)
  return this->ExternalDataSource->GetData();

 // Thread-safe path: use shared lock if mutex exists
 if (this->Mutex)
 {
  UGenericMutexSharedLocker locker(this->Mutex);
  
  if(this->IsConnectedFlag)
   UpdateLocalInputData(this->v);

  return this->v;
 }
 
 // No mutex: original logic
 if(this->IsConnectedFlag)
  UpdateLocalInputData(this->v);

 return this->v;
}

virtual void SetData(const T &value)
{
 if(this->ExternalDataSource)
 {
  this->ExternalDataSource->SetData(value);
  return;
 }

 if(this->IsConnectedFlag)
  return;

 // Thread-safe path: use exclusive lock if mutex exists
 if (this->Mutex)
 {
  UGenericMutexExclusiveLocker locker(this->Mutex);
  
  if(this->CheckEqualsFlag && this->v == value)
   return;

  if(this->Owner)
  {
   if(VSetterR)
   {
    typename T::const_iterator I,J;
    I=value.begin(); J=value.end();
    while(I != J)
    {
     if(!detail::InvokePropertySetter(this->Owner, VSetterR, *I))
      throw UIProperty::EPropertySetterFail(this->GetOwnerName(),this->GetName());

     ++I;
    }
   }
   else
   {
    if(this->SetterR && !detail::InvokePropertySetter(this->Owner, this->SetterR, value))
     throw UIProperty::EPropertySetterFail(this->GetOwnerName(),this->GetName());
   }
  }

  this->v=value;
  this->RenewUpdateTime();
  return;
 }
 
 // No mutex: original logic
 if(this->CheckEqualsFlag && this->v == value)
  return;

 if(this->Owner)
 {
  if(VSetterR)
  {
   typename T::const_iterator I,J;
   I=value.begin(); J=value.end();
   while(I != J)
   {
    if(!detail::InvokePropertySetter(this->Owner, VSetterR, *I))
     throw UIProperty::EPropertySetterFail(this->GetOwnerName(),this->GetName());

    ++I;
   }
  }
  else
  {
   if(this->SetterR && !detail::InvokePropertySetter(this->Owner, this->SetterR, value))
    throw UIProperty::EPropertySetterFail(this->GetOwnerName(),this->GetName());
  }
 }

 this->v=value;
 this->RenewUpdateTime();
}
// -----------------------------

// -----------------------------
// Устанавливает указатель на указатель выход
bool SetPointer(int index, UIPropertyOutput* property)
{
 if(index<0)
  return false;

 // Thread-safe path: use exclusive lock if mutex exists
 if (this->Mutex)
 {
  UGenericMutexExclusiveLocker locker(this->Mutex);
  
  if(int(this->ConnectedOutputs.size())<=index)
  {
   size_t new_size=index+1;
   if(has_resize<T>::value)
    this->v.resize(new_size);
   else
    throw std::runtime_error("resize doesn't support");
   this->ConnectedOutputs.resize(new_size,0);
  }
  this->ConnectedOutputs[index]=property;
  this->IsConnectedFlag=true;
  // Cache typed pointer for optimization
  this->CachedConnectedOutput = dynamic_cast<UVBaseDataProperty<T>*>(property);
  return true;
 }
 
 // No mutex: original logic
 if(int(this->ConnectedOutputs.size())<=index)
 {
  size_t new_size=index+1;
  if(has_resize<T>::value)
   this->v.resize(new_size);
  else
   throw std::runtime_error("resize doesn't support");
  this->ConnectedOutputs.resize(new_size,0);
 }
 this->ConnectedOutputs[index]=property;
 this->IsConnectedFlag=true;
 // Cache typed pointer for optimization
 this->CachedConnectedOutput = dynamic_cast<UVBaseDataProperty<T>*>(property);
 return true;
}

/// Возвращает указатель на указатель
bool ResetPointer(int index, UIPropertyOutput* property)
{
 if(index==-1 && property==nullptr)
 {
  this->DetachFrom();
  return true;
 }
 // Thread-safe path: use exclusive lock if mutex exists
 if (this->Mutex)
 {
  UGenericMutexExclusiveLocker locker(this->Mutex);
  
  if(int(this->v.size())>index && index >=0)
  {
   auto it = this->v.begin();
   std::advance(it,index);
   this->v.erase(it);
  }

  if(int(this->ConnectedOutputs.size())>index && index >= 0)
  {
   this->ConnectedOutputs.erase(this->ConnectedOutputs.begin()+index);
   if(this->ConnectedOutputs.empty())
   {
    this->IsConnectedFlag=false;
    this->CachedConnectedOutput = nullptr; // Clear cache
   }
   return true;
  }

  return false;
 }
 
 // No mutex: original logic
 if(int(this->v.size())>index && index >=0)
 {
  auto it = this->v.begin();
  std::advance(it,index);
  this->v.erase(it);
 }

 if(int(this->ConnectedOutputs.size())>index && index >= 0)
 {
  this->ConnectedOutputs.erase(this->ConnectedOutputs.begin()+index);
  if(this->ConnectedOutputs.empty())
  {
   this->IsConnectedFlag=false;
   this->CachedConnectedOutput = nullptr; // Clear cache
  }
  return true;
 }

 return false;
}
// -----------------------------

public: // Ошибка

// Метод для ошибки ошибки C (container) property
struct EPropertyRangeError: public UIProperty::EPropertyError
{
int MinValue, MaxValue, ErrorValue;
public:
EPropertyRangeError(const std::string &owner_name, const std::string &property_name, int min_value, int max_value, int error_value)
 : UIProperty::EPropertyError(owner_name, property_name),
   MinValue(min_value), MaxValue(max_value), ErrorValue(error_value) {}


// Создает строку сообщения для ошибки
virtual std::string CreateLogMessage(void) const
{
 return UIProperty::EPropertyError::CreateLogMessage()+std::string(" MinValue=")+
        sntoa(MinValue)+std::string(" MaxValue=")+sntoa(MaxValue)+
        std::string(" ErrorValue=")+sntoa(ErrorValue);
}
};

public:
// -----------------------------
// Функции доступа
// -----------------------------
// Возвращает значение элемента массива
const typename UProperty<T, OwnerT, type, true>::TV& operator () (size_t i) const
{
 const T& data_ref = this->GetData();
 if(i>=data_ref.size())
  throw EPropertyRangeError(this->GetOwnerName(),this->GetName(),
                               0,int(data_ref.size()),int(i));

 // GetData() returns reference to member 'v', not a temporary
 // For std::vector<bool>, operator[] returns a proxy object, not a direct reference
 // This is safe because the proxy object is valid as long as the vector exists
#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wreturn-local-addr"
#endif
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable:4172)
#endif
 return data_ref[i];
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif
#ifdef _MSC_VER
#pragma warning(pop)
#endif
}

// Устанавливает значение элемента массива
bool operator () (size_t i, const typename UProperty<T, OwnerT, type, true>::TV &value)
{
 if(VSetterR && !detail::InvokePropertySetter(this->Owner, VSetterR, value))
  throw UIProperty::EPropertySetterFail(this->GetOwnerName(),this->GetName());

 if(this->IsConnectedFlag)
  return false;

 // Thread-safe path: use exclusive lock if mutex exists
 if (this->Mutex)
 {
  UGenericMutexExclusiveLocker locker(this->Mutex);
  
  if(i>=this->v.size())
   throw EPropertyRangeError(this->GetOwnerName(),this->GetName(),
                                0,int(this->v.size()),int(i));

  this->v[i]=value;
  this->RenewUpdateTime();

  return true;
 }
 
 // No mutex: original logic
 if(i>=this->v.size())
  throw EPropertyRangeError(this->GetOwnerName(),this->GetName(),
                               0,int(this->v.size()),int(i));

 this->v[i]=value;
 this->RenewUpdateTime();

 return true;
}

operator T (void) const
{
 return this->GetData();
}

const T& operator () (void) const
{
 return this->GetData();
}

T* operator -> (void)
{ return const_cast<T*>(&this->GetData()); }

const T* operator -> (void) const
{ return &this->GetData(); }

T& operator * (void)
{ return const_cast<T&>(this->GetData()); }

const T& operator * (void) const
{ return this->GetData(); }

typename UProperty<T, OwnerT, type, true>::TV& operator [] (size_t i)
{ return const_cast<UProperty<T, OwnerT, type, true>::TV&>((*this)(i)); }

const typename UProperty<T, OwnerT, type, true>::TV& operator [] (size_t i) const
{ return (*this)(i); }

// Оператор присваивания
UProperty& operator = (const T &value)
{
 this->SetData(value);
 return *this;
}

UProperty& operator = (const UProperty &value)
{
 this->SetData(value.GetData());
 return *this;
}

bool empty(void) const
{
 return this->GetData().empty();
}

typename T::const_iterator begin(void) const
{
 return this->GetData().begin();
}

typename T::iterator begin(void)
{
 return const_cast<T&>(this->GetData()).begin();
}

typename T::const_iterator end(void) const
{
 return this->GetData().end();
}

typename T::iterator end(void)
{
 return const_cast<T&>(this->GetData()).end();
}

T& back(void)
{
 return const_cast<T&>(this->GetData()).back();
}

T& front(void)
{
 return const_cast<T&>(this->GetData()).front();
}

const T& back(void) const
{
 return this->GetData().back();
}

const T& front(void) const
{
 return this->GetData().front();
}

void push_back(const TV &value)
{
 // Thread-safe path: use exclusive lock if mutex exists
 if (this->Mutex)
 {
  UGenericMutexExclusiveLocker locker(this->Mutex);
  this->v.push_back(value);
  this->RenewUpdateTime();
  return;
 }
 
 // No mutex: original logic
 const_cast<T&>(this->GetData()).push_back(value);
}

size_t size(void) const
{
 return this->GetData().size();
}

void resize(size_t size, const TV &val)
{
 // Thread-safe path: use exclusive lock if mutex exists
 if (this->Mutex)
 {
  UGenericMutexExclusiveLocker locker(this->Mutex);
  if(has_resize<T>::value)
  {
   this->v.resize(size,val);
   this->RenewUpdateTime();
  }
  else
   throw std::runtime_error("resize doesn't support");
  return;
 }
 
 // No mutex: original logic
 if(has_resize<T>::value)
  this->v.resize(size,val);
 else
  throw std::runtime_error("resize doesn't support");
}

void resize(size_t size)
{
 // Thread-safe path: use exclusive lock if mutex exists
 if (this->Mutex)
 {
  UGenericMutexExclusiveLocker locker(this->Mutex);
  if(has_resize<T>::value)
  {
   this->v.resize(size);
   this->RenewUpdateTime();
  }
  else
   throw std::runtime_error("resize doesn't support");
  return;
 }
 
 // No mutex: original logic
 if(has_resize<T>::value)
  this->v.resize(size);
 else
  throw std::runtime_error("resize doesn't support");
}

void assign(size_t size, const TV &val)
{
 // Thread-safe path: use exclusive lock if mutex exists
 if (this->Mutex)
 {
  UGenericMutexExclusiveLocker locker(this->Mutex);
  if(has_resize<T>::value)
  {
   this->v.assign(size,val);
   this->RenewUpdateTime();
  }
  else
   throw std::runtime_error("resize doesn't support");
  return;
 }
 
 // No mutex: original logic
 if(has_resize<T>::value)
  this->v.assign(size,val);
 else
  throw std::runtime_error("resize doesn't support");
}

// --------------------------
// Функции работы со временем
// --------------------------
// Метод сравнивает тип для этого элемента в другом свойстве (для массива элементов)
virtual bool CompareElemLanguageType(const UIProperty &dt) const
{
 return (this->GetElemLanguageType() == dt.GetElemLanguageType()) || (typeid(TV) == dt.GetElemLanguageType());
}
// --------------------------

protected:
 const T& UpdateLocalInputData(T& data) const
{
 data.resize(this->ConnectedOutputs.size());
 size_t i=0;
 for(auto I=data.begin();I != data.end();I++)
 {
  *I = dynamic_cast<const UVBaseDataProperty<TV>*>(this->ConnectedOutputs[i])->GetData();
  ++i;
 }
 return data;
}
};

template <typename OwnerT, unsigned int type>
class UProperty<std::string, OwnerT, type, true>
    : public UProperty<std::string, OwnerT, type, false>
{
  using base = UProperty<std::string, OwnerT, type, false>;
  using base::base;

public:
 // Оператор присваивания
 UProperty& operator = (const std::string &value)
 {
  this->SetData(value);
  return *this;
 }

 UProperty& operator = (const UProperty &value)
 {
  this->SetData(value.GetData());
  return *this;
 }
};

// Deprecated aliases have been removed. Use UProperty<T, OwnerT, type> directly.
// All property types (Parameters, States, Inputs, Outputs) now use unified UProperty.
// For container properties, use UProperty<std::vector<T>, OwnerT, type>.




#ifdef __BORLANDC__
#pragma warning( default : 4700)
#endif

}

#endif

