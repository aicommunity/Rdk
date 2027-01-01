#ifndef RDK_ENGINE_SUPPORT_CPP
#define RDK_ENGINE_SUPPORT_CPP

#include "rdk_engine_support.h"
#include "rdk_cpp_initdll.h"
#include "rdk_error_codes.h"
#include "rdk_exceptions.h"
#include "rdk_logging.h"

#include <algorithm>
#include <ctime>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace
{

std::mutex gChannelConfigMutex;
RDK::Logging::ChannelRuntimeConfig gDefaultChannelConfig{RDK_EX_INFO, 0};

// Используем "вечный" heap-объект для карты конфигураций каналов логирования,
// чтобы избежать проблем с порядком разрушения статиков при завершении процесса.
std::unordered_map<int, RDK::Logging::ChannelRuntimeConfig>* gChannelConfigsPtr = nullptr;

std::unordered_map<int, RDK::Logging::ChannelRuntimeConfig>& GetChannelConfigs()
{
  // Инициализация при первом обращении, объект намеренно не уничтожается.
  if(!gChannelConfigsPtr)
    gChannelConfigsPtr = new std::unordered_map<int, RDK::Logging::ChannelRuntimeConfig>();
  return *gChannelConfigsPtr;
}

#ifdef RDK_USE_GLOG
// LogItem consumers (project mirror, file and JSON) use RDK_EX_* values.
constexpr int ToRdkSeverity(google::LogSeverity severity)
{
  switch(severity)
  {
    case google::GLOG_INFO:    return RDK_EX_INFO;
    case google::GLOG_WARNING: return RDK_EX_WARNING;
    case google::GLOG_ERROR:   return RDK_EX_ERROR;
    case google::GLOG_FATAL:   return RDK_EX_FATAL;
    default:                   return RDK_EX_UNKNOWN;
  }
}
static_assert(ToRdkSeverity(google::GLOG_FATAL) == RDK_EX_FATAL);

class FanoutSink: public google::LogSink
{
public:
  ~FanoutSink() override
  {
    // A late global destructor may log after this function-local static is gone.
    // Detach before destroying Sinks. A glog callback may itself need Mutex.
    if(Attached)
      google::RemoveLogSink(this);
  }

  static FanoutSink& Instance()
  {
    static FanoutSink instance;
    return instance;
  }

  void Register(const std::shared_ptr<RDK::Logging::ILogSink>& sink)
  {
    if(!sink)
      return;
    std::lock_guard<std::mutex> lock(Mutex);
    auto it = std::find(Sinks.begin(), Sinks.end(), sink);
    if(it == Sinks.end())
    {
      Sinks.push_back(sink);
      AttachIfNeededLocked();
    }
  }

  void Unregister(const std::shared_ptr<RDK::Logging::ILogSink>& sink)
  {
    if(!sink)
      return;
    std::lock_guard<std::mutex> lock(Mutex);
    auto it = std::remove(Sinks.begin(), Sinks.end(), sink);
    if(it != Sinks.end())
    {
      Sinks.erase(it, Sinks.end());
      DetachIfNeededLocked();
    }
  }

  void send(google::LogSeverity severity,
            const char* full_filename,
            const char* base_filename,
            int line,
            const struct ::tm* tm_time,
            const char* message,
            size_t message_len) override
  {
    RDK::Logging::LogItem item;
    item.Severity = ToRdkSeverity(severity);
    item.Verbosity = 0;
    item.BaseFilename = base_filename ? base_filename : "";
    item.Line = line;
    if(tm_time)
    {
      std::tm tm_copy = *tm_time;
      item.Timestamp = std::mktime(&tm_copy);
    }
    else
    {
      item.Timestamp = std::time(nullptr);
    }
    if(message && message_len > 0)
      item.Message.assign(message, message_len);

    std::vector<std::shared_ptr<RDK::Logging::ILogSink>> sinks_snapshot;
    {
      std::lock_guard<std::mutex> lock(Mutex);
      sinks_snapshot = Sinks;
    }
    for(const auto& sink : sinks_snapshot)
      sink->Consume(item);
  }

  void WaitTillSent() override
  {
    std::vector<std::shared_ptr<RDK::Logging::ILogSink>> sinks_snapshot;
    {
      std::lock_guard<std::mutex> lock(Mutex);
      sinks_snapshot = Sinks;
    }
    for(const auto& sink : sinks_snapshot)
      sink->Flush();
  }

private:
  void AttachIfNeededLocked()
  {
    if(!Attached && !Sinks.empty())
    {
      google::AddLogSink(this);
      Attached = true;
    }
  }

  void DetachIfNeededLocked()
  {
    if(Attached && Sinks.empty())
    {
      google::RemoveLogSink(this);
      Attached = false;
    }
  }

  std::mutex Mutex;
  std::vector<std::shared_ptr<RDK::Logging::ILogSink>> Sinks;
  bool Attached = false;
};
#endif

int NormalizeSeverityValue(int msg_level)
{
  if(msg_level == RDK_EX_APP)
    return RDK_EX_INFO;
  if(msg_level == RDK_EX_UNKNOWN)
    return RDK_EX_INFO;
  if(msg_level < RDK_EX_FATAL)
    return RDK_EX_FATAL;
  if(msg_level > RDK_EX_DEBUG)
    return RDK_EX_DEBUG;
  return msg_level;
}

RDK::Logging::ChannelRuntimeConfig ResolveChannelConfig(int channel_index)
{
  std::lock_guard<std::mutex> lock(gChannelConfigMutex);
  auto& cfgs = GetChannelConfigs();
  auto it = cfgs.find(channel_index);
  if(it != cfgs.end())
    return it->second;
  return gDefaultChannelConfig;
}

} // namespace

