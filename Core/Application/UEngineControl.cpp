#ifndef UENGINE_CONTROL_CPP
#define UENGINE_CONTROL_CPP

#include "UEngineControl.h"
#include "UEngineStateThread.h"
#include "UEngineControlThread.h"
#include "UChannelProfiler.h"
#include "UBroadcasterInterface.h"
#include "UApplication.h"
#include "../../Deploy/Include/rdk_cpp_initdll.h"
#include "../../Deploy/Include/rdk_logging.h"
#include "../../Core/System/rdk_system.h"

namespace RDK {

// --------------------------
// Конструкторы и деструкторы
// --------------------------
UEngineControl::UEngineControl(void)
{
    ThreadCalcCompleteEvent=0;//UCreateEvent(false);

    EngineStateThread=0;

    UseControllersMode=0;

	UpdateInterval = 100;

    SetGuiUpdateMode(0);

    InitFlag=false;

    LastInterfaceUpdateTime = 0;

    Name="EngineControl";
}

UEngineControl::~UEngineControl(void)
{
 UnInit();
}
// --------------------------

// --------------------------
// Методы управления параметрами
// --------------------------
/// Управление режимом работы
/// 0 - однопоточный (одноканальный) режим
/// 1 - многопоточный режим
int UEngineControl::GetThreadMode(void) const
{
 return ThreadMode;
}

void UEngineControl::SetThreadMode(int mode)
{
 if(ThreadMode == mode)
  return;

 PauseChannel(-1);
 ThreadMode=mode;
}

/// Режим вызова контроллеров
/// 0 - при обновлении интерфейса
/// 1 - индивидуально для каждого канала во время каждого расчета канала
int UEngineControl::GetUseControllersMode(void) const
{
 return UseControllersMode;
}

void UEngineControl::SetUseControllersMode(int value)
{
 if(UseControllersMode == value)
  return;

 PauseChannel(-1);
 UseControllersMode=value;
 return;
}

// Управление режимом расчетов
int UEngineControl::GetCalculateMode(int channel_index) const
{
 if(int(EngineControlThreads.size())>channel_index)
  return EngineControlThreads[channel_index]->GetCalculateMode();
 return 0; // TODO: здесь исключение
}

void UEngineControl::SetCalculateMode(int channel_index,int value)
{
 if(int(EngineControlThreads.size())>channel_index)
  EngineControlThreads[channel_index]->SetCalculateMode(value);
}

/// Режим использования времени для расчета
/// 0 - системное время
/// 1 - время источника данных
int UEngineControl::GetCalculationTimeSource(int channel_index) const
{
 if(channel_index>=int(EngineControlThreads.size()))
  return 0; // TODO: тут исключение
 return EngineControlThreads[channel_index]->GetCalculationTimeSource();
}

bool UEngineControl::SetCalculationTimeSource(int channel_index, int value)
{
 if(channel_index>=int(EngineControlThreads.size()))
  return false; // TODO: тут исключение

 EngineControlThreads[channel_index]->SetCalculationTimeSource(value);
 return true;
}

RDK::UTime UEngineControl::GetMinInterstepsInterval(int channel_index) const
{
 if(channel_index>=int(EngineControlThreads.size()))
  return 0; // TODO: тут исключение
 return EngineControlThreads[channel_index]->GetMinInterstepsInterval();
}

bool UEngineControl::SetMinInterstepsInterval(int channel_index, RDK::UTime value)
{
 if(channel_index>=int(EngineControlThreads.size()))
  return false;
 EngineControlThreads[channel_index]->SetMinInterstepsInterval(value);
 return true;
}

/// Режим обновления отрисовки GUI
/// 0 - В обычном режиме, независимо от работы каналов
/// 1 - Режим ожидания завершения расчета каналов перед отрисовкой GUI
/// (во время отрисовки каналы не ведут расчет, исключая внутренние потоки компонентов)
int UEngineControl::GetGuiUpdateMode(void) const
{
 return GuiUpdateMode;
}

bool UEngineControl::SetGuiUpdateMode(int value)
{
 if(GuiUpdateMode == value)
  return true;

 if(value<0 || value>1)
  return false;

 GuiUpdateMode=value;
 return true;
}
// --------------------------

// --------------------------
// Методы доступа к данным
// --------------------------
/// Возвращает указатель на экземпляр приложения
UEPtr<UApplication> UEngineControl::GetApplication(void)
{
 return Application;
}

bool UEngineControl::SetApplication(UEPtr<UApplication> value)
{
 if(Application == value)
  return true;

 Application=value;
 return true;
}

UEngineControlThread* UEngineControl::GetEngineThread(int i)
{
 if(i<0 || i>= int(EngineControlThreads.size()))
  return 0;

 return EngineControlThreads[i];
}

/// Доступ к треду мониторинга состояния модулей сервера
UEngineStateThread* UEngineControl::GetEngineStateThread(void)
{
 return EngineStateThread;
}

/// Возвращает данные о производительности канала
UChannelProfiler* UEngineControl::GetChannelProfiler(int i)
{
 if(i<0 || i>= int(EngineControlThreads.size()))
  return 0;

 return EngineControlThreads[i]->GetProfiler();
}
// --------------------------

// --------------------------
// Методы управления
// --------------------------
/// Инициализация (выполняется первой)
void UEngineControl::Init(void)
{
 if(IsInit())
  return;

 ThreadCalcCompleteEvent=UCreateEvent(false);

 EngineStateThread=0;

 EngineStateThread=CreateEngineStateThread(this);
 InitFlag=true;
}

/// Деинициализация (выполняется последней)
void UEngineControl::UnInit(void)
{
 if(!IsInit())
  return;

 UDestroyEvent(ThreadCalcCompleteEvent);
 ThreadCalcCompleteEvent=0;

 if(EngineStateThread)
 {
  EngineStateThread->Terminate();
  delete EngineStateThread;
  EngineStateThread=0;
 }
 InitFlag=false;
}

/// Проверка состояния инициализации
bool UEngineControl::IsInit(void) const
{
 return InitFlag;
}

/// Создание нового треда расчета
UEngineControlThread* UEngineControl::CreateEngineThread(UEngineControl* engine_control, int channel_index)
{
 return new UEngineControlThread(engine_control, channel_index);
}

/// Создание нового треда расчета
UEngineStateThread* UEngineControl::CreateEngineStateThread(UEngineControl* engine_control)
{
 return new UEngineStateThread(engine_control);
}

// Управление временной меткой сервера
double UEngineControl::GetServerTimeStamp(int channel_index) const
{
 if(channel_index>=GetNumChannels())
  return 0.0;

 return EngineControlThreads[channel_index]->GetServerTimeStamp();
}

void UEngineControl::SetServerTimeStamp(int channel_index, double stamp)
{
 if(channel_index>=GetNumChannels())
  return;
 EngineControlThreads[channel_index]->SetServerTimeStamp(stamp);
 EngineControlThreads[channel_index]->EnableCalculation();
}

/// Запускает аналитику выбранного канала, или всех, если channel_index == -1
void UEngineControl::StartChannel(int channel_index)
{
 if(channel_index>=GetNumChannels())
  return;

 switch(ThreadMode)
 {
 case 0:
  if(EngineControlThreads[Core_GetSelectedChannelIndex()]->GetCalculateMode() == 1)
   ResetChannel(-1);
//  Timer->Interval=1;
//  Timer->Enabled=true;
//  for(size_t i=0; i<EngineControlThreads.size(); i++)
//   CalculateState[i]=true;
  if(channel_index < 0)
  {
   RLOG(RDK_EX_INFO, RDK_GLOB_MESSAGE, "glob", std::string("Calculation started for all channels (mode: single-threaded)"));
  }
  else
  {
   RLOG(RDK_EX_INFO, RDK_GLOB_MESSAGE, "glob", std::string("Calculation started for channel #") + sntoa(channel_index) + std::string(" (mode: single-threaded)"));
  }
 break;

 case 1:
//  Timer->Interval=30;
//  Timer->Enabled=true;
  if(channel_index<0)
  {
   for(size_t i=0;i<EngineControlThreads.size();i++)
   {
	if(EngineControlThreads[i])
	{
	 EngineControlThreads[i]->Start();
	}
   }
   RLOG(RDK_EX_INFO, RDK_GLOB_MESSAGE, "glob", std::string("Calculation started for all channels (mode: multi-threaded)"));
  }
  else
  {
	if(EngineControlThreads[channel_index])
	{
	 EngineControlThreads[channel_index]->Start();
	}
   RLOG(RDK_EX_INFO, RDK_GLOB_MESSAGE, "glob", std::string("Calculation started for channel #") + sntoa(channel_index) + std::string(" (mode: multi-threaded)"));
  }
 break;
 }

}

/// Останавливает аналитику выбранного канала, или всех, если channel_index == -1
void UEngineControl::PauseChannel(int channel_index)
{
 if(channel_index < -1 || channel_index>=GetNumChannels())
  return;

// if(Timer->Enabled == false)
//  return;

 switch(ThreadMode)
 {
 case 0:
//  Timer->Enabled=false;
//  for(size_t i=0; i<EngineControlThreads.size(); i++)
//   CalculateState[i]=false;
  if(channel_index < 0)
  {
   RLOG(RDK_EX_INFO, RDK_GLOB_MESSAGE, "glob", std::string("Calculation paused for all channels (mode: single-threaded)"));
  }
  else
  {
   RLOG(RDK_EX_INFO, RDK_GLOB_MESSAGE, "glob", std::string("Calculation paused for channel #") + sntoa(channel_index) + std::string(" (mode: single-threaded)"));
  }
 break;

 case 1:
  if(channel_index == -1)
  {
//   Timer->Enabled=false;

   for(size_t i=0;i<EngineControlThreads.size();i++)
   {
	if(EngineControlThreads[i])
	{
	 EngineControlThreads[i]->Pause();
	 if(!EngineControlThreads[i]->WaitForCalculationComplete())
	 {
	  RLOG(RDK_EX_WARNING, RDK_GLOB_MESSAGE, "glob", std::string("UEngineControl::PauseChannel - Calculation complete waiting timed out. Channel: ") + sntoa(i));
	 }
	}
   }
   RLOG(RDK_EX_INFO, RDK_GLOB_MESSAGE, "glob", std::string("Calculation paused for all channels (mode: multi-threaded)"));
  }
  else
  {
	if(!EngineControlThreads[channel_index])
	 return;
	EngineControlThreads[channel_index]->Pause();

	if(!EngineControlThreads[channel_index]->WaitForCalculationComplete())
	{
	 RLOG(RDK_EX_WARNING, RDK_GLOB_MESSAGE, "glob", std::string("UEngineControl::PauseChannel - Calculation complete waiting timed out. Channel: ") + sntoa(channel_index));
	}

   bool all_stopped=true;
   for(size_t i=0;i<EngineControlThreads.size();i++)
   {
	if(EngineControlThreads[i])
	{
	 if(!EngineControlThreads[i]->IsCalcStarted())
	  all_stopped&=true;
	 else
	  all_stopped&=false;
	}
   }

   if(all_stopped)
   {
//	Timer->Enabled=false;
   }
   RLOG(RDK_EX_INFO, RDK_GLOB_MESSAGE, "glob", std::string("Calculation paused for channel #") + sntoa(channel_index) + std::string(" (mode: multi-threaded)"));
  }
 break;
 }

}

/// Сбрасывает аналитику выбранного канала, или всех, если channel_index == -1
void UEngineControl::ResetChannel(int channel_index)
{
 if(channel_index>=GetNumChannels())
  return;

 if(channel_index == -1)
 {
  if(!Model_Check())
  {
   RDK::UIVisualControllerStorage::UpdateInterface();
   return;
  }

  RDK::UIVisualControllerStorage::BeforeReset();
  for(int i=0;i<GetNumChannels();i++)
  {
   RDK::UIControllerStorage::BeforeReset(i);
   EngineControlThreads[i]->Reset();
   RDK::UIControllerStorage::AfterReset(i);
  }
  RDK::UIVisualControllerStorage::AfterReset();
  RDK::UIVisualControllerStorage::UpdateInterface();
  RLOG(RDK_EX_INFO, RDK_GLOB_MESSAGE, "glob", std::string("Calculation reset for all channels"));
 }
 else
 {
  if(!MModel_Check(channel_index))
  {
   RDK::UIVisualControllerStorage::UpdateInterface();
   return;
  }

  RDK::UIVisualControllerStorage::BeforeReset();
  RDK::UIControllerStorage::BeforeReset(channel_index);
  EngineControlThreads[channel_index]->Reset();
  RDK::UIControllerStorage::AfterReset(channel_index);
  RDK::UIVisualControllerStorage::AfterReset();
  RDK::UIVisualControllerStorage::UpdateInterface();
  RLOG(RDK_EX_INFO, RDK_GLOB_MESSAGE, "glob", std::string("Calculation reset for channel #") + sntoa(channel_index));
 }
}

/// Делает шаг расчета выбранного канала, или всех, если channel_index == -1
void UEngineControl::StepChannel(int channel_index)
{
 stepChannels(channel_index, false);
}

UEngineControl::ModelStepResult UEngineControl::StepModelChannels(int channel_index)
{
 return stepChannels(channel_index, true);
}

UEngineControl::ModelStepResult UEngineControl::stepChannels(int channel_index, bool modelStep)
{
 int num_channels=GetNumChannels();
 if(channel_index>=num_channels)
  return ModelStepResult::Unavailable;

 const int first = channel_index < 0 ? 0 : channel_index;
 const int end = channel_index < 0 ? num_channels : channel_index + 1;
 std::vector<int> channels;
 bool reachedTimeLimit = false;
 if(modelStep)
 {
  for(int i=first; i<end; ++i)
  {
   // The state monitor can still report the last stopped snapshot just
   // after StartChannel. Never inject a manual tick into a live worker.
   if(!EngineControlThreads[i] || EngineControlThreads[i]->IsCalcStarted() ||
      CheckCalcState(i) != csStopped || !MCore_IsChannelInit(i) || !MModel_Check(i))
    continue;
   const auto environment = GetEnvironmentLock(i);
   if(!environment)
    continue;
   const double limit = environment->GetMaxCalcTime();
   if(environment->IsCalcFinished() || (limit > 0.0 && environment->GetTime().GetDoubleTime() >= limit))
    reachedTimeLimit = true;
   else
    channels.push_back(i);
  }
  if(channels.empty())
   return reachedTimeLimit ? ModelStepResult::TimeLimitReached : ModelStepResult::Unavailable;
 }

 RDK::UIVisualControllerStorage::BeforeCalculate();
 int use_controllers_mode=UseControllersMode;
 if(use_controllers_mode == 0)
  RDK::UIControllerStorage::BeforeCalculate(channel_index);

 bool advanced = false;
 if(modelStep)
 {
  for(int i : channels)
   if(EngineControlThreads[i]->CalculateModelStep())
    advanced = true;
 }
 else
 {
  for(int i=first; i<end; ++i)
  {
   if(MCore_IsChannelInit(i) && MModel_Check(i))
   {
    EngineControlThreads[i]->EnableCalculation();
    EngineControlThreads[i]->Calculate();
   }
  }
 }

 if(use_controllers_mode == 0)
  RDK::UIControllerStorage::AfterCalculate(channel_index);

 try
 {
  SendMetadata();
 }
 catch(std::exception &ex)
 {
  RLOG(RDK_EX_FATAL, RDK_GLOB_MESSAGE, "glob", std::string("UEngineControl::StepChannel:SendMetadata - ") + ex.what());
  throw;
 }
 catch(...)
 {
  RLOG(RDK_EX_FATAL, RDK_GLOB_MESSAGE, "glob", "UEngineControl::StepChannel:SendMetadata - unhandled exception");
  throw;
 }
 RDK::UIVisualControllerStorage::AfterCalculate();
 RDK::UIVisualControllerStorage::ResetCalculationStepUpdatedFlag();
 if(!modelStep)
  RDK::UIVisualControllerStorage::UpdateInterface();

 try
 {
  if(channel_index <0)
  {
   for(int i=0;i<num_channels;i++)
	EngineControlThreads[i]->GetProfiler()->Calculate();
  }
  else
  {
   EngineControlThreads[channel_index]->GetProfiler()->Calculate();
  }
 }
 catch(std::exception &ex)
 {
  RLOG(RDK_EX_FATAL, RDK_GLOB_MESSAGE, "glob", std::string("UEngineControl::TimerExecute:Calculate profiler stats - ") + ex.what());
 }
 catch(...)
 {
  RLOG(RDK_EX_FATAL, RDK_GLOB_MESSAGE, "glob", "UEngineControl::TimerExecute:Calculate profiler stats - unhandled exception");
  throw;
 }
 if(modelStep)
  RDK::UIVisualControllerStorage::UpdateInterface();
 return advanced ? ModelStepResult::Advanced : ModelStepResult::Unavailable;
}


void UEngineControl::TimerExecute(void)
{
 switch(ThreadMode)
 {
 case 0:
 {
  StepChannel(-1);
 }
 break;

 case 1:
 {
  int num_channels=GetNumChannels();
  if(GuiUpdateMode == 1)
  {
   // Оптимизация: синхронизация потоков только для активных каналов
   for(int i=0;i<num_channels;i++)
   {
    if(EngineControlThreads[i] && EngineControlThreads[i]->IsCalcStarted())
    {
     EngineControlThreads[i]->WaitSyncSignal();
    }
   }

   // Оптимизация: проверка завершения расчета только для активных каналов с ненулевой длительностью шага
   for(int i=0;i<num_channels;i++)
   {
	if(EngineControlThreads[i] && EngineControlThreads[i]->IsCalcStarted())
	{
	 unsigned long long model_full_step_duration=EngineControlThreads[i]->GetLastFullStepDuration();
	 if(model_full_step_duration>0)
	 {
	  if(EngineControlThreads[i]->WaitForCalculationComplete(int(model_full_step_duration)) == false)
	  {
	   RLOG(RDK_EX_DEBUG, RDK_GLOB_MESSAGE, "glob", std::string("Calculation doesn't complete for channel #") + sntoa(i) + std::string(" for =") + sntoa(model_full_step_duration) + " ms");
	  }
	 }
	}
   }
  }

  if(UseControllersMode == 0)
   RDK::UIControllerStorage::AfterCalculate(-1);

  try
  {
   SendMetadata();
  }
  catch(std::exception &ex)
  {
   RLOG(RDK_EX_FATAL, RDK_GLOB_MESSAGE, "glob", std::string("UEngineControl::TimerExecute:SendMetadata - ") + ex.what());
  }
  catch(...)
  {
   RLOG(RDK_EX_FATAL, RDK_GLOB_MESSAGE, "glob", "UEngineControl::TimerExecute:SendMetadata - unhandled exception");
  }
//  RDK::UIVisualControllerStorage::AfterCalculate();
  RDK::UIVisualControllerStorage::ResetCalculationStepUpdatedFlag();
//  for(int i=0;i<GetNumChannels();i++)
//   EngineControlThreads[i]->GetProfiler()->CalcProfilerOutputData();
  // Оптимизация: дебаунсинг обновления интерфейса для снижения нагрузки на UI поток
  unsigned long long current_time = RDK::GetCurrentStartupTime();
  int update_interval = UpdateInterval;
  if(update_interval <= 0)
   update_interval = 100; // значение по умолчанию
  if(LastInterfaceUpdateTime == 0 || RDK::CalcDiffTime(current_time, LastInterfaceUpdateTime) >= (unsigned long long)update_interval)
  {
   RDK::UIVisualControllerStorage::UpdateInterface();
   LastInterfaceUpdateTime = current_time;
  }

  try
  {
   for(int i=0;i<num_channels;i++)
   {
	EngineControlThreads[i]->GetProfiler()->CalculateGui();
	EngineControlThreads[i]->GetProfiler()->CalcProfilerOutputData();
   }
  }
  catch(std::exception &ex)
  {
   RLOG(RDK_EX_FATAL, RDK_GLOB_MESSAGE, "glob", std::string("UEngineControl::TimerExecute:Calculate profiler stats - ") + ex.what());
  }
  catch(...)
  {
   RLOG(RDK_EX_FATAL, RDK_GLOB_MESSAGE, "glob", "UEngineControl::TimerExecute:Calculate profiler stats - unhandled exception");
  }

  if(GuiUpdateMode == 1)
  {
   // Оптимизация: синхронизация потоков только для активных каналов
   for(int i=0;i<num_channels;i++)
   {
	if(EngineControlThreads[i] && EngineControlThreads[i]->IsCalcStarted())
	{
	 EngineControlThreads[i]->WaitSyncSignalOff();
	}
   }
  }
 }
 break;
 }
}

/// Проверяет состояние расчета
UEngineControl::UCalcState UEngineControl::CheckCalcState(int channel_id) const
{
 if(channel_id<0 || channel_id>=GetNumChannels())
  return csStopped;

 switch(ThreadMode)
 {
 case 0:
  return csStopped;
 break;

 case 1:
 {
  UEngineControlThread::UCalcState state=EngineControlThreads[channel_id]->CheckCalcState();
  if(state == UEngineControlThread::csStopped)
   return csStopped;
  else
  if(state == UEngineControlThread::csRunning)
  {
   if(EngineStateThread)
   {
	UEngineStateThread::UCalcState thread_state=EngineStateThread->ReadCalcThreadState(channel_id);
	if(thread_state == UEngineStateThread::csRunning)
	 return csRunning;
	else
	if(thread_state == UEngineStateThread::csStopped)
	 return csStopped;
	else
	if(thread_state == UEngineStateThread::csHanging)
	 return csHanging;
	else
	 return csUnknown;
   }
   else
	return csUnknown;
  }
  else
   return csUnknown;
 }
 break;
 }
 return csUnknown;
}

/// Вклчает мониторинг сервера
void UEngineControl::StartEngineStateThread(void)
{
 if(EngineStateThread)
  EngineStateThread->CalcStarted->set();
}

/// Останавливает мониторинг сервера
void UEngineControl::StopEngineStateThread(void)
{
 if(EngineStateThread)
 {
  EngineStateThread->CalcStarted->reset();
  EngineStateThread->CalculationNotInProgress->wait(10000);
 }
}

/// Регистрирует вещатель метаданных
void UEngineControl::RegisterMetadataBroadcaster(UBroadcasterInterface *broadcaster)
{
 for(size_t i=0;i<BroadcastersList.size();i++)
 {
  if(BroadcastersList[i] == broadcaster)
   return;
 }
 BroadcastersList.push_back(broadcaster);
}

/// Снимает регистрацию вещателя метаданных
void UEngineControl::UnRegisterMetadataBroadcaster(UBroadcasterInterface *broadcaster)
{
 for(size_t i=0;i<BroadcastersList.size();i++)
 {
  if(BroadcastersList[i] == broadcaster)
  {
   BroadcastersList.erase(BroadcastersList.begin()+i);
   return;
  }
 }
}

/// Отправляет метаданные во все зарегистрированные вещатели
bool UEngineControl::AddMetadata(int channel_index, double time_stamp)
{
 bool res=true;
 std::ofstream ofs2;
 std::string s;
 //s = std::string("D:/debug_alarms_")+RDK::sntoa(channel_index)+std::string(".txt");
 //ofs2.open(s.c_str(), std::ios_base::app);
 //ofs2<<channel_index<<": UEngineControl::AddMetadata\n";
 //RDK::Logging::ChannelLog(channel_index, RDK_EX_DEBUG, "UEngineControl::AddMetadata");
 for(size_t i=0;i<BroadcastersList.size();i++)
 {
  if(BroadcastersList[i])
  {
   //ofs2<<channel_index<<": UEngineControl::AddMetadata (for cycle "<<i<<")\n";
   //RDK::Logging::ChannelLog(channel_index, RDK_EX_DEBUG, "UEngineControl::AddMetadata (in for cycle)");
   res&=BroadcastersList[i]->AddMetadata(channel_index,time_stamp);
  }
 }
 //ofs2.close();
 return res;
}

/// Инициирует процедуру отправки метаданных всеми зарегистрированными вещателями
bool UEngineControl::SendMetadata(void)
{
 bool res=true;
 for(size_t i=0;i<BroadcastersList.size();i++)
 {
  if(BroadcastersList[i])
   res&=BroadcastersList[i]->SendMetadata();
 }
 return res;
}
//---------------------------------------------------------------------------

// --------------------------
// Общие методы управления контроллером
// --------------------------
// Сохраняет параметры интерфейса в xml
void UEngineControl::SaveParameters(RDK::USerStorageXML &xml)
{
 xml.WriteInteger("ThreadMode",ThreadMode);
 xml.WriteInteger("UseControllersMode",UseControllersMode);

 if(!xml.SelectNode("EngineControlThreads"))
  xml.AddNode("EngineControlThreads");
 for(size_t i=0;i<EngineControlThreads.size();i++)
 {
  if(!xml.SelectNode(sntoa(i)))
   xml.AddNode(sntoa(i));
  xml.WriteInteger("CalculateMode",EngineControlThreads[i]->GetCalculateMode());
  xml.WriteInteger("MinInterstepsInterval",EngineControlThreads[i]->GetMinInterstepsInterval());
  xml.WriteInteger("CalculationTimeSource",EngineControlThreads[i]->GetCalculationTimeSource());

  // Данные профилирования
  if(!xml.SelectNode("Profiling"))
   xml.AddNode("Profiling");
  EngineControlThreads[i]->GetProfiler()->SaveParameters(xml);
  xml.SelectUp();
  // Конец данных профилирования

  xml.SelectUp();
 }
 xml.SelectUp();


}

// Загружает параметры интерфейса из xml
void UEngineControl::LoadParameters(RDK::USerStorageXML &xml)
{
 SetThreadMode(xml.ReadInteger("ThreadMode",ThreadMode));
 SetUseControllersMode(xml.ReadInteger("UseControllersMode",UseControllersMode));

 if(xml.SelectNode("EngineControlThreads"))
 {
  for(size_t i=0;i<EngineControlThreads.size();i++)
  {
   if(xml.SelectNode(sntoa(i)))
   {
	EngineControlThreads[i]->SetCalculateMode(xml.ReadInteger("CalculateMode",EngineControlThreads[i]->GetCalculateMode()));
	EngineControlThreads[i]->SetMinInterstepsInterval(xml.ReadInteger("MinInterstepsInterval",EngineControlThreads[i]->GetMinInterstepsInterval()));
	EngineControlThreads[i]->SetCalculationTimeSource(xml.ReadInteger("CalculationTimeSource",EngineControlThreads[i]->GetCalculationTimeSource()));

	if(xml.SelectNode("Profiling"))
	{
	 EngineControlThreads[i]->GetProfiler()->LoadParameters(xml);
	 xml.SelectUp();
	}

    xml.SelectUp();
   }
  }
  xml.SelectUp();
 }
}
// --------------------------

// --------------------------
/// Управление числом каналов
// --------------------------
/// Управление числом каналов
int UEngineControl::GetNumChannels(void) const
{
 return ::Core_GetNumChannels();
}

bool UEngineControl::SetNumChannels(int num)
{
 if(num == int(EngineControlThreads.size()))
  return true;
 if(num<1 || ::Core_SetNumChannels(num)!=RDK_SUCCESS) return false;

 int old_size=int(EngineControlThreads.size());
 for(int i=num;i<old_size;i++)
 {
  PauseChannel(i);
  delete EngineControlThreads[i];
 }

 EngineControlThreads.resize(num);
 for(int i=old_size;i<num;i++)
 {
  EngineControlThreads[i]=CreateEngineThread(this, i);
  #ifdef RDK_MUTEX_DEADLOCK_DEBUG
  TUThreadInfo info;
  info.Pid=ThreadChannels[i]->ThreadID;
  info.Name=string("ThreadChannels ")+RDK::sntoa(i);
  GlobalThreadInfoMap[info.Pid]=info;
  #endif
  EngineControlThreads[i]->SetPriority(RDK_DEFAULT_THREAD_PRIORITY);
  if(EngineStateThread)
   EngineStateThread->RegisterCalcThread(i,EngineControlThreads[i]);

//  ThreadChannels[i]->FreeOnTerminate=false;
 }

 return true;
}

namespace {
bool canReindex(UEngineControl& control)
{
 // Resizing the shared arrays also affects engines before the moved range.
 for(int i=0;i<Core_GetNumChannels();++i)
 {
  const auto* thread=control.GetEngineThread(i);
  if(!thread || thread->IsCalcStarted() || !thread->WaitForCalculationComplete(0) ||
     control.CheckCalcState(i)!=UEngineControl::csStopped) return false;
 }
 return true;
}
}

bool UEngineControl::InsertChannel(int index)
{
 if(index<0 || index>GetNumChannels() || GetNumChannels()!=int(EngineControlThreads.size())
    || !canReindex(*this) || Core_AddChannel(index)!=RDK_SUCCESS) return false;
 int new_num=GetNumChannels();

 EngineControlThreads.resize(new_num);

 for(int i=new_num-1;i>index;i--)
 {
  if(EngineStateThread)
   EngineStateThread->UnRegisterCalcThread(i-1);
  EngineControlThreads[i]=EngineControlThreads[i-1];
  EngineControlThreads[i]->ReindexStoppedChannel(i);
  if(EngineStateThread)
   EngineStateThread->RegisterCalcThread(i,EngineControlThreads[i]);
 }

 EngineControlThreads[index]=CreateEngineThread(this, index);
 EngineControlThreads[index]->SetPriority(RDK_DEFAULT_THREAD_PRIORITY);
 if(EngineStateThread)
  EngineStateThread->RegisterCalcThread(index,EngineControlThreads[index]);
 return true;
}

bool UEngineControl::DeleteChannel(int index)
{
 int old_num=GetNumChannels();

 if(index<0 || index>=old_num || old_num<=1 || old_num!=int(EngineControlThreads.size())
    || !canReindex(*this)) return false;
 int del_res=Core_DelChannel(index);

 if(del_res != RDK_SUCCESS)
 {
  RLOG(RDK_EX_FATAL, RDK_GLOB_MESSAGE, "glob", std::string("UEngineControl::DeleteChannel FAILED: ChNum=") + sntoa(index));
  return false;
 }
 int new_num=Core_GetNumChannels();

 if(new_num != old_num-1) return false;
 if(EngineStateThread) EngineStateThread->UnRegisterCalcThread(index);
 delete EngineControlThreads[index];

 for(int i=index;i<new_num;i++)
 {
  if(EngineStateThread)
   EngineStateThread->UnRegisterCalcThread(i+1);
  EngineControlThreads[i]=EngineControlThreads[i+1];
  EngineControlThreads[i]->ReindexStoppedChannel(i);
  if(EngineStateThread)
   EngineStateThread->RegisterCalcThread(i,EngineControlThreads[i]);
 }


 EngineControlThreads.resize(new_num);

 return true;
}

int UEngineControl::getUpdateInterval() const
{
    return UpdateInterval;
}

void UEngineControl::setUpdateInterval(const int value)
{
    UpdateInterval = value;
}

// --------------------------

}

#endif
