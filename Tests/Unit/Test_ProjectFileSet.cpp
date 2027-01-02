#include "../../Core/Serialize/UIOStream.h" // Same stream overloads as UApplication.
#include "../../Core/Application/ProjectFileSet.h"
#include <QCoreApplication>
#include <QProcess>
#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <cstdlib>

namespace {
namespace fs = std::filesystem;
using RDK::project_files::FileSet;
using RDK::project_files::ProjectBusy;

std::vector<fs::path> targets(const fs::path& dir)
{
 return {dir/"project.ini", dir/"Model_00.xml", dir/"Parameters_00.xml",
         dir/"States_00.xml", dir/"external"/"second channel.xml",
         dir/"Interface.xml", dir/"README.md", dir/"History.xml"};
}

void write(const fs::path& path,const std::string& value)
{
 std::ofstream output;
 output.exceptions(std::ios::failbit | std::ios::badbit);
 output.open(path,std::ios::binary);
 output << value;
 output.close();
}

std::string read(const fs::path& path)
{
 std::ifstream input(path,std::ios::binary);
 if(!input) throw std::runtime_error("Missing fixture file");
 return {std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>()};
}

std::string content(const fs::path& p,const char* version)
{
 return version+p.filename().string()+std::string("\0\r\n",3);
}

void prepare(FileSet& files,const fs::path& root)
{
 for(const auto& path:targets(root)) write(files.stage(path),content(path,"updated"));
}

class ProjectSave : public testing::Test
{
protected:
 QTemporaryDir tmp;
 fs::path dir;
 void SetUp() override
 {
  ASSERT_TRUE(tmp.isValid());
  dir=tmp.path().toLocal8Bit().constData();
  fs::create_directory(dir/"external");
  for(const auto& path:targets(dir))
   if(path.filename()!="States_00.xml") write(path,content(path,"original"));
  write(dir/"unrelated","keep");
 }
 void verify(bool committed=false)
 {
  for(const auto& path:targets(dir))
  {
   if(!committed && path.filename()=="States_00.xml") EXPECT_FALSE(fs::exists(path));
   else EXPECT_EQ(read(path),content(path,committed?"updated":"original"))<<path;
  }
  EXPECT_EQ(read(dir/"unrelated"),"keep");
  for(const auto& item:fs::recursive_directory_iterator(dir))
   EXPECT_NE(item.path().filename().string().find(".rdk-save"),0u)<<item.path();
 }
 int child(int action)
 {
  QProcess process;
  process.setWorkingDirectory(tmp.path());
  process.start(QCoreApplication::applicationFilePath(),QStringList{"--child",QString::number(action)});
  if(!process.waitForFinished(15000) || process.exitStatus()!=QProcess::NormalExit) return -1;
  return process.exitCode();
 }
};

TEST_F(ProjectSave, ExitBetweenAnyTwoFiles)
{
 // Include the interval between publishing project.ini and retiring the journal.
 for(int i=1;i<=int(targets(dir).size());++i)
 {
  SCOPED_TRACE(i);
  ASSERT_EQ(child(i),44);
  ASSERT_TRUE(fs::exists(dir/".rdk-save.pending"));
  ASSERT_EQ(read(dir/"Model_00.xml"),content(dir/"Model_00.xml","updated"));
  { FileSet recover(dir/"project.ini"); }
  verify();
  { FileSet reopen(dir/"project.ini"); }
  verify();
 }
}

TEST_F(ProjectSave, InterruptedFirstSaveLeavesNoPartialProject)
{
 for(const auto& path:targets(dir)) fs::remove(path);
 ASSERT_EQ(child(-1),44);
 EXPECT_FALSE(fs::exists(dir/"project.ini"));
 EXPECT_TRUE(fs::exists(dir/"Model_00.xml"));
 { FileSet recover(dir/"project.ini"); }
 for(const auto& path:targets(dir)) EXPECT_FALSE(fs::exists(path));
 EXPECT_EQ(read(dir/"unrelated"),"keep");
}

TEST_F(ProjectSave, NewCopyRefusesOccupiedDirectoryWithoutAttemptingRecovery)
{
 const auto output=dir/"copy";
 ASSERT_TRUE(fs::create_directory(output));
 const auto journal=output/".rdk-save.pending";
 write(journal,"other operation");
 EXPECT_THROW({FileSet copy(output/"project.ini",FileSet::Mode::Create);},std::exception);
 EXPECT_EQ(read(journal),"other operation");
 fs::remove(journal);
 EXPECT_TRUE(fs::is_empty(output));
 verify();
}

TEST_F(ProjectSave, NewCopyPreservesConcurrentFileAndRollsBackPublishedModel)
{
 const auto output=dir/"copy";
 ASSERT_TRUE(fs::create_directory(output));
 static fs::path stolen;
 stolen=output/"project.ini";
 {
  FileSet copy(stolen,FileSet::Mode::Create);
  write(copy.stage(stolen),"new configuration");
  write(copy.stage(output/"Model_00.xml"),"new model");
  EXPECT_THROW(copy.commit([](size_t n){if(n==1) write(stolen,"late writer");}),std::exception);
 }
 EXPECT_EQ(read(stolen),"late writer");
 fs::remove(stolen);
 EXPECT_TRUE(fs::is_empty(output));
 verify();
}

TEST_F(ProjectSave, RollbackPreservesExternalEditToPublishedFile)
{
 const auto output=dir/"copy";
 ASSERT_TRUE(fs::create_directory(output));
 static fs::path edited;
 edited=output/"Model_00.xml";
 {
  FileSet copy(output/"project.ini",FileSet::Mode::Create);
  write(copy.stage(output/"project.ini"),"new configuration");
  write(copy.stage(edited),"first");
  EXPECT_THROW(copy.commit([](size_t n){
   if(n==1) write(edited,"later");
   if(n==2) throw std::runtime_error("interrupted");
  }),std::exception);
 }
 EXPECT_EQ(read(edited),"later");
 fs::remove(edited);
 EXPECT_TRUE(fs::is_empty(output));
 verify();
}

TEST_F(ProjectSave, NewCopyPreservesJournalPlacedDuringStaging)
{
 const auto output=dir/"copy";
 ASSERT_TRUE(fs::create_directory(output));
 const auto journal=output/".rdk-save.pending";
 {
  FileSet copy(output/"project.ini",FileSet::Mode::Create);
  write(copy.stage(output/"project.ini"),"new configuration");
  write(journal,"late writer");
  EXPECT_THROW(copy.commit(),std::exception);
 }
 EXPECT_EQ(read(journal),"late writer");
 fs::remove(journal);
 EXPECT_TRUE(fs::is_empty(output));
 verify();
}

TEST_F(ProjectSave, FailureDuringPublication)
{
 {
  FileSet files(dir/"project.ini");
  prepare(files,dir);
  EXPECT_THROW(files.commit([](size_t n){if(n==5) throw std::runtime_error("write error");}),std::runtime_error);
 }
 verify();
}

TEST_F(ProjectSave, VerifySeesAllAbsoluteTargetsUnderBothLocksAndMayReject)
{
 struct Rejected {};
 bool before=false;
 int checks=0;
 {
  FileSet files(dir/"project.ini");
  EXPECT_TRUE(files.targets().empty());
  prepare(files,dir);
  const auto paths=targets(fs::canonical(dir));
  EXPECT_EQ(files.targets(),paths);
  EXPECT_THROW(files.commit(nullptr,[&]{
   EXPECT_TRUE(before);
   ++checks;
   EXPECT_EQ(files.targets(),paths);
   for(const auto& path:paths) EXPECT_EQ(read(path),content(path,"updated"));
   EXPECT_TRUE(fs::exists(dir/".rdk-save.pending"));
   EXPECT_EQ(child(0),45);
   EXPECT_EQ(child(-3),45);
   throw Rejected{};
  },[&]{
   EXPECT_FALSE(before);
   before=true;
   EXPECT_FALSE(fs::exists(dir/".rdk-save.pending"));
   EXPECT_EQ(read(dir/"project.ini"),content(dir/"project.ini","original"));
  }),Rejected);
  EXPECT_FALSE(fs::exists(dir/".rdk-save.pending"));
 }
 EXPECT_EQ(checks,1);
 verify();
}

TEST_F(ProjectSave, PrepublicationCheckRejectsStaleOpeningAfterBackups)
{
 struct Stale {};
 const auto project=dir/"project.ini";
 const auto accepted=read(project);
 int checks=0;
 {
  FileSet files(project);
  const fs::path first=files.stage(project);
  write(first,"new configuration");
  const fs::path second=files.stage(dir/"States_00.xml");
  write(second,"new state");
  // An unrelated editor ignored the lock after the application last checked
  // the opened version. The backup already contains this later generation.
  write(project,content(project,"outsider"));
  EXPECT_THROW(files.commit([](size_t){ADD_FAILURE()<<"Unexpected publication";},
                            []{ADD_FAILURE()<<"Unexpected post-publication verification";},[&]{
   ++checks;
   EXPECT_EQ(read(first.parent_path()/"0.old"),read(project));
   EXPECT_TRUE(fs::exists(second.parent_path()/"1.absent"));
   EXPECT_FALSE(fs::exists(dir/".rdk-save.pending"));
   EXPECT_EQ(child(0),45);
   EXPECT_THROW(files.stage(dir/"late.txt"),std::runtime_error);
   if(read(project)!=accepted) throw Stale{};
  }),Stale);
 }
 EXPECT_EQ(checks,1);
 EXPECT_EQ(read(project),content(project,"outsider"));
 EXPECT_FALSE(fs::exists(dir/"States_00.xml"));
 write(project,accepted);
 verify();
}

TEST_F(ProjectSave, PublishedBytesCannotBeReplacedBeforeVerification)
{
 static fs::path model;
 model=dir/"Model_00.xml";
 // Change the final byte beyond the first buffer, preserving the length
 // and embedded NULs. The model was the first file published.
 std::string bytes(65536,'\0');
 bytes.back()='A';
 bool checked=false;
 {
  FileSet files(dir/"project.ini");
  write(files.stage(dir/"project.ini"),"updated configuration");
  write(files.stage(model),bytes);
  EXPECT_THROW(files.commit([](size_t n){
   if(n!=2) return;
   auto changed=read(model);
   changed.back()='B';
   write(model,changed);
  },[&]{checked=true;}),std::runtime_error);
 }
 EXPECT_FALSE(checked);
 bytes.back()='B';
 EXPECT_EQ(read(model),bytes);
 EXPECT_EQ(read(dir/"project.ini"),content(dir/"project.ini","original"));
 write(model,content(model,"original"));
 verify();
}

TEST_F(ProjectSave, NewCopyDetectsReplacementDuringFinalVerification)
{
 const auto output=dir/"copy";
 ASSERT_TRUE(fs::create_directory(output));
 const auto ini=output/"project.ini";
 const auto model=output/"Model_00.xml";
 bool checked=false;
 {
  FileSet copy(ini,FileSet::Mode::Create);
  write(copy.stage(ini),"config");
  write(copy.stage(model),"first");
  EXPECT_THROW(copy.commit(nullptr,[&]{
   checked=true;
   EXPECT_EQ(read(ini),"config");
   EXPECT_EQ(read(model),"first");
   write(model,"later");
  }),std::runtime_error);
 }
 EXPECT_TRUE(checked);
 EXPECT_FALSE(fs::exists(ini));
 EXPECT_EQ(read(model),"later");
 fs::remove(model);
 EXPECT_TRUE(fs::is_empty(output));
 verify();
}

TEST_F(ProjectSave, RefusesChangedDestinationImmediatelyBeforeReplacement)
{
 static fs::path destination;
 destination=dir/"project.ini";
 {
  FileSet files(destination);
  prepare(files,dir);
  EXPECT_THROW(files.commit([](size_t n){
   if(n==1) write(destination,content(destination,"outsider"));
  }),std::runtime_error);
 }
 EXPECT_EQ(read(destination),content(destination,"outsider"));
 write(destination,content(destination,"original"));
 verify();
 // The ordinary update also publishes a previously absent file exclusively.
 destination=dir/"States_00.xml";
 {
  FileSet files(dir/"project.ini");
  prepare(files,dir);
  EXPECT_THROW(files.commit([](size_t n){
   if(n==1) write(destination,"someone else");
  }),std::exception);
 }
 EXPECT_EQ(read(destination),"someone else");
 fs::remove(destination);
 verify();
}

TEST_F(ProjectSave, StagedFileModifiedAfterFirstRenameIsNotPublished)
{
 static fs::path staged;
 {
  FileSet files(dir/"project.ini");
  staged=files.stage(dir/"project.ini");
  write(staged,"first");
  write(files.stage(dir/"Model_00.xml"),"published");
  EXPECT_THROW(files.commit([](size_t n){if(n==1) write(staged,"later");}),std::runtime_error);
 }
 verify();
}

TEST_F(ProjectSave, RecoveryAfterExitInVerifyKeepsExternalChanges)
{
 ASSERT_EQ(child(-2),44);
 const auto model=dir/"Model_00.xml";
 const auto state=dir/"States_00.xml";
 EXPECT_EQ(read(dir/"project.ini"),content(dir/"project.ini","updated"));
 write(model,content(model,"foreign"));
 write(state,content(state,"foreign"));
 { FileSet recover(dir/"project.ini"); }
 EXPECT_EQ(read(model),content(model,"foreign"));
 EXPECT_EQ(read(state),content(state,"foreign"));
 write(model,content(model,"original"));
 fs::remove(state);
 verify();
}

TEST_F(ProjectSave, InterruptedCopyKeepsLaterEditAndRemovesOwnFiles)
{
 const auto output=dir/"copy";
 ASSERT_TRUE(fs::create_directory(output));
 ASSERT_EQ(child(-4),44);
 ASSERT_EQ(read(output/"project.ini"),"config");
 write(output/"Model_00.xml","later");
 { FileSet recover(output/"project.ini"); }
 EXPECT_FALSE(fs::exists(output/"project.ini"));
 EXPECT_EQ(read(output/"Model_00.xml"),"later");
 fs::remove(output/"Model_00.xml");
 EXPECT_TRUE(fs::is_empty(output));
 verify();
}

TEST_F(ProjectSave, NewJournalCannotBeReadAsLegacyOrRecoveredWithoutReference)
{
 ASSERT_EQ(child(3),44);
 const auto journal=dir/".rdk-save.pending";
 const auto original=read(journal);
 // Simulate the old reader up to its first absolute path check.
 std::istringstream in(original);
 std::string token,name;
 size_t count=0;
 ASSERT_TRUE(std::getline(in,token,' ') && (in>>count) && (in>>std::quoted(name)));
 EXPECT_EQ(count,targets(dir).size());
 EXPECT_FALSE(fs::path(name).is_absolute());
 const auto reference=dir/(".rdk-save-"+token)/"2.expected";
 const auto bytes=read(reference);
 fs::remove(reference);
 EXPECT_THROW({FileSet retry(dir/"project.ini");},std::exception);
 EXPECT_EQ(read(journal),original);
 EXPECT_EQ(read(dir/"Model_00.xml"),content(dir/"Model_00.xml","updated"));
 write(reference,bytes);
 { FileSet recover(dir/"project.ini"); }
 verify();
}

TEST_F(ProjectSave, RecoversLegacyUpdateAndCopyMarkers)
{
 // A pre-upgrade journal has no format tag and no independent reference.
 const auto journal=dir/".rdk-save.pending";
 const auto state=dir/"States_00.xml";
 for(const std::string marker:{"","copy1 0 14695981039346656037"})
 {
  const std::string token(32,'a');
  const auto temp=dir/(".rdk-save-"+token);
  ASSERT_TRUE(fs::create_directory(temp));
  const auto root=fs::canonical(dir);
  const auto target=root/state.filename();
  write(temp/"0.path",root.string()+"\n"+target.string());
  write(temp/"0.absent",marker);
  write(state,"foreign");
  std::ostringstream plan;
  plan<<token.c_str()<<" 1\n"<<std::quoted(target.string())<<'\n';
  write(journal,plan.str());
  { FileSet recover(dir/"project.ini"); }
  if(marker.empty()) EXPECT_FALSE(fs::exists(state));
  else
  {
   EXPECT_EQ(read(state),"foreign");
   fs::remove(state);
  }
  verify();
 }
}

TEST_F(ProjectSave, FailedRollbackCanBeResumed)
{
 ASSERT_EQ(child(6),44);
 const auto token=read(dir/".rdk-save.pending").substr(0,32);
 const auto blocked=dir/(".rdk-save-"+token)/"5.old.restore";
 ASSERT_TRUE(fs::create_directory(blocked));
 EXPECT_THROW({FileSet retry(dir/"project.ini");},std::exception);
 ASSERT_TRUE(fs::exists(dir/".rdk-save.pending"));
 EXPECT_EQ(read(dir/"Model_00.xml"),content(dir/"Model_00.xml","original"));
 EXPECT_EQ(read(dir/"Interface.xml"),content(dir/"Interface.xml","updated"));
 fs::remove(blocked);
 { FileSet retry(dir/"project.ini"); }
 verify();
}

TEST_F(ProjectSave, InterruptedWriterReservesSharedChannels)
{
 ASSERT_EQ(child(5),44);
 const auto shared=dir/"external"/"second channel.xml";
 const auto other=dir/"separate";
 fs::create_directory(other);
 EXPECT_THROW({FileSet open(shared);},std::exception);
 {
  FileSet files(other/"project.ini");
  EXPECT_THROW(files.includeFile(shared),std::exception);
 }
 {
  FileSet files(other/"project.ini");
  write(files.stage(other/"project.ini"),"other");
  EXPECT_THROW(files.stage(shared),std::exception);
 }
 EXPECT_EQ(read(shared),content(shared,"updated"));
 { FileSet recover(dir/"project.ini"); }
 verify();
 { FileSet files(other/"project.ini"); files.includeFile(shared); }
}

TEST_F(ProjectSave, CorruptJournalCannotOverwriteFiles)
{
 ASSERT_EQ(child(3),44);
 const auto p=dir/".rdk-save.pending";
 const auto plan=read(p);
 auto wrong=plan;
 wrong.replace(wrong.find("Model_00.xml"),12,"unrelated");
 write(p,wrong);
 EXPECT_THROW({FileSet retry(dir/"project.ini");},std::exception);
 EXPECT_EQ(read(dir/"unrelated"),"keep");
 EXPECT_EQ(read(p),wrong);
 write(p,plan);
 { FileSet retry(dir/"project.ini"); }
 verify();
}

TEST_F(ProjectSave, SerializationAndNameFailures)
{
 {
  FileSet files(dir/"project.ini");
  files.stage(dir/"project.ini");
  EXPECT_THROW(files.commit(),std::exception);
 }
 verify();
 {
  FileSet files(dir/"project.ini");
  prepare(files,dir);
  EXPECT_THROW(files.stage(dir/"."/"Model_00.xml"),std::exception);
 }
 verify();
}

TEST_F(ProjectSave, ConcurrentWriterIsExcludedAndCleanCommitSurvivesReopen)
{
 {
  FileSet files(dir/"project.ini");
  prepare(files,dir);
  ASSERT_EQ(child(0),45);
  files.commit();
 }
 { FileSet reopen(dir/"project.ini"); }
 verify(true);
}
}

