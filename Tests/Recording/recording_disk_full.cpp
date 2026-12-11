#include "../../Core/Utilities/Recording/RecordingSession.h"
#include <fstream>
#include <iostream>
#include <random>

// Interactive fault fixture. The controller supplies an isolated filesystem,
// waits for READY, fills only that filesystem, then sends GO. Not a ctest:
// running it without the external fault must fail rather than claim coverage.
int main(int argc,char** argv)
{
    using namespace RDK::Recording;
    if(argc!=2)return 2;
    try {
        std::ofstream output(argv[1],std::ios::binary|std::ios::out);
        if(!output)return 3;
        RecordingSession session(output,nullptr,{{"synthetic_disk_full_fixture",true}});
        TraceSchema schema;
        for(int i=0;i<17;++i)schema.channels.append(QJsonObject{
            {"name",QString::number(i)},{"source","synthetic_fault_fixture"},{"units","raw"}});
        const auto stream=session.RegisterStream(schema);
        session.BeginTrial(stream,{{"trial_id","closed-before-failure"}});
        session.AppendSample(stream,-0.,std::vector<double>(17,-0.));
        session.AppendSample(stream,.1,std::vector<double>(17,1.));
        session.EndObservation(stream,{{"complete",true},{"valid",true},{"reason","fixture_closed"}});
        output.flush();
        if(session.Status().invalid || !output)return 4;
        std::cout<<"READY"<<std::endl;
        std::string command;std::getline(std::cin,command);
        if(command!="GO")return 5;
        session.BeginTrial(stream,{{"trial_id","interrupted-by-disk-full"}});
        std::mt19937_64 random(39173);
        std::vector<double> values(17);
        for(unsigned row=0;row<20000 && !session.Status().invalid;++row) {
            for(auto& value:values)value=double(random()>>11)*0x1p-53;
            session.AppendSample(stream,.2+row*.0005,values);
        }
        const auto failed=session.Status();
        if(!failed.invalid || failed.closed || failed.observations!=1)return 6;
        session.EndRun({{"execution","completed"}});
        if(session.Status().closed)return 7;
        std::cout<<"EXPECTED_RECORDING_FAILURE"<<std::endl;
        return 0;
    } catch(const std::exception& error) {
        std::cerr<<error.what()<<std::endl;return 8;
    }
}
