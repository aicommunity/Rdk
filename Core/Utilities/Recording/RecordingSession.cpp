#include "RecordingSession.h"
#include <QJsonDocument>
#include <set>
#include <cmath>
#include <cstring>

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
    static_assert(sizeof(double)==8);std::uint64_t bits;std::memcpy(&bits,&number,8);Put(out,bits,8);
}
}
RecordingPolicy RecordingPolicy::Decode(const QJsonObject& v) {
    Keys(v,{"kind","schema_version","format","codec","chunk_bytes","buffer_bytes",
            "mandatory_trace","events","boundary_snapshots","diagnostics"});
    Require(v["kind"]==QJsonValue("nmsdk_recording_policy") && v["schema_version"]==QJsonValue(1) &&
            v["format"]==QJsonValue("nmrec-v1") && v["codec"]==QJsonValue("deflate-1"),"unsupported_recording_policy");
    for(auto key:{"mandatory_trace","events","boundary_snapshots"})
        Require(v[key]==QJsonValue(true),"required_recording_disabled");
    RecordingPolicy p;p.chunkBytes=std::uint32_t(Count(v["chunk_bytes"],MaximumChunkBytes));
    p.bufferBytes=std::uint32_t(Count(v["buffer_bytes"],8*MaximumChunkBytes));
    Require(p.chunkBytes>=4096 && p.bufferBytes>=4*p.chunkBytes,"recording_buffer_limit");
    Require(v["diagnostics"].isObject(),"recording_diagnostics_required");const auto d=v["diagnostics"].toObject();
    Keys(d,{"components","maximum_bytes","maximum_model_seconds"});
    Require(d["components"].isArray(),"recording_components_required");std::set<QString> seen;
    for(const auto& item:d["components"].toArray()) {
        Require(item.isString(),"recording_component_required");const auto path=item.toString();
        Require(!path.trimmed().isEmpty() && seen.insert(path).second,"recording_duplicate_or_empty_component");
        for(const auto c:path)Require(c.unicode()>=32,"recording_component_control_character");
        p.diagnosticComponents.push_back(path);
    }
    p.diagnosticBytes=Count(d["maximum_bytes"],9007199254740991ULL);
    Require(d["maximum_model_seconds"].isDouble(),"recording_diagnostic_duration_required");
    p.diagnosticModelSeconds=d["maximum_model_seconds"].toDouble();
    Require(std::isfinite(p.diagnosticModelSeconds) && p.diagnosticModelSeconds>=0,"recording_diagnostic_duration");
    Require((p.diagnosticComponents.empty() && !p.diagnosticBytes && !p.diagnosticModelSeconds) ||
            (!p.diagnosticComponents.empty() && p.diagnosticBytes>0 && p.diagnosticModelSeconds>0),"recording_diagnostic_budget_required");
    return p;
}
QJsonObject RecordingPolicy::Encode() const {
    QJsonArray components;for(const auto& p:diagnosticComponents)components.append(p);
    return {{"kind","nmsdk_recording_policy"},{"schema_version",1},{"format","nmrec-v1"},{"codec","deflate-1"},
        {"chunk_bytes",double(chunkBytes)},{"buffer_bytes",double(bufferBytes)},
        {"mandatory_trace",true},{"events",true},{"boundary_snapshots",true},
        {"diagnostics",QJsonObject{{"components",components},{"maximum_bytes",double(diagnosticBytes)},
                                   {"maximum_model_seconds",diagnosticModelSeconds}}}};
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
    return {{"channels",channels},{"value_type",type==ValueType::Float64?"float64":"int32"},
            {"rest_convention",restConvention}};
}
RecordingSession::RecordingSession(std::ostream& out,std::ostream* index,const QJsonObject& run,RecordingPolicy p)
    :policy(RecordingPolicy::Decode(p.Encode())),writer(out,index,policy.chunkBytes) {
    batch.type=RecordType::Sample;Json(RecordType::Run,0,{{"identity",run},{"recording",policy.Encode()}});
}
void RecordingSession::Fail(const std::exception& error){if(!status.invalid){status.invalid=true;status.reason=error.what();}}
void RecordingSession::Flush(){if(!batch.payload.isEmpty()){writer.Append(batch);batch.payload.clear();}}
RecordingSession::Stream& RecordingSession::Active(std::uint64_t id) {
    Require(!status.closed && !status.invalid,"recording_session_not_writable");
    auto it=streams.find(id);Require(it!=streams.end() && it->second.active,"recording_trial_not_active");return it->second;
}
void RecordingSession::Json(RecordType type,std::uint64_t id,const QJsonObject& value) {
    Flush();Frame frame;frame.type=type;frame.stream=id;
    if(id){const auto& s=streams.at(id);frame.schema=id;frame.trial=s.trial;frame.revision=s.revision;}
    frame.payload=QJsonDocument(value).toJson(QJsonDocument::Compact);writer.Append(frame);
}
std::uint64_t RecordingSession::RegisterStream(const TraceSchema& schema) {
    try {
        Require(!status.closed && !status.invalid,"recording_session_not_writable");
        const auto definition=schema.Encode();const auto id=std::uint64_t(streams.size()+1);
        streams.emplace(id,Stream{schema});Json(RecordType::Schema,id,definition);return id;
    } catch(const std::exception& e){Fail(e);return 0;}
}
void RecordingSession::BeginTrial(std::uint64_t id,const QJsonObject& identity,std::uint64_t revision) {
    try {
        Require(!status.closed && !status.invalid,"recording_session_not_writable");
        auto& stream=streams.at(id);Require(!stream.active,"recording_trial_already_active");
        stream.trial=++trials;stream.samples=0;stream.revision=revision;stream.active=true;
        Json(RecordType::Trial,id,identity);
    } catch(const std::exception& e){Fail(e);}
}
void RecordingSession::Sample(std::uint64_t id,double timestamp,const void* values,std::size_t count,ValueType type) {
    auto& s=Active(id);Require(count==std::size_t(s.schema.channels.size()) && type==s.schema.type,"recording_sample_shape");
    const std::size_t width=type==ValueType::Float64?8:4;
    const auto tile=std::size_t((policy.chunkBytes-40)/width);
    for(std::size_t offset=0;offset<count;) {
        const auto n=std::min(tile,count-offset);QByteArray part;
        Put(part,s.samples,8);PutDouble(part,timestamp);Put(part,offset,8);Put(part,count,8);Put(part,n,4);
        for(std::size_t i=offset;i<offset+n;++i) {
            if(type==ValueType::Float64)PutDouble(part,static_cast<const double*>(values)[i]);
            else Put(part,std::uint32_t(static_cast<const std::int32_t*>(values)[i]),4);
        }
        if(batch.stream!=id || batch.trial!=s.trial || batch.payload.size()+4+part.size()>int(policy.chunkBytes))Flush();
        batch.stream=id;batch.schema=id;batch.trial=s.trial;batch.revision=s.revision;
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
void RecordingSession::AppendEvent(std::uint64_t id,const QJsonObject& event) {
    try{Active(id);Json(RecordType::Event,id,event);}catch(const std::exception& e){Fail(e);}
}
void RecordingSession::AppendSnapshot(std::uint64_t id,const QByteArray& bytes) {
    try {
        auto& s=Active(id);Flush();
        for(int offset=0;offset<bytes.size();) {
            const auto n=std::min(int(policy.chunkBytes)-16,bytes.size()-offset);Frame frame;
            frame.type=RecordType::Snapshot;frame.stream=id;frame.schema=id;frame.trial=s.trial;frame.revision=s.revision;
            Put(frame.payload,std::uint64_t(offset),8);Put(frame.payload,std::uint64_t(bytes.size()),8);
            frame.payload.append(bytes.constData()+offset,n);writer.Append(frame);offset+=n;
        }
    }catch(const std::exception& e){Fail(e);}
}
void RecordingSession::EndObservation(std::uint64_t id,const QJsonObject& observation) {
    try {
        auto& s=Active(id);auto value=observation;value["sample_count"]=double(s.samples);
        Require(value["complete"].isBool() && value["valid"].isBool() && value["reason"].isString(),"recording_observation_status_required");
        Json(RecordType::Observation,id,value);s.active=false;++status.observations;
    }catch(const std::exception& e){Fail(e);}
}
void RecordingSession::EndRun(const QJsonObject& terminal) {
    try {
        Require(!status.closed && !status.invalid,"recording_session_not_writable");
        for(const auto& pair:streams)Require(!pair.second.active,"recording_observation_not_closed");
        Json(RecordType::Run,0,{{"terminal",terminal},{"samples",double(status.samples)},{"observations",double(status.observations)}});
        writer.Finish();status.closed=true;
    }catch(const std::exception& e){Fail(e);}
}
}