int main(int argc,char** argv)
{
 QCoreApplication app(argc,argv);
 if(argc==3 && std::string(argv[1])=="--child")
 {
  static const int stopAt=std::atoi(argv[2]);
  try
  {
   const auto dir=fs::current_path();
   if(read(dir/"unrelated")!="keep") return 2;
   if(stopAt==0 || stopAt==-3)
   {
    FileSet busy(stopAt==0?dir/"project.ini":dir/"external"/"second channel.xml");
    return 1;
   }
   if(stopAt==-4)
   {
    const auto destination=dir/"copy";
    FileSet copy(destination/"project.ini",FileSet::Mode::Create);
    write(copy.stage(destination/"project.ini"),"config");
    write(copy.stage(destination/"Model_00.xml"),"first");
    copy.commit(nullptr,[]{std::_Exit(44);});
    return 1;
   }
   if(stopAt==-1)
   {
    for(const auto& path:targets(dir)) if(fs::exists(path)) return 2;
   }
   else if(read(dir/"project.ini")!=content(dir/"project.ini","original")) return 2;
   FileSet files(dir/"project.ini");
   prepare(files,dir);
   if(stopAt==-2)
   {
    files.commit(nullptr,[]{std::_Exit(44);});
    return 1;
   }
   files.commit([](size_t n){if(int(n)==(stopAt==-1?7:stopAt)) std::_Exit(44);});
  }
  catch(const ProjectBusy&){return stopAt==0 || stopAt==-3 ? 45 : 3;}
  catch(const std::exception&){return 3;}
  return 1;
 }
 testing::InitGoogleTest(&argc,argv);
 return RUN_ALL_TESTS();
}
