/* ***********************************************************
@Copyright Alexsandr V. Bakhshiev, 2002.
E-mail:        alexab@ailab.ru
Url:           http://ailab.ru

This file is part of the project: RDK

File License:       New BSD License
Project License:    New BSD License
See file license.txt for more information
*********************************************************** */
#ifndef UANET_CPP
#define UANET_CPP

#include "UNet.h"
#include "UXMLEnvSerialize.h"
#include "UComponent.h"
// Включаем заголовок для доступа к TProjectLoadDiagnostics
#include "TProjectLoadDiagnostics.h"
#include <functional>

namespace RDK {

namespace {
struct DirectCopyBinding {
 NameT path,property;
 std::vector<std::pair<NameT,NameT>> sources;
};
std::vector<DirectCopyBinding> CaptureDirectCopyBindings(const UNet& root)
{
 std::map<const UIProperty*,std::pair<NameT,NameT>> endpoints;
 std::vector<std::pair<const UContainer*,NameT>> nodes;
 std::function<void(const UContainer&,const NameT&)> collect=[&](const UContainer& node,const NameT& path) {
  nodes.emplace_back(&node,path);
  for(const auto& entry:node.GetPropertiesList())endpoints.emplace(entry.second.Property.Get(),std::make_pair(path,entry.first));
  std::vector<NameT> names;node.GetComponentsList(names);
  for(const auto& name:names)collect(*node.GetComponent(name,true),path.empty()?name:path+"."+name);
 };
 collect(root,"");std::vector<DirectCopyBinding> bindings;
 for(const auto& node:nodes)for(const auto& entry:node.first->GetPropertiesList())
 {
  auto input=dynamic_cast<UIPropertyInput*>(entry.second.Property.Get());
  if(!input || !input->CanInspectDataSources() || !input->IsConnected() || input->UsesExternalDataSource())continue;
  auto connector=dynamic_cast<const UConnector*>(node.first);
  if(connector && connector->GetNumActiveInputs(entry.first)>0)continue; // GetLinks owns registered wiring.
  DirectCopyBinding binding{node.second,entry.first,{}};bool closed=true;
  for(auto source:input->GetDataSources())
  {
   auto found=endpoints.find(source);if(found==endpoints.end()){closed=false;break;}
   binding.sources.push_back(found->second);
  }
  if(closed && !binding.sources.empty())bindings.push_back(std::move(binding));
 }
 return bindings;
}
bool RestoreDirectCopyBindings(UEPtr<UContainer> root,const std::vector<DirectCopyBinding>& bindings)
{
 for(const auto& binding:bindings)
 {
  auto node=binding.path.empty()?root:root->GetComponentL(binding.path,true);if(!node)return false;
  auto input=dynamic_cast<UIPropertyInput*>(node->FindProperty(binding.property).Get());if(!input)return false;
  input->ResetPointer(-1,nullptr);
  for(std::size_t i=0;i<binding.sources.size();++i)
  {
   const auto& endpoint=binding.sources[i];auto source=endpoint.first.empty()?root:root->GetComponentL(endpoint.first,true);
   if(!source)return false;
   auto output=dynamic_cast<UIPropertyOutput*>(source->FindProperty(endpoint.second).Get());
   if(!output || !input->SetPointer(int(i),output))return false;
  }
 }
 return true;
}
}

/* *************************************************************************** */
// --------------------------
// Конструкторы и деструкторы
// --------------------------
UNet::UNet(void)
{
}

UNet::~UNet(void)
{
}
// --------------------------

// --------------------------
// Методы доступа к компонентам
// --------------------------
// Метод проверяет на допустимость объекта данного типа
// в качестве компоненты данного объекта
// Метод возвращает 'true' в случае допустимости
// и 'false' в случае некорректного типа
bool UNet::CheckComponentType(UEPtr<UContainer> comp) const
{
 return (dynamic_pointer_cast<UItem>(comp) ||
 dynamic_pointer_cast<UNet>(comp) || dynamic_pointer_cast<UConnector>(comp))?true:false;
}

bool UNet::ABuild(void)
{
    // Вызываем базовую реализацию
    if (!UModule::ABuild())
        return false;
    
    // Загружаем алиасы свойств из описания класса
    LoadPropertyAliasesFromDescription();
    
    return true;
}
// --------------------------

// --------------------------
// Скрытые методы управления компонентами
// --------------------------
// Выполняет завершающие пользовательские действия
// при добавлении дочернего компонента в этот объект
// Метод будет вызван только если comp был
// успешно добавлен в список компонент
bool UNet::AAddComponent(UEPtr<UContainer> comp, UEPtr<UIPointer> pointer)
{
 return true;
}

// Выполняет предварительные пользовательские действия
// при удалении дочернего компонента из этого объекта
// Метод будет вызван только если comp
// существует в списке компонент
bool UNet::ADelComponent(UEPtr<UContainer> comp)
{
 if(!comp->IsMoving())
 {
  if(dynamic_pointer_cast<UItem>(comp))
   static_pointer_cast<UItem>(comp)->DisconnectBy(this);
  else
  if(dynamic_pointer_cast<UNet>(comp))
   static_pointer_cast<UNet>(comp)->BreakLinks(this);
 }
 return true;
}
// --------------------------

// --------------------------
// Системные методы управления объектом
// --------------------------
UContainer* UNet::New(void)
{
 return new UNet;
}

// Копирует этот объект в 'target' с сохранением всех компонент
// и значений параметров
// Если 'stor' == 0, то создание объектов осуществляется
// в том же хранилище где располагается этот объект
bool UNet::Copy(UEPtr<UContainer> target, UEPtr<UStorage> stor, bool copystate) const
{
 ULinksList linkslist;
 ULinksList oldlinkslist;

 if(!dynamic_pointer_cast<UNet>(target))
  return false;

 const auto directBindings=CaptureDirectCopyBindings(*this);

 if(UItem::Copy(target,stor,copystate))
  {
   static_pointer_cast<UNet>(target)->BreakLinks();

   if(static_pointer_cast<UNet>(target)->CreateLinks(GetLinks(linkslist,const_cast<UNet*>(this))))
    return RestoreDirectCopyBindings(target,directBindings);
  }

 return false;
}

// Осуществляет освобождение этого объекта в его хранилище
// или вызов деструктора, если Storage == 0
void UNet::Free(void)
{
 UItem::Free();
}
// --------------------------

// ----------------------
// Методы управления связями
// ----------------------
bool UNet::CreateLink(const NameT &item, const NameT &item_index,
						const NameT &connector, const NameT &connector_index, int connector_c_index, bool forced_connect_same_item)
{
 return CreateLink(UStringLinkSide(item,item_index),UStringLinkSide(connector,connector_index, connector_c_index), forced_connect_same_item);
}

// Разрывает все связи между выходом элемента сети, 'itemid'
// и коннектором 'connectorid'
bool UNet::BreakLink(const NameT &itemname, const NameT &connectorname)
{
 UEPtr<UItem> item;
 UEPtr<UConnector> connector;
 if(itemname.size() == 0)
  item=this;
 else
  item=dynamic_pointer_cast<UItem>(GetComponentL(itemname,true));

 if(connectorname.size() == 0)
  connector=this;
 else
  connector=dynamic_pointer_cast<UConnector>(GetComponentL(connectorname,true));

 item->Disconnect(connector);

 return true;
}

// Разрывает все связи между выходом элемента сети и любыми коннекторами
bool UNet::BreakAllOutgoingLinks(const NameT &itemname)
{
 UEPtr<UItem> item;
 if(itemname.size() == 0)
  item=this;
 else
  item=dynamic_pointer_cast<UItem>(GetComponentL(itemname,true));

 if(!item)
  return false;
 item->DisconnectAll();

 return true;
}

bool UNet::BreakAllOutgoingLinks(const NameT &itemname, const NameT &item_property_name)
{
 UEPtr<UItem> item;
 if(itemname.size() == 0)
  item=this;
 else
  item=dynamic_pointer_cast<UItem>(GetComponentL(itemname,true));

 if(!item)
  return false;
 item->DisconnectAll(item_property_name);

 return true;
}

bool UNet::BreakLink(const NameT &itemname, const NameT &item_property_name,
						const NameT &connectorname, const NameT &connector_property_name, int connector_c_index)
{
 return BreakLink(UStringLinkSide(itemname,item_property_name), UStringLinkSide(connectorname,connector_property_name, connector_c_index));
}

// Разрывает все связи сети
// исключая ее внутренние связи и обратные связи
// brklevel - объект, относительно которого связи считаются внутренними
void UNet::BreakLinks(UEPtr<UContainer> brklevel)
{
 for(int i=0;i<NumComponents;i++)
  {
   if(dynamic_pointer_cast<UItem>(PComponents[i]))
	static_pointer_cast<UItem>(PComponents[i])->DisconnectBy(brklevel);
   else
   if(dynamic_pointer_cast<UNet>(PComponents[i]))
    static_pointer_cast<UNet>(PComponents[i])->BreakLinks(brklevel);
  }
}

// Разрывает заданные связи сети
bool UNet::BreakLinks(const ULinksList &linkslist)
{
 bool res=true;

 for(int i=0;i<linkslist.GetSize();i++)
  res&=BreakLink(linkslist[i]);

 return res;
}

// Разрывает все внутренние связи сети.
void UNet::BreakLinks(void)
{
 for(int i=0;i<NumComponents;i++)
  if(dynamic_pointer_cast<UNet>(PComponents[i]))
   static_pointer_cast<UNet>(PComponents[i])->BreakLinks();
  else
  {
   if(dynamic_pointer_cast<UItem>(PComponents[i]))
	static_pointer_cast<UItem>(PComponents[i])->DisconnectAll();
   if(dynamic_pointer_cast<UConnector>(PComponents[i]))
	static_pointer_cast<UConnector>(PComponents[i])->DisconnectAllItems();
   PComponents[i]->DisconnectPropertyDataSources();
  }

 DisconnectAll();
 DisconnectAllItems();
 DisconnectPropertyDataSources();
}
/*
// Разрывает связь ко входу connector_index коннектора 'connectorid'
void UNet::BreakConnectorLink(const NameT &connectorname, int connector_index)
{
 UEPtr<UItem> connector;
 if(connectorname.size() == 0)
  connector=this;
 else
  connector=dynamic_pointer_cast<UItem>(GetComponentL(connectorname,true));

 if(!connector)
 {
  LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("Connector not found: ")+connectorname);
  return;
 }

 if(connector->GetNumInputs() <= connector_index)
  return;

 const UCItem &item = connector->GetCItem(connector_index);

  if(!item.Item)
  {
   LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("Item not found: ")+item.Name);
   return;
  }

  UEPtr<UItem> ad_item=dynamic_cast<UItem*>(item.Item);

  if(!ad_item)
  {
   LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("Dynamic cast failed"));
   return;
  }

  ad_item->Disconnect(connector,item.Index, connector_index);
}

void UNet::BreakConnectorLink(const NameT &connectorname, const NameT &connector_index, int connector_c_index)
{
 UEPtr<UConnector> connector;
 if(connectorname.size() == 0)
  connector=this;
 else
  connector=dynamic_pointer_cast<UConnector>(GetComponentL(connectorname,true));

 if(!connector)
 {
  LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("Connector not found: ")+connectorname);
  return;
 }

 std::vector<UCItem> buffer;
 connector->GetCItem(connector_index, buffer);

 for(size_t i=0;i<buffer.size();i++)
 {
  if(!buffer[i].Item)
  {
   LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("Item not found: ")+buffer[i].Name);
   return;
  }

  buffer[i].Item->Disconnect(connector,buffer[i].Name, connector_index, connector_c_index);
 }
}
*/
// Проверяет, существует ли заданная связь
/*bool UNet::CheckLink(const ULongId &item_id, int item_index, const ULongId &conn_id, int conn_index)
{
 return CheckLink(ULinkSide(item_id,item_index),ULinkSide(conn_id,conn_index));
}*/
/*
bool UNet::CheckLink(const NameT &itemname, int item_index,
						const NameT &connectorname, int connector_index)
{
 return CheckLink(UStringLinkSide(itemname,item_index),UStringLinkSide(connectorname,connector_index));
}*/

bool UNet::CheckLink(const NameT &itemname, const NameT &item_property_name,
						const NameT &connectorname, const NameT &connector_property_name, int connector_c_index)
{
 return CheckLink(UStringLinkSide(itemname,item_property_name),UStringLinkSide(connectorname,connector_property_name, connector_c_index));
}

bool UNet::CheckLink(const NameT &itemname,const NameT &connectorname, int connector_c_index)
{
 UEPtr<UItem> item=dynamic_pointer_cast<UItem>(GetComponentL(itemname,true));
 UEPtr<UConnector> connector=dynamic_pointer_cast<UConnector>(GetComponentL(connectorname,true));
 if(!item)
 {
  LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("Item not found: ")+itemname);
  return false;
 }

