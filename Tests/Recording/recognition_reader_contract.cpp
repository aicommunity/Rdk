#include "../../../App/NeuroModelerConsole/TimeLearnerRecognitionRecording.h"
#include <QTemporaryDir>
#include <iostream>

static std::vector<double> ExpectedHistory(int row) {
        std::vector<double> values;
        if(row<3) {for(int i=0;i<140000;++i)values.push_back(double(i)/2000.);
            if(row>0)values.front()=-0.;if(row==2)values.push_back(.77);}
        else if(row==4)values={-0.,.5};
        return values;
}


static QJsonObject Segmented(const QString& path) {
    using namespace RDK::Recording;
    FileRecording file(path,{{"synthetic_codec_fixture",true}});auto& session=file.Session();
    TraceSchema schema;
    for(const auto& name:{"stimulus","soma0","lt_output"})
        schema.channels.append(QJsonObject{{"name",name},{"units","raw"},{"source","codec_fixture"}});
    const auto stream=session.RegisterStream(schema);session.BeginTrial(stream,{{"trial_id","segmented"}});
    const auto position=session.TrialPosition(stream);const auto trial=session.TrialId(stream);
    NmsdkWorker::EventHistoryEncoder histories;
    for(int row=0;row<5;++row) {
        histories.Append(session,stream,row/2000.,ExpectedHistory(row),{});
        session.AppendSample(stream,row/2000.,{double(row),-0.,1.});
    }
    const QJsonObject packet{{"trial_id","segmented"},{"sample_count",5},{"source_observation_schema",1}};
    session.EndObservation(stream,{{"complete",true},{"valid",true},{"reason","fixture"},{"packet",packet}});
    NmsdkWorker::Require(!session.Status().invalid,"segmented_history_recording_failed");file.Flush();
    NmsdkWorker::RecordedRecognitionReader reader(path,position,stream,trial,1,false,packet);
    NMSDK::TimeLearner::NativeRecognitionTrialSample sample;
    for(int row=0;row<5;++row) {
        const auto values=ExpectedHistory(row);
        NmsdkWorker::Require(reader.Next(sample) && sample.stimulusHistory.size()==values.size() &&
            (values.empty() || std::memcmp(values.data(),sample.stimulusHistory.data(),values.size()*8)==0) &&
            sample.spikeHistory.empty(),"segmented_history_bits_changed");
    }
    NmsdkWorker::Require(!reader.Next(sample),"segmented_history_extra_sample");file.Close({{"execution","completed"}});
    return {{"reference",QJsonObject{{"stream",double(stream)},{"trial",double(trial)},{"channels",1},
        {"offset",double(position.offset)},{"sequence",double(position.sequence)},
        {"preceding_raw_bytes",double(position.rawBytes)}}},{"packet",packet},{"schema",schema.Encode()}};
}

int main(int argc,char** argv) try {
    using namespace RDK::Recording;
    if(argc==3 && std::string(argv[1])=="histories") {
        std::cout<<QJsonDocument(Segmented(QString::fromUtf8(argv[2]))).toJson(QJsonDocument::Compact).constData()<<'\n';return 0;
    }
    if(argc==4 && std::string(argv[1])=="read-histories") {
        QFile metadata(QString::fromUtf8(argv[3]));NmsdkWorker::Require(metadata.open(QIODevice::ReadOnly),"metadata_open");
        const auto info=QJsonDocument::fromJson(metadata.readAll()).object(),ref=info["reference"].toObject();
        const auto path=QString::fromUtf8(argv[2]);
        std::ifstream physical(std::filesystem::u8path(path.toUtf8().constData()),std::ios::binary);
        ChunkTraceReader strict(physical);Frame frame;while(strict.Next(frame)){}
        NmsdkWorker::Require(strict.Complete(),"physical_container_incomplete");
        NmsdkWorker::RecordedRecognitionReader reader(path,
            {std::uint64_t(ref["offset"].toDouble()),std::uint64_t(ref["sequence"].toDouble()),std::uint64_t(ref["preceding_raw_bytes"].toDouble())},
            std::uint64_t(ref["stream"].toDouble()),std::uint64_t(ref["trial"].toDouble()),1,false,info["packet"].toObject());
        NMSDK::TimeLearner::NativeRecognitionTrialSample sample;
        for(int row=0;row<5;++row) {
            const auto values=ExpectedHistory(row);
            NmsdkWorker::Require(reader.Next(sample) && values.size()==sample.stimulusHistory.size() &&
                (values.empty() || std::memcmp(values.data(),sample.stimulusHistory.data(),values.size()*8)==0),"cross_language_history_bits");
        }
        NmsdkWorker::Require(!reader.Next(sample),"cross_language_extra_sample");
        std::cout<<"python_history_fixture_verified\n";return 0;
    }
    QTemporaryDir directory;NmsdkWorker::Require(directory.isValid(),"temporary_directory_failed");
    {
        const auto root=directory.filePath("failure");QDir().mkdir(root);
        NmsdkWorker::NativeJobRecording recording(root,{{"job",QJsonObject{{"sha256","fixture"}}},{"sha256","envelope"}},{});
        bool physicalCallbackReturned=false;
        recording.Boundary([]{throw TraceError("injected_recording_io_error");});
        physicalCallbackReturned=true;
        NmsdkWorker::Require(physicalCallbackReturned && recording.Session().Status().invalid,"recording_boundary_threw");
        bool rejected=false;try {recording.Check();}catch(const std::exception&){rejected=true;}
        NmsdkWorker::Require(rejected && QFileInfo::exists(root+"/recording-failure.json"),"recording_job_failure_missing");
        QFile marker(root+"/recording-failure.json");NmsdkWorker::Require(marker.open(QIODevice::ReadOnly),"failure_marker_open");
        const auto failure=QJsonDocument::fromJson(marker.readAll()).object();
        // Independently calculated with Python canonical_model_sha256.
        NmsdkWorker::Require(failure["sha256"]==QJsonValue("f8af66ecd45a9e69766c1679b98124d5ce3cce07c14b9382c095d66975549499") &&
            failure["physical_result"].isNull(),"failure_signature_or_physical_result_changed");
    }
    Segmented(directory.filePath("segmented.nmrec"));
    const auto path=directory.filePath(QString::fromUtf8("СЂР°СЃРїРѕР·РЅР°РІР°РЅРёРµ.nmrec"));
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
