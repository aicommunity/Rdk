#include "../../../App/NeuroModelerConsole/TimeLearnerRecognitionRecording.h"
#include <QTemporaryDir>
#include <iostream>
#include "../../../Libraries/Nmsdk-PulseLib/Core/TimeLearner/NativeRecognitionContentIdentity.h"
#include "../../../Libraries/Nmsdk-PulseLib/Core/TimeLearner/NativeRecognitionProofResolver.h"
#include "../../../Libraries/Nmsdk-PulseLib/Core/TimeLearner/NativeRecognitionRawContext.h"
#include <sstream>
#include "../../../App/NeuroModelerConsole/RecordingRawContextStorage.h"
#include "../../../App/NeuroModelerConsole/SessionRecognitionProofs.h"
#include "../../../App/NeuroModelerConsole/RecordedRecognitionProofInput.h"
#include "../../../App/NeuroModelerConsole/TimeLearnerRecordingProofContext.h"

static void SourceJobWrappers(const QString& directory) {
    using namespace NmsdkWorker;
    const auto root=QDir(directory).filePath("source-job-wrapper");QDir().mkdir(root);
    const auto job=Signed({{"kind","timelearner_native_evaluation_job"},{"schema_version",1}});
    const QJsonObject source{{"container",QJsonObject{{"path","sources/fixture.nmrec"},{"bytes",1},{"sha256",QString(64,'a')}}},
        {"index",QJsonObject{{"path","recording-objects/index.jsonl"},{"bytes",1},{"sha256",QString(64,'b')}}},
        {"maximum_index_bytes",1048576},{"content_ids",QJsonArray{QString(64,'c')}}};
    const auto wrap=[&](const QJsonObject& value) {
        return Signed({{"kind","timelearner_recorded_source_job"},{"schema_version",1},{"job",value},
            {"recording_sources",QJsonArray{source}}});
    };
    const auto document=wrap(job);Write(root,"valid.json",document);const auto path=QDir(root).filePath("valid.json");
    NativeRecordingInputSpec input;Require(ReadNativeJobDocument(path,&input)==job && input.present && input.sources.size()==1 &&
        input.envelopeSha256==document["sha256"].toString(),"source_wrapper_changed_signed_job");
    bool rejected=false;try {ReadNativeJobDocument(path);}catch(const std::exception&){rejected=true;}
    Require(rejected,"source_wrapper_accepted_without_capability");
    rejected=false;try {ReadNativeJobDocument(path,&input);}catch(const std::exception&){rejected=true;}
    Require(rejected,"source_context_reused_across_jobs");
    const auto recorded=Signed({{"kind","timelearner_recorded_job"},{"schema_version",1},{"job",job},
        {"recording",RDK::Recording::RecordingPolicy{}.Encode()}});
    Write(root,"recorded.json",wrap(recorded));NativeRecordingInputSpec recordedInput;
    std::optional<RDK::Recording::RecordingPolicy> policy;QJsonObject envelope;
    Require(ReadRecordingDocument(QDir(root).filePath("recorded.json"),policy,envelope,&recordedInput)==job &&
        policy && envelope==recorded && recordedInput.present,"source_wrapper_changed_recording_envelope");
    for(int mutation=0;mutation<5;++mutation) {
        auto changed=document;
        if(mutation==0)changed["sha256"]=QString(64,'d');
        else {
            if(mutation==1)changed["recording_sources"]=QJsonArray{};
            if(mutation==2) {
                auto bad=source;auto container=bad["container"].toObject();container["path"]="../escape.nmrec";bad["container"]=container;
                changed["recording_sources"]=QJsonArray{bad};
            }
            if(mutation==3) {auto bad=source;bad["maximum_index_bytes"]=true;changed["recording_sources"]=QJsonArray{bad};}
            if(mutation==4)changed["job"]=document;
            changed.remove("sha256");changed=Signed(changed);
        }
        const auto name="bad-"+QString::number(mutation)+".json";Write(root,name,changed);NativeRecordingInputSpec invalid;
        rejected=false;try {ReadNativeJobDocument(QDir(root).filePath(name),&invalid);}catch(const std::exception&){rejected=true;}
        Require(rejected,"invalid_source_wrapper_accepted");
    }
}

