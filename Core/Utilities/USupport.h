/* ***********************************************************
@Copyright Alexsandr V. Bakhshiev, 2005.
E-mail:        alexab@ailab.ru
Url:           http://ailab.ru

This file is part of the project: RDK

File License:       New BSD License
Project License:    New BSD License
See file license.txt for more information
*********************************************************** */
#ifndef USUPPORT_H
#define USUPPORT_H

#include <string>
#include <vector>
#include <sstream>
#include <iomanip>
#include <locale>
#include <limits>
#include <algorithm>
#include <ostream>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <clocale>
#include <charconv>
#include <cmath>
#include <type_traits>
#include <cctype>
#include <cwchar>
#include "UPtr.h"

#ifndef u_min
#define u_min(a,b) (a<b?a:b)
#endif

#ifndef u_max
#define u_max(a,b) (a>b?a:b)
#endif

#ifndef M_E
 #define M_E 2.71828182845904523536
#endif

#ifndef M_LOG2E
#define M_LOG2E 1.44269504088896340736
#endif

#ifndef M_LOG10E
#define M_LOG10E 0.434294481903251827651
#endif

#ifndef M_LN2
#define M_LN2 0.693147180559945309417
#endif

#ifndef M_LN10
#define M_LN10 2.30258509299404568402
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#ifndef M_PI_2
#define M_PI_2 1.57079632679489661923
#endif

#ifndef M_PI_4
#define M_PI_4 0.785398163397448309616
#endif

#ifndef M_1_PI
#define M_1_PI 0.318309886183790671538
#endif

#ifndef M_2_PI
#define M_2_PI 0.636619772367581343076
#endif

#ifndef M_2_SQRTPI
#define M_2_SQRTPI 1.12837916709551257390
#endif

#ifndef M_SQRT2
#define M_SQRT2 1.41421356237309504880
#endif

#ifndef M_SQRT1_2
#define M_SQRT1_2 0.707106781186547524401
#endif

#ifndef ISNAN
#define ISNAN(x) ((x) != (x))
#endif