namespace RDK::Logging
{

void ResetChannelRuntimeConfig(const ChannelRuntimeConfig& default_config)
{
  std::lock_guard<std::mutex> lock(gChannelConfigMutex);
  gDefaultChannelConfig = default_config;
  GetChannelConfigs().clear();
}

void SetChannelRuntimeConfig(int channel_index, const ChannelRuntimeConfig& config)
{
  std::lock_guard<std::mutex> lock(gChannelConfigMutex);
  GetChannelConfigs()[channel_index] = config;
}

void RegisterLogSink(const std::shared_ptr<ILogSink>& sink)
{
#ifdef RDK_USE_GLOG
  FanoutSink::Instance().Register(sink);
#else
  (void)sink;
#endif
}

void UnregisterLogSink(const std::shared_ptr<ILogSink>& sink)
{
#ifdef RDK_USE_GLOG
  FanoutSink::Instance().Unregister(sink);
#else
  (void)sink;
#endif
}

bool ChannelFilterAllows(const ChannelDescriptor& channel, int msg_level, int verbose_level)
{
  const auto cfg = ResolveChannelConfig(channel.Index);
  const int normalized = NormalizeSeverityValue(msg_level);
  if(normalized > cfg.MinSeverity)
    return false;
  if(normalized == RDK_EX_DEBUG && verbose_level > cfg.MaxVerbosity)
    return false;
  return true;
}

} // namespace RDK::Logging

// Экземпляр менеджера
URdkCoreManager RdkCoreManager;

// Менеджер DLL
// --------------------------
// Конструкторы и деструкторы
// --------------------------
URdkCoreManager::URdkCoreManager(void)
{
 FuncCreateNewStorage=0;//&RDK::NewUStorage;
 FuncCreateNewEnvironment=0;//&RDK::NewUAContainerEnvironment;
 FuncCreateNewEngine=0;//&RDK::NewUEngine;
 GlobalMutex=UCreateMutex();
 SelectedChannelIndex=0;
 Engine=0;
 Environment=0;
 Storage=0;

 DebuggerMessageFlag=false;
 DebugMode=false;
 BufObjectsMode=1;
 GlobalLogger.SetChannelIndex(RDK_GLOB_MESSAGE);
 GlobalLogger.SetDebugMode(DebugMode);
 GlobalLogger.SetDebuggerMessageFlag(false);
 SystemLogger.RegisterGlobalLogger(&GlobalLogger);
 SystemLogger.SetChannelIndex(RDK_SYS_MESSAGE);
 SystemLogger.SetDebugMode(DebugMode);
 SystemLogger.SetDebuggerMessageFlag(false);

 StorageBuildMode = 1;
}

URdkCoreManager::~URdkCoreManager(void)
{
 Destroy();
 if(GlobalMutex)
 {
  UDestroyMutex(GlobalMutex);
  GlobalMutex=0;
 }
}
// --------------------------

// --------------------------
// Методы управления данными
// --------------------------

// Установка необходимого режима сборки
void URdkCoreManager::SetStorageBuildMode(int mode)
{
    StorageBuildMode = mode;
}

// Получение текущего режима сборки
int URdkCoreManager::GetStorageBuildMode()
{
    return StorageBuildMode;
}

// Установка пути к папкам библиотек
void URdkCoreManager::SetLibrariesPath(const std::string& value)
{
    LibrariesPath = value;
}

// Получение пути к папкам библиотек
const std::string URdkCoreManager::GetLibrariesPath(void) const
{
 return LibrariesPath;
}

// Установка пути к папке с описаниями классов
void URdkCoreManager::SetClDescPath(const std::string &value)
{
    ClDescPath = value;
}

// Получение пути к папке с описаниями классов
const std::string URdkCoreManager::GetClDescPath(void) const
{
 return ClDescPath;
}

// Возвращает имя каталога бинарных файлов
const char* URdkCoreManager::GetSystemDir(void)
{
 UGenericMutexExclusiveLocker lock(GlobalMutex);
 return SystemDir.c_str();
}

// Устанавливает имя каталога бинарных файлов
int URdkCoreManager::SetSystemDir(const char *dir)
{
 UGenericMutexExclusiveLocker lock(GlobalMutex);
 SystemDir=dir;
 return RDK_SUCCESS;
}

// Возвращает имя каталога логов
const char* URdkCoreManager::GetLogDir(void)
{
 UGenericMutexExclusiveLocker lock(GlobalMutex);
 return LogDir.c_str();
}

// Устанавливает имя каталога логов
int URdkCoreManager::SetLogDir(const char *dir)
{
 UGenericMutexExclusiveLocker lock(GlobalMutex);

 if(LogDir == dir)
  return RDK_SUCCESS;
 RLOG(RDK_EX_DEBUG, RDK_SYS_MESSAGE, "sys", std::string("Changing log directory to ") + dir);
 LogDir=dir;
 for(size_t i=0;i<LoggerList.size();i++)
 {
  if(LoggerList[i])
   LoggerList[i]->SetLogDir(LogDir);
 }

 SystemLogger.SetLogDir(LogDir);
 GlobalLogger.SetLogDir(LogDir);
 return RDK_SUCCESS;
}

/// Флаг режима отладки
bool URdkCoreManager::GetDebugMode(void) const
{
 UGenericMutexExclusiveLocker lock(GlobalMutex);
 return DebugMode;
}

int URdkCoreManager::SetDebugMode(bool value)
{
 UGenericMutexExclusiveLocker lock(GlobalMutex);
 if(DebugMode == value)
  return RDK_SUCCESS;
 DebugMode=value;
 for(size_t i=0;i<LoggerList.size();i++)
 {
  if(LoggerList[i])
   LoggerList[i]->SetDebugMode(DebugMode);
 }
 SystemLogger.SetDebugMode(DebugMode);
 GlobalLogger.SetDebugMode(DebugMode);
 return RDK_SUCCESS;
}

bool URdkCoreManager::GetDebuggerMessageFlag(void) const
{
 UGenericMutexExclusiveLocker lock(GlobalMutex);
 return DebuggerMessageFlag;
}

int URdkCoreManager::SetDebuggerMessageFlag(bool value)
{
 UGenericMutexExclusiveLocker lock(GlobalMutex);
 if(DebuggerMessageFlag == value)
  return RDK_SUCCESS;
 DebuggerMessageFlag=value;
 for(size_t i=0;i<LoggerList.size();i++)
 {
  if(LoggerList[i])
   LoggerList[i]->SetDebuggerMessageFlag(DebuggerMessageFlag);
 }
 SystemLogger.SetDebuggerMessageFlag(DebuggerMessageFlag);
 return RDK_SUCCESS;
}

int URdkCoreManager::GetBufObjectsMode(void)
{
 UGenericMutexExclusiveLocker lock(GlobalMutex);
 return BufObjectsMode;
}