static QJsonObject SessionProofs(const QString& directory) {
    using namespace NMSDK::TimeLearner;
    const auto root=QDir(directory).filePath("session-proof-context");QDir().mkdir(root);
    auto owner=std::make_shared<NmsdkWorker::NativeJobRecording>(root,QJsonObject{},RDK::Recording::RecordingPolicy{});
    auto context=std::make_shared<NmsdkWorker::SessionRecognitionProofs>(owner);
    NativeRecognitionTrialObservation o;o.request.runId="fixture";o.request.trialId="proof";
    o.request.maximumSamples=1;o.request.duration=.5;o.request.pattern.Resize(1,1);o.request.pattern(0,0)=-0.;
    o.request.recording=context->MakeRecording(o.request,1);
    o.modelBefore=o.modelAfter=std::string(64,'a');o.frequencyHz=2.;o.begin=-0.;o.end=o.closedAt=.5;
    o.reason="technical_codec_fixture";o.recordedSampleCount=1;o.stimulusTimes={-0.};
    auto hooks=o.request.recording;hooks->onPrepared(o.modelBefore);
    NativeRecognitionTrialSample sample;sample.time=-0.;sample.stimulus=-0.;sample.somaPotentials={-0.};
    hooks->onSample(sample);hooks->onObservation(o);
    const auto reference=context->Store(o),packet=NativeRecognitionTrialJsonWithReference(o,reference);
    NmsdkWorker::Require(context->Store(o)==reference,"session_proof_duplicate_changed_reference");
    auto restored=o;restored.begin=0.;restored.stimulusTimes.front()=0.;restored.request.pattern(0,0)=0.;
    restored.request.recording=context->Bind(reference,o.request,packet);
    NmsdkWorker::Require(!restored.request.recording->onPrepared && !restored.request.recording->onSample &&
        !restored.request.recording->onSampleHistoryView && !restored.request.recording->onObservation &&
        restored.request.recording->sinkIdentity.expired(),"session_input_binding_writable");
    context->RestoreRawContext(restored);CheckNativeRecognitionContent(restored,reference);
    NmsdkWorker::Require(NativeRecognitionTrialJson(restored)==packet,"session_proof_metadata_changed");
    bool rejected=false;try {context->Store(restored);}catch(const std::exception&){rejected=true;}
    NmsdkWorker::Require(rejected,"session_input_accepted_as_owned_output");
    auto missing=reference;missing["content_id"]=QString(64,'b');rejected=false;
    try {context->Bind(missing,o.request,packet);}catch(const std::exception&){rejected=true;}
    NmsdkWorker::Require(rejected,"missing_session_proof_accepted");
    const auto index=context->FinishIndex();
    NmsdkWorker::Require(index["bytes"].toDouble()>0 && index["sha256"].toString().size()==64 &&
        owner->Session().Status().artifacts==1,"session_proof_index_not_stored");
    owner->Close("completed");CheckNativeRecognitionContent(restored,reference);
    QFile closed(owner->Path());NmsdkWorker::Require(closed.open(QIODevice::ReadOnly),"source_fixture_open");
    const auto sourceBytes=std::uint64_t(closed.size());QCryptographicHash sha(QCryptographicHash::Sha256);
    NmsdkWorker::Require(sha.addData(&closed),"source_fixture_hash");closed.close();
    const auto digest=QString::fromLatin1(sha.result().toHex());QTemporaryDir scratch;
    NmsdkWorker::Require(scratch.isValid(),"source_fixture_scratch");
    NmsdkWorker::RecordedRecognitionProofInput input(owner->Path(),sourceBytes,digest,index,scratch.path(),1048576);
    auto imported=restored;imported.begin=0.;imported.stimulusTimes.front()=0.;imported.request.pattern(0,0)=0.;
    imported.request.recording=input.Bind(reference,o.request,packet);input.RestoreRawContext(imported);
    CheckNativeRecognitionContent(imported,reference);
    NmsdkWorker::Require(!imported.request.recording->onObservation && imported.request.recording->sinkIdentity.expired(),
        "foreign_proof_binding_writable");
    rejected=false;try {
        NmsdkWorker::RecordedRecognitionProofInput changed(owner->Path(),sourceBytes,QString(64,'b'),index,scratch.path(),1048576);
    } catch(const std::exception&){rejected=true;}
    NmsdkWorker::Require(rejected,"wrong_source_container_sha_accepted");
    rejected=false;try {
        NmsdkWorker::RecordedRecognitionProofInput limited(owner->Path(),sourceBytes,digest,index,scratch.path(),1);
    } catch(const std::exception&){rejected=true;}
    NmsdkWorker::Require(rejected,"source_index_disk_budget_ignored");
    const QJsonObject declaration{{"container",QJsonObject{{"path","recording.nmrec"},{"bytes",double(sourceBytes)},{"sha256",digest}}},
        {"index",index},{"maximum_index_bytes",1048576},{"content_ids",QJsonArray{reference["content_id"]}}};
    NmsdkWorker::NativeRecordingInputSpec specification;specification.present=true;specification.root=root;
    specification.sources=QJsonArray{declaration};
    auto routed=std::make_shared<NmsdkWorker::RecordingProofContext>(specification);
    auto routedBinding=routed->Bind(reference,o.request,packet);auto routedObservation=restored;
    routedObservation.request.recording=routedBinding;routed->RestoreRawContext(routedObservation);
    CheckNativeRecognitionContent(routedObservation,reference);routedObservation.request.recording.reset();
    auto independentReader=routedBinding->openSamples();std::weak_ptr<NmsdkWorker::RecordingProofContext> lifetime=routed;
    routedBinding.reset();routed.reset();NmsdkWorker::Require(!lifetime.expired(),"proof_reader_lost_scratch_owner");
    NativeRecognitionTrialSample actual;
    NmsdkWorker::Require(independentReader->Next(actual) && std::signbit(actual.time) && !independentReader->Next(actual),
        "routed_source_sample_changed");independentReader.reset();
    NmsdkWorker::Require(lifetime.expired(),"proof_context_lifetime_cycle");
    auto ambiguous=std::make_shared<NmsdkWorker::RecordingProofContext>(specification);ambiguous->AttachOutput(context);
    rejected=false;try {ambiguous->Bind(reference,o.request,packet);}catch(const std::exception&){rejected=true;}
    NmsdkWorker::Require(rejected,"ambiguous_input_output_proof_source_accepted");
    specification.sources.append(declaration);rejected=false;
    try {std::make_shared<NmsdkWorker::RecordingProofContext>(specification);}catch(const std::exception&){rejected=true;}
    NmsdkWorker::Require(rejected,"duplicate_declared_proof_route_accepted");
    rejected=false;try {context->FinishIndex();}catch(const std::exception&){rejected=true;}
    NmsdkWorker::Require(rejected,"session_proof_index_published_twice");
    return {{"kind","technical_session_proof_fixture"},{"schema_version",1},{"scientific_verdict",QJsonValue(QJsonValue::Null)},
        {"container",QJsonObject{{"path","session-proof-context/recording.nmrec"},{"bytes",double(sourceBytes)},{"sha256",digest}}},
        {"index",index},{"packet",packet},{"request_duration",o.request.duration},{"content_reference",reference}};
}