 if(!connector)
 {
  LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("Connector not found: ")+connectorname);
  return false;
 }


 if(item->CheckLink(connector,connector_c_index))
  return true;

 return false;
}

bool UNet::SwitchOutputLinks(const UStringLinkSide &item1, const UStringLinkSide &item2)
{
 UEPtr<UItem> pitem1,pitem2;
 if(!CheckLongId(item1.Id))
  pitem1=this;
 else
  pitem1=dynamic_pointer_cast<UItem>(GetComponentL(item1.Id,true));

 if(!CheckLongId(item2.Id))
  pitem2=this;
 else
  pitem2=dynamic_pointer_cast<UItem>(GetComponentL(item2.Id,true));

 if(!pitem1)
 {
  LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("Item 1 not found: ")+item1.Name);
  return false;
 }

 if(!pitem2)
 {
  LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("Item 2 not found: ")+item2.Name);
  return false;
 }
	  /*
 UIProperty* property1(0);
 UIProperty* property2(0);
 pitem1->FindOutputProperty(item1.Name, property1);
 pitem2->FindOutputProperty(item2.Name, property2);

 UIPropertyOutput* output_property1(dynamic_cast<UIPropertyOutput*>(property1));
 UIPropertyOutput* output_property2(dynamic_cast<UIPropertyOutput*>(property2));

 if(!output_property1)
 {
  LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("Property 1 not found: ")+item1.Name);
  return false;
 }

 if(!output_property2)
 {
  LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("Property 2 not found: ")+item2.Name);
  return false;
 }
		 */
 int num_connectors1=pitem1->GetNumAConnectors(item1.Name);
 std::vector<UConnector*> conns;
 std::vector<std::string> conn_names;
 conn_names.reserve(num_connectors1);
 conns.reserve(num_connectors1);
 for(int i=0;i<num_connectors1;i++)
 {
  conns.push_back(pitem1->GetAConnectorByIndex(item1.Name, i));
  std::vector<UCLink> buffer;
  conns[i]->GetCLink(dynamic_pointer_cast<UItem>(pitem1), buffer);
  for(size_t j=0;j<buffer.size();j++)
   if(buffer[j].OutputName == item1.Name)
   {
	conn_names.push_back(buffer[j].InputName);
    break;
   }
 }

 pitem1->DisconnectAll(item1.Name);

 bool res(true);
 for(size_t i=0;i<conn_names.size();i++)
 {
  int c_index(-1);
  res &=pitem2->Connect(conns[i], item2.Name, conn_names[i], c_index);
 }

 return res;
}