int URdkCoreManager::SetBufObjectsMode(int value)
{
 UGenericMutexExclusiveLocker lock(GlobalMutex);
 int res=RDK_UNHANDLED_EXCEPTION;
 RDK_SYS_TRY
 {
  try
  {
   if(BufObjectsMode == value)
	return RDK_SUCCESS;

   for(size_t i=0;i<EngineList.size();i++)
   {
    GetEngineLock(int(i))->SetBufObjectsMode(value);
   }
   BufObjectsMode=value;
   res=RDK_SUCCESS;
  }
  catch (RDK::UException &exception)
  {
   SystemLogger.ProcessException(exception);
   res=RDK_EXCEPTION_CATCHED;
  }
  catch (std::exception &exception)
  {
   SystemLogger.ProcessException(RDK::UExceptionWrapperStd(exception));
   res=RDK_EXCEPTION_CATCHED;
  }
 }
 RDK_SYS_CATCH
 {
  SystemLogger.ProcessException(RDK::UExceptionWrapperSEH(GET_SYSTEM_EXCEPTION_DATA));
  res=RDK_EXCEPTION_CATCHED;
 }

 return res;
}

// Очищает коллекцию глобальных шрифтов
int URdkCoreManager::ClearFonts(void)
{
 Fonts.DelAllFonts();
 return RDK_SUCCESS;
}

// Загружает глобальные шрифты
int URdkCoreManager::LoadFonts(void)
{
 int res=RDK_UNHANDLED_EXCEPTION;
 RDK_SYS_TRY
 {
  try
  {
   // Грузим шрифты
   std::vector<std::string> font_names;
   std::string font_path=SystemDir+"Fonts/";
   RDK::FindFilesList(font_path, "*.fnt", true, font_names);
   RLOG(RDK_EX_DEBUG, RDK_SYS_MESSAGE, "sys", std::string("Loading fonts form ") + font_path);

   ClearFonts();
   RDK::UBitmapFont font;
   for(size_t i=0;i<font_names.size();i++)
   {
    if(AddFont(font_path+font_names[i]))
     RLOG(RDK_EX_DEBUG, RDK_SYS_MESSAGE, "sys", std::string("Loaded font ") + font_names[i]);
    else
     RLOG(RDK_EX_DEBUG, RDK_SYS_MESSAGE, "sys", std::string("Failed to load font ") + font_names[i]);
   }
   res=RDK_SUCCESS;
  }
  catch (RDK::UException &exception)
  {
   SystemLogger.ProcessException(exception);
   res=RDK_EXCEPTION_CATCHED;
  }
  catch (std::exception &exception)
  {
   SystemLogger.ProcessException(RDK::UExceptionWrapperStd(exception));
   res=RDK_EXCEPTION_CATCHED;
  }
 }
 RDK_SYS_CATCH
 {
  SystemLogger.ProcessException(RDK::UExceptionWrapperSEH(GET_SYSTEM_EXCEPTION_DATA));
  res=RDK_EXCEPTION_CATCHED;
 }

 return res;
}

// Загружает новый глобальный шрифт
bool URdkCoreManager::AddFont(const std::string &font_file_name)
{
 //int res=RDK_SUCCESS;
 RDK_SYS_TRY
 {
  try
  {
   RDK::UBitmapFont font;
   std::size_t dir_sep_pos=font_file_name.find_last_of("\\/");
   std::string font_name;
   if(dir_sep_pos != std::string::npos)
	font_name=font_file_name.substr(dir_sep_pos+1);
   else
	font_name=font_file_name;
   std::size_t _pos=font_name.find_first_of("_");
   std::size_t _pos2=font_name.find_first_not_of("0123456789",_pos+1);
   if(_pos != std::string::npos)
   {
	std::string font_string_size=font_name.substr(_pos+1,_pos2-_pos-1);
	int size=RDK::atoi(font_string_size);
	if(!font.LoadFromFile(font_name.substr(0,_pos),font_file_name,size))
	 return false;
	return Fonts.AddFont(font.GetName(),size,font);
   }
  }
  catch (RDK::UException &exception)
  {
   SystemLogger.ProcessException(exception);
  }
  catch (std::exception &exception)
  {
   SystemLogger.ProcessException(RDK::UExceptionWrapperStd(exception));
  }
 }
 RDK_SYS_CATCH
 {
  SystemLogger.ProcessException(RDK::UExceptionWrapperSEH(GET_SYSTEM_EXCEPTION_DATA));
 }

 return false;
}

// Возвращает ссылку на коллекцию шрифтов
RDK::UBitmapFontCollection& URdkCoreManager::GetFonts(void)
{
 return Fonts;
}


// Имя файла описаний параметров классов
const std::string& URdkCoreManager::GetClassesDescriptionFileName(void) const
{
 return ClassesDescriptionFileName;
}

bool URdkCoreManager::SetClassesDescriptionFileName(const std::string& value)
{
 if(ClassesDescriptionFileName == value)
  return true;

 ClassesDescriptionFileName=value;
 return true;
}

// Имя файла описаний общих параметров классов
const std::string& URdkCoreManager::GetCommonClassesDescriptionFileName(void) const
{
 return CommonClassesDescriptionFileName;
}

bool URdkCoreManager::SetCommonClassesDescriptionFileName(const std::string& value)
{
 if(CommonClassesDescriptionFileName == value)
  return true;

 CommonClassesDescriptionFileName=value;
 return true;
}

/// Возвращет версию ядра
const RDK::UVersion& URdkCoreManager::GetVersion(void) const
{
 return RDK::GetGlobalVersion();
}
// --------------------------

// --------------------------
// Методы управления созданием каналов
// --------------------------
bool URdkCoreManager::SetCoreElementsCreationFunctions(PCreateNewStorage fCreateNewStorage,
							PCreateNewEnvironment fCreateNewEnvironment,
							PCreateNewEngine fCreateNewEngine)
{
 FuncCreateNewStorage=fCreateNewStorage;
 FuncCreateNewEnvironment=fCreateNewEnvironment;
 FuncCreateNewEngine=fCreateNewEngine;

 return true;
}

/// Возвращает число движков
int URdkCoreManager::GetNumChannels(void) const
{
 return NumChannels;
}

