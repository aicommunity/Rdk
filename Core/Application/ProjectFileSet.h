#pragma once

// A project has fixed, user-visible filenames. Keep the old generation until
// one atomic rename removes the undo journal. Readers take the same directory
// lock and finish any interrupted rollback before reading even the first XML.
#include <filesystem>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <random>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <vector>
#include <memory>
#include <algorithm>
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#ifdef __linux__
#include <sys/syscall.h>
#include <linux/fs.h>
#endif
#include <unistd.h>
#endif

namespace RDK::project_files
{
namespace fs = std::filesystem;

class DirectoryLock
{
#ifdef _WIN32
 HANDLE mutex = nullptr;
#else
 int fd = -1;
#endif
public:
 DirectoryLock(const DirectoryLock&) = delete;
 DirectoryLock& operator=(const DirectoryLock&) = delete;
 explicit DirectoryLock(const fs::path& dir)
 {
#ifdef _WIN32
  // Use the directory identity, so case variants and aliases share the lock.
  const HANDLE h = CreateFileW(dir.c_str(), FILE_READ_ATTRIBUTES,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
      OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
  if(h == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot access project directory");
  BY_HANDLE_FILE_INFORMATION id{};
  const auto ok = GetFileInformationByHandle(h,&id);
  CloseHandle(h);
  if(!ok) throw std::runtime_error("Cannot identify project directory");
  std::wostringstream name;
  name << L"Global\\RdkProject-" << id.dwVolumeSerialNumber << L'-'
       << id.nFileIndexHigh << L'-' << id.nFileIndexLow;
  mutex = CreateMutexW(nullptr,FALSE,name.str().c_str());
  if(!mutex) throw std::runtime_error("Cannot create project lock");
  const auto state = WaitForSingleObject(mutex,0);
  if(state != WAIT_OBJECT_0 && state != WAIT_ABANDONED)
  {
   CloseHandle(mutex);
   throw std::runtime_error("Project directory is busy");
  }
#else
  fd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if(fd < 0 || ::flock(fd, LOCK_EX | LOCK_NB) != 0)
  {
   if(fd >= 0) ::close(fd);
   throw std::runtime_error("Cannot lock project directory");
  }
#endif
 }
 ~DirectoryLock()
 {
#ifdef _WIN32
  ReleaseMutex(mutex);
  CloseHandle(mutex);
#else
  ::close(fd);
#endif
 }
};

inline void flush(const fs::path& path)
{
#ifdef _WIN32
 const HANDLE h = CreateFileW(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,
                              OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(h == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot open staged project file");
 const auto ok = FlushFileBuffers(h);
 CloseHandle(h);
#else
 const int fd = ::open(path.c_str(),O_RDONLY | O_CLOEXEC);
 if(fd < 0) throw std::runtime_error("Cannot open staged project file");
 const bool ok = ::fsync(fd) == 0;
 ::close(fd);
#endif
 if(!ok) throw std::runtime_error("Cannot flush staged project file");
}

inline void syncDirectory(const fs::path& dir)
{
#ifndef _WIN32
 flush(dir);
#else
 (void)dir; // MOVEFILE_WRITE_THROUGH below.
#endif
}

inline void moveFile(const fs::path& from, const fs::path& to)
{
#ifdef _WIN32
 if(!MoveFileExW(from.c_str(),to.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
  throw fs::filesystem_error("Cannot replace project file",from,to,
                            std::error_code(GetLastError(),std::system_category()));
#else
 fs::rename(from,to);
#endif
}

// A snapshot must never replace a file placed at its destination by another writer.
inline void publishNew(const fs::path& staged,const fs::path& destination)
{
#ifdef _WIN32
 if(!MoveFileExW(staged.c_str(),destination.c_str(),MOVEFILE_WRITE_THROUGH))
  throw fs::filesystem_error("Cannot publish new project file",staged,destination,
                             std::error_code(GetLastError(),std::system_category()));
#elif defined(__linux__) && defined(SYS_renameat2)
 if(::syscall(SYS_renameat2,AT_FDCWD,staged.c_str(),AT_FDCWD,destination.c_str(),RENAME_NOREPLACE)!=0)
  throw fs::filesystem_error("Cannot publish new project file",staged,destination,
                             std::error_code(errno,std::generic_category()));
#else
 throw std::runtime_error("Exclusive project publication unavailable");
#endif
}

class FileSet
{
 struct Entry
 {
  fs::path target, fresh, old, absent, binding;
 };
 fs::path root, journal;
 DirectoryLock lock;
 std::vector<std::unique_ptr<DirectoryLock>> otherLocks;
 std::vector<fs::path> locked;
 std::vector<fs::path> folders;
 std::vector<Entry> files;
 std::string token;
 const bool createOnly;
 bool pending = false;
 bool finished = false;

 static bool same(const fs::path& a,const fs::path& b)
 {
#ifdef _WIN32
  return CompareStringOrdinal(a.c_str(),-1,b.c_str(),-1,TRUE)==CSTR_EQUAL;
#else
  return a==b;
#endif
 }
 static void regularOrMissing(const fs::path& p)
 {
  const auto type=fs::symlink_status(p).type();
  if(type!=fs::file_type::not_found && type!=fs::file_type::regular)
   throw fs::filesystem_error("Expected a regular project file",p,std::make_error_code(std::errc::invalid_argument));
 }
 static void writeText(const fs::path& path,const std::string& value)
 {
  std::ofstream out;
  out.exceptions(std::ios::failbit | std::ios::badbit);
  out.open(path,std::ios::binary);
  out.write(value.data(),static_cast<std::streamsize>(value.size()));
  out.close();
  flush(path);
 }
 static std::string text(const fs::path& p)
 {
  regularOrMissing(p);
  std::ifstream in(p,std::ios::binary);
  if(!in) throw std::runtime_error("Missing project recovery data");
  return {std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
 }
 fs::path folder(const fs::path& parent) const { return parent / (".rdk-save-"+token); }

 // A channel file may be shared by two projects. A process crash releases
 // OS locks, so each participating directory also points to its coordinator
 // until the commit or rollback is durable.
 std::string owner() const { return token+"\n"+journal.string(); }
 void checkOwner(const fs::path& dir)
 {
  const auto marker=dir/".rdk-save.owner";
  regularOrMissing(marker);
  if(!fs::exists(marker)) return;
  const auto value=text(marker);
  if(pending && value==owner()) return;
  if(value.size()<34 || value[32]!='\n' ||
     value.substr(0,32).find_first_not_of("0123456789abcdef")!=std::string::npos)
   throw std::runtime_error("Invalid project reservation");
  const auto origin=fs::path(value.substr(33));
  if(!origin.is_absolute() || origin.filename()!=".rdk-save.pending" ||
     !fs::is_directory(origin.parent_path()) || fs::exists(origin))
   throw std::runtime_error("Recover the interrupted project first: "+origin.string());
  // An exit after the commit point can leave an obsolete reservation.
  fs::remove(marker);
  syncDirectory(dir);
 }
 void hold(const fs::path& dir)
 {
  if(same(dir,root) || std::any_of(locked.begin(),locked.end(),
     [&](const fs::path& held){return same(dir,held);})) return;
  otherLocks.emplace_back(std::make_unique<DirectoryLock>(dir));
  checkOwner(dir);
  if(fs::exists(dir/".rdk-save.pending"))
   throw std::runtime_error("Recover the interrupted project first: "+dir.string());
  locked.push_back(dir);
 }

 // External channel files may live on a different volume. Keep each pair
 // beside its target and bind it to this transaction, never to a bare path
 // supplied by a journal in an imported project.
 Entry entry(const fs::path& target,bool recovering)
 {
  regularOrMissing(target);
  if(same(target,journal) || same(target.filename(),".rdk-save.owner") || std::any_of(files.begin(),files.end(),
      [&](const Entry& f){return same(f.target,target);}))
   throw std::runtime_error("Duplicate or reserved project filename");
  const auto dir = target.parent_path();
  const auto tmp = folder(dir);
  if(!std::any_of(folders.begin(),folders.end(),[&](const fs::path& f){return same(f,tmp);}))
  {
   hold(dir);
   if(recovering)
   {
    if(fs::symlink_status(tmp).type()!=fs::file_type::directory)
     throw std::runtime_error("Missing project recovery directory");
   }
   else if(!fs::create_directory(tmp))
    throw std::runtime_error("Cannot reserve project staging directory");
   folders.push_back(tmp);
  }
  const auto key=std::to_string(files.size());
  Entry e{target,tmp/(key+".new"),tmp/(key+".old"),tmp/(key+".absent"),tmp/(key+".path")};
  const auto binding=root.string()+"\n"+target.string();
  if(recovering)
  {
   if(text(e.binding)!=binding) throw std::runtime_error("Project recovery path mismatch");
   regularOrMissing(e.fresh);
   regularOrMissing(e.old);
   regularOrMissing(e.absent);
   if(fs::exists(e.old)==fs::exists(e.absent))
    throw std::runtime_error("Incomplete project backup");
  }
  else writeText(e.binding,binding);
  return e;
 }

 void clean() noexcept
 {
  // Never recursively remove a path obtained from a project.
  std::error_code ec;
  for(const auto& e:files)
   for(const auto& p:{&e.old,&e.fresh,&e.absent,&e.binding}) fs::remove(*p,ec);
  for(const auto& d:folders)
  {
   if(!same(d.parent_path(),root))
   {
    try
    {
     const auto marker=d.parent_path()/".rdk-save.owner";
     if(fs::exists(marker) && text(marker)==owner()) fs::remove(marker,ec);
    }
    catch(...) {} // checkOwner will handle a stale marker on next access
    fs::remove(d/"owner",ec);
   }
   fs::remove(d/"undo",ec);
   fs::remove(d,ec);
  }
 }

 void retire()
 {
  moveFile(journal,folder(root)/"undo");
  pending=false;
  finished=true;
  syncDirectory(root);
 }

 // Identify the just-published bytes across a rollback or process restart.
 // FNV-1a is a change detector, not an authenticity check. Empty markers
 // belong to the original update protocol, which has no such record.
 static std::string copyMarker(const fs::path& file)
 {
  regularOrMissing(file);
  std::ifstream in(file,std::ios::binary);
  if(!in) throw std::runtime_error("Cannot check snapshot file");
  std::uint64_t hash=14695981039346656037ULL;
  char buffer[32768];
  do
  {
   in.read(buffer,sizeof buffer);
   for(std::streamsize n=0;n<in.gcount();++n)
    hash=(hash^static_cast<unsigned char>(buffer[n]))*1099511628211ULL;
  } while(in);
  if(in.bad() || !in.eof()) throw std::runtime_error("Cannot read snapshot file");
  return "copy1 "+std::to_string(fs::file_size(file))+" "+std::to_string(hash);
 }

 void rollback()
 {
  // Only names whose .new has been consumed have been published. Keep
  // backups immutable so even a second interruption during recovery is safe.
  for(const auto& e:files)
  {
   if(fs::exists(e.fresh)) continue;
   if(fs::exists(e.absent))
   {
    if(fs::exists(e.target))
    {
     const auto marker=text(e.absent);
     // A newer external edit belongs to its writer, even after a crash.
     if(marker.empty() || marker==copyMarker(e.target)) moveFile(e.target,e.fresh);
    }
   }
   else
   {
    const auto restore=e.old.parent_path()/(e.old.filename().string()+".restore");
    regularOrMissing(restore);
    fs::remove(restore);
    fs::copy_file(e.old,restore);
    flush(restore);
    moveFile(restore,e.target);
   }
   syncDirectory(e.target.parent_path());
  }
  retire();
 }

 void recover()
 {
  regularOrMissing(journal);
  if(!fs::exists(journal)) return;
  pending=true;
  std::istringstream input(text(journal));
  input.imbue(std::locale::classic());
  // RDK::operator>>(istream,string) consumes a complete line in the host.
  // Read just the token explicitly irrespective of header inclusion order.
  size_t count=0;
  if(!std::getline(input,token,' ') || !(input>>count) || token.size()!=32 ||
     token.find_first_not_of("0123456789abcdef")!=std::string::npos || !count)
   throw std::runtime_error("Invalid project recovery journal");
  for(size_t i=0;i<count;++i)
  {
   std::string name;
   if(!(input>>std::quoted(name)) || name.find('\0')!=std::string::npos || !fs::path(name).is_absolute())
    throw std::runtime_error("Truncated project recovery journal");
   files.push_back(entry(fs::path(name),true));
  }
  if(!(input>>std::ws).eof() || !same(files.front().target.parent_path(),root))
   throw std::runtime_error("Project recovery journal does not match directory");
  rollback();
  clean();
  files.clear();
  folders.clear();
  otherLocks.clear();
  locked.clear();
  finished=false;
 }
public:
 enum class Mode { Update, Create };
 explicit FileSet(const fs::path& project,Mode mode = Mode::Update)
  : root(fs::canonical(fs::absolute(project).parent_path())), journal(root/".rdk-save.pending"), lock(root),
    createOnly(mode == Mode::Create)
 {
  if(createOnly)
  {
   if(!fs::is_empty(root)) throw std::runtime_error("New project needs an empty directory");
   return;
  }
  checkOwner(root);
  recover();
 }
 ~FileSet() { if(!pending) clean(); }

 // Keep the reservation until the application has read the last channel.
 void includeFile(const fs::path& path)
 {
  auto dir=fs::absolute(path).parent_path();
  if(fs::is_directory(dir)) hold(fs::canonical(dir));
 }

 // All serializers write to private paths. No live file is touched here.
 std::string stage(const fs::path& path)
 {
  if(finished || pending || path.filename().empty()) throw std::runtime_error("Invalid project save");
  if(files.empty())
  {
   std::random_device random;
   std::ostringstream s;
   s.imbue(std::locale::classic());
   for(int i=0;i<4;++i) s<<std::hex<<std::setfill('0')<<std::setw(8)<<random();
   token=s.str();
  }
  const auto target=fs::canonical(fs::absolute(path).parent_path())/path.filename();
  if(files.empty() && !same(target.parent_path(),root))
   throw std::runtime_error("First staged file must be local to project");
  files.push_back(entry(target,false));
  return files.back().fresh.string();
 }

 void commit(void (*published)(size_t)=nullptr)
 {
  if(finished || pending || files.empty()) throw std::runtime_error("Invalid project commit");
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out<<token.c_str()<<' '<<files.size()<<'\n';
  for(const auto& e:files)
  {
   regularOrMissing(e.fresh);
   flush(e.fresh);
   if(fs::exists(e.target))
   {
    if(createOnly) throw std::runtime_error("New project file already exists");
#ifdef _WIN32
    if(GetFileAttributesW(e.target.c_str()) & FILE_ATTRIBUTE_READONLY)
     throw std::runtime_error("Read-only project file: "+e.target.string());
#endif
    fs::copy_file(e.target,e.old);
    flush(e.old);
   }
   else writeText(e.absent,createOnly?copyMarker(e.fresh):"");
   out<<std::quoted(e.target.string())<<'\n';
  }
  const auto plan=folder(root)/"undo";
  writeText(plan,out.str());
  for(const auto& d:folders) {syncDirectory(d);syncDirectory(d.parent_path());}
  if(createOnly) publishNew(plan,journal);
  else moveFile(plan,journal);
  pending=true;
  try
  {
   syncDirectory(root);
   for(const auto& d:folders)
   {
    if(same(d.parent_path(),root)) continue;
    writeText(d/"owner",owner());
    if(createOnly) publishNew(d/"owner",d.parent_path()/".rdk-save.owner");
    else moveFile(d/"owner",d.parent_path()/".rdk-save.owner");
    syncDirectory(d.parent_path());
   }
   // The configuration is staged first and published last.
   for(size_t n=1;n<=files.size();++n)
   {
    const auto& e=files[n%files.size()];
    if(createOnly) publishNew(e.fresh,e.target);
    else moveFile(e.fresh,e.target);
    syncDirectory(e.target.parent_path());
    if(published) published(n);
   }
   retire();
  }
  catch(...)
  {
   if(pending) rollback();
   throw;
  }
 }
};
}
