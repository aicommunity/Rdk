#pragma once

#include "ProjectFileSet.h"
#include <utility>

namespace RDK::project_files
{
// Owns only the directories created for a new copy. FileSet handles staged
// files, rollback and recovery. Never clean a user-provided directory recursively.
class NewDirectories
{
 std::vector<fs::path> created;
public:
 void add(const fs::path& dir)
 {
  if(!fs::create_directory(dir)) throw std::runtime_error("Cannot reserve snapshot directory");
  created.push_back(dir);
 }
 void keep() {created.clear();}
 ~NewDirectories()
 {
  std::error_code ec;
  for(auto it=created.rbegin();it!=created.rend();++it) fs::remove(*it,ec);
 }
};

class ProjectSnapshot
{
 fs::path source;
 DirectoryLock sourceLock;
 NewDirectories directories;
 fs::path destination;
 std::unique_ptr<FileSet> output;
 std::vector<fs::path> regenerated;
 std::string configuration;
 fs::path originalIni;

 static bool sameName(const fs::path& a,const fs::path& b)
 {
#ifdef _WIN32
  return CompareStringOrdinal(a.c_str(),-1,b.c_str(),-1,TRUE)==CSTR_EQUAL;
#else
  return a==b;
#endif
 }

 static void checkEntry(const fs::path& file)
 {
  const auto status=fs::symlink_status(file);
  if(!fs::is_regular_file(status) && !fs::is_directory(status))
   throw std::runtime_error("Only ordinary files and directories can be copied");
#ifdef _WIN32
  const auto attr=GetFileAttributesW(file.c_str());
  if(attr==INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_REPARSE_POINT))
   throw std::runtime_error("Cannot copy linked project data");
#endif
  const auto name=file.filename().string();
  if(name.rfind(".rdk-save",0)==0)
   throw std::runtime_error("Recover the interrupted project before copying it");
 }

 void copyTree(const fs::path& relative)
 {
  const auto base=relative.empty()?source:source/relative;
  for(const auto& entry:fs::directory_iterator(base))
  {
   const auto& file=entry.path();
   checkEntry(file);
   const auto name=file.filename();
   const auto item=relative/name;
   if(relative.empty())
   {
    if(sameName(name,originalIni)) continue;
    if(sameName(name,configuration) && !sameName(originalIni,configuration))
     throw std::runtime_error("Requested configuration name masks an attachment");
    if(std::any_of(regenerated.begin(),regenerated.end(),[&](const auto& owned){return sameName(name,owned);}))
    {
     if(!entry.is_regular_file()) throw std::runtime_error("Directory conflicts with project file");
     continue;
    }
   }
   if(entry.is_directory())
   {
    directories.add(destination/item);
    copyTree(item);
   }
   else
   {
    const auto staged=output->stage(destination/item);
    if(!fs::copy_file(file,staged))
     throw std::runtime_error("Could not copy project attachment");
#ifdef _WIN32
    // CopyFile also propagates the read-only attribute. Flush and rollback
    // must operate on our private copy even when the source is read-only.
    fs::permissions(staged,fs::perms::owner_write,fs::perm_options::add);
#endif
   }
  }
 }

public:
 bool hasLocalFile(const std::string& name) const
 {
  const auto file=source/name;
  if(fs::symlink_status(file).type()==fs::file_type::not_found) return false;
  checkEntry(file);
  if(!fs::is_regular_file(file)) throw std::runtime_error("Expected a regular project file");
  return true;
 }

 static bool localName(const std::string& value)
 {
  const fs::path path(value);
  return !value.empty() && value!="." && value!=".." && path.filename()==path &&
         value.find_first_of("/\\:") == std::string::npos && value.find('\0')==std::string::npos &&
         value.back()!=' ' && value.back()!='.' && value.rfind(".rdk-save",0)!=0;
 }

 ProjectSnapshot(const fs::path& original,const fs::path& requested)
  : source(fs::canonical(fs::absolute(original).parent_path())), sourceLock(source),
    configuration(requested.filename().string()), originalIni(original.filename())
 {
  if(!requested.is_absolute() || !localName(configuration) || source==source.root_path())
   throw std::runtime_error("Expected an absolute configuration path in a new directory");
  checkEntry(source/originalIni);
  const auto path=requested.parent_path();
  if(path==path.root_path() || path.filename().empty() || path.filename()=="." || path.filename()=="..")
   throw std::runtime_error("Missing destination directory");
  const auto parent=fs::canonical(path.parent_path());
  for(auto dir=parent;;dir=dir.parent_path())
  {
   if(fs::equivalent(source,dir)) throw std::runtime_error("Destination is inside the source project");
   if(dir==dir.root_path()) break;
  }
  destination=parent/path.filename();
  if(fs::symlink_status(destination).type()==fs::file_type::not_found) directories.add(destination);
  else checkEntry(destination);
  if(!fs::is_directory(destination) || fs::equivalent(source,destination))
   throw std::runtime_error("Cannot copy a project to itself");
  output=std::make_unique<FileSet>(destination/configuration,FileSet::Mode::Create);
  regenerated.push_back(configuration);
 }

 std::string stageConfiguration()
 {
  return output->stage(destination/configuration);
 }

 std::string stage(const std::string& name)
 {
  if(!localName(name) || sameName(name,originalIni))
   throw std::runtime_error("Invalid local project filename");
  regenerated.emplace_back(name);
  return output->stage(destination/name);
 }

 // External RDK channel paths are not portable. Generate a local filename
 // instead of ever staging writes beside the external file.
 std::string resolve(const std::string& name,const std::string& fallback) const
 {
  if(localName(name)) return name;
  if(fs::exists(source/fallback))
   throw std::runtime_error("Local filename conflicts with an attachment");
  return fallback;
 }

 void commit(const std::function<void(const std::vector<fs::path>&)>& review={})
 {
  // Attachments are copied and checked by FileSet, but are not model documents.
  const auto documents=output->targets();
  copyTree({});
  output->commit(nullptr,[&]{if(review)review(documents);});
  directories.keep();
 }
};
}