/// Создает требуемое число пустых движков
int URdkCoreManager::SetNumChannels(int num)
{
 int res=RDK_UNHANDLED_EXCEPTION;
 RDK_SYS_TRY
 {
  try
  {
   {
    UGenericMutexExclusiveLocker lock(GlobalMutex);

    if(num<0)
     return RDK_E_CORE_INCORRECT_CHANNELS_NUMBER;

    for(int i=num;i<int(EngineList.size());i++)
    {
     ChannelDestroy(i);
     UDestroyMutex(MutexList[i]);
    }

    int old_num=int(EngineList.size());

    EngineList.resize(num,0);
    StorageList.resize(num,0);
    EnvironmentList.resize(num,0);
    MutexList.resize(num,0);
    LockerList.resize(num,0);
    LoggerList.resize(num,0);
    for(int i=old_num;i<num;i++)
    {
     MutexList[i]=UCreateMutex();
     #ifdef RDK_MUTEX_DEADLOCK_DEBUG
     MutexList[i]->DebugId=i;
     #endif
    }
    NumChannels=int(EngineList.size());
   }

   SetSelectedChannelIndex(num-1);

   res=RDK_SUCCESS;
  }
  catch (RDK::UException &exception)
  {
   SystemLogger.ProcessException(exception);
   res=RDK_EXCEPTION_CATCHED;
  }
  catch (std::exception &exception)
  {
   SystemLogger.ProcessException(RDK::UExceptionWrapperStd(exception));
   res=RDK_EXCEPTION_CATCHED;
  }
 }
 RDK_SYS_CATCH
 {
  SystemLogger.ProcessException(RDK::UExceptionWrapperSEH(GET_SYSTEM_EXCEPTION_DATA));
  res=RDK_EXCEPTION_CATCHED;
 }

 return res;
}

/// Делает текущим канал с заданным индексом
int URdkCoreManager::SelectChannel(int index)
{
 if(index<0 || index>=NumChannels)
  return RDK_E_CORE_CHANNEL_NOT_FOUND;

 int res=RDK_UNHANDLED_EXCEPTION;
 RDK_SYS_TRY
 {
  try
  {
   if(SelectedChannelIndex == index)
	return RDK_SUCCESS;

   RDK::UELockPtr<RDK::UEngine> ptr1(GetEngineLock(SelectedChannelIndex));
   RDK::UELockPtr<RDK::UEngine> ptr2(GetEngineLock(index));

   if(!SetSelectedChannelIndex(index))
	res=RDK_E_CORE_CHANNEL_NOT_FOUND;
   else
    res=RDK_SUCCESS;
  }
  catch (RDK::UException &exception)
  {
   SystemLogger.ProcessException(exception);
   res=RDK_EXCEPTION_CATCHED;
  }
  catch (std::exception &exception)
  {
   SystemLogger.ProcessException(RDK::UExceptionWrapperStd(exception));
   res=RDK_EXCEPTION_CATCHED;
  }
 }
 RDK_SYS_CATCH
 {
  SystemLogger.ProcessException(RDK::UExceptionWrapperSEH(GET_SYSTEM_EXCEPTION_DATA));
  res=RDK_EXCEPTION_CATCHED;
 }


 return res;
}

/// Возвращает индекс текущего выбраного канала
int URdkCoreManager::GetSelectedChannelIndex(void) const
{
 return SelectedChannelIndex;
}

/// Добавляет новый движок в позицию index
/// Если index <0 или >= NumChannels то добавляет в конец
int URdkCoreManager::Add(int index)
{
 if(index<0 || index >= GetNumChannels())
  return SetNumChannels(GetNumChannels()+1);

 int old_num=GetNumChannels();
 int num=old_num+1;

 {
  UGenericMutexExclusiveLocker lock(GlobalMutex);
  EngineList.resize(num,0);
  StorageList.resize(num,0);
  EnvironmentList.resize(num,0);
  MutexList.resize(num,0);
  LockerList.resize(num,0);
  LoggerList.resize(num,0);
 }

 for(int i=int(EngineList.size())-1;i>index;i--)
 {
  UGenericMutexExclusiveLocker lock1(MutexList[i-1]);
  EngineList[i]=EngineList[i-1];
  if(EngineList[i]) EngineList[i]->SetChannelIndex(i);
  StorageList[i]=StorageList[i-1];
  EnvironmentList[i]=EnvironmentList[i-1];
  MutexList[i]=MutexList[i-1];
  LockerList[i]=LockerList[i-1];
  LoggerList[i]=LoggerList[i-1];
 }

 EngineList[index]=0;
 StorageList[index]=0;
 EnvironmentList[index]=0;
 MutexList[index]=0;
 LockerList[index]=0;
 LoggerList[index]=0;
 MutexList[index]=UCreateMutex();
 #ifdef RDK_MUTEX_DEADLOCK_DEBUG
 MutexList[index]->DebugId=index;
 #endif

 {
  UGenericMutexExclusiveLocker lock(GlobalMutex);
  NumChannels=int(EngineList.size());
 }
 // Keep the same engine selected when another channel is inserted before it.
 SetSelectedChannelIndex(SelectedChannelIndex+(SelectedChannelIndex>=index ? 1 : 0));
 return RDK_SUCCESS;
}

/// Удаляет движок из позиции index
int URdkCoreManager::Del(int index)
{
 if(index<0 || index >= GetNumChannels())
  return RDK_E_CORE_CHANNEL_NOT_FOUND;

 if(GetNumChannels() == 1)
  return RDK_E_CORE_ZERO_CHANNEL_MUST_EXIST;

 int res=RDK_UNHANDLED_EXCEPTION;
 RDK_SYS_TRY
 {
  try
  {
   {
    UGenericMutexExclusiveLocker lock(MutexList[index]);
    ChannelDestroy(index);
   }
   UDestroyMutex(MutexList[index]);
   for(int i=index+1;i<int(EngineList.size());i++)
   {
    UGenericMutexExclusiveLocker lock2(MutexList[i]);
    EngineList[i-1]=EngineList[i];
    if(EngineList[i-1]) EngineList[i-1]->SetChannelIndex(i-1);
    StorageList[i-1]=StorageList[i];
    EnvironmentList[i-1]=EnvironmentList[i];
    MutexList[i-1]=MutexList[i];
    LockerList[i-1]=LockerList[i];
    LoggerList[i-1]=LoggerList[i];
   }

   int new_num_size=0;
   int curr_selected_channel_index=0;

   {
    UGenericMutexExclusiveLocker lock(GlobalMutex);
    EngineList.resize(EngineList.size()-1);
    StorageList.resize(StorageList.size()-1);
    EnvironmentList.resize(EnvironmentList.size()-1);
    MutexList.resize(MutexList.size()-1);
    LoggerList.resize(LoggerList.size()-1);
    LockerList.resize(LockerList.size()-1);
    new_num_size=NumChannels=int(EngineList.size());
    curr_selected_channel_index=SelectedChannelIndex;
   }

   if(curr_selected_channel_index>index || curr_selected_channel_index>=new_num_size)
    SetSelectedChannelIndex(curr_selected_channel_index-1);
   else
    SetSelectedChannelIndex(curr_selected_channel_index);

   res=RDK_SUCCESS;
  }
  catch (RDK::UException &exception)
  {
   SystemLogger.ProcessException(exception);
   res=RDK_EXCEPTION_CATCHED;
  }
  catch (std::exception &exception)
  {
   SystemLogger.ProcessException(RDK::UExceptionWrapperStd(exception));
   res=RDK_EXCEPTION_CATCHED;
  }
 }
 RDK_SYS_CATCH
 {
  SystemLogger.ProcessException(RDK::UExceptionWrapperSEH(GET_SYSTEM_EXCEPTION_DATA));
  res=RDK_EXCEPTION_CATCHED;
 }

 return res;
}