bool UNet::SwitchOutputLinks(const NameT &itemname1, const NameT &output_name1,
						const NameT &itemname2, const NameT &output_name2)
{
 return SwitchOutputLinks(UStringLinkSide(itemname1,output_name1), UStringLinkSide(itemname2,output_name2));
}
// ----------------------


// --------------------------
// Методы сериализации компонент
// --------------------------
// Возвращает свойства компонента по идентификатору
bool UNet::GetComponentProperties(RDK::USerStorageXML *serstorage, unsigned int type_mask)
{
  if(!serstorage)
   return false;

  const RDK::UContainer::VariableMapT &props=GetPropertiesList();
  const std::vector<NameT>& order = GetPropertiesOrder();

  for(size_t oi = 0; oi < order.size(); ++oi)
  {
   RDK::UContainer::VariableMapCIteratorT I = props.find(order[oi]);
   if(I == props.end())
    continue;
   if(I->second.CheckMask(type_mask))
   {
	try
	{
	 GetProperty(I->first,serstorage);
	}
	catch(UIProperty::EPropertyError &exception)
	{
	 ProcessException(exception);
	}

	std::string paramname=I->first;//I->second.Property->GetName();
    if(serstorage->SelectNode(paramname))
    {
     serstorage->SetNodeAttribute("PType",sntoa(I->second.Type));
     serstorage->SetNodeAttribute("IoType",sntoa(I->second.Property->GetIoType()));
     serstorage->SelectUp();
	}
   }
  }

 return true;
}

// Возвращает выборочные свойства компонента по идентификатору
// Память для buffer должна быть выделена!
bool UNet::GetComponentSelectedProperties(RDK::USerStorageXML *serstorage)
{
  if(!serstorage)
   return false;

 return true;
}

// Возвращает свойства компонента по идентификатору с описаниями
// Память для buffer должна быть выделена!
bool UNet::GetComponentPropertiesEx(RDK::USerStorageXML *serstorage, unsigned int type_mask)
{
  if(!serstorage)
   return false;

  const RDK::UContainer::VariableMapT &props=GetPropertiesList();
  const std::vector<NameT>& order = GetPropertiesOrder();

  UEPtr<UContainerDescription> descr=dynamic_pointer_cast<UContainerDescription>(Storage->GetClassDescription(Storage->FindClassName(GetClass()),true));

  for(size_t oi = 0; oi < order.size(); ++oi)
  {
   RDK::UContainer::VariableMapCIteratorT I = props.find(order[oi]);
   if(I == props.end())
    continue;
   if(I->second.CheckMask(type_mask))
   {
	try
	{
	 GetProperty(I->first,serstorage);
	}
	catch(UIProperty::EPropertyError &exception)
	{
	 ProcessException(exception);
	}

	std::string paramname=I->first;//I->second.Property->GetName();
	if(serstorage->SelectNode(paramname))
	{
	 serstorage->SetNodeAttribute("PType",sntoa(I->second.Type));
     serstorage->SetNodeAttribute("IoType",sntoa(I->second.Property->GetIoType()));
	 if(descr)
	 {
	  serstorage->SetNodeAttribute("Header",descr->GetPropertyDescription(paramname).Header);
	 }
	 serstorage->SelectUp();
	}
   }
  }

 return true;
}