static void RawContextSnapshots(const QString& directory) {
    using namespace NMSDK::TimeLearner;
    const auto root=QDir(directory).filePath("raw-context-snapshot");QDir().mkdir(root);
    auto owner=std::make_shared<NmsdkWorker::NativeJobRecording>(root,QJsonObject{},RDK::Recording::RecordingPolicy{});
    NativeRecognitionTrialObservation o;o.request.runId="context-fixture";o.request.trialId="trial";
    o.request.maximumSamples=2;o.request.pattern.Resize(1,1);o.request.pattern(0,0)=-0.;o.request.duration=20.;
    o.modelBefore=o.modelAfter=std::string(64,'a');o.begin=-0.;o.end=o.closedAt=20.;o.frequencyHz=20000.;
    o.reason="technical_codec_fixture";o.stimulusTimes.resize(2*RDK::Recording::MaximumChunkBytes/8+17);
    for(std::size_t i=0;i<o.stimulusTimes.size();++i)o.stimulusTimes[i]=i?double(i)/20000.:-0.;
    o.spikeTimes={-0.,.125};NativeRecognitionTrialSample sample;sample.somaPotentials={-0.};o.samples={sample};
    const auto id=NativeRecognitionContentId(o);
    const auto reference=NmsdkWorker::WriteRecognitionRawContextSnapshot(owner,o,id);
    const auto restore=[&] {
        auto value=o;value.begin=0.;value.request.pattern(0,0)=0.;value.stimulusTimes.front()=0.;
        NmsdkWorker::RestoreRecognitionRawContextSnapshot(owner->Path(),reference,id,value);
        NmsdkWorker::Require(NativeRecognitionContentId(value)==id,"snapshot_context_bits_changed");
    };
    restore();owner->Close("completed");restore();
    for(int mutation=0;mutation<3;++mutation) {
        auto changed=reference;auto value=o;bool rejected=false;
        if(mutation==0)changed["bytes"]=changed["bytes"].toDouble()-8.;
        else if(mutation==1)changed["trial"]=changed["trial"].toDouble()+1.;
        else changed["unexpected"]=true;
        try {NmsdkWorker::RestoreRecognitionRawContextSnapshot(owner->Path(),changed,id,value);}
        catch(const std::exception&){rejected=true;}
        NmsdkWorker::Require(rejected,"bad_snapshot_context_reference_accepted");
    }
    NmsdkWorker::Require(QDir(root).entryList(QStringList{".nmrec-raw-context-*"},QDir::Files|QDir::Hidden).isEmpty(),
        "raw_context_spool_not_released");
}

