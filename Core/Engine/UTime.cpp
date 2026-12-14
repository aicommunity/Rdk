#ifndef UTIME_CPP
#define UTIME_CPP

#include "UTime.h"

namespace RDK {

UTime DefaultTimeStep=(UTime)2000;

// --------------------------
// Конструкторы и деструкторы
// --------------------------
UTimeControl::UTimeControl(void)
{
 // Текущее время модели
 Time=0;
 DoubleTime=0;

 // Реальное время
 RealTime=0;
 DoubleRealTime=0;

 // Мгновенный шаг в реальном времени
 RealTimeStep=1;
 DoubleRealTimeStep=1.0e-6;

 // Текущее время внешних источников данных в микросекундах
// SourceTime=0;

 // Текущее время внешних источников данных в секундах
 DoubleSourceTime=0;

 // Мгновенный шаг во времени внешних источников данных в микросекундах
// SourceTimeStep=1;

 // Мгновенный шаг во времени внешних источников данных в секундах
 DoubleSourceTimeStep=1.0e-6;

 SourceStartGlobalTime=0;
 SourceCurrentGlobalTime=0;
 SourceStartLocalTime=0;
 SourceCurrentLocalTime=0;
 ModelStartSecondTime=0.0;
 StepStartSecondTime=0.0;
}

UTimeControl::~UTimeControl(void)
{

}
// --------------------------

// --------------------------
// Методы управления глобальными свойствами
// --------------------------
/// Время начала расчета в днях (по времени источника данных)
double UTimeControl::GetSourceStartGlobalTime(void) const
{
 return SourceStartGlobalTime;
}

bool UTimeControl::SetSourceStartGlobalTime(double value)
{
 SourceStartGlobalTime=value;
 return true;
}

/// Текущее время источника данных в днях
// Реализация перенесена в заголовочный файл как inline

bool UTimeControl::SetSourceCurrentGlobalTime(double value)
{
 SourceCurrentGlobalTime=value;
 return true;
}

/// Текущее время в днях
double UTimeControl::GetSourceStartLocalTime(void) const
{
 return SourceStartLocalTime;
}

bool UTimeControl::SetSourceStartLocalTime(double value)
{
 SourceStartLocalTime=value;
 return true;
}

/// Текущее время в днях
double UTimeControl::GetSourceCurrentLocalTime(void) const
{
 return SourceCurrentLocalTime;
}

bool UTimeControl::SetSourceCurrentLocalTime(double value)
{
 SourceCurrentLocalTime=value;
 return SetRealTime(ULongTime((SourceCurrentLocalTime-SourceStartLocalTime)*1000000.0));
}

/// Текущее время в миллисекундах
ULongTime UTimeControl::GetSourceCurrentLocalTimeMs(void) const
{
 return ULongTime(SourceCurrentLocalTime*1000);
}
// --------------------------

// --------------------------
// Методы управления глобальными свойствами
// --------------------------
// Возвращает текущее время модели
// Реализация перенесена в заголовочный файл как inline

// Устанавливает текущее время модели
bool UTimeControl::SetTime(ULongTime value)
{
 Phase=PhaseRate=0;

 Time=value;
 DoubleTime=Time/1000000.0;
 return true;
}

// Увеличивает время модели на заданную величину
bool UTimeControl::IncreaseModelTime(ULongTime value)
{
 if(!Phase) return SetTime(Time+value);
 Time+=value;
 DoubleTime=(Time+double(Phase)/PhaseRate)/1000000.0;
 return true;
}

// Увеличивает время модели на заданную величину при заданном шаге вычислений
// в тысячных долях секунды
bool UTimeControl::IncreaseModelTimeByStep(ULongTime step)
{
 if(!step) return false;
 if(!FractionalModelTime) return IncreaseModelTime(1000000/step);
 // Model frequency is UTime (32 bits). Rebase the fraction on a rate
 // change, rounding only once at the transition.
 if(step>0xffffffffULL) return false;
 if(PhaseRate && PhaseRate!=step)
  Phase=(Phase*step+PhaseRate/2)/PhaseRate;
 PhaseRate=step;
 Phase+=1000000;
 Time+=Phase/step;
 Phase%=step;
 DoubleTime=(Time+double(Phase)/step)/1000000.0;
 return true;
}

void UTimeControl::SetFractionalModelTime(bool enabled)
{
 if(FractionalModelTime==enabled) return;
 FractionalModelTime=enabled;
 SetTime(Time);
}

// Возвращает реальное время
const ULongTime& UTimeControl::GetRealTime(void) const
{
 return RealTime;
}

const double& UTimeControl::GetDoubleRealTime(void) const
{
 return DoubleRealTime;
}

// Устанавливает реальное время
bool UTimeControl::SetRealTime(ULongTime value)
{
 RealTimeStep=value-RealTime;
 if(RealTimeStep == 0)
  RealTimeStep=1;

 DoubleRealTimeStep=RealTimeStep/1.0e6;

 RealTime=value;
 DoubleRealTime=RealTime/1000000.0;
 return true;
}

// Увеличивает реальное время на заданную величину
bool UTimeControl::IncreaseRealTime(ULongTime value)
{
 return SetRealTime(RealTime+value);
}

// Возвращает мгновенный шаг в реальном времени
const ULongTime& UTimeControl::GetRealTimeStep(void) const
{
 return RealTimeStep;
}

const double& UTimeControl::GetDoubleRealTimeStep(void) const
{
 return DoubleRealTimeStep;
}
// --------------------------

// --------------------------
/// Методы доступа к текущему времени расчета от начала времен в днях
// --------------------------
/// Возвращает текущее время от начала времен в днях
/// Принимает аргументом текущее локальное время в секундах или миллисекундах
double UTimeControl::CalcCurrentGlobalTime(double current_local_time) const
{
 return SourceCurrentGlobalTime+(current_local_time-SourceCurrentLocalTime)/86400.0;
}

double UTimeControl::CalcCurrentGlobalTime(ULongTime current_local_time) const
{
 return SourceCurrentGlobalTime+(double(current_local_time)/1000.0-SourceCurrentLocalTime)/86400.0;
}
// --------------------------


}

#endif