// устанавливает свойства компонента по идентификатору
int UNet::SetComponentProperties(RDK::USerStorageXML *serstorage)
{
  if(!serstorage)
   return 1;

  const RDK::UContainer::VariableMapT &props=GetPropertiesList();

  // Match native CopyProperties/GetComponentProperties: a mode setter can
  // change the representation or defaults of properties registered after it.
  // Map iteration (or XML node order) must not apply that setter last.
  const std::vector<NameT> order = GetPropertiesOrder();
  for(size_t oi = 0; oi < order.size(); ++oi)
  {
   RDK::UContainer::VariableMapCIteratorT I = props.find(order[oi]);
   if(I == props.end())
    continue;
   try
   {
	SetProperty(I->first,serstorage);
   }
   catch(UIProperty::EPropertyError &exception)
   {
	std::string value("<ZeroPtr>");
	if(serstorage)
	{
	 value=serstorage->GetNodeText();
	 if(value.empty())
	  serstorage->SaveFromNode(value);
	}

	LogMessageEx(RDK_EX_ERROR, __FUNCTION__, std::string("Error set property '")+GetFullName()+std::string(":")+I->first+std::string("' to ")+value+std::string(". Reason: ")+exception.what());
   }
   catch(UException &exception)
   {
	std::string value("<ZeroPtr>");
	if(serstorage)
	{
	 value=serstorage->GetNodeText();
	 if(value.empty())
	  serstorage->SaveFromNode(value);
	}

	LogMessageEx(RDK_EX_ERROR, __FUNCTION__, std::string("Error set property '")+GetFullName()+std::string(":")+I->first+std::string("' to ")+value+std::string(". Reason: ")+exception.what());
   }
   catch(std::exception &exception)
   {
	std::string value("<ZeroPtr>");
	if(serstorage)
	{
	 value=serstorage->GetNodeText();
	 if(value.empty())
	  serstorage->SaveFromNode(value);
	}

	LogMessageEx(RDK_EX_ERROR, __FUNCTION__, std::string("Error set property '")+GetFullName()+std::string(":")+I->first+std::string("' to ")+value+std::string(". Reason: ")+exception.what());
   }
   catch(...)
   {
	std::string value("<ZeroPtr>");
	if(serstorage)
	{
	 value=serstorage->GetNodeText();
	 if(value.empty())
	  serstorage->SaveFromNode(value);
	}

	LogMessageEx(RDK_EX_ERROR, __FUNCTION__, std::string("Error set property '")+GetFullName()+std::string(":")+I->first+std::string("' to ")+value+std::string(". Reason: Undefined exception"));
   }
  }
 return 0;
}


// Сохраняет все внутренние данные компонента, и всех его дочерних компонент, исключая
// переменные состояния в xml
bool UNet::SaveComponent(RDK::USerStorageXML *serstorage, bool links, unsigned int params_type_mask)
{
  if(!serstorage)
   return false;

  serstorage->AddNode(GetName());
  if(Storage)
   serstorage->SetNodeAttribute("Class",/*RDK::sntoa(cont->GetClass())*/Storage->FindClassName(GetClass()));

  unsigned int prop_type = 0x1;
  unsigned int prop_group = params_type_mask & 0xFFFF00;
  for(int i = 0; i < 5; i++)
  {
   prop_type = params_type_mask & (0x1 << i);
   if(prop_type)
   {
    serstorage->AddNode(UVariable::GetPropertyTypeNameByType(prop_type));
    if(!GetComponentProperties(serstorage, prop_type | prop_group))
    {
     serstorage->SelectUp();
     return false;
    }
    serstorage->SelectUp();
   }
  }
    /*
  serstorage->AddNode(UVariable::GetPropertyTypeNameByType(ptParameter));
  if(!GetComponentProperties(serstorage,params_type_mask))
  {
   serstorage->SelectUp();
   return false;
  }
  serstorage->SelectUp();
  */
  if(links)
  {
   serstorage->AddNode("Links");
   if(GetComponentInternalLinks(serstorage,0))
   {
    serstorage->SelectUp();
    return false;
   }

   serstorage->SelectUp();
  }

  // Сохраняем алиасы свойств
  if(!PropertyAliases.empty())
  {
   serstorage->AddNode("PropertyAliases");
   *serstorage << PropertyAliases;
   serstorage->SelectUp();
  }

  serstorage->AddNode("Components");
  for(int i=0;i<GetNumComponents();i++)
  {
   if(!dynamic_pointer_cast<RDK::UNet>(GetComponentByIndex(i))->SaveComponent(serstorage,false,params_type_mask))
   {
	std::string name;
	LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("Sub component not found: ")+GetFullName(name));
//	return false;
   }
  }
  serstorage->SelectUp();

  serstorage->SelectUp();

 return true;
}

/// Сохраняет полную структуру компонента
bool UNet::SaveComponentStructure(RDK::USerStorageXML *serstorage, bool links, unsigned int type_mask)
{
  if(!serstorage)
   return false;

  if(Storage)
   serstorage->SetNodeAttribute("Class",/*RDK::sntoa(cont->GetClass())*/Storage->FindClassName(GetClass()));

  unsigned int prop_type = 0x1;
  unsigned int prop_group = type_mask & 0xFFFF00;
  for(int i = 0; i < 5; i++)
  {
   prop_type = type_mask & (0x1 << i);
   if(prop_type)
   {
    serstorage->AddNode(UVariable::GetPropertyTypeNameByType(prop_type));
    if(!GetComponentProperties(serstorage, prop_type | prop_group))
    {
     serstorage->SelectUp();
     return false;
    }
    serstorage->SelectUp();
   }
  }
  /*
  serstorage->AddNode(UVariable::GetPropertyTypeNameByType(type_mask)); // ptParameter
  if(!GetComponentProperties(serstorage,type_mask))
  {
   serstorage->SelectUp();
   return false;
  }
  serstorage->SelectUp();
  */
  if(links)
  {
   serstorage->AddNode("Links");
   if(GetComponentInternalLinks(serstorage,0))
   {
    serstorage->SelectUp();
    return false;
   }
   serstorage->SelectUp();
  }

  serstorage->AddNode("Components");
  for(int i=0;i<GetNumComponents();i++)
  {
//   if(!serstorage->AddNode(GetComponentByIndex(i)->GetName()))
//    continue;
   if(!dynamic_pointer_cast<RDK::UNet>(GetComponentByIndex(i))->SaveComponent(serstorage,false,type_mask))
   {
	std::string name;
	LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("Sub component not found: ")+GetFullName(name));
//	return false;
   }
//   serstorage->SelectUp();
  }
  serstorage->SelectUp();


 return true;
}