static void RawRecognitionContentIdentity() {
    using namespace NMSDK::TimeLearner;
    NativeRecognitionTrialObservation o;
    auto& q=o.request;q.runId="r";q.trialId="t";q.sampleId="sample";q.label="target";q.patternHash="pattern";
    q.pattern.Resize(1,1);q.pattern(0,0)=.125;q.duration=.5;q.maximumSamples=8;
    o.modelBefore="before";o.modelAfter="after";o.reason="fixture";o.begin=-0.;o.end=.5;o.closedAt=.5;o.frequencyHz=2.;
    o.armed=true;o.complete=true;o.valid=false;o.stimulusTimes={-0.};
    NativeRecognitionTrialSample s;s.time=-0.;s.stimulus=-0.;s.ltOutput=1.;
    s.somaPotentials={-0.,std::numeric_limits<double>::infinity()};s.stimulusHistory={-0.};o.samples={s};
    const auto identity=NativeRecognitionContentId(o);
    NmsdkWorker::Require(identity=="42330fc92a19c9f159b9bbcdbedf6965d75c84aae4ce576ed7e200abd8b29b60","raw_recognition_content_golden_mismatch");
    const QJsonObject reference{{"kind","nmsdk_recorded_recognition_samples"},{"schema_version",2},{"content_id",identity}};
    CheckNativeRecognitionContent(o,reference);
    auto invalidReference=reference;invalidReference["offset"]=8;
    bool badReference=false;try{NativeRecognitionReferenceContentId(invalidReference);}catch(const std::exception&){badReference=true;}
    NmsdkWorker::Require(badReference,"portable_content_reference_accepted_file_position");
    auto changed=o;changed.samples[0].somaPotentials[0]=0.;
    NmsdkWorker::Require(NativeRecognitionContentId(changed)!=identity,"raw_content_signed_zero_lost");
    std::ostringstream context;WriteNativeRecognitionRawContext(o,context);
    auto normalized=o;normalized.begin=0.;normalized.stimulusTimes={0.};
    std::istringstream restore(context.str());RestoreNativeRecognitionRawContext(normalized,restore);
    NmsdkWorker::Require(NativeRecognitionContentId(normalized)==identity,"raw_context_binary64_roundtrip_changed");
    for(int fault=0;fault<3;++fault) {
        auto bytes=context.str();if(fault==0)bytes.pop_back();else if(fault==1)bytes.push_back('x');else bytes[8]=char(255);
        std::istringstream invalid(bytes);bool rejected=false;
        try {RestoreNativeRecognitionRawContext(normalized,invalid);}catch(const std::exception&){rejected=true;}
        NmsdkWorker::Require(rejected && normalized.request.pattern.GetRows()==1,"invalid_raw_context_accepted_or_resized");
    }
    changed=o;changed.reason="other";
    NmsdkWorker::Require(NativeRecognitionContentId(changed)!=identity,"raw_content_closure_not_bound");
    struct Reader:NativeRecognitionSampleReader {
        std::vector<NativeRecognitionTrialSample> rows;std::size_t next=0;
        explicit Reader(std::vector<NativeRecognitionTrialSample> rows):rows(std::move(rows)){}
        bool Next(NativeRecognitionTrialSample& value) override {
            if(next==rows.size())return false;value=rows[next++];return true;
        }
    };
    auto rows=o.samples;o.samples.clear();o.recordedSampleCount=1;
    q.recording=std::make_shared<NativeRecognitionRecording>();q.recording->reference={{"container","different-file"},{"stream",999}};
    q.recording->openSamples=[rows]{return std::make_unique<Reader>(rows);};
    NmsdkWorker::Require(NativeRecognitionContentId(o)==identity,"raw_content_depends_on_container_or_vector");
    o.recordedSampleCount=2;bool rejected=false;
    try {NativeRecognitionContentId(o);}catch(const std::exception&){rejected=true;}
    NmsdkWorker::Require(rejected,"raw_content_accepted_truncated_source");
}

class RecordingClientFixture:public RDK::Recording::IRecordingSessionClient {
    std::shared_ptr<RDK::Recording::RecordingSession> session;
    std::uint64_t stream=0;
    bool active=false;
public:
    bool finished=false,detached=false;
    bool RecordingRequested() override{return true;}
    void ValidateRawRecording() override{}
    void SetRecordingSession(std::shared_ptr<RDK::Recording::RecordingSession> value) override {
        session=std::move(value);RDK::Recording::TraceSchema schema;
        schema.channels.append(QJsonObject{{"name","fixture"},{"units","raw"},{"source","client"}});
        stream=session->RegisterStream(schema);session->BeginTrial(stream,{});active=true;
        session->AppendSample(stream,-0.,{-0.});
    }
    void FinishRecording() override {
        if(session && active && !session->Status().invalid)session->EndObservation(stream,
            {{"complete",false},{"valid",false},{"reason","controlled_close_no_scientific_window"}});
        active=false;finished=true;
    }
    void DetachRecordingSession() noexcept override {FinishRecording();session.reset();detached=true;}
};

