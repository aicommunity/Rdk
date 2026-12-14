#include "UEngineControlQt.h"
#include <QTimerEvent>
#ifdef QT_GUI_LIB
#include <UVisualControllerWidget.h>
#endif
#include "../../Deploy/Include/rdk_logging.h"

UEngineControlQt::UEngineControlQt(QObject *parent):
    QObject(parent)
{
    timer = new QBasicTimer();
    //connect(timer, SIGNAL(timeout()), this, SLOT(timerEvent()));
    UpdateInterval = 30;
}

UEngineControlQt::~UEngineControlQt()
{
    timer->stop();
    delete timer;
}

void UEngineControlQt::StartChannel(int channel_index)
{
    RDK::UEngineControl::StartChannel(channel_index);
    switch(GetThreadMode())
    {
    case 0:
        #ifdef QT_GUI_LIB
        UVisualControllerWidget::CalculationModeFlag=true;
        #endif
        // Оптимизация: увеличен минимальный интервал с 1 мс до 16 мс для снижения нагрузки на UI поток
        // 16 мс соответствует ~60 FPS, что достаточно для плавного обновления интерфейса
        timer->start(16, this);
        break;

    case 1:
        #ifdef QT_GUI_LIB
        UVisualControllerWidget::CalculationModeFlag=true;
        #endif
        timer->start(GetApplication()->GetProjectConfig().MTUpdateInterfaceInterval, this);
        break;
    }
}

void UEngineControlQt::PauseChannel(int channel_index)
{
    RDK::UEngineControl::PauseChannel(channel_index);
    if (GetThreadMode() == 0 || workersIdle())
        endUpdates();
}

bool UEngineControlQt::workersIdle()
{
    for (int i = 0; i < GetApplication()->GetNumChannels(); ++i)
    {
        auto *worker = GetEngineThread(i);
        if (worker && (worker->IsCalcStarted() || !worker->WaitForCalculationComplete(0)))
            return false;
    }
    return true;
}

void UEngineControlQt::endUpdates()
{
    timer->stop();
#ifdef QT_GUI_LIB
    UVisualControllerWidget::CalculationModeFlag = false;
#endif
}

void UEngineControlQt::timerEvent(QTimerEvent *event)
{
 if (!timer->isActive() || event->timerId() != timer->timerId())
     return;
 try
 {
  TimerExecute();
  // Workers pause themselves at their time limit. Do the final refresh
  // on the GUI thread only after the last callback has returned.
  if (!timer->isActive())
      return;
  if (GetThreadMode() == 1)
  {
      if (!workersIdle())
          return;
  }
  else
  {
      for (int i = 0; i < GetApplication()->GetNumChannels(); ++i)
      {
          auto env = RDK::GetEnvironmentLock(i);
          if (env && !env->IsCalcFinished())
              return;
      }
  }
  endUpdates();
  RDK::UIVisualControllerStorage::UpdateInterface(true);
 }
 catch(RDK::UException &ex)
 {
  RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UEngineControlQt::TimerTimer - ")+ex.what()).c_str());
 }
 catch(std::exception &ex)
 {
  RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, (std::string("UEngineControlQt::TimerTimer - ")+ex.what()).c_str());
 }
 catch(...)
 {
  RDK::Logging::ChannelLog(RDK_GLOB_MESSAGE, RDK_EX_FATAL, "UEngineControlQt::TimerTimer - unhandled exception");
 }
}