// Загружает все внутренние данные компонента, и всех его дочерних компонент, исключая
// переменные состояния из xml
bool UNet::LoadComponent(RDK::USerStorageXML *serstorage, bool links, void* diagnostics)
{
  if(!serstorage)
   return false;

  // Приводим diagnostics к правильному типу для накопления ошибок
  TProjectLoadDiagnostics* diag = diagnostics ? static_cast<TProjectLoadDiagnostics*>(diagnostics) : nullptr;

  std::string name=serstorage->GetNodeAttribute("Class");
  UId id;
  try
  {
   id=Storage->FindClassId(name);
  }
  catch(UStorage::EClassNameNotExist &exception)
  {
   // Класс не существует - это критическая ошибка для корневого компонента
   std::string full_name;
   GetFullName(full_name);
   std::string error_msg = std::string("Component '") + serstorage->GetNodeName() + 
						   std::string("': Class '") + name + 
						   std::string("' does not exist in storage");
   LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, error_msg);
   if(diag)
   {
	diag->errors.push_back(full_name.empty() ? error_msg : full_name + std::string(": ") + error_msg);
   }
   ProcessException(exception);
   return false;
  }
  catch(UException &exception)
  {
   std::string full_name;
   GetFullName(full_name);
   std::string error_msg = std::string("Exception finding class '") + name + 
						   std::string("': ") + exception.what();
   LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, error_msg);
   if(diag)
   {
	diag->errors.push_back(full_name.empty() ? error_msg : full_name + std::string(": ") + error_msg);
   }
   ProcessException(exception);
   return false;
  }

  if(GetClass() != id)
  {
   std::string full_name;
   GetFullName(full_name);
   std::string error_msg = std::string("Wrong class id: expected ")+sntoa(GetClass())+std::string(" found ")+sntoa(id);
   LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, error_msg);
   if(diag)
   {
	diag->errors.push_back(full_name.empty() ? error_msg : full_name + std::string(": ") + error_msg);
   }
   return false;
  }

  SetName(serstorage->GetNodeName());

  // Full graph loading replaces the previous bindings. Detach them before
  // assigning local input values: connected properties otherwise keep reading
  // the old source while SetComponentProperties applies the saved document.
  // Use the same native detachment as Copy, retaining the existing property /
  // child construction order. LoadComponentProperties remains an overlay.
  DisconnectPropertyDataSources();

  for(unsigned int i=0, mask=1;i<7;i++, mask<<=1)
  {
   if(serstorage->SelectNode(UVariable::GetPropertyTypeNameByType(mask)))
   {
	try
	{
	 if(SetComponentProperties(serstorage))
	 {
	  std::string full_name;
	  LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("SetComponentProperties failed: ")+GetFullName(full_name));
//	  return false;
	 }
	}
	catch(UException &exception)
	{
	 ProcessException(exception);
    }
	serstorage->SelectUp();
   }
  }

  DelAllComponents();

  if(!serstorage->SelectNode("Components"))
  {
   LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("Components section not found"));
   return false;
  }
  UStorage* storage=GetStorage();
  // diag уже определен выше в начале функции
  
  for(int i=0;i<serstorage->GetNumNodes();i++)
  {
   serstorage->SelectNode(i);
   std::string nodename=serstorage->GetNodeName();
   name=serstorage->GetNodeAttribute("Class");
   try
   {
    id=Storage->FindClassId(name);
	
	// Проверяем, существует ли класс (FindClassId бросает исключение, но на всякий случай проверяем)
	if(id == 0 || id == ForbiddenId)
	{
	 std::string full_name;
	 GetFullName(full_name);
	 std::string error_msg = std::string("Component '") + nodename + 
							 std::string("': Class '") + name + 
							 std::string("' does not exist in storage (ID=0 or ForbiddenId)");
	 LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, error_msg);
	 if(diag)
	 {
	  diag->errors.push_back(full_name.empty() ? error_msg : full_name + std::string(": ") + error_msg);
	 }
	 serstorage->SelectUp();
	 continue;
	}
	
	// An embedded component already belongs to this container. Restore the
	// same instance that will be used by Build and Calculate.
	auto embedded=FindStaticComponent(name,nodename);
	UEPtr<UNet> newcont=embedded ? dynamic_pointer_cast<UNet>(embedded)
	                           : dynamic_pointer_cast<UNet>(storage->TakeObject(id));
	if(!newcont)
	{
	 std::string full_name;
	 GetFullName(full_name);
	 std::string error_msg = std::string("Component '") + nodename + 
							 std::string("' with class '") + name + 
							 std::string("' failed to create");
	 LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, error_msg);
	 if(diag)
	 {
	  diag->errors.push_back(full_name.empty() ? error_msg : full_name + std::string(": ") + error_msg);
	 }
	 serstorage->SelectUp();
	 continue;
	}
	
	if(!embedded)
	{
	 if(AddComponent(static_pointer_cast<UContainer>(newcont)) == ForbiddenId)
	 {
	  storage->ReturnObject(newcont);
	  std::string full_name;
	  GetFullName(full_name);
	  std::string error_msg = std::string("Component '") + nodename + 
							  std::string("' failed to add");
	  LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, error_msg);
	  if(diag)
	  {
	   diag->errors.push_back(full_name.empty() ? error_msg : full_name + std::string(": ") + error_msg);
	  }
	  serstorage->SelectUp();
	  continue;
	 }
	}

	if(!newcont->LoadComponent(serstorage,false, diagnostics))
	{
	 std::string tempname;
	 newcont->GetFullName(tempname);
	 std::string error_msg = std::string("LoadComponent failed: ") + tempname;
	 LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, error_msg);
	 if(diag)
	 {
	  diag->errors.push_back(error_msg);
	 }
