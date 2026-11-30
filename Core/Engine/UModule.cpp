/* ***********************************************************
@Copyright Alexsandr V. Bakhshiev, 2002.
E-mail:        alexab@ailab.ru
Url:           http://ailab.ru

This file is part of the project: RDK

File License:       New BSD License
Project License:    New BSD License
See file license.txt for more information
*********************************************************** */


#ifndef UMODULE_CPP
#define UMODULE_CPP

#include "UModule.h"
#include <atomic>
#include <limits>
#include <utility>
#include <mutex>

namespace RDK {

struct UModuleLifecycleObservation::State
{
 std::atomic<std::uint64_t> Revision{0};
 std::atomic<bool> Alive{true},Overflowed{false};
 std::atomic<std::uint64_t> IdentityRevision{0};
 std::atomic<bool> IdentityOverflowed{false};
 std::atomic<std::uint64_t> FailureSequence{0};
 std::atomic<bool> FailureOverflowed{false};
 mutable std::mutex FailureMutex;
 std::string FailureOperation,FailureReason;
};
UModuleLifecycleObservation::UModuleLifecycleObservation(std::shared_ptr<State> state,std::uint64_t revision)
 : ObservedState(std::move(state)),Revision(revision) {}
bool UModuleLifecycleObservation::IsAlive() const
{ return ObservedState && ObservedState->Alive.load(std::memory_order_acquire); }
bool UModuleLifecycleObservation::IsCurrent() const
{
 return IsAlive() && !ObservedState->Overflowed.load(std::memory_order_acquire) &&
  ObservedState->Revision.load(std::memory_order_acquire)==Revision;
}
UModuleLifecycleObservation UModule::ObserveLifecycle() const
{ return {LifecycleState,LifecycleState->Revision.load(std::memory_order_acquire)}; }
void UModule::AdvanceLifecycleObservation()
{
 auto revision=LifecycleState->Revision.load(std::memory_order_acquire);
 while(revision!=std::numeric_limits<std::uint64_t>::max())
  if(LifecycleState->Revision.compare_exchange_weak(revision,revision+1,std::memory_order_acq_rel))return;
 LifecycleState->Overflowed.store(true,std::memory_order_release);
}

UModuleIdentityObservation::UModuleIdentityObservation(
 std::shared_ptr<UModuleLifecycleObservation::State> state,std::uint64_t revision)
 : ObservedState(std::move(state)),Revision(revision) {}
bool UModuleIdentityObservation::IsAlive() const
{ return ObservedState && ObservedState->Alive.load(std::memory_order_acquire); }
bool UModuleIdentityObservation::IsCurrent() const
{
 return IsAlive() && !ObservedState->IdentityOverflowed.load(std::memory_order_acquire) &&
  ObservedState->IdentityRevision.load(std::memory_order_acquire)==Revision;
}
UModuleIdentityObservation UModule::ObserveIdentity() const
{ return {LifecycleState,LifecycleState->IdentityRevision.load(std::memory_order_acquire)}; }
void UModule::AdvanceIdentityObservation()
{
 auto revision=LifecycleState->IdentityRevision.load(std::memory_order_acquire);
 while(revision!=std::numeric_limits<std::uint64_t>::max())
  if(LifecycleState->IdentityRevision.compare_exchange_weak(revision,revision+1,std::memory_order_acq_rel))return;
 LifecycleState->IdentityOverflowed.store(true,std::memory_order_release);
}

std::uint64_t UModule::OperationFailureSequence() const
{return LifecycleState->FailureSequence.load(std::memory_order_acquire);}
bool UModule::HasOperationFailureSince(std::uint64_t sequence) const
{
 return LifecycleState->FailureOverflowed.load(std::memory_order_acquire) ||
  LifecycleState->FailureSequence.load(std::memory_order_acquire)!=sequence;
}
UModuleOperationFailure UModule::LastOperationFailure() const
{
 std::lock_guard<std::mutex> lock(LifecycleState->FailureMutex);
 return {LifecycleState->FailureSequence.load(std::memory_order_acquire),
  LifecycleState->FailureOverflowed.load(std::memory_order_acquire),
  LifecycleState->FailureOperation,LifecycleState->FailureReason};
}
void UModule::RecordOperationFailure(const std::string& operation,const std::string& reason)
{
 std::lock_guard<std::mutex> lock(LifecycleState->FailureMutex);
 LifecycleState->FailureOperation=operation;LifecycleState->FailureReason=reason;
 const auto sequence=LifecycleState->FailureSequence.load(std::memory_order_relaxed);
 if(sequence==std::numeric_limits<std::uint64_t>::max())
  LifecycleState->FailureOverflowed.store(true,std::memory_order_release);
 else LifecycleState->FailureSequence.store(sequence+1,std::memory_order_release);
}


// --------------------------
// Конструкторы и деструкторы
// --------------------------
UModule::UModule(void)
: Ready(false), InitFlag(false),LifecycleState(std::make_shared<UModuleLifecycleObservation::State>())
{
}

UModule::UModule(const UModule& source):UModule()
{ Ready=source.Ready;InitFlag=source.InitFlag; }
UModule& UModule::operator=(const UModule& source)
{
 if(this!=&source){AdvanceIdentityObservation();AdvanceLifecycleObservation();Ready=source.Ready;InitFlag=source.InitFlag;}
 return *this;
}

UModule::~UModule(void)
{
 LifecycleState->Alive.store(false,std::memory_order_release);
}
// --------------------------

// --------------------------
// Методы доступа к свойствам
// --------------------------
// Флаг готовности объекта к счету
// Moved to header as inline functions
// Флаг готовности объекта к начальной инициализации
// Moved to header as inline functions
// --------------------------

// --------------------------
// Методы управления счетом
// --------------------------
// Восстановление настроек по умолчанию и сброс процесса счета
bool UModule::BeforeDefault(void)
{
 AdvanceIdentityObservation();
 AdvanceLifecycleObservation();
 ABeforeDefault();
 return true;
}

bool UModule::AfterDefault(void)
{
 AAfterDefault();
 Build();
 return true;
}

bool UModule::Default(void)
{
 BeforeDefault();
 Ready=false;
 ADefault();
 AfterDefault();
 return true;
}

// Обеспечивает сборку внутренней структуры объекта
// после настройки параметров
// Автоматически вызывает метод Reset() и выставляет Ready в true
// в случае успешной сборки
bool UModule::BeforeBuild(void)
{
 AdvanceLifecycleObservation();
 ABeforeBuild();
 return true;
}

bool UModule::AfterBuild(void)
{
 AAfterBuild();
 Reset();
 return true;
}

bool UModule::Build(void)
{
 if(IsReady())
  return true;
 BeforeBuild();
 ABuild();
 Ready=true;
 AfterBuild();
 return true;
}

// Сброс процесса счета.
bool UModule::BeforeReset(void)
{
 AdvanceLifecycleObservation();
 ABeforeReset();
 return true;
}

bool UModule::AfterReset(void)
{
 AAfterReset();
 return true;
}

bool UModule::Reset(void)
{
 if(!IsReady())
 {
  Build();
  return true;
 }
 BeforeReset();
 AReset();
 AfterReset();
 return true;
}

// Выполняет расчет этого объекта
bool UModule::BeforeCalculate(void)
{
 ABeforeCalculate();
 return true;
}

bool UModule::AfterCalculate(void)
{
 AAfterCalculate();
 return true;
}

bool UModule::Calculate(void)
{
 if(!IsReady())
  Build();

 BeforeCalculate();
 ACalculate();
 AfterCalculate();
 return true;
}

// Выполняет инициализацию этого объекта
void UModule::BeforeInit(void)
{
 AdvanceLifecycleObservation();
 ABeforeInit();
}

void UModule::AfterInit(void)
{
 AAfterInit();
}

void UModule::Init(void)
{
 if(IsInit())
  return;

 BeforeInit();
 AInit();
 InitFlag=true;
 AfterInit();
}

// Выполняет деинициализацию этого объекта
void UModule::BeforeUnInit(void)
{
 AdvanceIdentityObservation();
 AdvanceLifecycleObservation();
 ABeforeUnInit();
}

void UModule::AfterUnInit(void)
{
 AAfterUnInit();
}

void UModule::UnInit(void)
{
 if(!IsInit())
  return;


 BeforeUnInit();
 AUnInit();
 AfterUnInit();
}
// --------------------------

// --------------------------
// Скрытые методы управления счетом
// --------------------------
// Восстановление настроек по умолчанию и сброс процесса счета
bool UModule::ABeforeDefault(void)
{
 return true;
}

bool UModule::AAfterDefault(void)
{
 return true;
}

bool UModule::ADefault(void)
{
 return true;
}

// Обеспечивает сборку внутренней структуры объекта
// после настройки параметров
// Автоматически вызывает метод Reset() и выставляет Ready в true
// в случае успешной сборки
bool UModule::ABeforeBuild(void)
{
 return true;
}

bool UModule::AAfterBuild(void)
{
 return true;
}

bool UModule::ABuild(void)
{
 return true;
}

// Сброс процесса счета.
bool UModule::ABeforeReset(void)
{
 return true;
}

bool UModule::AAfterReset(void)
{
 return true;
}

bool UModule::AReset(void)
{
 return true;
}

// Выполняет расчет этого объекта
bool UModule::ABeforeCalculate(void)
{
 return true;
}

bool UModule::AAfterCalculate(void)
{
 return true;
}

// Выполняет расчет этого объекта
bool UModule::ACalculate(void)
{
 return true;
}

// Выполняет инициализацию этого объекта
void UModule::ABeforeInit(void)
{

}

void UModule::AAfterInit(void)
{

}

void UModule::AInit(void)
{
}

// Выполняет деинициализацию этого объекта
void UModule::ABeforeUnInit(void)
{

}

void UModule::AAfterUnInit(void)
{

}

void UModule::AUnInit(void)
{
}
// --------------------------

}

#endif

