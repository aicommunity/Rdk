#pragma once

// Implementation private to UApplication.cpp. Keep the public UApplication
// layout unchanged for binary components built against the existing SDK.
#include "ProjectDisk.h"
#include "VerifiedSave.h"
#include "ProjectFileSet.h"
#include "ProjectSettingsOutput.h"
#include "../Engine/ProjectRevision.h"
#include <algorithm>
#include <array>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#ifdef QT_CORE_LIB
#include <QCryptographicHash>
#endif

namespace RDK::project_files
{
namespace {
struct Conflict final : std::runtime_error
{
 Conflict():std::runtime_error("Project files changed since they were opened") {}
};

struct PathOrder
{
 bool operator()(const fs::path& a,const fs::path& b) const
 {
#ifdef _WIN32
  return CompareStringOrdinal(a.c_str(),-1,b.c_str(),-1,TRUE)==CSTR_LESS_THAN;
#else
  return a<b;
#endif
 }
};

fs::path location(const fs::path& path)
{
 if(path.empty() || path.filename().empty()) throw std::runtime_error("Missing project filename");
 return fs::weakly_canonical(fs::absolute(path).parent_path())/path.filename();
}

// There is a significant difference between an absent file and an empty one.
// Hash bytes rather than timestamps. SDK builds without Qt keep exact bytes.
using Stamp=std::optional<std::string>;
using Documents=std::map<fs::path,Stamp,PathOrder>;
Stamp fingerprint(const fs::path& path)
{
 const auto type=fs::symlink_status(path).type();
 if(type==fs::file_type::not_found)return {};
 if(type!=fs::file_type::regular)throw Conflict();
 std::ifstream input(path,std::ios::binary);
 if(!input) throw std::runtime_error("Cannot read project document");
 std::array<char,65536> block;
#ifdef QT_CORE_LIB
 QCryptographicHash hash(QCryptographicHash::Sha256);
#else
 std::string bytes;
#endif
 for(;;)
 {
  input.read(block.data(),static_cast<std::streamsize>(block.size()));
  if(input.gcount())
  {
#ifdef QT_CORE_LIB
   hash.addData(QByteArray::fromRawData(block.data(),int(input.gcount())));
#else
   bytes.append(block.data(),size_t(input.gcount()));
#endif
  }
  if(input.bad() || (input.fail() && !input.eof()))
   throw std::runtime_error("Incomplete project document read");
  if(input.eof())break;
 }
#ifdef QT_CORE_LIB
 return hash.result().toStdString();
#else
 return bytes;
#endif
}

fs::path projectFile(const UApplication& app)
{
 return location(app.GetProjectPath()+app.GetProjectFileName());
}

// Match OpenProject: bare names are project relative, legacy references
// with directory components are passed directly to the file API.
fs::path channelFile(const UApplication& app,const std::string& name)
{
 return location(extract_file_path(name).empty()?app.GetProjectPath()+name:name);
}

Documents references(const UApplication& app,const TProjectConfig& config,bool allStates=false)
{
 Documents docs;
 const auto local=[&](const std::string& name){
  if(!name.empty())docs.try_emplace(location(app.GetProjectPath()+name));
 };
 const auto include=[&](const std::string& name){
  if(!name.empty())docs.try_emplace(channelFile(app,name));
 };
 docs.try_emplace(projectFile(app));
 local("History.xml");
 local("settings.qt");
 local("README.md");
 local(config.DescriptionFileName.empty()?"Description.rtf":config.DescriptionFileName);
 include(config.InterfaceFileName.empty()?"Interface.xml":config.InterfaceFileName);
 for(const auto& ch:config.ChannelsConfig)
 {
  include(ch.ModelFileName);
  include(ch.ParametersFileName);
  if(allStates || config.ProjectAutoSaveStatesFlag)include(ch.StatesFileName);
 }
 return docs;
}

void capture(FileSet& files,Documents& docs)
{
 for(auto& d:docs)
 {
  files.includeFile(d.first);
  d.second=fingerprint(d.first);
 }
}

void checkAll(FileSet& files,const Documents& docs)
{
 for(const auto& d:docs)
 {
  files.includeFile(d.first);
  if(fingerprint(d.first)!=d.second)throw Conflict();
 }
}

using Names=std::set<std::string>;
using Payload=std::map<std::string,std::string>;
void writePrivate(const fs::path& path,const std::string& data);

// Use the same portable name space on all hosts. In particular, COM1.x.json
// is a device on Windows, and two spellings must never describe one target.
bool portableNames(const Names& names)
{
 Names seen;
 for(auto name:names)
 {
  if(name.size()<=5 || name.size()>255 || name.compare(name.size()-5,5,".json") ||
     name.find("..")!=std::string::npos || name.find_first_of("._-")==0)return false;
  for(auto& c:name)
  {
   if(c>='A' && c<='Z')c=char(c-'A'+'a');
   if(!(c>='a' && c<='z') && !(c>='0' && c<='9') && c!='.' && c!='-' && c!='_')return false;
  }
  const auto stem=name.substr(0,name.find('.'));
  if(stem=="con" || stem=="prn" || stem=="aux" || stem=="nul" ||
     (stem.size()==4 && (stem.substr(0,3)=="com" || stem.substr(0,3)=="lpt") &&
      stem[3]>='0' && stem[3]<='9') || !seen.insert(name).second)return false;
 }
 return true;
}

void checkNames(const UApplication& app,const TProjectConfig& config,const fs::path& dir,const Names& names)
{
 if(names.empty())return;
 const auto reserved=references(app,config,true);
 for(const auto& name:names)
 {
  const auto path=dir/name;
  if(reserved.count(path) || (fs::exists(path) && fs::hard_link_count(path)!=1))throw Conflict();
 }
}

struct Review
{
 const SaveReview& verify;
 bool copy;
 bool called=false;
 const Payload* extra=nullptr;
 void check(const TProjectConfig& config,const std::vector<fs::path>& paths)
 {
  bool accepted=false;
  try { accepted=!called && verify(config,paths); }
  catch(...) { throw std::runtime_error("Project readback interrupted"); }
  if(!accepted)throw std::runtime_error("Saved project did not pass readback");
  called=true;
 }
};

struct Version
{
 fs::path file;
 Documents documents;
 Names registered;
 const char* status="failed";
 bool writing=false;
 Review* review=nullptr;
};

// Applications register during construction and unregister during destruction.
// Model operations already run on the owning application thread. The mutex
// protects only registry membership, never I/O, Qt, or a component callback.
struct Applications
{
 std::mutex mutex;
 std::map<const UApplication*,Version> entries;
 static Applications& registry()
 {
  static Applications instance;
  return instance;
 }
 static Version& get(const UApplication& app)
 {
  auto& r=registry();
  std::lock_guard<std::mutex> guard(r.mutex);
  return r.entries[&app];
 }
 static void release(const UApplication& app)
 {
  auto& r=registry();
  std::lock_guard<std::mutex> guard(r.mutex);
  r.entries.erase(&app);
 }
};

void beginProject(const UApplication& app,Documents current)
{
 auto& version=Applications::get(app);
 version.file=projectFile(app);
 version.documents=std::move(current);
 version.registered.clear();
 version.status="failed";
}

void moveProject(const UApplication& app)
{
 auto& v=Applications::get(app);
 const auto next=projectFile(app);
 Documents rebased;
 for(const auto& d:v.documents)
 {
  auto path=d.first;
  const auto relative=path.lexically_relative(v.file.parent_path());
  if(!relative.empty() && *relative.begin()!="..")path=next.parent_path()/relative;
  if(!rebased.emplace(path,d.second).second)
  {
   // A renamed directory must never grant permission to overwrite an alias.
   v.file.clear();
   v.status="disk_conflict";
   return;
  }
 }
 v.file=next;
 v.documents.swap(rebased);
}

void checkOpening(const UApplication& app,FileSet& files)
{
 auto& v=Applications::get(app);
 if(!app.GetProjectOpenFlag() || v.file.empty() || v.file!=projectFile(app))throw Conflict();
 checkAll(files,v.documents);
}

// Use an independent reader. The serializer can successfully write XML that
// refers to a different channel or fails to preserve the autosave mode.
void verifyConfiguration(const UApplication& app,const TProjectConfig& expected)
{
 USerStorageXML xml;
 UProject stored;
 if(!xml.LoadFromFile(app.GetProjectPath()+app.GetProjectFileName(),"Project") ||
    !stored.ReadFromXml(xml))throw std::runtime_error("Cannot reopen saved configuration");
 const auto& actual=stored.GetConfig();
 if(actual.NumChannels!=expected.NumChannels ||
    actual.ProjectAutoSaveFlag!=expected.ProjectAutoSaveFlag ||
    actual.ProjectAutoSaveStatesFlag!=expected.ProjectAutoSaveStatesFlag)
  throw std::runtime_error("Saved configuration differs from the active project");
 for(int i=0;i<actual.NumChannels;++i)
 {
  const auto& left=actual.ChannelsConfig.at(i);
  const auto& right=expected.ChannelsConfig.at(i);
  if(left.ModelFileName!=right.ModelFileName || left.ParametersFileName!=right.ParametersFileName ||
     (expected.ProjectAutoSaveStatesFlag && left.StatesFileName!=right.StatesFileName))
   throw std::runtime_error("Saved channel references differ from the active project");
 }
}

// Keep the accepted generation until FileSet has verified and retired its
// recovery journal. Advancing the baseline after a failed write would silently
// authorize the very overwrite the conflict was meant to prevent.
template<class Prepare>
bool update(UApplication& app,Prepare prepare, bool* unchanged=nullptr,const TProjectConfig* full=nullptr)
{
 auto& version=Applications::get(app);
 if(version.writing || (version.review && (!full || version.review->copy)))return false;
 version.status="failed";
 if(!app.GetProjectOpenFlag() || app.GetProjectFileName().empty())return false;
 struct Writing
 {
  bool& active;
  explicit Writing(bool& value):active(value){active=true;}
  ~Writing(){active=false;}
 } writing(version.writing);
 try
 {
  const auto opening=ProjectRevision::opening();
  FileSet files(projectFile(app));
  checkOpening(app,files);
  if(!prepare(files))return false;
  if(opening!=ProjectRevision::opening())throw Conflict();
  checkOpening(app,files);
  const auto& config=full?*full:app.GetProjectConfig();
  const auto dir=version.file.parent_path();
  checkNames(app,config,dir,version.registered);
  if(version.review && version.review->extra)
  {
   const auto& payload=*version.review->extra;
   if(payload.size()!=version.registered.size())throw Conflict();
   for(const auto& name:version.registered)
    writePrivate(files.stage(dir/name),payload.at(name));
  }
  const auto targets=files.targets();
  if(!targets.empty() && (!unchanged || !*unchanged))
  {
   const bool configuration=targets.front()==version.file;
   Documents next=configuration?references(app,config):version.documents;
   for(const auto& name:version.registered)next.try_emplace(dir/name);
   for(const auto& path:targets)next.try_emplace(path);
   for(auto& d:next)
   {
    files.includeFile(d.first);
    const auto old=version.documents.find(d.first);
    if(old!=version.documents.end())d.second=old->second;
   }
   const auto beforePublish=[&]{
    if(opening!=ProjectRevision::opening())throw Conflict();
    checkAll(files,next);
   };
   beforePublish();
   files.commit(nullptr,[&]{
    if(opening!=ProjectRevision::opening())throw Conflict();
    for(const auto& path:targets)
    {
     const auto observed=fingerprint(path);
     if(!observed)throw std::runtime_error("Missing committed file");
     next.at(path)=observed;
    }
    checkAll(files,next);
    if(configuration)verifyConfiguration(app,config);
    if(version.review)version.review->check(*full,targets);
   },beforePublish);
   version.documents.swap(next);
  }
  version.status="saved";
  return true;
 }
 catch(const Conflict& error)
 {
  version.status="disk_conflict";
  std::fprintf(stderr,"SaveProject: %s\n",error.what());
 }
 catch(const ProjectBusy& error)
 {
  version.status="busy";
  std::fprintf(stderr,"SaveProject: %s\n",error.what());
 }
 catch(const std::exception& error)
 {
  std::fprintf(stderr,"SaveProject: %s\n",error.what());
 }
 return false;
}

// Keep the virtual SaveProject/SaveProjectAs entry points and SDK layout.
// The request belongs only to this application and only to this call.
bool checkedWrite(UApplication& app,const std::string* destination,const SaveReview& verify,
                  const Payload* extra=nullptr)
{
 auto& v=Applications::get(app);
 if(!verify || v.review || v.writing || !app.GetProjectOpenFlag())return false;
 v.status="failed";
 Review request{verify,destination!=nullptr,false,extra};
 struct Reset
 {
  Version& v;
  ~Reset(){v.review=nullptr;}
 } reset{v};
 v.review=&request;
 const bool ok=destination?app.SaveProjectAs(*destination):app.SaveProject();
 if(!ok || !request.called)
 {
  if(request.called)v.status="failed";
  return false;
 }
 v.status="saved";
 return true;
}

void writePrivate(const fs::path& path,const std::string& data)
{
 std::ofstream out;
 out.exceptions(std::ios::badbit|std::ios::failbit);
 out.open(path,std::ios::binary);
 out.write(data.data(),static_cast<std::streamsize>(data.size()));
 out.close();
}
} // namespace

bool trackDocuments(UApplication& app,const std::vector<std::string>& names)
{
 auto& v=Applications::get(app);
 Names registered;
 Documents docs;
 // A read-only update takes the usual locks and recovers pending journals.
 // Install the extended baseline only if the entire batch was accepted.
 if(!update(app,[&](FileSet& files){
  if(names.empty() || Names(names.begin(),names.end()).size()!=names.size())return false;
  registered=v.registered;
  registered.insert(names.begin(),names.end());
  if(!portableNames(registered))return false;
  const auto dir=v.file.parent_path();
  checkNames(app,app.GetProjectConfig(),dir,registered);
  docs=v.documents;
  for(const auto& name:names)
  {
   if(v.registered.count(name))continue;
   const auto path=dir/name;
   if(!docs.emplace(path,fingerprint(path)).second)throw Conflict();
  }
  checkAll(files,docs);
  return true;
 }))return false;
 v.registered.swap(registered);
 v.documents.swap(docs);
 return true;
}

bool saveWithDocuments(UApplication& app,const std::map<std::string,std::string>& bytes)
{
 auto& v=Applications::get(app);
 if(v.writing || v.review)return false;
 v.status="failed";
 if(bytes.empty() || bytes.size()!=v.registered.size())return false;
 for(const auto& item:bytes)if(!v.registered.count(item.first))return false;
 // Saving calls back into components and editors. Keep the requested bytes
 // independent of their buffers and reject a switch to another opening.
 const auto payload=bytes;
 const auto opening=ProjectRevision::opening();
 // FileSet verifies the exact bytes before and after this review. Check
 // that every requested attachment was included in the original save.
 return checkedWrite(app,nullptr,[&](const TProjectConfig&,const std::vector<fs::path>& paths){
  if(opening!=ProjectRevision::opening())return false;
  for(const auto& item:payload)
   if(std::find(paths.begin(),paths.end(),v.file.parent_path()/item.first)==paths.end())return false;
  return true;
 },&payload);
}

bool saveVerified(UApplication& app,const SaveReview& review)
{
 return checkedWrite(app,nullptr,review);
}

bool copyVerified(UApplication& app,const std::string& destination,const SaveReview& review)
{
 return !destination.empty() && checkedWrite(app,&destination,review);
}

std::string lastSaveStatus(const UApplication& app)
{
 return Applications::get(app).status;
}

bool saveReadme(UApplication& app,const std::string& utf8)
{
 if(!app.GetProjectOpenFlag())return false;
 auto config=app.GetProjectConfig();
 config.ProjectDescription=utf8;
 config.DescriptionFileName="README.md";
 if(!update(app,[&](FileSet& files){
  writePrivate(files.stage(app.GetProjectPath()+"README.md"),utf8);
  return true;
 }))return false;
 if(!app.SetProjectConfig(config))
 {
  Applications::get(app).status="failed";
  return false;
 }
 return true;
}

bool saveSettings(UApplication& app,const std::function<void()>& write)
{
 bool unchanged=false;
 return update(app,[&](FileSet& files){
  const auto path=app.GetProjectPath()+"settings.qt";
  std::string staged;
  SettingsOutput output([&](const std::string& file){
   if(path!=file)throw std::runtime_error("Unexpected controller settings path");
   if(staged.empty())
   {
    staged=files.stage(path);
    if(fs::exists(path))fs::copy_file(path,staged);
    else writePrivate(staged,"");
   }
   return staged;
  });
  write();
  if(output.failed || staged.empty())return false;
  unchanged=fingerprint(staged)==fingerprint(path);
  return true;
 },&unchanged);
}
}