//	 return false;
    }
   }
   catch(UStorage::EClassNameNotExist &exception)
   {
	// Специальная обработка для несуществующих классов
	std::string full_name;
	GetFullName(full_name);
	std::string error_msg = std::string("Component '") + nodename + 
							std::string("': Class '") + name + 
							std::string("' does not exist in storage");
	LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, error_msg);
	if(diag)
	{
	 diag->errors.push_back(full_name.empty() ? error_msg : full_name + std::string(": ") + error_msg);
	}
	ProcessException(exception);
	serstorage->SelectUp();
	continue;
   }
   catch(UException &exception)
   {
	std::string full_name;
	GetFullName(full_name);
	std::string error_msg = std::string("Exception loading component '") + nodename + 
							std::string("': ") + exception.what();
	LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, error_msg);
	if(diag)
	{
	 diag->errors.push_back(full_name.empty() ? error_msg : full_name + std::string(": ") + error_msg);
	}
	ProcessException(exception);
   }
   serstorage->SelectUp();
  }
  serstorage->SelectUp();

  if(links)
  {
   serstorage->SelectNode("Links");
   if(!SetComponentInternalLinks(serstorage,0, diagnostics))
	return false;
   serstorage->SelectUp();
  }

  // Загружаем алиасы свойств
  if(serstorage->SelectNode("PropertyAliases"))
  {
   *serstorage >> PropertyAliases;
   serstorage->SelectUp();
  }

 return true;
}


// Сохраняет все свойства компонента и его дочерних компонент в xml
bool UNet::SaveComponentProperties(RDK::USerStorageXML *serstorage, unsigned int type_mask)
{
  if(!serstorage)
   return false;

  serstorage->AddNode(GetName());
  serstorage->SetNodeAttribute("Class",Storage->FindClassName(GetClass()));
  unsigned int prop_type = 0x1;
  unsigned int prop_group = type_mask & 0xFFFF00;
  for(int i = 0; i < 5; i++)
  {
   prop_type = type_mask & (0x1 << i);
   if(prop_type)
   {
    serstorage->AddNode(UVariable::GetPropertyTypeNameByType(prop_type));
    if(!GetComponentProperties(serstorage, prop_type | prop_group))
    {
     serstorage->SelectUp();
     return false;
    }
    serstorage->SelectUp();
   }
  }
//  serstorage->AddNode(UVariable::GetPropertyTypeNameByType(type_mask));
//  if(!GetComponentProperties(serstorage,type_mask))
//   return false;
//  serstorage->SelectUp();

  serstorage->AddNode("Components");
  for(int i=0;i<GetNumComponents();i++)
  {
   try
   {
	if(!dynamic_pointer_cast<RDK::UNet>(GetComponentByIndex(i))->SaveComponentProperties(serstorage,type_mask))
	{
	 std::string name;
	 LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("SaveComponentProperties failed: ")+GetFullName(name));
//	 return false;
	}
   }
   catch (UException &exception)
   {
	ProcessException(exception);
   }
  }
  serstorage->SelectUp();

  serstorage->SelectUp();

 return true;
}

// Загружает все свойства компонента и его дочерних компонент из xml
bool UNet::LoadComponentProperties(RDK::USerStorageXML *serstorage)
{
  if(!serstorage)
   return false;

  std::string name=serstorage->GetNodeAttribute("Class");
  UId id=Storage->FindClassId(name);
  if(GetClass() != id)
  {
   LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("Wrong class id: expected ")+sntoa(GetClass())+std::string(" found ")+sntoa(id));
   return false;
  }

  for(unsigned int i=0, mask=1;i<7;i++, mask<<=1)
  {
   if(serstorage->SelectNode(UVariable::GetPropertyTypeNameByType(mask)))
   {
	try
	{
	 if(SetComponentProperties(serstorage))
	 {
	  std::string full_name;
	  LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("SetComponentProperties failed: ")+GetFullName(full_name));
//	  return false;
	 }
	}
	catch (UException &exception)
	{
	 ProcessException(exception);
    }
    serstorage->SelectUp();
   }
  }

  // A property overlay may omit children. Keep the cursor on this node
  // so the caller can return to the sibling list exactly once.
  if(!serstorage->SelectNode("Components"))
   return true;

  for(int i=0;i<GetNumComponents();i++)
  {
   if(!serstorage->SelectNode(GetComponentByIndex(i)->GetName()))
	continue;
   std::string nodename=serstorage->GetNodeName();
   try
   {
	if(!dynamic_pointer_cast<RDK::UNet>(GetComponentByIndex(i))->LoadComponentProperties(serstorage))
	{
	 std::string full_name;
	 LogMessageEx(RDK_EX_DEBUG, __FUNCTION__, std::string("LoadComponentProperties failed: ")+GetFullName(full_name));
//	 return false;
	}
   }
   catch (UException &exception)
   {
	ProcessException(exception);
   }
   serstorage->SelectUp();
  }
  serstorage->SelectUp();

 return true;
}

// Устанавливает значение свойства всем дочерним компонентам компонента stringid, производным от класса class_stringid
// включая этот компонент
void UNet::SetGlobalComponentPropertyValue(UId classid, const char *paramname, const char *buffer)
{
  if(classid == ForbiddenId)
   return;

  if(GetClass() == classid)
  {
   try
   {
	SetPropertyValue(paramname,buffer);
   }
   catch(UIProperty::EPropertyError &exception)
   {
	ProcessException(exception);
   }
  }

  for(int i=0;i<GetNumComponents();i++)
  {
   dynamic_pointer_cast<RDK::UNet>(GetComponentByIndex(i))->SetGlobalComponentPropertyValue(classid, paramname, buffer);
  }
}

// Устанавливает значение свойства всем дочерним компонентам компонента stringid, производным от класса class_stringid
// и владельцем, производным от класса 'class_owner_stringid' включая этот компонент
void UNet::SetGlobalOwnerComponentPropertyValue(UId classid, UId owner_classid, const char *paramname, const char *buffer)
{
  if(classid == ForbiddenId)
   return;

  if(GetClass() == classid && GetOwner() && GetOwner()->GetClass() == owner_classid)
  {
   try
   {
	SetPropertyValue(paramname,buffer);
   }
   catch(UIProperty::EPropertyError &exception)
   {
	ProcessException(exception);
   }
  }

  for(int i=0;i<GetNumComponents();i++)
  {
   dynamic_pointer_cast<RDK::UNet>(GetComponentByIndex(i))->SetGlobalOwnerComponentPropertyValue(classid, owner_classid, paramname, buffer);
  }
}

// Возращает все связи внутри компонента stringid в виде xml в буфер buffer
// Имена формируются до уровня компонента owner_level
// Если owner_level не задан, то имена формируются до уровня текущего компонента
int UNet::GetComponentInternalLinks(RDK::USerStorageXML *serstorage, RDK::UNet* owner_level)
{
  if(!serstorage)
   return 1;

  UStringLinksList linkslist;
  if(owner_level)
   GetLinks(linkslist, owner_level);
  else
   GetLinks(linkslist, this);


  *serstorage<<linkslist;
 return 0;
}