static void StreamedJobMembers(const QString& directory) {
    const auto path=QDir(directory).filePath("streamed-job-members");QDir().mkdir(path);
    const QByteArray data(3*RDK::Recording::MaximumChunkBytes+17,'x');
    const auto sha=QString::fromLatin1(QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex());
    auto owner=std::make_shared<NmsdkWorker::NativeJobRecording>(path,QJsonObject{},RDK::Recording::RecordingPolicy{});
    NmsdkWorker::RecordingArrayInput buffer(data);std::istream input(&buffer);
    const auto member=owner->WriteMemberStream("recording-objects/streamed",input,data.size(),sha,"proof_capsule");
    NmsdkWorker::Require(member["bytes"]==QJsonValue(double(data.size())) && member["sha256"]==QJsonValue(sha),"streamed_job_member_metadata_changed");
    owner->Close("completed");
    RDK::Recording::ArtifactContainer container(owner->Path(),path);
    NmsdkWorker::Require(container.ReadMember("recording-objects/streamed",data.size(),sha,data.size())==data,
                        "streamed_job_member_bytes_changed");
    const auto failed=QDir(directory).filePath("failed-streamed-job-member");QDir().mkdir(failed);
    auto broken=std::make_shared<NmsdkWorker::NativeJobRecording>(failed,QJsonObject{},RDK::Recording::RecordingPolicy{});
    std::istringstream shortSource("short");bool rejected=false;
    try {broken->WriteMemberStream("recording-objects/truncated",shortSource,data.size(),sha);}
    catch(const std::exception&){rejected=true;}
    NmsdkWorker::Require(rejected && broken->Session().Status().invalid && !broken->Session().Status().closed,
                        "streamed_member_failure_did_not_poison_recording");
    rejected=false;try {broken->Close("completed");}catch(const std::exception&){rejected=true;}
    NmsdkWorker::Require(rejected,"truncated_job_member_published_success");
}

static void RecordingClients(const QString& directory) {
    for(bool failed:{false,true}) {
        const auto root=QDir(directory).filePath(failed?"failed-client":"closed-client");QDir().mkdir(root);
        auto owner=std::make_shared<NmsdkWorker::NativeJobRecording>(root,QJsonObject{},RDK::Recording::RecordingPolicy{});
        std::weak_ptr<NmsdkWorker::NativeJobRecording> weak=owner;RecordingClientFixture client;
        owner->AttachClient(client,owner);
        if(failed) {
            owner->Boundary([]{throw RDK::Recording::TraceError("injected_client_failure");});
            bool rejected=false;try{owner->Check();}catch(const std::exception&){rejected=true;}
            NmsdkWorker::Require(rejected && !owner->Session().Status().closed,"client_failure_closed_run");
        } else {
            owner->Close("completed");
            NmsdkWorker::Require(client.finished && owner->Session().Status().observations==1 &&
                owner->Session().Status().samples==1,"client_not_closed_before_run");
        }
        owner->DetachClient(client);owner.reset();
        NmsdkWorker::Require(client.detached && weak.expired(),"client_owner_alias_leaked");
    }
}

static void ReadbackFailures(const QString& directory) {
    struct FaultReader: NMSDK::TimeLearner::NativeRecognitionSampleReader {
        int& calls;
        explicit FaultReader(int& calls):calls(calls){}
        bool Next(NMSDK::TimeLearner::NativeRecognitionTrialSample&) override {
            ++calls;throw RDK::Recording::TraceError("injected_recording_readback_failure");
        }
    };
    for(bool openFailure:{false,true}) {
        const auto root=QDir(directory).filePath(openFailure?"failed-reader-open":"failed-reader-next");QDir().mkdir(root);
        auto owner=std::make_shared<NmsdkWorker::NativeJobRecording>(root,QJsonObject{},RDK::Recording::RecordingPolicy{});
        int calls=0;bool rejected=false;
        try {
            if(openFailure) {
                NmsdkWorker::OpenRecordedRecognition(owner,{},1,1,1,false,{});
            } else {
                NmsdkWorker::CheckedRecognitionReader reader(owner,std::make_unique<FaultReader>(calls));
                NMSDK::TimeLearner::NativeRecognitionTrialSample sample;reader.Next(sample);
            }
        } catch(const std::exception& error) {rejected=std::string(error.what()).find("recording_invalid:")==0;}
        NmsdkWorker::Require(rejected && owner->Session().Status().invalid && calls==(openFailure?0:1),
                            "recording_readback_failure_became_scientific_eof");
        rejected=false;try{owner->Close("completed");}catch(const std::exception&){rejected=true;}
        NmsdkWorker::Require(rejected && !owner->Session().Status().closed,"failed_readback_published_success");
        QFile marker(root+"/recording-failure.json");NmsdkWorker::Require(marker.open(QIODevice::ReadOnly),"readback_failure_marker_missing");
        const auto failure=QJsonDocument::fromJson(marker.readAll()).object();
        NmsdkWorker::Require(failure["recording_invalid"]==QJsonValue(true) && failure["physical_result"].isNull() &&
                            failure["scientific_verdict"].isNull(),"readback_failure_changed_physical_verdict");
    }
}

