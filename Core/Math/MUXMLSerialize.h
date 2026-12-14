/* ***********************************************************
@Copyright Alexsandr V. Bakhshiev, 2011.
E-mail:        alexab@ailab.ru
Url:           http://ailab.ru

This file is part of the project: RDK

File License:       New BSD License
Project License:    New BSD License
See file license.txt for more information
*********************************************************** */

#ifndef MUXML_SERIALIZE_H
#define MUXML_SERIALIZE_H

#include <vector>
#include <map>
//#include <strstream>
#include <sstream>
#include <iomanip>
#include <limits>
#include <type_traits>
#include "../Serialize/USerStorageXML.h"
#include "../Utilities/USupport.h"
#include "../Math/UMath.h"
#include "../Serialize/UXMLStdSerialize.h"

namespace RDK {

USerStorageXML& operator << (USerStorageXML& storage, const MMatrixSize &data);

USerStorageXML& operator >> (USerStorageXML& storage, MMatrixSize &data);

template<typename T, unsigned Rows>
USerStorageXML& operator << (USerStorageXML& storage, const MVector<T,Rows> &data)
{
 storage.SetNodeAttribute("Type",std::string("MVector<")+typeid(T).name()+">");
 storage.SetNodeAttribute("Size",sntoa(Rows));
 std::stringstream stream;
 stream.imbue(std::locale::classic());
 if constexpr (std::is_floating_point_v<T>)
  stream.precision(std::numeric_limits<T>::max_digits10);

 for(unsigned i=0;i<Rows;i++)
 {
  stream<<data.Data[i][0];
  if(i<Rows-1)
   stream<<" ";
 }

 storage.SetNodeText(stream.str());

 return storage;
}

template<class T>
inline constexpr bool XmlNumericMatrixElement = std::is_arithmetic_v<T> && !std::is_same_v<T,char> && !std::is_same_v<T,unsigned char> && !std::is_same_v<T,signed char>;

template<typename T, unsigned Rows>
std::enable_if_t<XmlNumericMatrixElement<T>,bool> ReadPropertyXml (USerStorageXML& storage, MVector<T,Rows> &data)
{
 std::vector<T> values;
 if(!ReadXmlNumbers(storage,Rows,values)) return false;
 for(unsigned i=0;i<Rows;++i) data.Data[i][0]=values[i];
 return true;
}

template<typename T, unsigned Rows>
USerStorageXML& operator >> (USerStorageXML& storage, MVector<T,Rows> &data)
{
 if constexpr (XmlNumericMatrixElement<T>)
 {
  ReadPropertyXml(storage,data);
 }
 else
 {
 std::string text=storage.GetNodeText();
 if constexpr (std::is_floating_point_v<T>)
  NormalizeDecimalSeparatorsInPlace(text);
 std::stringstream stream(text);
 stream.imbue(std::locale::classic());

 for(unsigned i=0;i<Rows;i++)
  stream>>data.Data[i][0];

 return storage;
 }
 return storage;
}

// MMatrix
template<typename T, unsigned Rows, unsigned Cols>
USerStorageXML& operator << (USerStorageXML& storage, const MMatrix<T,Rows,Cols> &data)
{
 std::stringstream stream;
 stream.imbue(std::locale::classic());
 if constexpr (std::is_floating_point_v<T>)
  stream.precision(std::numeric_limits<T>::max_digits10);
 storage.SetNodeAttribute("Type",std::string("MMatrix<")+typeid(T).name()+">");
 storage.SetNodeAttribute("Rows",sntoa(Rows));
 storage.SetNodeAttribute("Cols",sntoa(Cols));

 for(unsigned i=0;i<Rows;i++)
 {
  AppendMatrixTextRow(stream, (int)Cols, [&](unsigned j) { stream << data.Data[i][j]; });
  if(i+1<Rows)
   stream<<'\n';
 }

 storage.SetNodeText(stream.str());

 return storage;
}

template<typename T, unsigned Rows, unsigned Cols>
std::enable_if_t<XmlNumericMatrixElement<T>,bool> ReadPropertyXml (USerStorageXML& storage, MMatrix<T,Rows,Cols> &data)
{
 std::vector<T> values;
 if(!ReadXmlNumbers(storage,Rows*Cols,values)) return false;
 for(unsigned i=0;i<Rows;++i)
  for(unsigned j=0;j<Cols;++j) data.Data[i][j]=values[i*Cols+j];
 return true;
}

template<typename T, unsigned Rows, unsigned Cols>
USerStorageXML& operator >> (USerStorageXML& storage, MMatrix<T,Rows,Cols> &data)
{
 if constexpr (XmlNumericMatrixElement<T>)
 {
  ReadPropertyXml(storage,data);
 }
 else
 {
 std::string text=storage.GetNodeText();
 MatrixNodeTextTrimInPlace(text);
 if constexpr (std::is_floating_point_v<T>)
  NormalizeDecimalSeparatorsInPlace(text);
 std::stringstream stream(text);
 stream.imbue(std::locale::classic());

 for(unsigned i=0;i<Rows;i++)
 {
  for(unsigned j=0;j<Cols;j++)
  {
   stream>>data.Data[i][j];
  }
 }

 return storage;
 }
 return storage;
}


// MDVector
template<typename T>
USerStorageXML& operator << (USerStorageXML& storage, const MDVector<T> &data)
{
 std::stringstream stream;
 stream.imbue(std::locale::classic());
 if constexpr (std::is_floating_point_v<T>)
  stream.precision(std::numeric_limits<T>::max_digits10);

 storage.SetNodeAttribute("Type",std::string("MDVector<")+typeid(T).name()+">");
 int size=data.GetSize();
 storage.SetNodeAttribute("Size",sntoa(size));
 for(int i=0;i<data.GetRows();i++)
 {
  stream<<data.Data[i];
  if(i<data.GetRows()-1)
   stream<<" ";
 }

 storage.SetNodeText(stream.str());

 return storage;
}

template<typename T>
std::enable_if_t<XmlNumericMatrixElement<T>,bool> ReadPropertyXml (USerStorageXML& storage, MDVector<T> &data)
{
 std::vector<T> values;
 int count=0;
 if(!ParseXmlNumber(storage.GetNodeAttribute("Size"),count) ||
    !ReadXmlNumbers(storage,count,values)) return false;
 data.Resize(count);
 for(int i=0;i<count;++i) data.Data[i]=values[i];
 return true;
}

template<typename T>
USerStorageXML& operator >> (USerStorageXML& storage, MDVector<T> &data)
{
 if constexpr (XmlNumericMatrixElement<T>)
 {
  ReadPropertyXml(storage,data);
 }
 else
 {
 if(storage.GetNodeAttribute("Type") == "std::vector")
 {
  int size=0;
  size=RDK::atoi(storage.GetNodeAttribute("Size"));

  if(size == 0)
  {
   data.Resize(0);
   return storage;
  }

  data.Resize(size);
  for(int i=0;i<size;i++)
  {
   if(!storage.SelectNode("elem",i))
	return storage;
   operator >>(storage,data.Data[i]);
   storage.SelectUp();
  }
 }
 else
 {
  int size=0;
  size=RDK::atoi(storage.GetNodeAttribute("Size"));

  data.Resize(size);

  if(size>0)
  {
   std::string text=storage.GetNodeText();
   if constexpr (std::is_floating_point_v<T>)
    NormalizeDecimalSeparatorsInPlace(text);
   std::stringstream stream(text);
   stream.imbue(std::locale::classic());

   for(int i=0;i<data.GetRows();i++)
	stream>>data.Data[i];
  }
 }
 return storage;
 }
 return storage;
}

// MDMatrix
template<typename T>
USerStorageXML& operator << (USerStorageXML& storage, const MDMatrix<T> &data)
{
 storage.SetNodeAttribute("Type",std::string("MDMatrix<")+typeid(T).name()+">");
 int rows=data.GetRows();
 int cols=data.GetCols();
 storage.SetNodeAttribute("Rows",sntoa(rows));
 storage.SetNodeAttribute("Cols",sntoa(cols));

 std::stringstream stream;
 stream.imbue(std::locale::classic());
 if constexpr (std::is_floating_point_v<T>)
  stream.precision(std::numeric_limits<T>::max_digits10);

 for(int i=0;i<rows;i++)
 {
  AppendMatrixTextRow(stream, cols, [&](int j) { stream << data(i, j); });
  if(i+1<rows)
   stream<<'\n';
 }

 storage.SetNodeText(stream.str());

 return storage;
}

template<typename T>
std::enable_if_t<XmlNumericMatrixElement<T>,bool> ReadPropertyXml (USerStorageXML& storage, MDMatrix<T> &data)
{
 std::vector<T> values;
 int rows=0,cols=0;
 if(!ParseXmlNumber(storage.GetNodeAttribute("Rows"),rows) ||
    !ParseXmlNumber(storage.GetNodeAttribute("Cols"),cols) ||
    rows<0 || cols<0 || (cols && rows>std::numeric_limits<int>::max()/cols) ||
    !ReadXmlNumbers(storage,rows*cols,values)) return false;
 data.Resize(rows,cols);
 for(int i=0;i<rows*cols;++i) data.Data[i]=values[i];
 return true;
}

template<typename T>
USerStorageXML& operator >> (USerStorageXML& storage, MDMatrix<T> &data)
{
 if constexpr (XmlNumericMatrixElement<T>)
 {
  ReadPropertyXml(storage,data);
 }
 else
 {
 int rows=0;
 rows=RDK::atoi(storage.GetNodeAttribute("Rows"));
 int cols=0;
 cols=RDK::atoi(storage.GetNodeAttribute("Cols"));

 data.Resize(rows,cols);

 std::string text=storage.GetNodeText();
 MatrixNodeTextTrimInPlace(text);
 if constexpr (std::is_floating_point_v<T>)
  NormalizeDecimalSeparatorsInPlace(text);
 std::stringstream stream(text);
 stream.imbue(std::locale::classic());

 for(int i=0;i<rows;i++)
 {
  for(int j=0;j<cols;j++)
  {
   stream>>data.Data[i*cols+j];
  }
 }

 return storage;
 }
 return storage;
}
			/*

// MBorder
USerStorageXML& operator << (USerStorageXML& storage, const MBorder &data);
USerStorageXML& operator >> (USerStorageXML& storage, MBorder &data);


// MVertex
template<typename T, int Rows>
USerStorageXML& operator << (USerStorageXML& storage, const MVertex<T, Rows> &data)
{
 storage.SetNodeAttribute("Type","MVertex");
 storage.AddNode("Vertex");
 storage<<data.GetVertex();
 storage.SelectUp();

 storage.AddNode("Names");
 storage<<data.GetNames();
 storage.SelectUp();

 return storage;
}

template<typename T, int Rows>
USerStorageXML& operator >> (USerStorageXML& storage, MVertex<T, Rows> &data)
{
 //Временные переменные
 std::vector<MVector<T,Rows> > varVertexVector;
 std::vector<std::string> varNames;

// if(storage.GetNodeAttribute("Type") != "MVertex")
//  return storage;

 if(!storage.SelectNode("Vertex"))
  return storage;

 storage>>varVertexVector;
 data.SetVertexVector(varVertexVector);
 storage.SelectUp();

 if(!storage.SelectNode("Names"))
  return storage;

 storage>>varNames;
 data.SetNames(varNames);
 storage.SelectUp();

 return storage;

}
            */
// MGeometry
template<typename T, int Rows>
USerStorageXML& operator << (USerStorageXML& storage, const MGeometry<T, Rows> &data)
{
 storage.SetNodeAttribute("Type",std::string("MGeometry<")+typeid(T).name()+">");
 storage.AddNode("Vertices");
 storage<<data.GetVertices();
 storage.SelectUp();

 storage.AddNode("VerticesNames");
 storage<<data.GetVerticesNames();
 storage.SelectUp();

 storage.AddNode("Borders");
 storage<<data.GetBorders();
 storage.SelectUp();

 return storage;
}

template<typename T, int Rows>
USerStorageXML& operator >> (USerStorageXML& storage, MGeometry<T, Rows> &data)
{
 //Временные переменные
 std::vector<MVector<T,Rows> > varVertices;
 std::vector<std::string> varVerticesNames;
 std::vector<MBorder> varBorders;

// if(storage.GetNodeAttribute("Type") != "MGeometry")
//  return storage;

 if(!storage.SelectNode("Vertices"))
  return storage;

 storage>>varVertices;
 data.SetVertices(varVertices);
 storage.SelectUp();

 if(!storage.SelectNode("VerticesNames"))
  return storage;

 storage>>varVertices;
 data.SetVerticesNames(varVerticesNames);
 storage.SelectUp();

 if(!storage.SelectNode("Borders"))
  return storage;

 storage>>varBorders;
 data.SetBorders(varBorders);
 storage.SelectUp();

 return storage;

}

/*
/// Предупреждение: эта функция предполагает, что в строке содержится матрица
/// той же размерности, что и принимающая переменная
template<typename T>
bool VarFromStrRaw(const std::string &str, MDMatrix<T> &value)
{
 USerStorage xml;
 xml.Create("Value");
 xml.SetNodeAttribute("Rows",sntoa(value.GetRows()));
 xml.SetNodeAttribute("Cols",sntoa(value.GetCols()));
 xml.SetNodeText(str);
 xml>>value;
 return true;
}
*/

}
#endif