/// Создаает требуемый канал
/// (если канал уже инициализирован, то не делает ничего
int URdkCoreManager::ChannelCreate(int index)
{
 if(index<0 || index>=GetNumChannels())
  return RDK_E_CORE_CHANNEL_NOT_FOUND;

 if(EngineList[index])
  return RDK_SUCCESS;

 int res=RDK_UNHANDLED_EXCEPTION;
 RDK_SYS_TRY
 {
  try
  {
   RLOG(RDK_EX_DEBUG, RDK_SYS_MESSAGE, "sys", std::string("Preparing to create channel ") + RDK::sntoa(index));
   // TODO: здесь инициализация параметров логгера и его запуск
   LoggerList[index]=new RDK::UExceptionLogger;
   LoggerList[index]->RegisterGlobalLogger(&GlobalLogger);
   LoggerList[index]->SetLogDir(LogDir);
   LoggerList[index]->SetDebugMode(GlobalLogger.GetDebugMode());
   LoggerList[index]->SetDebuggerMessageFlag(GetDebuggerMessageFlag());

   EngineList[index]=FuncCreateNewEngine();
   if(!EngineList[index])
   {
    ChannelDestroy(index);
    return RDK_E_CORE_ENGINE_CREATE_FAIL;
   }

   EngineList[index]->SetLogger(LoggerList[index]);

   StorageList[index]=FuncCreateNewStorage();
   if(!StorageList[index])
   {
    ChannelDestroy(index);
    return RDK_E_CORE_STORAGE_CREATE_FAIL;
   }
   //
   StorageList[index]->SetBuildMode(StorageBuildMode);
   StorageList[index]->SetLibrariesPath(LibrariesPath);
   StorageList[index]->SetClDescPath(ClDescPath);

   EnvironmentList[index]=FuncCreateNewEnvironment();
   if(!EnvironmentList[index])
   {
    ChannelDestroy(index);
    return RDK_E_CORE_ENVIRONMENT_CREATE_FAIL;
   }

   EnvironmentList[index]->SetFonts(Fonts);
   EngineList[index]->Default();

   EnvironmentList[index]->SetSystemDir(SystemDir);
   EngineList[index]->SetCommonClassesDescriptionFileName(CommonClassesDescriptionFileName);
   EngineList[index]->SetClassesDescriptionFileName(ClassesDescriptionFileName);
   if(!EngineList[index]->Init(StorageList[index],EnvironmentList[index]))
   {
    ChannelDestroy(index);
    return RDK_E_CORE_ENGINE_INIT_FAIL;
   }

   {
    UGenericMutexExclusiveLocker lock(GlobalMutex);
    /// Данные текущего выбранного канала
    Engine=EngineList[SelectedChannelIndex];
    Environment=EnvironmentList[SelectedChannelIndex];
    Storage=StorageList[SelectedChannelIndex];
    Logger=LoggerList[SelectedChannelIndex];
   }

   RLOG(RDK_EX_DEBUG, RDK_SYS_MESSAGE, "sys", std::string("Channel ") + RDK::sntoa(index) + " has been created");
   res=RDK_SUCCESS;
  }
  catch (RDK::UException &exception)
  {
   SystemLogger.ProcessException(exception);
   res=RDK_EXCEPTION_CATCHED;
  }
  catch (std::exception &exception)
  {
   SystemLogger.ProcessException(RDK::UExceptionWrapperStd(exception));
   res=RDK_EXCEPTION_CATCHED;
  }
 }
 RDK_SYS_CATCH
 {
  SystemLogger.ProcessException(RDK::UExceptionWrapperSEH(GET_SYSTEM_EXCEPTION_DATA));
  res=RDK_EXCEPTION_CATCHED;
 }

 return res;
}

/// Уничтожает требуемый движок
/// (если движок уже уничтожен, то не делает ничего
int URdkCoreManager::ChannelDestroy(int index)
{
 if(index<0 || index>=GetNumChannels())
  return RDK_E_CORE_CHANNEL_NOT_FOUND;

 UGenericMutexExclusiveLocker lock(MutexList[index]);

 if(EngineList[index])
 {
  if(EngineList[index] == Engine)
   Engine=0;
  delete EngineList[index];
  EngineList[index]=0;
 }

 // Native Free/Disconnect can Build/Reset pooled components. Their Environment
 // must remain alive throughout storage teardown, including unused instances.
 // Clear the environment's model references before the storage deletes it.
 if(EnvironmentList[index])
  EnvironmentList[index]->DestroyModel();

 if(StorageList[index])
 {
  if(StorageList[index] == Storage)
   Storage=0;
  delete StorageList[index];
  StorageList[index]=0;
 }

 if(EnvironmentList[index])
 {
  if(EnvironmentList[index] == Environment)
   Environment=0;
  delete EnvironmentList[index];
  EnvironmentList[index]=0;
 }

 delete LoggerList[index];
 LoggerList[index]=0;
 return RDK_SUCCESS;
}