static void StreamedCanonicalIdentity() {
    QJsonArray rows;
    for(int i=0;i<17;++i)rows.append(QJsonObject{{"time",i/20000.},{"soma",QJsonArray{-0.,double(i)}},
        {"history",QJsonArray{.125,.25}},{"source",QString::fromUtf8("\xCE\xBB")}});
    QJsonObject metadata{{"samples",QJsonArray{}},{"before",true},{"after",QJsonValue(QJsonValue::Null)}};
    auto materialized=metadata;materialized["samples"]=rows;
    int next=0;const auto hash=NmsdkTools::CanonicalModelDataArraySha256(metadata,"samples",17,[&]{return rows[next++];});
    NmsdkWorker::Require(next==17 && hash==NmsdkTools::CanonicalModelDataSha256(materialized),"streamed_canonical_identity_changed");
    NmsdkWorker::Require(NmsdkTools::CanonicalModelDataArraySha256(metadata,"samples",0,[]{return QJsonValue{};})==
                        NmsdkTools::CanonicalModelDataSha256(metadata),"empty_streamed_canonical_identity_changed");
    bool rejected=false;
    try {NmsdkTools::CanonicalModelDataArraySha256(materialized,"samples",17,[&]{return rows[0];});}
    catch(const std::exception&){rejected=true;}
    NmsdkWorker::Require(rejected,"nonempty_streamed_identity_placeholder_accepted");
    rejected=false;try {NmsdkTools::CanonicalModelDataArraySha256(metadata,"samples",1,[]{return QJsonValue(QJsonValue::Undefined);});}
    catch(const std::exception&){rejected=true;}
    NmsdkWorker::Require(rejected,"missing_streamed_identity_value_accepted");
}

static void ExplicitLegacy(const QString& directory) {
    const auto root=QDir(directory).filePath("explicit-legacy");QDir().mkdir(root);
    RDK::Recording::RecordingPolicy policy;policy.legacy=true;policy.chunkBytes=policy.bufferBytes=0;
    const auto job=NmsdkWorker::Signed({{"kind","timelearner_native_probe_job"},{"schema_version",1}});
    const auto envelope=NmsdkWorker::Signed({{"kind","timelearner_recorded_job"},{"schema_version",1},
        {"job",job},{"recording",policy.Encode()}});
    QJsonArray artifacts;const auto recording=NmsdkWorker::BeginJobRecording(root,policy,envelope,artifacts,job);
    NmsdkWorker::Require(!recording && artifacts.size()==2 && QDir(root).entryList(QDir::Files|QDir::Hidden).size()==2,
                        "legacy_rollback_created_binary_sink");
    QFile input(root+"/job.json");NmsdkWorker::Require(input.open(QIODevice::ReadOnly) &&
        QJsonDocument::fromJson(input.readAll()).object()==job,"legacy_rollback_job_document_changed");
    std::optional<RDK::Recording::RecordingPolicy> decoded;QJsonObject restored;
    NmsdkWorker::Require(NmsdkWorker::ReadRecordingDocument(root+"/recording-envelope.json",decoded,restored)==job &&
                        decoded && decoded->legacy && restored==envelope,"legacy_rollback_inner_job_changed");
    bool rejected=false;
    try {RDK::Recording::FileRecording file(root+"/forbidden.nmrec",{},policy);}
    catch(const std::exception&){rejected=true;}
    NmsdkWorker::Require(rejected && !QFileInfo(root+"/forbidden.nmrec").exists(),"legacy_policy_written_as_binary");
}

