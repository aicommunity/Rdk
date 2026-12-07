#include "../../Core/Utilities/Recording/ChunkTrace.h"
#include "../../Core/Utilities/Recording/RecordingSession.h"
#include <fstream>
#include <iostream>
#include <sstream>
using namespace RDK::Recording;
void Check(bool value){if(!value)throw std::runtime_error("contract_failed");}
int main(int argc,char** argv) try {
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