// Инициализирует канал (функция должна быть вызвана первой!)
// Upd: Функция может быть вызвана после SetNumChannels и SelectChannel
int URdkCoreManager::ChannelInit(int channel_index, int predefined_structure, void* exception_handler)
{
 int res=RDK_UNHANDLED_EXCEPTION;
 RDK_SYS_TRY
 {
  try
  {
   if(channel_index<0 || channel_index>=NumChannels)
    return RDK_E_CORE_CHANNEL_NOT_FOUND;

   RLOG(RDK_EX_DEBUG, RDK_SYS_MESSAGE, "sys", std::string("Preparing to initialize channel ") + RDK::sntoa(channel_index));
   res=RDK_ASSERT_LOG(ChannelUnInit(channel_index));
   if(res != RDK_SUCCESS)
   {
	return res;
   }

   res=RDK_ASSERT_LOG(ChannelCreate(channel_index));
   if(res != RDK_SUCCESS)
	return res;

   GetEngineLock(channel_index)->SetChannelIndex(channel_index);
   GetEngineLock(channel_index)->SetBufObjectsMode(BufObjectsMode);
   RDK_ASSERT_LOG(MLog_SetExceptionHandler(channel_index, exception_handler));

   res=RDK_ASSERT_LOG(MEnv_SetPredefinedStructure(channel_index, predefined_structure));
   if(res != RDK_SUCCESS)
    return res;

   res=RDK_ASSERT_LOG(MEnv_CreateStructure(channel_index));
   if(res != RDK_SUCCESS)
    return res;

   res=RDK_ASSERT_LOG(MEnv_Init(channel_index));
   if(res != RDK_SUCCESS)
    return res;
   RLOG(RDK_EX_DEBUG, RDK_SYS_MESSAGE, "sys", std::string("Channel ") + RDK::sntoa(channel_index) + " has been initialized successfully");
  }
  catch (RDK::UException &exception)
  {
   SystemLogger.ProcessException(exception);
   res=RDK_EXCEPTION_CATCHED;
  }
  catch (std::exception &exception)
  {
   SystemLogger.ProcessException(RDK::UExceptionWrapperStd(exception));
   res=RDK_EXCEPTION_CATCHED;
  }
 }
 RDK_SYS_CATCH
 {
  SystemLogger.ProcessException(RDK::UExceptionWrapperSEH(GET_SYSTEM_EXCEPTION_DATA));
  res=RDK_EXCEPTION_CATCHED;
 }

 return res;
}

// Деинициализирует канал (функция автоматически вызывается при вызове инициализации)
int URdkCoreManager::ChannelUnInit(int channel_index)
{
 if(channel_index<0 || channel_index>=NumChannels)
  return RDK_E_CORE_CHANNEL_NOT_FOUND;

 int res=RDK_UNHANDLED_EXCEPTION;
 RDK_SYS_TRY
 {
  try
  {
   if(EngineList[channel_index])
   {
    res = RDK_ASSERT_LOG(MEnv_UnInit(channel_index));
	if(res==RDK_E_CORE_ENVIRONMENT_UNINIT_FAIL)
	 return res;
   }

   res=ChannelDestroy(channel_index);
  }
  catch (RDK::UException &exception)
  {
   SystemLogger.ProcessException(exception);
   res=RDK_EXCEPTION_CATCHED;
  }
  catch (std::exception &exception)
  {
   SystemLogger.ProcessException(RDK::UExceptionWrapperStd(exception));
   res=RDK_EXCEPTION_CATCHED;
  }
 }
 RDK_SYS_CATCH
 {
  SystemLogger.ProcessException(RDK::UExceptionWrapperSEH(GET_SYSTEM_EXCEPTION_DATA));
  res=RDK_EXCEPTION_CATCHED;
 }


 return res;
}

/// Уничтожает все
void URdkCoreManager::Destroy(void)
{
 UGenericMutexExclusiveLocker lock(GlobalMutex);

 if(NumChannels <= 0 && EngineList.empty() && StorageList.empty())
  return;

 for(int i=0;i<NumChannels;i++)
 {
  RLOG(RDK_EX_DEBUG, RDK_SYS_MESSAGE, "sys", std::string("Prepearing to Uninitialize channel ") + RDK::sntoa(i));
  ChannelUnInit(i);
  RLOG(RDK_EX_DEBUG, RDK_SYS_MESSAGE, "sys", std::string("Channel ") + RDK::sntoa(i) + std::string(" has been successfully uninitialized"));
 }

 RDK_SYS_TRY
 {
  try
  {
   for(size_t i=0;i<EnvironmentList.size();i++)
	if(EnvironmentList[i])
    {
     RLOG(RDK_EX_DEBUG, RDK_SYS_MESSAGE, "sys", std::string("Deleting previously undeleted environment ") + RDK::sntoa(i));
     delete EnvironmentList[i];
    }

   EnvironmentList.resize(0);

   for(size_t i=0;i<StorageList.size();i++)
	if(StorageList[i])
    {
     RLOG(RDK_EX_DEBUG, RDK_SYS_MESSAGE, "sys", std::string("Deleting previously undeleted storage ") + RDK::sntoa(i));
     delete StorageList[i];
    }

   StorageList.resize(0);

   for(size_t i=0;i<EngineList.size();i++)
	if(EngineList[i])
    {
     RLOG(RDK_EX_DEBUG, RDK_SYS_MESSAGE, "sys", std::string("Deleting previously undeleted engine ") + RDK::sntoa(i));
     delete EngineList[i];
    }

   EngineList.resize(0);

   for(size_t i=0;i<LoggerList.size();i++)
	if(LoggerList[i])
    {
     RLOG(RDK_EX_DEBUG, RDK_SYS_MESSAGE, "sys", std::string("Deleting previously undeleted channel logger ") + RDK::sntoa(i));
     delete LoggerList[i];
    }
   LoggerList.resize(0);

   for(size_t i=0;i<MutexList.size();i++)
	if(MutexList[i])
	 UDestroyMutex(MutexList[i]);

   MutexList.resize(0);

   LockerList.resize(0);
   NumChannels = 0;
  }
  catch (RDK::UException &exception)
  {
   SystemLogger.ProcessException(exception);
  }
  catch (std::exception &exception)
  {
   SystemLogger.ProcessException(RDK::UExceptionWrapperStd(exception));
  }
 }
 RDK_SYS_CATCH
 {
  SystemLogger.ProcessException(RDK::UExceptionWrapperSEH(GET_SYSTEM_EXCEPTION_DATA));
 }
}
// --------------------------

// --------------------------
// Методы доступа к каналам
// --------------------------
// Возвращает ссылку на указатель управляющего ядра
RDK::UEPtr<RDK::UEngine>& URdkCoreManager::GetEngine(void)
{
 return Engine;
}