// Устанавливает все связи внутри компонента stringid из строки xml в буфере buffer
// Имена применяются до уровня компонента owner_level
// Если owner_level не задан, то имена применяются до уровня текущего компонента
int UNet::SetComponentInternalLinks(RDK::USerStorageXML *serstorage, RDK::UNet* owner_level, void* diagnostics)
{
  if(!serstorage)
   return 1;

  UStringLinksList linkslist;
  *serstorage>>linkslist;

  BreakLinks();
  CreateLinks(linkslist, owner_level, diagnostics);

 return true;
}

// Возращает все входные связи к компоненту stringid в виде xml в буфер buffer
// если 'sublevel' == -2, то возвращает связи всех элементов включая
// все вложенные сети и сам опрашиваемый компонент.
// если 'sublevel' == -1, то возвращает связи всех подсетей включая
// все вложенные сети.
// если 'sublevel' == 0, то возвращает связи подсетей только этой сети
// Имена формируются до уровня компонента owner_level
// Если owner_level не задан, то имена формируются до уровня текущего компонента
int UNet::GetComponentInputLinks(RDK::USerStorageXML *serstorage, RDK::UNet* owner_level, int sublevel)
{
  if(!serstorage)
   return 1;

  UStringLinksList linkslist;
//  cont->GetInputLinks(linkslist, cont);

  *serstorage<<linkslist;
 return 0;
}

// Возращает все выходные связи из компонента stringid в виде xml в буфер buffer
// если 'sublevel' == -2, то возвращает связи всех элементов включая
// все вложенные сети и сам опрашиваемый компонент.
// если 'sublevel' == -1, то возвращает связи всех подсетей включая
// все вложенные сети.
// если 'sublevel' == 0, то возвращает связи подсетей только этой сети
// Имена формируются до уровня компонента owner_level
// Если owner_level не задан, то имена формируются до уровня текущего компонента
int UNet::GetComponentOutputLinks(RDK::USerStorageXML *serstorage, RDK::UNet* owner_level, int sublevel)
{
  if(!serstorage)
   return 1;

  UStringLinksList linkslist;
//  cont->GetOutputLinks(linkslist, cont);

  *serstorage<<linkslist;
 return 0;
}

// Возращает все внешние связи c компонентом и его дочерними компонентами в виде xml в буфер buffer
// Информация о связях формируется относительно владельца компонента cont!
// Имена формируются до уровня компонента owner_level
// Если owner_level не задан, то имена формируются до уровня текущего компонента
int UNet::GetComponentPersonalLinks(RDK::USerStorageXML *serstorage, RDK::UNet* owner_level)
{
  if(!serstorage)
   return 1;

  UStringLinksList linkslist;
  if(owner_level)
   GetLinks(linkslist, owner_level, true, this);
  else
   GetLinks(linkslist, GetOwner(), true, this);

  *serstorage<<linkslist;
 return 0;
}

// Сохраняет внутренние данные компонента, и его _непосредственных_ дочерних компонент, исключая
// переменные состояния в xml
bool UNet::SaveComponentDrawInfo(RDK::USerStorageXML *serstorage)
{
  if(!serstorage)
   return false;

  serstorage->AddNode(GetName());
  serstorage->SetNodeAttribute("Class",Storage->FindClassName(GetClass()));

  serstorage->AddNode("Links");

  UStringLinksList linkslist;

  for(int i=0;i<GetNumComponents();i++)
  {
   UEPtr<UNet> sub_cont=static_pointer_cast<UNet>(GetComponentByIndex(i));
   sub_cont->GetLinks(linkslist, this, true, sub_cont);
  }
  *serstorage<<linkslist;
  serstorage->SelectUp();

  serstorage->AddNode("Components");
  for(int i=0;i<GetNumComponents();i++)
  {
   UEPtr<UNet> sub_cont=static_pointer_cast<UNet>(GetComponentByIndex(i));
   serstorage->AddNode(sub_cont->GetName());
   serstorage->SetNodeAttribute("Class",Storage->FindClassName(sub_cont->GetClass()));
   serstorage->AddNode("Parameters");
   try
   {
	if(!sub_cont->GetComponentProperties(serstorage,ptPubParameter))
	 return false;
   }
   catch (UException &exception)
   {
	ProcessException(exception);
   }
   serstorage->SelectUp();
   serstorage->SelectUp();
  }
  serstorage->SelectUp();

  serstorage->SelectUp();

 return true;
}
// --------------------------

// ----------------------
// Методы управления алиасами свойств вложенных компонентов
// ----------------------
bool UNet::AddPropertyAlias(const std::string& alias, const std::string& component_path,
                            const std::string& property_name, unsigned int property_type)
{
 // Проверяем, не существует ли уже такой алиас
 if(CheckPropertyAlias(alias))
 {
  LogMessageEx(RDK_EX_WARNING, __FUNCTION__, std::string("Property alias already exists: ") + alias);
  return false;
 }

 // Если тип не указан, пытаемся определить автоматически
 unsigned int detected_type = property_type;
 if(detected_type == 0)
 {
  detected_type = DetectPropertyType(component_path, property_name);
  if(detected_type == 0)
  {
   LogMessageEx(RDK_EX_WARNING, __FUNCTION__,
                std::string("Cannot detect property type for alias: ") + alias +
                std::string(" (") + component_path + "." + property_name + ")");
   return false;
  }
 }

 // Создаем и добавляем алиас
 UPropertyAlias new_alias(alias, component_path, property_name, detected_type);
 PropertyAliases[alias] = new_alias;

 return true;
}

void UNet::DelPropertyAlias(const std::string& alias)
{
 PropertyAliasMapIteratorT it = PropertyAliases.find(alias);
 if(it != PropertyAliases.end())
 {
  PropertyAliases.erase(it);
 }
}

void UNet::ClearPropertyAliases(void)
{
 PropertyAliases.clear();
}

bool UNet::CheckPropertyAlias(const std::string& alias) const
{
 return PropertyAliases.find(alias) != PropertyAliases.end();
}

