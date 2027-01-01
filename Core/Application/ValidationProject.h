#pragma once
// Private to UApplication.cpp. Copy only referenced RDK documents. A failed
// copy must never turn --check-config into an open/autosave of the original.
#include "ProjectReferences.h"
#include <random>

namespace RDK::project_files
{
namespace {
class ValidationProject
{
 fs::path directory;
 std::map<std::string,std::string> labels;
 Documents originals;

 void copy(const fs::path& source,const std::string& alias)
 {
  const auto& expected=originals.try_emplace(source,fingerprint(source)).first->second;
  if(!expected)return; // Preserve ordinary missing-file diagnostics.
  if(!fs::copy_file(source,directory/alias) || fingerprint(directory/alias)!=expected)
   throw std::runtime_error("Cannot copy project document for validation");
#ifdef _WIN32
  fs::permissions(directory/alias,fs::perms::owner_write,fs::perm_options::add);
#endif
 }

 void field(USerStorageXML& xml,ReferencePaths& paths,const std::string& key)
 {
  if(xml.GetNumNodes(key)>1)throw std::runtime_error("Duplicate project reference");
  const auto name=xml.ReadString(key,"");
  if(name.empty())return;
  const auto alias="validation-"+std::to_string(labels.size())+".xml";
  copy(paths.bind(name),alias);
  labels.emplace(alias,name);
  xml.WriteString(key,alias);
 }

public:
 ValidationProject()=default;
 ValidationProject(const ValidationProject&)=delete;
 ValidationProject& operator=(const ValidationProject&)=delete;
 ~ValidationProject()
 {
  std::error_code ec;
  if(!directory.empty())fs::remove_all(directory,ec);
 }

 std::string make(const std::string& file)
 {
  const auto original=location(file);
  originals.emplace(original,fingerprint(original));
  ReferencePaths paths(original.parent_path());
  // A transient entry inside the source tree is observable even after cleanup.
  // An input project below the system temp directory is valid.
  const auto temp=fs::canonical(fs::temp_directory_path());
  for(auto parent=temp;;parent=parent.parent_path())
  {
   if(fs::equivalent(parent,original.parent_path()))
    throw std::runtime_error("Validation workspace must be outside the project directory");
   if(parent==parent.root_path())break;
  }
  const auto dir=temp/("nmsdk_validate_"+std::to_string(std::random_device{}())+
                                           "_"+std::to_string(std::random_device{}()));
  if(!fs::create_directory(dir))throw std::runtime_error("Cannot reserve validation directory");
  directory=dir;
#ifndef _WIN32
  fs::permissions(directory,fs::perms::owner_all,fs::perm_options::replace);
#endif
  USerStorageXML xml;
  if(!xml.LoadFromFile(original.string(),"") || xml.GetNodeName()!="Project")
   throw std::runtime_error("Cannot read project file");
  const auto version=xml.GetNodeAttribute("Version");
  const bool channels=version=="2.0" || version=="2.1";
  int count=1;
  if(xml.SelectNode("MultiGeneral"))count=std::max(1,xml.ReadInteger("NumEngines",1));
  xml.SelectRoot();
  if(!xml.SelectNode("General"))
   throw std::runtime_error("Missing project settings");
  xml.WriteInteger("ProjectAutoSaveFlag",0);
  xml.WriteInteger("ProjectAutoSaveModelTimeInterval",0);
  const bool states=xml.ReadInteger("ProjectAutoSaveStateFlag",0)!=0;
  field(xml,paths,"InterfaceFileName");
  // README.md takes precedence even for a historical Description.rtf reference.
  const auto readme=paths.local("README.md");
  if(fs::is_regular_file(readme))
  {
   copy(readme,"README.md");
   xml.WriteString("ProjectDescriptionFileName","README.md");
  }
  else
  {
   const auto text=xml.ReadString("ProjectDescriptionFileName","Description.rtf");
   copy(paths.local(text.empty()?"Description.rtf":text),"Description.rtf");
   xml.WriteString("ProjectDescriptionFileName","Description.rtf");
  }

  const auto channel=[&](const std::string& suffix){
   field(xml,paths,"ModelFileName"+suffix);
   field(xml,paths,"ParametersFileName"+suffix);
   if(states)field(xml,paths,"StatesFileName"+suffix);
  };
  if(channels)
  {
   xml.SelectRoot();
   if(xml.SelectNode("Channels"))
   {
    for(int i=0;i<count;++i)
    {
     if(!xml.SelectNode(RDK::sntoa(i,2)))continue;
     channel("");
     xml.SelectUp();
    }
   }
  }
  else
  {
   channel("");
   for(int i=1;i<count;++i)channel("_"+std::to_string(i));
  }
  paths.verify();
  for(const auto& item:originals)
   if(fingerprint(item.first)!=item.second)throw Conflict();
  const auto path=(directory/"project.ini").string();
  xml.SelectRoot();
  std::string snapshot,stored;
  if(!xml.Save(snapshot) || snapshot.empty() || !SaveFile(path,snapshot) ||
     !LoadFile(path,stored) || stored!=snapshot)
   throw std::runtime_error("Cannot write validation project");
  return path;
 }

 void explain(TProjectLoadDiagnostics& diagnostics) const
 {
  for(auto& text:diagnostics.missingFiles)
  {
   const auto it=labels.find(fs::path(text).filename().string());
   if(it!=labels.end())text=it->second;
  }
  for(auto& text:diagnostics.errors)
   for(const auto& item:labels)
    if(const auto pos=text.find(item.first);pos!=text.npos)
    {
     text.replace(pos,item.first.size(),item.second);
     break;
    }
 }
};
}
}
