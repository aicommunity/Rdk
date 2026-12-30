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
   if(stopAt==-1)
   {
    for(const auto& path:targets(dir)) if(fs::exists(path)) return 2;
   }
   else if(read(dir/"project.ini")!=content(dir/"project.ini","original")) return 2;
   FileSet files(dir/"project.ini");
   if(stopAt==0) return 1;
   prepare(files,dir);
   files.commit([](size_t n){if(int(n)==(stopAt==-1?7:stopAt)) std::_Exit(44);});
  }
  catch(const std::exception&){return stopAt==0?45:3;}
  return 1;
 }
 testing::InitGoogleTest(&argc,argv);
 return RUN_ALL_TESTS();
}