namespace RDK {

using namespace std;

// Cистемные буферы
//extern string ustrbuf;
//extern wstring uwstrbuf;

/*
 Функции возвращают указатель на внутренний буфер
 Значение буфера изменяется при следующем вызове функции библиотеки
*/

/// Проверка на NaN
template<typename NumT>
bool is_nan(NumT n)
{
 return n != n;
}

/// Проверка на Inf
template<typename NumT>
bool is_inf(NumT n)
{
 return ((n==std::numeric_limits<NumT>::infinity()) || (n==-std::numeric_limits<NumT>::infinity()));
}

/// Force ASCII '.' after snprintf which may emit locale ',' for LC_NUMERIC.
inline void ForceCDecimalPointInPlace(char *buffer, int len)
{
 if(!buffer || len <= 0)
  return;
 for(int i = 0; i < len; ++i)
 {
  if(buffer[i] == ',')
   buffer[i] = '.';
 }
}

/// Accept both '.' and legacy locale ',' before strtod/wcstod.
inline void NormalizeDecimalSeparatorsInPlace(std::string &text)
{
 for(char &ch : text)
 {
  if(ch == ',')
   ch = '.';
 }
}

inline void NormalizeDecimalSeparatorsInPlace(std::wstring &text)
{
 for(wchar_t &ch : text)
 {
  if(ch == L',')
   ch = L'.';
 }
}

// Input has already been normalized. No change to the process locale.
inline bool ParseFloatToken(const char *&first, const char *last, double &value)
{
 const char *start = first;
 if(start != last && *start == '+')
 {
  ++start;
  if(start == last || *start == '-' || *start == '+') return false;
 }
 double parsed = 0;
 const auto result = std::from_chars(start, last, parsed);
 if(result.ec != std::errc() ||
    (result.ptr != last && !std::isspace(static_cast<unsigned char>(*result.ptr))))
  return false;
 first = result.ptr;
 value = parsed;
 return true;
}

template<class Char>
inline double ParseFloatLocaleIndependent(const Char *text, double fallback = 0.0)
{
 if(!text) return fallback;
 std::string normalized;
 for(; *text; ++text)
 {
  if(static_cast<unsigned>(*text) > 127) return fallback;
  normalized += *text == ',' ? '.' : static_cast<char>(*text);
 }
 const char *first = normalized.data(), *last = first + normalized.size();
 while(first != last && std::isspace(static_cast<unsigned char>(*first))) ++first;
 double value;
 if(!ParseFloatToken(first, last, value)) return fallback;
 while(first != last && std::isspace(static_cast<unsigned char>(*first))) ++first;
 return first == last ? value : fallback;
}

// Parse the exact destination type. Commit the result only after the last
// token has been validated. Avoid changing the process-wide locale.
template<class T>
inline bool ParseXmlNumberToken(const char *&p, const char *end, T &value)
{
 while(p != end && std::isspace(static_cast<unsigned char>(*p))) ++p;
 if(p == end) return false;
 if(*p == '+')
 {
  ++p;
  if(p == end || *p == '-' || *p == '+') return false;
 }
 std::conditional_t<std::is_same_v<T,bool>, int, T> temp{};
 auto result = std::from_chars(p, end, temp);
 if(result.ec != std::errc() ||
    (result.ptr != end && !std::isspace(static_cast<unsigned char>(*result.ptr))))
  return false;
 if constexpr (std::is_floating_point_v<T>)
    if(!std::isfinite(temp)) return false;
  value = static_cast<T>(temp);
 p = result.ptr;
 return true;
}

template<class T>
inline bool ParseXmlNumber(std::string text, T &value)
{
 if constexpr (std::is_floating_point_v<T>) NormalizeDecimalSeparatorsInPlace(text);
 const char *p = text.data(), *end = p + text.size();
 T parsed{};
 if(!ParseXmlNumberToken(p,end,parsed)) return false;
 while(p != end && std::isspace(static_cast<unsigned char>(*p))) ++p;
 if(p != end) return false;
 value = parsed;
 return true;
}

/// Trim legacy matrix node text (leading/trailing whitespace) before parse.
inline void MatrixNodeTextTrimInPlace(std::string &text)
{
 auto notSpace = [](unsigned char c) {
  return c != ' ' && c != '\t' && c != '\r' && c != '\n';
 };
 text.erase(text.begin(), std::find_if(text.begin(), text.end(), notSpace));
 text.erase(std::find_if(text.rbegin(), text.rend(), notSpace).base(), text.end());
}

/// Write one matrix row: v0\\tv1\\t... without trailing tab.
template<typename WriteFn>
inline void AppendMatrixTextRow(std::ostream &out, int cols, WriteFn writeCell)
{
 for(int j = 0; j < cols; ++j)
 {
  if(j > 0)
   out << '\t';
  writeCell(j);
 }
}

inline bool IsMatrixPropertyTypeName(const std::string &typeName)
{
 return typeName.find("MDMatrix") != std::string::npos
     || typeName.find("MMatrix") != std::string::npos;
}

/// Normalize matrix property text for GUI display/edit (trim + strip trailing tabs per line).
inline std::string NormalizeMatrixPropertyText(std::string text)
{
 MatrixNodeTextTrimInPlace(text);
 if(text.empty())
  return text;

 std::string result;
 result.reserve(text.size());
 std::size_t lineStart = 0;
 for(std::size_t i = 0; i <= text.size(); ++i)
 {
  if(i == text.size() || text[i] == '\n')
  {
   std::size_t lineEnd = i;
   while(lineEnd > lineStart && (text[lineEnd - 1] == '\t' || text[lineEnd - 1] == '\r'))
    --lineEnd;
   if(!result.empty())
    result += '\n';
   result.append(text, lineStart, lineEnd - lineStart);
   lineStart = i + 1;
  }
 }
 return result;
}

// Оптимизированные перегрузки для преобразования чисел в строку
// Для вещественных чисел используется максимальная точность для сохранения полной мантиссы

// Перегрузка для double - сохраняет полную мантиссу (17 значащих цифр)
inline string& ntoa(double n, string &buf)
{
 char buffer[64]; // Достаточно для double в любом формате
 int len = snprintf(buffer, sizeof(buffer), "%.17g", n);
 if(len < 0 || len >= (int)sizeof(buffer))
 {
  // Fallback на stringstream в случае ошибки
  basic_stringstream<char> stream;
  stream.imbue(std::locale::classic());
  stream << std::setprecision(17) << n;
  buf = stream.str();
 }
 else
 {
  ForceCDecimalPointInPlace(buffer, len);
  buf.assign(buffer, len);
 }
 return buf;
}

// Перегрузка для float - сохраняет полную мантиссу (9 значащих цифр)
inline string& ntoa(float n, string &buf)
{
 char buffer[64];
 int len = snprintf(buffer, sizeof(buffer), "%.9g", n);
 if(len < 0 || len >= (int)sizeof(buffer))
 {
  basic_stringstream<char> stream;
  stream.imbue(std::locale::classic());
  stream << std::setprecision(9) << n;
  buf = stream.str();
 }
 else
 {
  ForceCDecimalPointInPlace(buffer, len);
  buf.assign(buffer, len);
 }
 return buf;
}

// Перегрузка для long double - сохраняет полную мантиссу (21 значащая цифра)
inline string& ntoa(long double n, string &buf)
{
 char buffer[128]; // Больше места для long double
 int len = snprintf(buffer, sizeof(buffer), "%.21Lg", n);
 if(len < 0 || len >= (int)sizeof(buffer))
 {
  basic_stringstream<char> stream;
  stream.imbue(std::locale::classic());
  stream << std::setprecision(21) << n;
  buf = stream.str();
 }
 else
 {
  ForceCDecimalPointInPlace(buffer, len);
  buf.assign(buffer, len);
 }
 return buf;
}

// Перегрузки для целых чисел - используют быстрые методы
inline string& ntoa(int n, string &buf)
{
 char buffer[32];
 int len = snprintf(buffer, sizeof(buffer), "%d", n);
 buf.assign(buffer, len);
 return buf;
}

inline string& ntoa(unsigned int n, string &buf)
{
 char buffer[32];
 int len = snprintf(buffer, sizeof(buffer), "%u", n);
 buf.assign(buffer, len);
 return buf;
}

inline string& ntoa(long n, string &buf)
{
 char buffer[32];
 int len = snprintf(buffer, sizeof(buffer), "%ld", n);
 buf.assign(buffer, len);
 return buf;
}

inline string& ntoa(unsigned long n, string &buf)
{
 char buffer[32];
 int len = snprintf(buffer, sizeof(buffer), "%lu", n);
 buf.assign(buffer, len);
 return buf;
}

inline string& ntoa(long long n, string &buf)
{
 char buffer[32];
 int len = snprintf(buffer, sizeof(buffer), "%lld", n);
 buf.assign(buffer, len);
 return buf;
}

inline string& ntoa(unsigned long long n, string &buf)
{
 char buffer[32];
 int len = snprintf(buffer, sizeof(buffer), "%llu", n);
 buf.assign(buffer, len);
 return buf;
}

inline string& ntoa(short n, string &buf)
{
 char buffer[32];
 int len = snprintf(buffer, sizeof(buffer), "%d", (int)n);
 buf.assign(buffer, len);
 return buf;
}

inline string& ntoa(unsigned short n, string &buf)
{
 char buffer[32];
 int len = snprintf(buffer, sizeof(buffer), "%u", (unsigned int)n);
 buf.assign(buffer, len);
 return buf;
}

inline string& ntoa(char n, string &buf)
{
 char buffer[32];
 int len = snprintf(buffer, sizeof(buffer), "%d", (int)n);
 buf.assign(buffer, len);
 return buf;
}

inline string& ntoa(unsigned char n, string &buf)
{
 char buffer[32];
 int len = snprintf(buffer, sizeof(buffer), "%u", (unsigned int)n);
 buf.assign(buffer, len);
 return buf;
}

inline string& ntoa(bool n, string &buf)
{
 buf = n ? "1" : "0";
 return buf;
}

// Общий шаблон для остальных типов (fallback на stringstream)
template<typename CharT, typename NumT>
basic_string<CharT>& ntoa(NumT n, basic_string<CharT> &buf)
{
 basic_stringstream<CharT> stream;
 stream<<n;
 return buf=stream.str();
}

template<typename NumT>
string sntoa(NumT n)
{
 std::string res;
 return ntoa(n,res);
}

template<typename NumT>
wstring wntoa(NumT n)
{
 std::wstring res;
 return ntoa(n,res);
}

// Оптимизированная версия ntoa с заданной точностью
// Для вещественных чисел сохраняет полную мантиссу при digs >= необходимой точности

// Перегрузка для double с точностью
inline string& ntoa(double n, int digs, string &buf)
{
 char buffer[128];
 char format[32];
 if(digs >= 17)
 {
  // Используем максимальную точность для сохранения полной мантиссы
  int len = snprintf(buffer, sizeof(buffer), "%.17g", n);
  if(len < 0 || len >= (int)sizeof(buffer))
  {
   basic_stringstream<char> stream;
   stream.imbue(std::locale::classic());
   stream << std::setprecision(17) << n;
   buf = stream.str();
  }
  else
  {
   ForceCDecimalPointInPlace(buffer, len);
   buf.assign(buffer, len);
  }
 }
 else
 {
  snprintf(format, sizeof(format), "%%.%df", digs);
  int len = snprintf(buffer, sizeof(buffer), format, n);
  if(len < 0 || len >= (int)sizeof(buffer))
  {
   basic_stringstream<char> stream;
   stream.imbue(std::locale::classic());
   stream.width(digs);
   stream.fill('0');
   stream << std::fixed << std::setprecision(digs) << n;
   buf = stream.str();
  }
  else
  {
   ForceCDecimalPointInPlace(buffer, len);
   buf.assign(buffer, len);
  }
 }
 return buf;
}

// Перегрузка для float с точностью
inline string& ntoa(float n, int digs, string &buf)
{
 char buffer[128];
 char format[32];
 if(digs >= 9)
 {
  // Используем максимальную точность для сохранения полной мантиссы
  int len = snprintf(buffer, sizeof(buffer), "%.9g", n);
  if(len < 0 || len >= (int)sizeof(buffer))
  {
   basic_stringstream<char> stream;
   stream.imbue(std::locale::classic());
   stream << std::setprecision(9) << n;
   buf = stream.str();
  }
  else
  {
   ForceCDecimalPointInPlace(buffer, len);
   buf.assign(buffer, len);
  }
 }
 else
 {
  snprintf(format, sizeof(format), "%%.%df", digs);
  int len = snprintf(buffer, sizeof(buffer), format, n);
  if(len < 0 || len >= (int)sizeof(buffer))
  {
   basic_stringstream<char> stream;
   stream.imbue(std::locale::classic());
   stream.width(digs);
   stream.fill('0');
   stream << std::fixed << std::setprecision(digs) << n;
   buf = stream.str();
  }
  else
  {
   ForceCDecimalPointInPlace(buffer, len);
   buf.assign(buffer, len);
  }
 }
 return buf;
}

// Перегрузка для long double с точностью
inline string& ntoa(long double n, int digs, string &buf)
{
 char buffer[256];
 char format[32];
 if(digs >= 21)
 {
  // Используем максимальную точность для сохранения полной мантиссы
  int len = snprintf(buffer, sizeof(buffer), "%.21Lg", n);
  if(len < 0 || len >= (int)sizeof(buffer))
  {
   basic_stringstream<char> stream;
   stream.imbue(std::locale::classic());
   stream << std::setprecision(21) << n;
   buf = stream.str();
  }
  else
  {
   ForceCDecimalPointInPlace(buffer, len);
   buf.assign(buffer, len);
  }
 }
 else
 {
  snprintf(format, sizeof(format), "%%.%dLf", digs);
  int len = snprintf(buffer, sizeof(buffer), format, n);
  if(len < 0 || len >= (int)sizeof(buffer))
  {
   basic_stringstream<char> stream;
   stream.imbue(std::locale::classic());
   stream.width(digs);
   stream.fill('0');
   stream << std::fixed << std::setprecision(digs) << n;
   buf = stream.str();
  }
  else
  {
   ForceCDecimalPointInPlace(buffer, len);
   buf.assign(buffer, len);
  }
 }
 return buf;
}

// Перегрузки для целых чисел с шириной
inline string& ntoa(int n, int digs, string &buf)
{
 char buffer[64];
 char format[32];
 snprintf(format, sizeof(format), "%%0%dd", digs);
 int len = snprintf(buffer, sizeof(buffer), format, n);
 buf.assign(buffer, len);
 return buf;
}

inline string& ntoa(unsigned int n, int digs, string &buf)
{
 char buffer[64];
 char format[32];
 snprintf(format, sizeof(format), "%%0%du", digs);
 int len = snprintf(buffer, sizeof(buffer), format, n);
 buf.assign(buffer, len);
 return buf;
}

// Общий шаблон для остальных типов (fallback на stringstream)
template<typename CharT, typename NumT>
basic_string<CharT>& ntoa(NumT n, int digs, basic_string<CharT> &buf)
{
 basic_stringstream<CharT> stream;
 stream.width(digs);
 stream.fill('0');
 stream<<fixed<<setprecision(digs)<<n;
 return buf=stream.str();
}

template<typename NumT>
string sntoa(NumT n,int digs)
{
 string res;
 return ntoa(n,digs,res);
}

template<typename NumT>
wstring wntoa(NumT n,int digs)
{
 wstring res;
 return ntoa(n,digs,res);
}

// Функция, преобразующая число в шестнадцатиричную строку
template<typename CharT, typename NumT>
basic_string<CharT>& ntohex(NumT n, basic_string<CharT> &buf)
{
 basic_stringstream<CharT> stream;
 stream<<hex<<n;
 return buf=stream.str();
}

template<typename CharT, typename NumT>
basic_string<CharT>& ntohex(NumT n, int digs, basic_string<CharT> &buf)
{
 basic_stringstream<CharT> stream;
 stream.width(digs);
 stream.fill('0');
 stream<<hex<<fixed<<setprecision(digs)<<n;
 return buf=stream.str();
}


template<typename NumT>
string sntohex(NumT n)
{
 std::string res;
 return ntohex(n,res);
}

template<typename NumT>
string sntohex(NumT n, int digs)
{
 std::string res;
 return ntohex(n,digs, res);
}

template<typename NumT>
wstring wntohex(NumT n)
{
 std::wstring res;
 return ntohex(n,res);
}

template<typename NumT>
wstring wntohex(NumT n, int digs)
{
 std::wstring res;
 return ntohex(n,digs, res);
}

// Оптимизированная функция, преобразующая строку в вещественное число
// Сохраняет полную точность при десериализации; '.' и ',' принимаются.
template<typename CharT>
double atof(const std::basic_string<CharT> &str)
{
 return ParseFloatLocaleIndependent(str.c_str());
}

// Оптимизированная функция, преобразующая строку в целое число
template<typename CharT>
int atoi(const std::basic_string<CharT> &str)
{
 if(str.empty())
  return 0;
 // Используем стандартную функцию C для быстрого преобразования
 return std::atoi(str.c_str());
}

// Специализация для wstring
template<>
inline int atoi<wchar_t>(const std::basic_string<wchar_t> &str)
{
 if(str.empty())
  return 0;
 // Для wide string используем wcstol
 return (int)std::wcstol(str.c_str(), nullptr, 10);
}

// Функция, преобразующая шестнадцатиричную строку в целое число
template<typename CharT, typename T>
T hextoi(const std::basic_string<CharT> &str)
{
 basic_stringstream<CharT> stream(str);
 int res(0);
 stream>>hex>>res;
 return static_cast<T>(res);
}

// Выделяет дробную часть числа с точностью digs знаков после запятой
RDK_LIB_TYPE int fraction(double d, int digs);

// Разделяет строку на составлящие через сепаратор 'sep'
// Возвращает число полученных строк
template<typename CharT>
int separatestring(const basic_string<CharT> &str, vector<basic_string<CharT> > &output, CharT sep, int num=0, int *lastpos=0)
{
 if(lastpos) *lastpos=0;
 output.clear();
 if(str.empty())
  return 0;

 // Предварительно подсчитываем количество элементов для резервирования памяти
 typename basic_string<CharT>::size_type i=0, j=0;
 int count = 0;
 int nnum = (num>0) ? num-1 : 0;
 
 // Первый проход - подсчет элементов
 while(i != string::npos && (nnum>=0))
 {
  i = str.find_first_of(sep, j);
  if(i == j)
  {
   j++;
   continue;
  }
  ++count;
  if(num)
   nnum--;
  if(i == string::npos)
   break;
  j = i + 1;
  if(j >= str.size())
   break;
 }
 
 // Резервируем память
 output.reserve(count);
 
 // Второй проход - заполнение вектора
 i = 0;
 j = 0;
 nnum = (num>0) ? num-1 : 0;
 int size = 0;
 
 while(i != string::npos && (nnum>=0))
 {
  i = str.find_first_of(sep, j);
  if(i == j)
  {
   j++;
   continue;
  }
  
  ++size;
  if(num)
   nnum--;
  if(i == string::npos)
   output.push_back(str.substr(j));
  else
   output.push_back(str.substr(j, i-j));
  j = i + 1;
  if(j >= str.size())
   break;
 }

 if(lastpos) *lastpos = int(i);

 return size;
}

template<typename CharT>
std::basic_string<CharT> concat_strings(const std::vector<std::basic_string<CharT> > &elements,
                           const std::basic_string<CharT> &separator)
{
 if (!elements.empty())
 {
  std::basic_stringstream<CharT> ss;
  typename std::vector<std::basic_string<CharT> >::const_iterator it = elements.begin();
  while (true)
  {
   ss << *it++;
   if (it != elements.end())
    ss << separator;
   else
    return ss.str();
  }
 }
 return "";
}

/// Возвращает время в виде понятной строки вида YYYY.MM.DD HH:MM:SS
RDK_LIB_TYPE std::string get_text_time(time_t time_data, char date_sep='.', char time_sep=':');

/// Возвращает время в виде понятной строки вида YYYYy MMm DDd HHh MMm SS:MSMSs из времени в секундах
/// отображает только те элементы времени, которые необходимы
/// Если is_full_time==true то время выводится полностью всегда
RDK_LIB_TYPE std::string get_text_time_from_seconds(double time_data, char date_sep='.', char time_sep=':', bool is_full_time=false);

// Возвращает время в виде понятной строки вида YYYY/MM/DD HH:MM:SS,MS + добавочная строка additional_line
//std::string get_text_current_time(char date_sep='/', char time_sep=':', char m_sec_sep=',', std::string additional_line="GMT+04:00");

// Конвертация string<->wstring
// !!! Платформенно-зависимая реализация !!!
// Копипаста с http://habrahabr.ru/blogs/cpp/112997/
//@brief Сужает широкую строку, используя локализацию loc
//   @return Возвращает суженную строку или пустую суженную строку, в
//   случае. если возникла ошибка
//RDK_LIB_TYPE std::string& narrow(const std::wstring& wstr, const std::locale& loc, std::string &result);
//RDK_LIB_TYPE std::string& narrow(const std::wstring& wstr, std::string &result, unsigned codepage);

//std::string narrow2(const std::wstring& wstr);

//@brief Расширяет строку, используя локализацию loc
//   @return Возвращает расширенную строку или пустую расширенную строку, в
//   случае, если возникла ошибка.
//RDK_LIB_TYPE std::wstring& widen(const std::string& str, const std::locale& loc, std::wstring &result);
//RDK_LIB_TYPE std::wstring& widen(const std::string& str, std::wstring &result, unsigned codepage);

//std::wstring widen2(const std::string& str);

/// From http://stackoverflow.com/questions/1903954/is-there-a-standard-sign-function-signum-sgn-in-c-c
#if __cplusplus >= 201103L
#include <type_traits>

template <typename T>
inline int signum(T x, std::false_type is_signed)
{
 return T(0) < x;
}

template <typename T>
inline int signum(T x, std::true_type is_signed)
{
 return (T(0) < x) - (x < T(0));
}

template <typename T>
inline int signum(T x)
{
 return signum(x, std::is_signed<T>());
}
#else
template <typename T>
inline int signum(T x)
{
 return (x>0)?1:((x<0)?-1:0);
}
#endif

/// Обрезает лидирующие и завершающие пробелы в строке
RDK_LIB_TYPE std::string trim_spaces(const std::string &str);

/// Извлекает путь из полного имени файла
RDK_LIB_TYPE std::string extract_file_path(const std::string& full_name);

/// Извлекает имя файла из полного имени файла
RDK_LIB_TYPE std::string extract_file_name(const std::string& full_name);

/// Извлекает имя файла из полного имени файла исключая расширение
RDK_LIB_TYPE std::string extract_file_name_wo_ext(const std::string& full_name);

/// Извлекает расширение файла из имени файла
RDK_LIB_TYPE std::string extract_file_ext(const std::string& full_name);

/// Модифицирует имя файла так, чтобы оно стало относительным относительно заданного пути
RDK_LIB_TYPE string relative_file_path(const string &path, const string &relative_path_base);

/// Заменяет все вхождения подстроки find_str на подстроку replace_str
RDK_LIB_TYPE string replace_substring(const string &src, const string &find_str, const string &replace_str);



/// Загружает файл в строку
RDK_LIB_TYPE bool LoadFile(const std::string &file_name, std::string &buffer);
RDK_LIB_TYPE bool LoadFileBin(const std::string &file_name, std::vector<uint8_t> &buffer);

/// Сохраняет файл из строки
RDK_LIB_TYPE bool SaveFile(const std::string &file_name, const std::string &buffer);
RDK_LIB_TYPE bool SaveFileBin(const std::string &file_name, const std::vector<uint8_t> &buffer);

}
#endif



