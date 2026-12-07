#include "../../Core/Utilities/Recording/ChunkTrace.h"
#include "../../Core/Utilities/Recording/RecordingSession.h"
#include "../../Core/Utilities/Recording/FileRecording.h"
#include <QTemporaryDir>
#include <fstream>
#include <iostream>
#include <sstream>
#include <cstring>
using namespace RDK::Recording;
void Check(bool value){if(!value)throw std::runtime_error("contract_failed");}
int main(int argc,char** argv) try {
    if((argc==2 || argc==3) && std::string(argv[1])=="artifacts") {
        QTemporaryDir directory;Check(directory.isValid());
        const auto path=argc==3?QString::fromUtf8(argv[2]):directory.filePath("members.nmrec");
        RecordingPolicy policy;policy.chunkBytes=4096;
        FileRecording file(path,{{"synthetic_codec_fixture",true}},policy);auto& session=file.Session();
        const auto append=[&](const QString& name,const std::string& raw,const QString& status="stored") {
            std::istringstream input(raw,std::ios::binary);
            const auto sha=QString::fromLatin1(QCryptographicHash::hash(QByteArray(raw.data(),int(raw.size())),QCryptographicHash::Sha256).toHex());
            session.AppendArtifact(name,input,raw.size(),sha,status);Check(!session.Status().invalid);
        };
        Check(QString::fromUtf8("каталог/packet.json").toUtf8()==QByteArray::fromHex("d0bad0b0d182d0b0d0bbd0bed0b32f7061636b65742e6a736f6e"));
        append(QString::fromUtf8("каталог/packet.json"),"{\"exact\":1.00}\r\n","censored");append("empty",{});
        std::string large;for(int i=0;i<1200000;++i)large.push_back(char(i%256));append("large",large);
        for(int i=0;i<2000;++i)append("tiny/"+QString::number(i),{});
        file.Close({{"execution","completed"}});Check(session.Status().artifacts==2003);
        if(argc==2)Check(QDir(directory.path()).entryList(QDir::Files|QDir::Hidden).size()==2);
        std::ifstream input(std::filesystem::u8path(path.toUtf8().constData()),std::ios::binary);
        ChunkTraceReader reader(input);ArtifactMemberReader members(directory.path());Frame frame;std::uint64_t total=0;
        while(reader.Next(frame))if(members.Feed(frame))total+=members.data.size();
        members.CheckComplete();Check(reader.Complete() && members.Count()==2003 && total==large.size()+16);
        {
            FileRecording duplicate(directory.filePath("duplicate.nmrec"),{});std::istringstream one(""),two("");
            const auto sha=QString::fromLatin1(QCryptographicHash::hash({},QCryptographicHash::Sha256).toHex());
            duplicate.Session().AppendArtifact("same",one,0,sha);Check(!duplicate.Session().Status().invalid);
            duplicate.Session().AppendArtifact("same",two,0,sha);Check(duplicate.Session().Status().invalid);
            duplicate.Session().EndRun({});Check(!duplicate.Session().Status().closed);
        }
        std::cout<<"artifact member contract passed\n";return 0;
    }
    if(argc==3 && std::string(argv[1])=="read-artifacts") {
        QTemporaryDir directory;Check(directory.isValid());
        std::ifstream input(std::filesystem::u8path(argv[2]),std::ios::binary);
        ChunkTraceReader reader(input);ArtifactMemberReader members(directory.path());Frame frame;
        while(reader.Next(frame))members.Feed(frame);
        members.CheckComplete();Check(reader.Complete() && members.Count()>0);
        std::cout<<members.Count()<<" verified members\n";return 0;
    }
    if(argc==2 && std::string(argv[1])=="files") {
        QTemporaryDir directory;Check(directory.isValid());const auto path=directory.filePath(QString::fromUtf8("наблюдение.nmrec"));
        FileRecording file(path,{{"run_id","unicode"}});TraceSchema schema;
        schema.channels.append(QJsonObject{{"name","soma"},{"units","raw"},{"source","native"}});
        auto& session=file.Session();const auto stream=session.RegisterStream(schema);
        session.BeginTrial(stream,{{"trial_id","one"}});
        session.AppendDoubleSource(stream,0.,1,[](std::size_t){return -0.;});
        std::istringstream blob("snapshot");session.AppendSnapshotStream(stream,blob,8);
        session.AppendSnapshot(stream,{});
        session.EndObservation(stream,{{"complete",false},{"valid",false},{"reason","cancelled"}});
        file.Close({{"execution","cancelled"}});
        bool rejected=false;try{FileRecording duplicate(path,{});}catch(const TraceError&){rejected=true;}
        Check(rejected);QFile input(path);Check(input.open(QIODevice::ReadOnly));Check(input.read(8)==QByteArray("NMRREC01"));
        std::cout<<"exclusive Unicode recording passed\n";return 0;
    }
    if(argc==2 && std::string(argv[1])=="faults") {
        std::ostringstream stream(std::ios::binary);ChunkTraceWriter writer(stream);Frame frame;frame.payload="sample";
        writer.Append(frame);writer.Finish();const auto original=stream.str();
        for(std::size_t i=0;i<original.size();++i) {
            auto damaged=original;damaged[i]^=1;std::istringstream input(damaged,std::ios::binary);
            bool rejected=false;try{ChunkTraceReader reader(input);while(reader.Next(frame)){};}catch(const TraceError&){rejected=true;}
            Check(rejected);
        }
        std::ostringstream broken;ChunkTraceWriter failed(broken);broken.setstate(std::ios::badbit);
        bool rejected=false;try{failed.Append(frame);}catch(const TraceError&){rejected=true;}
        Check(rejected && failed.Failed());rejected=false;
        try{failed.Finish();}catch(const TraceError&){rejected=true;}Check(rejected);
        std::cout<<"corruption and poisoned writer passed\n";return 0;
    }
    if(argc==3 && std::string(argv[1])=="matrix") {
        std::ofstream output(argv[2],std::ios::binary);RecordingSession session(output,nullptr,{{"synthetic_codec_fixture",true}});
        TraceSchema schema;schema.channels.append(QJsonObject{{"name","matrix"},{"units","raw"},{"source","fixture"}});
        schema.type=ValueType::Int32;schema.dimensions={1024,1024};const auto stream=session.RegisterStream(schema);Check(stream!=0);
        session.BeginTrial(stream,{{"trial_id","wide"}});
        session.AppendEventAt(stream,-0.,{{"kind","signed_zero_fixture"}});
        std::uint64_t payload=0x7ff8000000000035ULL;double special;std::memcpy(&special,&payload,8);
        session.AppendEventAt(stream,special,{{"kind","nan_payload_fixture"}});
        session.AppendIntSource(stream,-0.,1024*1024,[](std::size_t n){return std::int32_t(n)-524288;});
        session.EndObservation(stream,{{"complete",false},{"valid",false},{"reason","fixture"}});session.EndRun({{"execution","completed"}});
        Check(session.Status().closed && !session.Status().invalid && session.Status().samples==1);return 0;
    }
    if(argc==3 && std::string(argv[1])=="session") {
        std::ofstream output(argv[2],std::ios::binary);
        RecordingSession session(output,nullptr,{{"run_id","contract"}});
        TraceSchema schema;
        for(int i=0;i<17;++i)schema.channels.append(QJsonObject{{"name",QString::number(i)},{"units","model_units_SI_unverified"},{"source","native_after_children"}});
        const auto stream=session.RegisterStream(schema);Check(stream!=0);
        session.BeginTrial(stream,{{"trial_id","first"}});
        for(int i=0;i<20000;++i)session.AppendSample(stream,double(i)/20000.,std::vector<double>(17,double(i)));
        session.EndObservation(stream,{{"complete",true},{"valid",true},{"reason","window_closed"}});
        session.BeginTrial(stream,{{"trial_id","reset"}},1);
        session.AppendSample(stream,-0.,std::vector<double>(17,-0.));
        session.EndObservation(stream,{{"complete",false},{"valid",false},{"reason","cancelled"}});
        session.EndRun({{"execution","cancelled"}});
        Check(session.Status().closed && !session.Status().invalid && session.Status().samples==20001);
        std::cout<<"session contract passed\n";return 0;
    }
    if(argc==3 && std::string(argv[1])=="read") {
        std::ifstream input(argv[2],std::ios::binary);ChunkTraceReader reader(input);Frame frame;
        std::uint64_t count=0;while(reader.Next(frame))++count;
        Check(reader.Complete());std::cout<<count<<'\n';return 0;
    }
    std::ostringstream stream(std::ios::binary),index(std::ios::binary);
    ChunkTraceWriter writer(stream,&index);Frame sample;sample.type=RecordType::Sample;
    sample.stream=2;sample.trial=3;sample.schema=4;sample.revision=5;
    sample.payload=QByteArray("\x00\x80\xff",3);writer.Append(sample);
    sample.payload=QByteArray(MaximumChunkBytes,'x');writer.Append(sample);writer.Finish();
    const auto bytes=stream.str();Check(index.str().size()==48);
    std::istringstream input(bytes,std::ios::binary);ChunkTraceReader reader(input);Frame result;
    Check(reader.Next(result) && result.payload==QByteArray("\x00\x80\xff",3));
    Check(reader.Next(result) && result.payload==sample.payload);
    Check(!reader.Next(result) && reader.Complete());
    for(std::size_t n=0;n<bytes.size();++n) {
        std::istringstream broken(bytes.substr(0,n),std::ios::binary);ChunkTraceReader diagnostic(broken,true);
        while(diagnostic.Next(result)){}Check(!diagnostic.Complete() && !diagnostic.Error().empty());
    }
    if(argc==3 && std::string(argv[1])=="write") {
        std::ofstream output(argv[2],std::ios::binary);output.write(bytes.data(),bytes.size());Check(bool(output));
    }
    std::cout<<"recording contract passed\n";return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