RDK::UEPtr<RDK::UEngine> URdkCoreManager::GetEngine(int channel_index)
{
 if(channel_index<0 || channel_index>=int(EngineList.size()))
  return 0;

 return EngineList[channel_index];
}

// Возвращает ссылку на указатель среды выполнения
RDK::UEPtr<RDK::UEnvironment>& URdkCoreManager::GetEnvironment(void)
{
 return Environment;
}

RDK::UEPtr<RDK::UEnvironment> URdkCoreManager::GetEnvironment(int channel_index)
{
 if(channel_index<0 || channel_index>=int(EnvironmentList.size()))
  return 0;

 return EnvironmentList[channel_index];
}

// Возвращает ссылку на указатель хранилища
RDK::UEPtr<RDK::UStorage>& URdkCoreManager::GetStorage(void)
{
 return Storage;
}

RDK::UEPtr<RDK::UStorage> URdkCoreManager::GetStorage(int channel_index)
{
 if(channel_index<0 || channel_index>=int(StorageList.size()))
  return 0;

 return StorageList[channel_index];
}

// Возвращает указатель на текущую модель
RDK::UEPtr<RDK::UContainer> URdkCoreManager::GetModel(void)
{
 if(Environment)
  return Environment->GetModel();

 return 0;
}

RDK::UEPtr<RDK::UContainer> URdkCoreManager::GetModel(int channel_index)
{
 if(channel_index<0 || channel_index>=int(EnvironmentList.size()))
  return 0;

 RDK::UEPtr<RDK::UEnvironment> environment=EnvironmentList[channel_index];
 if(environment)
  return environment->GetModel();

 return 0;
}
// --------------------------


// --------------------------
// Методы доступа к каналам с блокировками
// --------------------------
/// Метод доступа к глобальному мьютексу
UGenericMutex* URdkCoreManager::GetGlobalMutex(void)
{
 return GlobalMutex;
}

/// Метод доступ к мьютексу
UGenericMutex* URdkCoreManager::GetEngineMutex(void)
{
 if(MutexList.empty())
  return 0;
 return MutexList[0];
}

UGenericMutex* URdkCoreManager::GetEngineMutex(int index)
{
 if(index<0 || index>=int(MutexList.size()))
  return 0;

 return MutexList[index];
}

// Возвращает ссылку на указатель управляющего ядра
RDK::UELockPtr<RDK::UEngine> URdkCoreManager::GetEngineLock(void)
{
#ifdef RDK_ENGINE_UNLOCKED
 return RDK::UELockPtr<RDK::UEngine>(0,GetEngine());
#else
 return RDK::UELockPtr<RDK::UEngine>(MutexList[SelectedChannelIndex],GetEngine());
#endif
}

RDK::UELockPtr<RDK::UEngine> URdkCoreManager::GetEngineLock(int channel_index)
{
#ifdef RDK_ENGINE_UNLOCKED
 return RDK::UELockPtr<RDK::UEngine>(0,GetEngine(channel_index));
#else
 if(channel_index<0 || channel_index>=int(MutexList.size()))
  return RDK::UELockPtr<RDK::UEngine>(0,0);
 return RDK::UELockPtr<RDK::UEngine>(MutexList[channel_index],GetEngine(channel_index));
#endif
}

RDK::UELockPtr<RDK::UEngine> URdkCoreManager::GetEngineLockTimeout(unsigned timeout)
{
#ifdef RDK_ENGINE_UNLOCKED
 return RDK::UELockPtr<RDK::UEngine>(0,GetEngine());
#else
// UGenericMutexSharedLocker lock(GlobalMutex);
 return RDK::UELockPtr<RDK::UEngine>(MutexList[SelectedChannelIndex],GetEngine(),timeout);
#endif
}

RDK::UELockPtr<RDK::UEngine> URdkCoreManager::GetEngineLockTimeout(int channel_index, unsigned timeout)
{
#ifdef RDK_ENGINE_UNLOCKED
 return RDK::UELockPtr<RDK::UEngine>(0,GetEngine(channel_index));
#else
 if(channel_index<0 || channel_index>=int(MutexList.size()))
  return RDK::UELockPtr<RDK::UEngine>(0,0);
 return RDK::UELockPtr<RDK::UEngine>(MutexList[channel_index],GetEngine(channel_index),timeout);
#endif
}

// Возвращает ссылку на указатель среды выполнения
RDK::UELockPtr<RDK::UEnvironment> URdkCoreManager::GetEnvironmentLock(void)
{
#ifdef RDK_ENGINE_UNLOCKED
 return RDK::UELockPtr<RDK::UEnvironment>(0,GetEnvironment());
#else
// UGenericMutexSharedLocker lock(GlobalMutex);
 return RDK::UELockPtr<RDK::UEnvironment>(MutexList[SelectedChannelIndex],GetEnvironment());
#endif
}

RDK::UELockPtr<RDK::UEnvironment> URdkCoreManager::GetEnvironmentLock(int channel_index)
{
#ifdef RDK_ENGINE_UNLOCKED
 return RDK::UELockPtr<RDK::UEnvironment>(0,GetEnvironment(channel_index));
#else
 if(channel_index<0 || channel_index>=int(MutexList.size()))
  return RDK::UELockPtr<RDK::UEnvironment>(0,0);
 return RDK::UELockPtr<RDK::UEnvironment>(MutexList[channel_index],GetEnvironment(channel_index));
#endif
}

// Возвращает ссылку на указатель хранилища
RDK::UELockPtr<RDK::UStorage> URdkCoreManager::GetStorageLock(void)
{
#ifdef RDK_ENGINE_UNLOCKED
 return RDK::UELockPtr<RDK::UStorage>(0,GetStorage());
#else
// UGenericMutexSharedLocker lock(GlobalMutex);
 return RDK::UELockPtr<RDK::UStorage>(MutexList[SelectedChannelIndex],GetStorage());
#endif
}

RDK::UELockPtr<RDK::UStorage> URdkCoreManager::GetStorageLock(int channel_index)
{
#ifdef RDK_ENGINE_UNLOCKED
 return RDK::UELockPtr<RDK::UStorage>(0,GetStorage(channel_index));
#else
 if(channel_index<0 || channel_index>=int(MutexList.size()))
  return RDK::UELockPtr<RDK::UStorage>(0,0);
 return RDK::UELockPtr<RDK::UStorage>(MutexList[channel_index],GetStorage(channel_index));
#endif
}

