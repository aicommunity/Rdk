#pragma once
// Private to UApplication.cpp. No changes to the exported UApplication layout.
#include <filesystem>
#include <map>
#include <stdexcept>
#include <string>

namespace RDK::project_files
{
namespace fs = std::filesystem;
namespace {
struct Conflict final : std::runtime_error
{
 explicit Conflict(const std::string& why="Project files changed since they were opened"):std::runtime_error(why) {}
};

fs::path location(const fs::path& path)
{
 if(path.empty() || path.filename().empty() || path.filename()=="." || path.filename()=="..")
  throw std::runtime_error("Missing project filename");
 return fs::weakly_canonical(fs::absolute(path).parent_path())/path.filename();
}

// Resolve once at open. Neither a later chdir nor changing the set of available
// candidates may redirect a reload, a save or a fingerprint to a different file.
class ReferencePaths
{
 fs::path directory, working;
 std::map<std::string,fs::path> selected;

 static fs::path reference(const std::string& text)
 {
  if(text.empty() || text.find('\0')!=text.npos)
   throw std::runtime_error("Invalid project reference");
  fs::path name(text);
#ifndef _WIN32
  if(text.find('\\')!=text.npos || (text.size()>1 && text[1]==':'))
   throw std::runtime_error("Use native absolute paths or forward slashes in relative references");
#endif
  if(!name.is_absolute() && name.has_root_path())
   throw std::runtime_error("Incomplete project reference: "+text);
  return name;
 }

 static bool present(const fs::path& path)
 {
  const auto status=fs::symlink_status(path);
  if(!fs::exists(status))return false;
  if(!fs::is_regular_file(status))throw Conflict("Expected a regular project document: "+path.string());
  return true;
 }

 fs::path candidate(const std::string& text,bool writing=false) const
 {
  const auto name=reference(text);
  const auto local=location(directory/name);
  if(name.is_absolute() || !name.has_parent_path())return local;
  const auto legacy=location(working/name);
  if(local==legacy || !present(legacy))return local;
  if(!present(local))return legacy;
  if(!fs::equivalent(local,legacy))
   throw Conflict("Ambiguous project reference (project and working directory): "+text);
  // A rename-based atomic save would split two different hard links.
  if(writing && fs::hard_link_count(local)>1)
   throw Conflict("Cannot replace two hard-linked names of one project document: "+text);
  return local;
 }

public:
 ReferencePaths()=default;
 explicit ReferencePaths(const fs::path& dir)
  : directory(fs::canonical(dir)), working(fs::current_path()) {}

 // Descriptions have always been project-relative, without a cwd fallback.
 fs::path local(const std::string& name) const {return location(directory/reference(name));}

 fs::path bind(const std::string& name)
 {
  const auto it=selected.find(name);
  if(it!=selected.end())return it->second;
  const auto path=candidate(name);
  selected.emplace(name,path);
  return path;
 }

 fs::path file(const std::string& name,bool writing=false) const
 {
  const auto it=selected.find(name);
  const auto target=it==selected.end()?local(name):it->second;
  if(candidate(name,writing)!=target)throw Conflict("Project reference changed: "+name);
  return target;
 }

 void verify() const
 {
  for(const auto& item:selected)file(item.first);
 }

 // Newly introduced references may target only the project-relative (or
 // explicitly absolute) name. Never turn a cwd-only file into a new output.
 ReferencePaths next() const
 {
  auto copy=*this;
  copy.selected.clear();
  return copy;
 }
 void retain(const ReferencePaths& opened,const std::string& name)
 {
  selected.emplace(name,opened.file(name));
 }

 void moved(const fs::path& target)
 {
  for(auto& item:selected)
  {
   const auto relative=item.second.lexically_relative(directory);
   if(!fs::path(item.first).is_absolute() && !relative.empty() && *relative.begin()!="..")
    item.second=target/relative;
  }
  directory=target;
 }
};
}
}