static void LTReadouts(const QString& directory) {
    const auto root=QDir(directory).filePath("lt-readouts");QDir().mkdir(root);
    auto owner=std::make_shared<NmsdkWorker::NativeJobRecording>(root,QJsonObject{},RDK::Recording::RecordingPolicy{});
    int row=0;std::vector<QJsonObject> segments;
    NmsdkWorker::LTRecordingSink sink(owner,[&] {
        NmsdkWorker::LTRecordingReadout value;
        if(row!=2) {
            value.path="$.LTZone";value.componentClass="fixture";value.values={-0.,1.,.75};
            if(row==1)value.values[1].reset();
            if(row==4)value.potentialExternal=true;
        }
        return value;
    },[&](const QJsonObject& segment){segments.push_back(segment);});
    sink.Begin({{"physical_trial_id","fixture"},{"physical_stream",17},{"physical_trial",23}});
    for(;row<5;++row)sink.Sample(row/2000.);
    sink.End(true,true,"window_closed");owner->Close("completed");
    NmsdkWorker::Require(segments.size()==4,"lt_segment_callback_missing_source_boundary");
    const int counts[]={2,1,1,1};std::set<quint64> valueTrials,availabilityTrials;
    for(std::size_t i=0;i<segments.size();++i) {
        const auto& segment=segments[i];const auto identity=segment["identity"].toObject();
        const auto values=segment["values"].toObject(),flags=segment["availability"].toObject();
        const auto status=segment["status"].toObject();
        NmsdkWorker::Require(segment["sample_count"]==QJsonValue(counts[i]) &&
            identity["physical_stream"]==QJsonValue(17) && identity["physical_trial"]==QJsonValue(23) &&
            values["stream"]!=flags["stream"] && values["offset"].toDouble()>0 && flags["offset"].toDouble()>0 &&
            values["trial"].toDouble()>0 && flags["trial"].toDouble()>0 &&
            status["complete"]==QJsonValue(i==3) && status["valid"]==QJsonValue(i==3) &&
            status["reason"]==QJsonValue(i==3?"window_closed":"lt_source_changed"),"lt_segment_reference_or_status_changed");
        valueTrials.insert(quint64(values["trial"].toDouble()));availabilityTrials.insert(quint64(flags["trial"].toDouble()));
    }
    NmsdkWorker::Require(valueTrials.size()==4 && availabilityTrials.size()==4,"lt_segment_trial_identity_reused");
    NmsdkWorker::Require(owner->Session().Status().samples==10 && owner->Session().Status().observations==8,
                        "lt_readout_missing_capture_or_shape_boundary");
    std::ifstream input(std::filesystem::u8path(owner->Path().toUtf8().constData()),std::ios::binary);
    RDK::Recording::ValidatedTraceReader reader(input);RDK::Recording::Frame frame;
    std::map<std::uint64_t,bool> flags;std::vector<int> masks;std::size_t doubles=0,externalTrials=0;
    const auto get=[](const QByteArray& raw,int at,int n) {
        std::uint64_t result=0;for(int i=0;i<n;++i)result|=std::uint64_t(static_cast<unsigned char>(raw[at+i]))<<(i*8);return result;
    };
    while(reader.Next(frame)) {
        if(frame.type==RDK::Recording::RecordType::Schema)
            flags[frame.stream]=RDK::Recording::RecordingJson::Decode(frame.payload)["value_type"]==QJsonValue("int32");
        if(frame.type==RDK::Recording::RecordType::Trial &&
           RDK::Recording::RecordingJson::Decode(frame.payload)["potential_external"]==QJsonValue(true))++externalTrials;
        if(frame.type!=RDK::Recording::RecordType::Sample)continue;
        for(int at=0;at<frame.payload.size();) {
            const auto length=int(get(frame.payload,at,4));at+=4;
            if(flags.at(frame.stream))masks.push_back(int(get(frame.payload,at+36,4)));
            else {
                const auto bits=get(frame.payload,at+36,8),output=get(frame.payload,at+44,8),threshold=get(frame.payload,at+52,8);
                if(doubles==2) {
                    double missing;std::memcpy(&missing,&bits,8);NmsdkWorker::Require(std::isnan(missing),"lt_missing_ordinate_fabricated");
                } else {
                    double actual;std::memcpy(&actual,&threshold,8);
                    NmsdkWorker::Require(bits==0x8000000000000000ULL && actual==.75,"lt_potential_or_threshold_bits_changed");
                    if(doubles==1){std::memcpy(&actual,&output,8);NmsdkWorker::Require(std::isnan(actual),"lt_missing_output_fabricated");}
                }
                ++doubles;
            }
            at+=length;
        }
    }
    NmsdkWorker::Require(reader.Complete() && doubles==5 && externalTrials==2 && masks==std::vector<int>({7,5,0,7,7}),"lt_availability_changed");
}

static std::vector<double> ExpectedHistory(int row) {
        std::vector<double> values;
        if(row<3) {for(int i=0;i<140000;++i)values.push_back(double(i)/2000.);
            if(row>0)values.front()=-0.;if(row==2)values.push_back(.77);}
        else if(row==4)values={-0.,.5};
        return values;
}


