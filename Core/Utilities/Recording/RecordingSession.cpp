#include "RecordingSession.h"
#include <QJsonDocument>
#include <set>
#include <cmath>
#include <cstring>
#include <limits>

namespace RDK::Recording {
namespace {
void Require(bool v,const char* why){if(!v)throw TraceError(why);}
void Keys(const QJsonObject& value,std::initializer_list<const char*> names) {
    Require(value.size()==int(names.size()),"recording_field_set");
    for(auto name:names)Require(value.contains(name),"recording_field_missing");
}
std::uint64_t Count(const QJsonValue& value,std::uint64_t maximum) {
    Require(value.isDouble(),"recording_integer_required");const auto n=value.toDouble();
    Require(std::isfinite(n) && n>=0 && n<=double(maximum) && std::floor(n)==n,"recording_integer_bound");
    return std::uint64_t(n);
}
void Put(QByteArray& out,std::uint64_t value,int bytes) {
    for(int i=0;i<bytes;++i)out.append(char((value>>(8*i))&255));
}
void PutDouble(QByteArray& out,double number) {
    static_assert(sizeof(double)==8 && std::numeric_limits<double>::is_iec559);std::uint64_t bits;std::memcpy(&bits,&number,8);Put(out,bits,8);
}
}
RecordingPolicy RecordingPolicy::Decode(const QJsonObject& v) {
    Keys(v,{"kind","schema_version","format","codec","chunk_bytes","buffer_bytes",
            "mandatory_trace","events","boundary_snapshots","diagnostics"});
    const bool legacy=v["format"]==QJsonValue("legacy");
    Require(v["kind"]==QJsonValue("nmsdk_recording_policy") && v["schema_version"]==QJsonValue(1) &&
            ((legacy && v["codec"]==QJsonValue("none")) ||
             (v["format"]==QJsonValue("nmrec-v1") && v["codec"]==QJsonValue("deflate-1"))),"unsupported_recording_policy");
    for(auto key:{"mandatory_trace","events","boundary_snapshots"})
        Require(v[key]==QJsonValue(true),"required_recording_disabled");
    RecordingPolicy p;p.legacy=legacy;p.chunkBytes=std::uint32_t(Count(v["chunk_bytes"],MaximumChunkBytes));
    p.bufferBytes=std::uint32_t(Count(v["buffer_bytes"],8*MaximumChunkBytes));
    Require(legacy?(!p.chunkBytes && !p.bufferBytes):(p.chunkBytes>=4096 && p.bufferBytes>=4*p.chunkBytes),"recording_buffer_limit");
    Require(v["diagnostics"].isObject(),"recording_diagnostics_required");const auto d=v["diagnostics"].toObject();
    Keys(d,{"components","maximum_bytes","maximum_model_seconds"});
    Require(d["components"].isArray() && d["components"].toArray().size()<=256,"recording_components_required");
    std::set<QString> seen;std::size_t componentBytes=0;
    for(const auto& item:d["components"].toArray()) {
        Require(item.isString(),"recording_component_required");const auto path=item.toString();
        Require(!path.trimmed().isEmpty() && seen.insert(path).second,"recording_duplicate_or_empty_component");
        const auto bytes=path.toUtf8().size();componentBytes+=std::size_t(bytes);
        Require(bytes<=4096 && componentBytes<=65536,"recording_component_metadata_budget");
        for(const auto c:path)Require(c.unicode()>=32,"recording_component_control_character");
        p.diagnosticComponents.push_back(path);
    }
    p.diagnosticBytes=Count(d["maximum_bytes"],9007199254740991ULL);
    Require(d["maximum_model_seconds"].isDouble(),"recording_diagnostic_duration_required");
    p.diagnosticModelSeconds=d["maximum_model_seconds"].toDouble();
    Require(std::isfinite(p.diagnosticModelSeconds) && p.diagnosticModelSeconds>=0,"recording_diagnostic_duration");
    Require((p.diagnosticComponents.empty() && !p.diagnosticBytes && !p.diagnosticModelSeconds) ||
            (!p.diagnosticComponents.empty() && p.diagnosticBytes>0 && p.diagnosticModelSeconds>0),"recording_diagnostic_budget_required");
    Require(!legacy || p.diagnosticComponents.empty(),"legacy_recording_diagnostics_not_supported");
    return p;
}
QJsonObject RecordingPolicy::Encode() const {
    QJsonArray components;for(const auto& p:diagnosticComponents)components.append(p);
    return {{"kind","nmsdk_recording_policy"},{"schema_version",1},{"format",legacy?"legacy":"nmrec-v1"},{"codec",legacy?"none":"deflate-1"},
        {"chunk_bytes",double(chunkBytes)},{"buffer_bytes",double(bufferBytes)},
        {"mandatory_trace",true},{"events",true},{"boundary_snapshots",true},
        {"diagnostics",QJsonObject{{"components",components},{"maximum_bytes",double(diagnosticBytes)},
                                   {"maximum_model_seconds",diagnosticModelSeconds}}}};
}
std::uint64_t TraceSchema::ElementCount() const {
    if(dimensions.empty())return std::uint64_t(channels.size());
    Require(channels.size()==1 && dimensions.size()<=8,"recording_matrix_schema");
    std::uint64_t total=1;for(auto n:dimensions) {
        Require(n>0 && n<=9007199254740991ULL/total,"recording_matrix_dimension_bound");total*=n;
    }
    return total;
}
QJsonObject TraceSchema::Encode() const {
    Require(!channels.empty(),"empty_recording_channels");std::set<QString> names;
    for(const auto& c:channels) {
        Require(c.isObject(),"recording_channel_object_required");const auto channel=c.toObject();
        Keys(channel,{"name","units","source"});
        for(const auto& key:{"name","units","source"})Require(channel[key].isString() && !channel[key].toString().isEmpty(),"recording_channel_metadata");
        Require(names.insert(channel["name"].toString()).second,"duplicate_recording_channel");
    }
    Require(type==ValueType::Float64 || type==ValueType::Int32,"unsupported_recording_scalar");
    auto result=QJsonObject{{"channels",channels},{"value_type",type==ValueType::Float64?"float64":"int32"},
            {"rest_convention",restConvention}};
    ElementCount();
    if(!dimensions.empty()) {QJsonArray shape;for(auto n:dimensions)shape.append(double(n));
        result["dimensions"]=shape;result["layout"]="row-major";}
    return result;
}
RecordingSession::RecordingSession(std::ostream& out,std::ostream* index,const QJsonObject& run,RecordingPolicy p,QString directory)
    :policy(RecordingPolicy::Decode(p.Encode())),writer(out,index,policy.chunkBytes),artifactDirectory(std::move(directory)) {
    Json(RecordType::Run,0,{{"identity",run},{"recording",policy.Encode()}});
}
void RecordingSession::Fail(const std::exception& error){if(!status.invalid){status.invalid=true;status.reason=error.what();}}
void RecordingSession::FlushBatch(Frame& batch) {
    // Keep the explicitly bounded allocation across tiles. clear() releases it
    // on Qt, so the next byte-wise append would grow geometrically instead.
    if(!batch.payload.isEmpty()){writer.Append(batch);batch.payload.resize(0);}
}
void RecordingSession::Flush() {
    for(auto& item:batches)FlushBatch(item.second);
    batches.clear(); // Release capacities before schemas/trial membership change.
}
std::uint32_t RecordingSession::BatchBound() const {
    const auto schemaReserve=std::min<std::uint32_t>(128*1024,policy.bufferBytes/8);
    const auto overhead=std::min<std::uint32_t>(256*1024,policy.bufferBytes/16);
    // Reserve room for a tiled source part, compressed output and artifact
    // assembly. Codec state is reserved separately by the owning job.
    const auto reserve=3*policy.chunkBytes+schemaReserve+overhead;
    Require(activeStreams>0 && policy.bufferBytes>reserve,"recording_buffer_pool_budget");
    const auto bound=std::min<std::uint32_t>(policy.chunkBytes,std::uint32_t((policy.bufferBytes-reserve)/activeStreams));
    Require(bound>=48,"recording_active_stream_budget");return bound;
}
RecordingSession::Stream& RecordingSession::Active(std::uint64_t id) {
    Require(!status.closed && !status.invalid,"recording_session_not_writable");
    auto it=streams.find(id);Require(it!=streams.end() && it->second.active,"recording_trial_not_active");return it->second;
}
void RecordingSession::Json(RecordType type,std::uint64_t id,const QJsonObject& value) {
    Flush();Frame frame;frame.type=type;frame.stream=id;
    if(id){const auto& s=streams.at(id);frame.schema=id;frame.trial=s.trial;frame.revision=s.revision;}
    frame.payload=QJsonDocument(value).toJson(QJsonDocument::Compact);writer.Append(frame);
}
bool RecordingSession::CanRegisterStream(const TraceSchema& schema) const {
    const auto charge=std::size_t(QJsonDocument(schema.Encode()).toJson(QJsonDocument::Compact).size())+128;
    const auto budget=std::min<std::size_t>(128*1024,policy.bufferBytes/8);
    return !status.closed && !status.invalid && streams.size()<256 && charge<=budget && schemaBytes<=budget-charge;
}
bool RecordingSession::CanBeginAdditionalStreams(std::size_t count) const {
    const auto reserve=3*policy.chunkBytes+std::min<std::uint32_t>(128*1024,policy.bufferBytes/8)+
        std::min<std::uint32_t>(256*1024,policy.bufferBytes/16);
    return !status.closed && !status.invalid && policy.bufferBytes>reserve &&
        count<=256 && activeStreams+count<=(policy.bufferBytes-reserve)/48;
}
bool RecordingSession::CanRegisterOptionalStream(const TraceSchema& schema) const {
    const auto charge=std::size_t(QJsonDocument(schema.Encode()).toJson(QJsonDocument::Compact).size())+128;
    const auto optionalBudget=std::min<std::size_t>(128*1024,policy.bufferBytes/8)/2;
    // Keep 64 schema IDs and half the metadata budget available to later
    // mandatory shape/source revisions, even after diagnostics have stopped.
    return CanRegisterStream(schema) && streams.size()<192 && charge<=optionalBudget && schemaBytes<=optionalBudget-charge;
}
std::uint64_t RecordingSession::RegisterStream(const TraceSchema& schema) {
    try {
        Require(!status.closed && !status.invalid,"recording_session_not_writable");
        const auto definition=schema.Encode();const auto id=std::uint64_t(streams.size()+1);
        const auto charge=std::size_t(QJsonDocument(definition).toJson(QJsonDocument::Compact).size())+128;
        const auto budget=std::min<std::size_t>(128*1024,policy.bufferBytes/8);
        Require(streams.size()<256 && charge<=budget && schemaBytes<=budget-charge,"recording_schema_memory_budget");
        schemaBytes+=charge;
        streams.emplace(id,Stream{schema});Json(RecordType::Schema,id,definition);return id;
    } catch(const std::exception& e){Fail(e);return 0;}
}
void RecordingSession::BeginTrial(std::uint64_t id,const QJsonObject& identity,std::uint64_t revision) {
    try {
        Require(!status.closed && !status.invalid,"recording_session_not_writable");
        auto& stream=streams.at(id);Require(!stream.active,"recording_trial_already_active");
        stream.trial=++trials;stream.samples=0;stream.revision=revision;stream.active=true;++activeStreams;
        Flush();stream.position=writer.Position();
        Json(RecordType::Trial,id,identity);
    } catch(const std::exception& e){Fail(e);}
}
void RecordingSession::BeginTrialWithRevision(std::uint64_t id,const QJsonObject& identity,const QString& semanticSha256) {
    try {
        Require(!status.closed && !status.invalid,"recording_session_not_writable");
        const auto text=semanticSha256.toLatin1(),bytes=QByteArray::fromHex(text);
        Require(text.size()==64 && bytes.size()==32 && bytes.toHex()==text,"recording_model_revision_digest");
        Require(!identity.contains("model_revision_sha256") || identity["model_revision_sha256"]==QJsonValue(semanticSha256),
                "recording_model_revision_identity_changed");
        if(!modelRevisions)modelRevisions=std::make_unique<DiskPathSet>(artifactDirectory);
        const auto revision=modelRevisions->Intern(semanticSha256);auto value=identity;value["model_revision_sha256"]=semanticSha256;
        BeginTrial(id,value,revision);
    }catch(const std::exception& e){Fail(e);}
}
void RecordingSession::Sample(std::uint64_t id,double timestamp,const void* values,std::size_t count,ValueType type) {
    SampleSource(id,timestamp,count,type,[&](std::size_t i)->std::uint64_t {
        if(type==ValueType::Int32)return std::uint32_t(static_cast<const std::int32_t*>(values)[i]);
        std::uint64_t bits;std::memcpy(&bits,static_cast<const double*>(values)+i,8);return bits;
    });
}
void RecordingSession::SampleSource(std::uint64_t id,double timestamp,std::size_t count,ValueType type,
    const std::function<std::uint64_t(std::size_t)>& source) {
    auto& s=Active(id);Require(count==s.schema.ElementCount() && type==s.schema.type,"recording_sample_shape");
    const std::size_t width=type==ValueType::Float64?8:4;
    const auto bound=BatchBound();
    const auto tile=std::size_t((bound-40)/width);
    auto& batch=batches[id];batch.type=RecordType::Sample;
    batch.stream=id;batch.schema=id;batch.trial=s.trial;batch.revision=s.revision;
    batch.payload.reserve(int(bound));
    for(std::size_t offset=0;offset<count;) {
        const auto n=std::min(tile,count-offset);QByteArray part;
        part.reserve(int(36+n*width));
        Put(part,s.samples,8);PutDouble(part,timestamp);Put(part,offset,8);Put(part,count,8);Put(part,n,4);
        for(std::size_t i=offset;i<offset+n;++i) {
            Put(part,source(i),int(width));
        }
        if(batch.payload.size()+4+part.size()>int(bound))FlushBatch(batch);
        Put(batch.payload,std::uint64_t(part.size()),4);batch.payload.append(part);offset+=n;
    }
    ++s.samples;++status.samples;
}
void RecordingSession::AppendSample(std::uint64_t id,double time,const std::vector<double>& values) {
    try{Sample(id,time,values.data(),values.size(),ValueType::Float64);}catch(const std::exception& e){Fail(e);}
}
void RecordingSession::AppendIntSample(std::uint64_t id,double time,const std::vector<std::int32_t>& values) {
    try{Sample(id,time,values.data(),values.size(),ValueType::Int32);}catch(const std::exception& e){Fail(e);}
}
void RecordingSession::AppendDoubleSource(std::uint64_t id,double time,std::size_t count,
    const std::function<double(std::size_t)>& source) {
    try {SampleSource(id,time,count,ValueType::Float64,[&](std::size_t i) {
        const auto value=source(i);std::uint64_t bits;std::memcpy(&bits,&value,8);return bits;
    });}catch(const std::exception& e){Fail(e);}
}
void RecordingSession::AppendIntSource(std::uint64_t id,double time,std::size_t count,
    const std::function<std::int32_t(std::size_t)>& source) {
    try {SampleSource(id,time,count,ValueType::Int32,[&](std::size_t i)->std::uint64_t {
        return std::uint32_t(source(i));
    });}catch(const std::exception& e){Fail(e);}
}
void RecordingSession::AppendEvent(std::uint64_t id,const QJsonObject& event) {
    if(event["time"].isDouble()) {AppendEventAt(id,event["time"].toDouble(),event);return;}
    try {Active(id);Json(RecordType::Event,id,event);}catch(const std::exception& e){Fail(e);}
}
void RecordingSession::AppendEventAt(std::uint64_t id,double timestamp,const QJsonObject& event) {
    try {
        Active(id);auto encoded=event;
        QByteArray bits;PutDouble(bits,timestamp);
        encoded["time"]=std::isfinite(timestamp)?QJsonValue(timestamp):QJsonValue(QJsonValue::Null);
        encoded["time_binary64_le"]=QString::fromLatin1(bits.toHex());
        Json(RecordType::Event,id,encoded);
    }catch(const std::exception& e){Fail(e);}
}
void RecordingSession::AppendSnapshot(std::uint64_t id,const QByteArray& bytes) {
    try {
        auto& s=Active(id);Flush();
        bool first=true;
        for(qint64 offset=0;first || offset<bytes.size();) {
            first=false;
            const auto n=int(std::min<qint64>(qint64(policy.chunkBytes)-16,qint64(bytes.size())-offset));Frame frame;
            frame.type=RecordType::Snapshot;frame.stream=id;frame.schema=id;frame.trial=s.trial;frame.revision=s.revision;
            Put(frame.payload,std::uint64_t(offset),8);Put(frame.payload,std::uint64_t(bytes.size()),8);
            frame.payload.append(bytes.constData()+offset,n);writer.Append(frame);offset+=n;
        }
    }catch(const std::exception& e){Fail(e);}
}
void RecordingSession::AppendSnapshotStream(std::uint64_t id,std::istream& source,std::uint64_t bytes) {
    try {
        auto& s=Active(id);Flush();std::uint64_t offset=0;bool first=true;
        while(first || offset<bytes) {
            first=false;const auto n=std::min<std::uint64_t>(policy.chunkBytes-16,bytes-offset);
            QByteArray block(int(n),'\0');source.read(block.data(),std::streamsize(n));
            Require(std::uint64_t(source.gcount())==n,"recording_snapshot_source_truncated");
            Frame frame;frame.type=RecordType::Snapshot;frame.stream=id;frame.schema=id;frame.trial=s.trial;frame.revision=s.revision;
            Put(frame.payload,offset,8);Put(frame.payload,bytes,8);frame.payload.append(block);
            writer.Append(frame);offset+=n;
        }
    }catch(const std::exception& e){Fail(e);}
}
void RecordingSession::EndObservation(std::uint64_t id,const QJsonObject& observation) {
    try {
        auto& s=Active(id);auto value=observation;value["sample_count"]=double(s.samples);
        Require(value["complete"].isBool() && value["valid"].isBool() && value["reason"].isString(),"recording_observation_status_required");
        Json(RecordType::Observation,id,value);s.active=false;--activeStreams;++status.observations;
    }catch(const std::exception& e){Fail(e);}
}
TracePosition RecordingSession::AppendArtifact(const QString& path,std::istream& source,std::uint64_t bytes,
    const QString& sha256,const QString& sourceStatus) {
    try {
        Require(!status.closed && !status.invalid,"recording_session_not_writable");
        CheckedMemberPath(path);
        Require(bytes<=9007199254740991ULL && status.artifacts<9007199254740991ULL,"recording_member_size");
        const auto text=sha256.toLatin1(),digest=QByteArray::fromHex(text);
        Require(text.size()==64 && digest.size()==32 && digest.toHex()==text,"recording_member_digest");
        Require(!sourceStatus.isEmpty() && sourceStatus.toUtf8().size()<=4096 &&
                QString::fromUtf8(sourceStatus.toUtf8())==sourceStatus,"recording_member_status");
        const auto metadata=QJsonDocument(QJsonObject{{"path",path},{"sha256",sha256},{"source_status",sourceStatus}}).toJson(QJsonDocument::Compact);
        Require(std::uint64_t(metadata.size())+20+(bytes>0)<=policy.chunkBytes,"recording_member_metadata_budget");
        if(!artifactPaths)artifactPaths=std::make_unique<DiskPathSet>(artifactDirectory);
        artifactPaths->Add(path);Flush();const auto position=writer.Position();
        QCryptographicHash actual(QCryptographicHash::Sha256);std::uint64_t offset=0;bool first=true;
        while(first || offset<bytes) {
            const auto header=first?metadata:QByteArray();
            const auto n=std::min<std::uint64_t>(bytes-offset,policy.chunkBytes-20-std::uint64_t(header.size()));
            QByteArray block(int(n),'\0');source.read(block.data(),std::streamsize(n));
            Require(std::uint64_t(source.gcount())==n,"recording_member_source_truncated");actual.addData(block);
            Frame frame;frame.type=RecordType::Artifact;frame.trial=status.artifacts+1;
            Put(frame.payload,offset,8);Put(frame.payload,bytes,8);Put(frame.payload,std::uint64_t(header.size()),4);
            frame.payload.append(header);frame.payload.append(block);writer.Append(frame);offset+=n;first=false;
        }
        Require(source.peek()==std::char_traits<char>::eof() && !source.bad() && actual.result()==digest,
                "recording_member_source_changed");
        ++status.artifacts;return position;
    }catch(const std::exception& e){Fail(e);return {};}
}
void RecordingSession::EndRun(const QJsonObject& terminal) {
    try {
        Require(!status.closed && !status.invalid,"recording_session_not_writable");
        for(const auto& pair:streams)Require(!pair.second.active,"recording_observation_not_closed");
        QJsonObject value{{"terminal",terminal},{"samples",double(status.samples)},{"observations",double(status.observations)}};
        if(status.artifacts)value["artifacts"]=double(status.artifacts);
        Json(RecordType::Run,0,value);
        writer.Finish();artifactPaths.reset();modelRevisions.reset();status.closed=true;
    }catch(const std::exception& e){Fail(e);}
}
}
