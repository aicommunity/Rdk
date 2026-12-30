#ifndef UENGINE_CONTROL_THREAD_CPP
#define UENGINE_CONTROL_THREAD_CPP

#include "UEngineControlThread.h"
#include "UEngineControl.h"
#include "UChannelProfiler.h"
#include "UBroadcasterInterface.h"

#include "../../Deploy/Include/rdk_cpp_initdll.h"
#ifdef WIN32
#include <windows.h>
#endif

namespace RDK {

/// Возвращает версию boost
const char* BoostVersion(void)
{
#ifdef BOOST_VERSION
    static char version[100];
    std::stringstream tempstr;
	tempstr<<BOOST_VERSION;
	#ifdef __BORLANDC__
		strcpy_s(version,99,tempstr.str().c_str());
    #elif __GNUC__
        strncpy(version,tempstr.str().c_str(),99);
        version[99]='\0';
    #else
        strcpy_s(version,tempstr.str().c_str());
    #endif
    return version;
#else
 return "";
#endif
}


// --------------------------
// Конструкторы и деструкторы
// --------------------------
UEngineControlThread::UEngineControlThread(UEngineControl* engine_control, int channel_index)
: EngineIndex(channel_index), EngineControl(engine_control), Terminated(false)
{
 ThreadTimeout=1000;
 CalcState=UCreateEvent(false);

 CalcEnable=UCreateEvent(false);

 CalcStarted=UCreateEvent(false);

 CalculationNotInProgress=UCreateEvent(true);

 CalcWaitOff=UCreateEvent(true);

 RealLastCalculationTime=0.0;
 CalculationTime=0.0;
 ServerTimeStamp=0.0;
 CalculationTimeSource=0;
 CalculateMode=0;
 MinInterstepsInterval=1;
 Thread=boost::thread(boost::bind(&UEngineControlThread::Execute, boost::ref(*this)));
 Profiler=new UChannelProfiler;
 Profiler->SetChannelIndex(channel_index);

 LastFullStepDuration=0;
}

void UEngineControlThread::ReindexStoppedChannel(int index)
{
 EngineIndex=index;
 Profiler->SetChannelIndex(index);
}

UEngineControlThread::~UEngineControlThread(void)
{
 Pause();
 Terminated=true;
 Thread.join();

 UDestroyEvent(CalcWaitOff);
 UDestroyEvent(CalcState);
 UDestroyEvent(CalcEnable);
 UDestroyEvent(CalcStarted);
 UDestroyEvent(CalculationNotInProgress);

 if(Profiler)
 {
  delete Profiler;
  Profiler=0;
 }
}
// --------------------------

// --------------------------
// Управление параметрами
// --------------------------
/// Режим счета
int UEngineControlThread::GetCalculateMode(void) const
{
 return CalculateMode;
}

bool UEngineControlThread::SetCalculateMode(int value)
{
 if(CalculateMode == value)
  return true;

 if(CalculationNotInProgress->wait(1000) == false)
  return false;

 CalculateMode=value;

 return true;
}

/// Минимальный интервал времени между итерациями расчета в режиме 0 и 2, мс
int UEngineControlThread::GetMinInterstepsInterval(void) const
{
 return MinInterstepsInterval;
}

bool UEngineControlThread::SetMinInterstepsInterval(RDK::UTime value)
{
 if(MinInterstepsInterval == value)
  return true;

 if(CalculationNotInProgress->wait(1000) == false)
  return false;

 MinInterstepsInterval=value;
 return true;
}

/// Источник времени для модели
/// 0 - часы
/// 1 - время внешнего видеоисточника
int UEngineControlThread::GetCalculationTimeSource(void) const
{
 return CalculationTimeSource;
}

bool UEngineControlThread::SetCalculationTimeSource(int value)
{
 if(CalculationTimeSource == value)
  return true;

 CalculationTimeSource=value;
 return true;
}
// --------------------------

// --------------------------
// Управление данными
// --------------------------
/// Возвращает время расчета, переданное в модель последний раз
/// в соответствии с режимом CalculationTimeSource
double UEngineControlThread::GetCalculationTime(void) const
{
 return CalculationTime;
}

/// Внешний источник времени
double UEngineControlThread::GetServerTimeStamp(void) const
{
 return ServerTimeStamp;
}

bool UEngineControlThread::SetServerTimeStamp(double value)
{
 ServerTimeStamp=value;
 return true;
}

/// Метка внешнего источника времени когда был произведен последний расчет
double UEngineControlThread::GetLastCalculationServerTimeStamp(void) const
{
 return LastCalculationServerTimeStamp;
}

double UEngineControlThread::GetRealLastCalculationTime(void) const
{
 return RealLastCalculationTime;
}


/// Время, затраченное последней итерацией расчета, мс
int UEngineControlThread::GetLastFullStepDuration(void) const
{
 return LastFullStepDuration;
}

/// Возвращает класс-владелец потока
UEngineControl* UEngineControlThread::GetEngineControl(void)
{
 return EngineControl;
}

/// Экземпляр обработчика данных производительности
UChannelProfiler* UEngineControlThread::GetProfiler(void)
{
 return Profiler;
}
// --------------------------

// --------------------------
// Управление потоком
// --------------------------
void UEngineControlThread::BeforeCalculate(void)
{
 ABeforeCalculate();
}

void UEngineControlThread::ABeforeCalculate(void)
{
}

void UEngineControlThread::AfterCalculate(void)
{
 std::ofstream ofs2;
  std::string s;

 GetEngineControl()->AddMetadata(EngineIndex, GetEngineControl()->GetEngineThread(EngineIndex)->GetLastCalculationServerTimeStamp());
 AAfterCalculate();
 if(GetEnvironmentLock(EngineIndex)->IsCalcFinished())
  // Calculate() publishes CalculationNotInProgress only after this callback.
  // Stop this channel locally. External callers still wait for the real event.
  Pause();
}

void UEngineControlThread::AAfterCalculate(void)
{
}

void UEngineControlThread::Calculate(void)
{
  calculate(false);
}

bool UEngineControlThread::CalculateModelStep()
{
  return calculate(true);
}

bool UEngineControlThread::calculate(bool modelStep)
{
  if(!modelStep && CalculateMode == 2)
  {
   if(CalcEnable->wait(30) == false)
	return false;

   CalcEnable->reset();
  }

  if(CalculationNotInProgress->wait(30) == false)
  {
   return false;
  }
  CalculationNotInProgress->reset();
  // Restore the event on early returns and when a callback throws. On the
  // normal path keep the publication point after the last controller sample.
  struct Completion {
   UGenericEvent *event;
   void signal() {
    event->set();
    event=nullptr;
   }
   ~Completion() { if(event) event->set(); }
  } completion{CalculationNotInProgress};

  // Pause can return between Execute's wake-up and the start of this step.
  // Recheck after publishing the busy state so pause either observes this
  // calculation or cancels it. StepChannel may explicitly step a paused model.
  if(!IsCalcStarted() && boost::this_thread::get_id()==Thread.get_id())
   return false;

  double diff=(RDK::GetVariantLocalTime()-RealLastCalculationTime)*86400*1000.0;
  int wait_diff=(MinInterstepsInterval>1)?MinInterstepsInterval:1;
  if(!modelStep && diff<wait_diff)
  {
   completion.signal();
   Sleep(int(static_cast<int>(wait_diff)-diff));
   return false;
  }
  // Взяли блокировку канала т.к. дальше будет много обращений в ядро
  UELockPtr<UContainer> model=GetModelLock(EngineIndex);
  auto environment = modelStep ? GetEnvironment(EngineIndex) : UEPtr<UEnvironment>();
  if(modelStep && (!model || !environment || environment->IsCalcFinished()))
   return false;

  int use_controllers_mode=EngineControl->GetUseControllersMode();
  if(use_controllers_mode == 1)
   RDK::UIControllerStorage::BeforeCalculate(EngineIndex);
  BeforeCalculate();
  double current_time(0.0);
  if(CalculationTimeSource == 0)
  {
   current_time=GetVariantLocalTime();
  }
  else
  if(CalculationTimeSource == 1)
  {
   current_time=ServerTimeStamp;
  }
  CalculationTime=current_time;
  MModel_SetDoubleSourceTime(EngineIndex,current_time);

  bool advanced = false;
  if(modelStep)
  {
   const auto before = environment->GetTime().GetTime();
   const bool calculated = environment->CalculateModelStep();
   advanced = calculated && environment->GetTime().GetTime() != before;
  }
  else if(CalculateMode == 1)
  {
   MEnv_RTCalculate(EngineIndex);
  }
  else
  if(CalculateMode == 3)
  {
   MEnv_FastCalculate(EngineIndex, 1.0); // TODO: magic constant
  }
  else
  {
   MEnv_Calculate(EngineIndex,0);
  }
  AfterCalculate();
  LastCalculationServerTimeStamp=ServerTimeStamp; // TODO: Возможно тут current_time?
  RealLastCalculationTime=GetVariantLocalTime();
//  ServerLastCalculationTime=current_time;
  if(use_controllers_mode == 1)
   RDK::UIControllerStorage::AfterCalculate(EngineIndex);
  completion.signal();
  Profiler->CalculateCore();
  LastFullStepDuration=int(MModel_GetFullStepDuration(EngineIndex,0));
  return advanced;
}

void UEngineControlThread::Execute(void)
{
 while(!Terminated)
 {
  try
  {
   if(CalcStarted->wait(30) == false)
	continue;

   if(CalcWaitOff->wait(30) == false)
	continue;

   Calculate();
  }
  catch(RDK::UException &ex)
  {
   RDK::Logging::ChannelLog(RDK_SYS_MESSAGE,RDK_EX_FATAL, (std::string("UEngineControlThread::Execute rased exception: ")+ex.what()).c_str());
   Terminated=true;
  }
  catch(std::exception &ex)
  {
   RDK::Logging::ChannelLog(RDK_SYS_MESSAGE,RDK_EX_FATAL, (std::string("UEngineControlThread::Execute rased exception: ")+ex.what()).c_str());
   Terminated=true;
  }
  catch(...)
  {
   RDK::Logging::ChannelLog(RDK_SYS_MESSAGE,RDK_EX_FATAL, "UEngineControlThread::Execute rased unhandled exception");
   Terminated=true;
  }
 }
}

/// Проверяет состояние расчета по id канала
UEngineControlThread::UCalcState UEngineControlThread::CheckCalcState(void) const
{
 if(CalcState->wait(0))
  return csRunning;

 return csStopped;
}

/// Возвращает true когда завершится текущая итерация расчета за заданный timeout
/// Если timeout == -1 То ждет с таймаутом по умолчанию
bool UEngineControlThread::WaitForCalculationComplete(int timeout) const
{
 if(timeout >= 0)
  return CalculationNotInProgress->wait(timeout);
 return CalculationNotInProgress->wait(ThreadTimeout);
}


/// Включает режим ожидания
/// Снимает состояние события CalcWaitOff
/// и ожидает окончание итерации расчета
void UEngineControlThread::WaitSyncSignal(void)
{
 CalcWaitOff->reset();
}

/// Выключает режим ожидания
/// Взводит состояние события CalcWaitOff и отдает управление
void UEngineControlThread::WaitSyncSignalOff(void)
{
 CalcWaitOff->set();
}

/// Возвращает состояния запуска треда
int UEngineControlThread::IsCalcStarted(void) const
{
 if(CalcStarted->wait(0))
  return 1;

 return 0;
}

/// Взводит флаг разрешения расчета
bool UEngineControlThread::EnableCalculation(void)
{
 CalcEnable->set();
 return true;
}

/// Запускает аналитику канала
void UEngineControlThread::Start(void)
{
 if(EngineIndex<0 || EngineIndex>Core_GetNumChannels())
  return;

 CalcStarted->set();
 CalcState->set();
 CalcWaitOff->set();
}

/// Останавливает аналитику канала
void UEngineControlThread::Pause(void)
{
 if(EngineIndex<0 || EngineIndex>Core_GetNumChannels())
  return;

 CalcStarted->reset();
 CalcState->reset();
 LastFullStepDuration=0;
}

/// Сбрасывает аналитику канала
void UEngineControlThread::Reset(void)
{
 if(EngineIndex<0 || EngineIndex>Core_GetNumChannels())
  return;

 MEnv_Reset(EngineIndex,0);
 RealLastCalculationTime=0;
 CalculationTime=0.0;
 ServerTimeStamp=0.0;
 LastFullStepDuration=0;
}

/// Устанавливает приоритет потока
bool UEngineControlThread::SetPriority(int priority_id)
{
#ifdef WIN32
 BOOL res = FALSE;
 HANDLE th = Thread.native_handle();

 switch (priority_id)
	{
	case RDK_THREAD_PRIORITY_REALTIME:
	 res = SetThreadPriority(th, THREAD_PRIORITY_TIME_CRITICAL);
	break;
	case RDK_THREAD_PRIORITY_HIGH:
	 res = SetThreadPriority(th, THREAD_PRIORITY_HIGHEST);
	break;
	case RDK_THREAD_PRIORITY_ABOVE_NORMAL:
	 res = SetThreadPriority(th, THREAD_PRIORITY_ABOVE_NORMAL);
	break;
	case RDK_THREAD_PRIORITY_NORMAL:
	 res = SetThreadPriority(th, THREAD_PRIORITY_NORMAL);
	break;
	case RDK_THREAD_PRIORITY_BELOW_NORMAL:
	 res = SetThreadPriority(th, THREAD_PRIORITY_BELOW_NORMAL);
	break;
	case RDK_THREAD_PRIORITY_IDLE:
	 res = SetThreadPriority(th, THREAD_PRIORITY_LOWEST);
	break;
	default:
	 res = FALSE;
	break;
	}

 return res;
#else
 return false;
#endif
}
// --------------------------


}

#endif