static QJsonObject Segmented(const QString& path,bool borrowed=true) {
    using namespace RDK::Recording;
    FileRecording file(path,{{"synthetic_codec_fixture",true}});auto& session=file.Session();
    TraceSchema schema;
    for(const auto& name:{"stimulus","soma0","lt_output"})
        schema.channels.append(QJsonObject{{"name",name},{"units","raw"},{"source","codec_fixture"}});
    const auto stream=session.RegisterStream(schema);session.BeginTrial(stream,{{"trial_id","segmented"}});
    const auto position=session.TrialPosition(stream);const auto trial=session.TrialId(stream);
    NmsdkWorker::EventHistoryEncoder histories;
    for(int row=0;row<5;++row) {
        if(borrowed) {
            const auto count=row<3?std::size_t(140000+(row==2)):row==4?2u:0u;
            histories.AppendSources(session,stream,row/2000.,count,[row](std::size_t i) {
                if(row==4)return i==0?-0.:.5;
                if(row==2 && i==140000)return .77;
                return i==0 && row>0?-0.:double(i)/2000.;
            },0,[](std::size_t){throw std::runtime_error("empty_history_getter_called");return 0.;});
        }else histories.Append(session,stream,row/2000.,ExpectedHistory(row),{});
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

static QJsonObject PackedModels(const QString& root) {
    NmsdkWorker::Require(QDir().mkpath(root),"packed_fixture_directory");
    auto owner=std::make_shared<NmsdkWorker::NativeJobRecording>(root,QJsonObject{},RDK::Recording::RecordingPolicy{});
    const QJsonObject object{{"sha256","codec_fixture_not_native_proof"},
        {"before",QJsonObject{{"identity",QString(900000,QChar(0x03b1))}}},
        {"after",QJsonObject{{"identity",QString(900000,QChar(0x03b1))}}}};
    owner->WriteModel("before.json",object);owner->WriteModel("after.json",object);
    owner->Close("completed");
    NmsdkWorker::Require(owner->Session().Status().artifacts==2 && !QFileInfo(root+"/model-objects").exists(),
                        "packed_model_objects_duplicated");
    NmsdkWorker::Require(QDir(root).entryList(QDir::Files|QDir::Dirs|QDir::NoDotAndDotDot).size()==5,
                        "packed_model_physical_file_count");
    QFile file(root+"/before.json");NmsdkWorker::Require(file.open(QIODevice::ReadOnly),"packed_model_metadata");
    const auto parse=[](const QByteArray& bytes){return NMSDK::TimeLearner::ParseStrictNativeJsonObject(bytes.toStdString(),256*1024*1024);};
    const auto envelope=parse(file.readAll());file.close();
    NmsdkWorker::Require(envelope["schema_version"]==QJsonValue(2) &&
        RDK::Recording::ModelObjectStore(root).Decode(envelope,parse,root)==object,"packed_model_roundtrip_changed");
    return object;
}

int main(int argc,char** argv) try {
    if(argc==3 && std::string(argv[1])=="session-proofs") {
        const auto directory=QString::fromUtf8(argv[2]);
        NmsdkWorker::Require(QDir().mkdir(directory),"session_fixture_output_exists_or_parent_missing");
        std::cout<<QJsonDocument(SessionProofs(directory)).toJson(QJsonDocument::Compact).constData()<<'\n';return 0;
    }
    using namespace RDK::Recording;
    if(argc==3 && std::string(argv[1])=="packed-models") {
        std::cout<<QJsonDocument(PackedModels(QString::fromUtf8(argv[2]))).toJson(QJsonDocument::Compact).constData();return 0;
    }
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
    RecordingClients(directory.path());
    StreamedJobMembers(directory.path());
    RawContextSnapshots(directory.path());
    SessionProofs(directory.path());
    for(const bool contentProofs:{false,true}) {
        using namespace NMSDK::TimeLearner;
        const auto root=directory.filePath(contentProofs?"proof-callback-failure":"sample-callback-failure");QDir().mkdir(root);
        auto owner=std::make_shared<NmsdkWorker::NativeJobRecording>(root,QJsonObject{},RDK::Recording::RecordingPolicy{});
        NativeRecognitionTrialRequest request;request.runId="io-boundary";request.trialId="trial";
        request.pattern.Resize(2,1);request.pattern(0,0)=0.;request.pattern(1,0)=.0005;
        request.duration=.001;request.maximumSamples=4;
        auto store=contentProofs?std::make_shared<NmsdkWorker::SessionRecognitionProofs>(owner):nullptr;
        auto hooks=store?store->MakeRecording(request,2):NmsdkWorker::RecordRecognitionTrial(request,2,owner);
        owner->Session().Invalidate("injected_mandatory_recording_failure");
        NativeRecognitionTrialObservation physical;physical.request=request;physical.request.recording=hooks;
        physical.armed=physical.complete=physical.valid=true;physical.reason="physical_fixture_unchanged";
        NativeRecognitionTrialSample sample;sample.time=-0.;sample.somaPotentials={0.,0.};
        hooks->onPrepared(std::string(64,'a'));hooks->onSample(sample);hooks->onObservation(physical);
        NmsdkWorker::Require(physical.armed && physical.complete && physical.valid &&
            physical.reason=="physical_fixture_unchanged" && owner->Session().Status().invalid,
            "recording_failure_changed_physical_callback_status");
        bool stopped=false;try {owner->Check();}catch(const std::exception&){stopped=true;}
        NmsdkWorker::Require(stopped && QFileInfo::exists(root+"/recording-failure.json"),
            "outer_job_did_not_observe_recording_failure");
        // Storage/callback fixture only; no native execution or scientific
        // validity is inferred from this deliberately unrecorded observation.
    }
    SourceJobWrappers(directory.path());
    ReadbackFailures(directory.path());
    StreamedCanonicalIdentity();
    RawRecognitionContentIdentity();
    ExplicitLegacy(directory.path());
    LTReadouts(directory.path());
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
    PackedModels(directory.filePath("packed-models"));
    Segmented(directory.filePath("segmented.nmrec"));
    Segmented(directory.filePath("segmented-vector.nmrec"),false);
    {
        QFile borrowed(directory.filePath("segmented.nmrec")),vector(directory.filePath("segmented-vector.nmrec"));
        NmsdkWorker::Require(borrowed.open(QIODevice::ReadOnly) && vector.open(QIODevice::ReadOnly) &&
            borrowed.readAll()==vector.readAll(),"borrowed_history_wire_changed");
    }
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
