#include "../../../App/NeuroModelerConsole/TimeLearnerRecognitionRecording.h"
#include <QTemporaryDir>
#include <iostream>

int main() try {
    using namespace RDK::Recording;
    QTemporaryDir directory;NmsdkWorker::Require(directory.isValid(),"temporary_directory_failed");
    const auto path=directory.filePath(QString::fromUtf8("распознавание.nmrec"));
    FileRecording file(path,{{"synthetic_codec_fixture",true}});auto& session=file.Session();
    TraceSchema schema;
    const auto channel=[&](QString name){schema.channels.append(QJsonObject{{"name",name},{"units","raw"},{"source","codec_fixture"}});};
    channel("stimulus");for(int i=0;i<17;++i)channel("soma"+QString::number(i));channel("lt_output");channel("lt_potential");
    const auto stream=session.RegisterStream(schema);session.BeginTrial(stream,{{"trial_id","trial"}});
    const auto position=session.TrialPosition(stream);const auto trial=session.TrialId(stream);
    for(int row=0;row<3;++row) {
        if(row<2)session.AppendEvent(stream,{{"kind","raw_event_histories"},{"time",row/2000.},
            {"stimulus_history",row==0?QJsonArray{0.}:QJsonArray{0.,.0005}},
            {"spike_history",row==0?QJsonArray{}:QJsonArray{.0005}}});
        session.AppendDoubleSource(stream,row/2000.,20,[&](std::size_t column){return double(column)+row;});
    }
    const QJsonObject packet{{"trial_id","trial"},{"sample_count",3}};
    session.EndObservation(stream,{{"complete",true},{"valid",true},{"reason","window_closed"},{"packet",packet}});
    NmsdkWorker::Require(!session.Status().invalid,"recording_failed");file.Flush();
    // Validate a closed observation while the job container is still open.
    NmsdkWorker::RecordedRecognitionReader reader(path,position,stream,trial,17,true,packet);
    NMSDK::TimeLearner::NativeRecognitionTrialSample sample;
    for(int row=0;row<3;++row) {
        NmsdkWorker::Require(reader.Next(sample),"missing_sample");
        NmsdkWorker::Require(sample.time==row/2000. && sample.somaPotentials.size()==17 &&
            sample.somaPotentials[16]==17.+row && sample.ltOutput==18.+row && sample.thresholdPotential==19.+row,
            "sample_changed");
        NmsdkWorker::Require(sample.stimulusHistory==(row==0?std::vector<double>{0.}:std::vector<double>{0.,.0005}),"history_changed");
    }
    NmsdkWorker::Require(!reader.Next(sample),"extra_sample");
    bool rejected=false;
    try {NmsdkWorker::RecordedRecognitionReader wrong(path,position,stream,trial+1,17,true,packet);}
    catch(const std::exception&){rejected=true;}
    NmsdkWorker::Require(rejected,"wrong_trial_accepted");file.Close({{"execution","completed"}});
    std::cout<<"recorded recognition reader contract passed\n";return 0;
} catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