const UPropertyAlias* UNet::GetPropertyAlias(const std::string& alias) const
{
 PropertyAliasMapCIteratorT it = PropertyAliases.find(alias);
 if(it != PropertyAliases.end())
 {
  return &(it->second);
 }
 return nullptr;
}

const UNet::PropertyAliasMapT& UNet::GetPropertyAliases(void) const
{
 return PropertyAliases;
}

void UNet::LoadPropertyAliasesFromDescription()
{
    if (!Storage)
        return;
    
    // Получаем описание класса
    std::string className = Storage->FindClassName(GetClass());
    if (className.empty())
        return;
    
    UEPtr<UContainerDescription> descr = Storage->GetClassDescription(className, true);
    if (!descr)
        return;
    
    // Получаем все алиасы из Favorites
    std::vector<std::pair<std::string, std::string>> aliases = descr->GetPropertyAliases();
    
    // Добавляем алиасы в UNet
    for (const auto& aliasPair : aliases)
    {
        const std::string& aliasName = aliasPair.first;
        const std::string& fullPath = aliasPair.second;
        
        // Разбираем путь на компонент и свойство
        std::string componentPath, propertyName;
        if (descr->ParseFavoritePath(fullPath, componentPath, propertyName))
        {
            // Определяем тип свойства автоматически
            unsigned int propertyType = DetectPropertyType(componentPath, propertyName);
            
            // Добавляем алиас (метод проверит, не существует ли уже такой алиас)
            AddPropertyAlias(aliasName, componentPath, propertyName, propertyType);
        }
    }
}

std::vector<UPropertyAlias> UNet::GetPropertyAliasesByType(unsigned int type_mask) const
{
 std::vector<UPropertyAlias> result;
 for(PropertyAliasMapCIteratorT it = PropertyAliases.begin(); it != PropertyAliases.end(); ++it)
 {
  if((it->second.PropertyType & type_mask) != 0)
  {
   result.push_back(it->second);
  }
 }
 return result;
}

bool UNet::CreateLinkByAlias(const std::string& item_alias, const std::string& connector_alias)
{
 // Разрешаем алиасы в полные пути
 std::string item_path = ResolveAlias(item_alias);
 std::string connector_path = ResolveAlias(connector_alias);

 // Получаем алиасы для определения имен свойств
 const UPropertyAlias* item_alias_ptr = GetPropertyAlias(item_alias);
 const UPropertyAlias* connector_alias_ptr = GetPropertyAlias(connector_alias);

 std::string item_comp_path, item_prop_name;
 std::string conn_comp_path, conn_prop_name;

 if(item_alias_ptr)
 {
  item_comp_path = item_alias_ptr->ComponentPath;
  item_prop_name = item_alias_ptr->PropertyName;
 }
 else
 {
  // Если алиас не найден, пробуем разбить как "component.property"
  size_t dot_pos = item_path.rfind('.');
  if(dot_pos != std::string::npos)
  {
   item_comp_path = item_path.substr(0, dot_pos);
   item_prop_name = item_path.substr(dot_pos + 1);
  }
  else
  {
   item_prop_name = item_path;
  }
 }

 if(connector_alias_ptr)
 {
  conn_comp_path = connector_alias_ptr->ComponentPath;
  conn_prop_name = connector_alias_ptr->PropertyName;
 }
 else
 {
  // Если алиас не найден, пробуем разбить как "component.property"
  size_t dot_pos = connector_path.rfind('.');
  if(dot_pos != std::string::npos)
  {
   conn_comp_path = connector_path.substr(0, dot_pos);
   conn_prop_name = connector_path.substr(dot_pos + 1);
  }
  else
  {
   conn_prop_name = connector_path;
  }
 }

 return CreateLink(item_comp_path, item_prop_name, conn_comp_path, conn_prop_name);
}

bool UNet::BreakLinkByAlias(const std::string& item_alias, const std::string& connector_alias)
{
 // Получаем алиасы для определения имен свойств
 const UPropertyAlias* item_alias_ptr = GetPropertyAlias(item_alias);
 const UPropertyAlias* connector_alias_ptr = GetPropertyAlias(connector_alias);

 std::string item_comp_path, item_prop_name;
 std::string conn_comp_path, conn_prop_name;

 if(item_alias_ptr)
 {
  item_comp_path = item_alias_ptr->ComponentPath;
  item_prop_name = item_alias_ptr->PropertyName;
 }
 else
 {
  std::string item_path = item_alias;
  size_t dot_pos = item_path.rfind('.');
  if(dot_pos != std::string::npos)
  {
   item_comp_path = item_path.substr(0, dot_pos);
   item_prop_name = item_path.substr(dot_pos + 1);
  }
  else
  {
   item_prop_name = item_path;
  }
 }

 if(connector_alias_ptr)
 {
  conn_comp_path = connector_alias_ptr->ComponentPath;
  conn_prop_name = connector_alias_ptr->PropertyName;
 }
 else
 {
  std::string connector_path = connector_alias;
  size_t dot_pos = connector_path.rfind('.');
  if(dot_pos != std::string::npos)
  {
   conn_comp_path = connector_path.substr(0, dot_pos);
   conn_prop_name = connector_path.substr(dot_pos + 1);
  }
  else
  {
   conn_prop_name = connector_path;
  }
 }

 return BreakLink(item_comp_path, item_prop_name, conn_comp_path, conn_prop_name);
}

std::string UNet::ResolveAlias(const std::string& alias) const
{
 const UPropertyAlias* alias_ptr = GetPropertyAlias(alias);
 if(alias_ptr)
 {
  return alias_ptr->GetFullPropertyPath();
 }
 return alias;
}

unsigned int UNet::DetectPropertyType(const std::string& component_path, const std::string& property_name) const
{
 // Получаем компонент по пути
 UEPtr<UContainer> comp;
 if(component_path.empty())
 {
  comp = const_cast<UNet*>(this);
 }
 else
 {
  comp = GetComponentL(component_path, true);
 }

 if(!comp)
 {
  return 0;
 }

 // Ищем свойство в компоненте
 UEPtr<UIProperty> prop = comp->FindProperty(property_name);
 if(!prop)
 {
  return 0;
 }

 // Получаем тип свойства из таблицы свойств
 const UContainer::VariableMapT& props = comp->GetPropertiesList();
 UContainer::VariableMapCIteratorT it = props.find(property_name);
 if(it != props.end())
 {
  return it->second.Type;
 }

 return 0;
}
// ----------------------


}
#endif