// Возвращает указатель на текущую модель
RDK::UELockPtr<RDK::UContainer> URdkCoreManager::GetModelLock(void)
{
#ifdef RDK_ENGINE_UNLOCKED
 return RDK::UELockPtr<RDK::UContainer>(0,GetModel());
#else
// UGenericMutexSharedLocker lock(GlobalMutex);
 return RDK::UELockPtr<RDK::UContainer>(MutexList[SelectedChannelIndex],GetModel());
#endif
}

RDK::UELockPtr<RDK::UContainer> URdkCoreManager::GetModelLock(int channel_index)
{
#ifdef RDK_ENGINE_UNLOCKED
 return RDK::UELockPtr<RDK::UContainer>(0,GetModel(channel_index));
#else
 if(channel_index<0 || channel_index>=int(MutexList.size()))
  return RDK::UELockPtr<RDK::UContainer>(0,0);
 return RDK::UELockPtr<RDK::UContainer>(MutexList[channel_index],GetModel(channel_index));
#endif
}

RDK::UELockPtr<RDK::UContainer> URdkCoreManager::GetModelLockTimeout(unsigned timeout)
{
#ifdef RDK_ENGINE_UNLOCKED
 return RDK::UELockPtr<RDK::UContainer>(0,GetModel(SelectedChannelIndex));
#else
 return RDK::UELockPtr<RDK::UContainer>(MutexList[SelectedChannelIndex],GetModel(),timeout);
#endif
}

RDK::UELockPtr<RDK::UContainer> URdkCoreManager::GetModelLockTimeout(int channel_index, unsigned timeout)
{
#ifdef RDK_ENGINE_UNLOCKED
 return RDK::UELockPtr<RDK::UContainer>(0,GetModel(channel_index));
#else
 if(channel_index<0 || channel_index>=int(MutexList.size()))
  return RDK::UELockPtr<RDK::UContainer>(0,0);
 return RDK::UELockPtr<RDK::UContainer>(MutexList[channel_index],GetModel(channel_index), timeout);
#endif
}

// Возвращает указатель на текущую модель с shared (read-only) блокировкой
RDK::UESharedLockPtr<RDK::UContainer> URdkCoreManager::GetModelReadLock(void)
{
#ifdef RDK_ENGINE_UNLOCKED
 return RDK::UESharedLockPtr<RDK::UContainer>(0,GetModel());
#else
 return RDK::UESharedLockPtr<RDK::UContainer>(MutexList[SelectedChannelIndex],GetModel());
#endif
}

RDK::UESharedLockPtr<RDK::UContainer> URdkCoreManager::GetModelReadLock(int channel_index)
{
#ifdef RDK_ENGINE_UNLOCKED
 return RDK::UESharedLockPtr<RDK::UContainer>(0,GetModel(channel_index));
#else
 if(channel_index<0 || channel_index>=int(MutexList.size()))
  return RDK::UESharedLockPtr<RDK::UContainer>(0,0);
 return RDK::UESharedLockPtr<RDK::UContainer>(MutexList[channel_index],GetModel(channel_index));
#endif
}

RDK::UESharedLockPtr<RDK::UContainer> URdkCoreManager::GetModelReadLockTimeout(int channel_index, unsigned timeout)
{
#ifdef RDK_ENGINE_UNLOCKED
 return RDK::UESharedLockPtr<RDK::UContainer>(0,GetModel(channel_index));
#else
 if(channel_index<0 || channel_index>=int(MutexList.size()))
  return RDK::UESharedLockPtr<RDK::UContainer>(0,0);
 return RDK::UESharedLockPtr<RDK::UContainer>(MutexList[channel_index],GetModel(channel_index), timeout);
#endif
}

/// Метод прямой блокировки канала
int URdkCoreManager::LockChannel(int index)
{
 if(RdkCoreManager.LockerList[index])
  return RDK_E_CORE_LOCK_FAIL;

 if(!RdkCoreManager.LockerList[index])
  RdkCoreManager.LockerList[index]=new RDK::UELockPtr<RDK::UEngine>(RDK::GetEngineLock(index));//new UGenericMutexExclusiveLocker(RdkCoreManager.MutexList[index]);

 return RDK_SUCCESS;
}

/// Метод снятия прямой блокировки канала
int URdkCoreManager::UnLockChannel(int index)
{
 if(!RdkCoreManager.LockerList[index])
  return RDK_E_CORE_UNLOCK_FAIL;

 if(RdkCoreManager.LockerList[index])
 {
  delete RdkCoreManager.LockerList[index];//new UGenericMutexExclusiveLocker(RdkCoreManager.MutexList[index]);
  RdkCoreManager.LockerList[index]=0;
 }
 return RDK_SUCCESS;
}
// --------------------------

// --------------------------
/// Средства логгирования
// --------------------------
// Возвращает ссылку на указатель на логгер
RDK::UEPtr<RDK::UExceptionLogger>& URdkCoreManager::GetLogger(void)
{
 return Logger;
}

RDK::UEPtr<RDK::UExceptionLogger> URdkCoreManager::GetLogger(int channel_index)
{
 if(channel_index == RDK_SYS_MESSAGE)
  return &SystemLogger;

 if(channel_index == RDK_GLOB_MESSAGE)
  return &GlobalLogger;

 return LoggerList[channel_index];
}

/// Возвращает ссылку на системный логгер
RDK::UEPtr<RDK::UExceptionLogger> URdkCoreManager::GetSystemLogger(void)
{
 return &SystemLogger;
}

/// Возвращает указатель  на глобальный логгер (интегрирует информацию со всех логгеров)
RDK::UEPtr<RDK::UExceptionLogger> URdkCoreManager::GetGlobalLogger(void)
{
 return &GlobalLogger;
}
// --------------------------

// --------------------------
// Вспомогательные методы управления
// --------------------------
/// Меняет текущий выбраный канал
bool URdkCoreManager::SetSelectedChannelIndex(int channel_index)
{
// UGenericMutexExclusiveLocker lock(GlobalMutex);
 if(channel_index<0 || channel_index>=GetNumChannels())
  return false;

 SelectedChannelIndex=channel_index;
// ::SelectedEngineIndex=SelectedChannelIndex;
 /// Данные текущего выбранного канала
 Engine=EngineList[channel_index];
 Environment=EnvironmentList[channel_index];
 Storage=StorageList[channel_index];
 Logger=LoggerList[channel_index];

 return true;
}
// --------------------------

#endif
