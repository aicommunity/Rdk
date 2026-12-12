#pragma once
#include "RecordingSession.h"
#include "ArtifactMember.h"
#include <map>
#include <set>
#include <cmath>
#include <cstring>
#include <algorithm>

namespace RDK::Recording {
// Qt deliberately accepts repeated JSON keys. Reject them before its object
// decoder can discard evidence. The wire bounds the input; nesting is bounded.
class RecordingJson {
    const QByteArray& raw;
    int at=0;
    static void Check(bool v){if(!v)throw TraceError("recording_json_syntax_or_duplicate_key");}
    void Space(){while(at<raw.size() && (raw[at]==' ' || raw[at]=='\t' || raw[at]=='\n' || raw[at]=='\r'))++at;}
    QString String() {
        Space();Check(at<raw.size() && raw[at]=='"');const auto begin=at++;
        while(at<raw.size()) {
            const auto c=raw[at++];
            if(c=='\\'){Check(at<raw.size());++at;}
            else if(c=='"') {
                QJsonParseError error;const auto doc=QJsonDocument::fromJson("["+raw.mid(begin,at-begin)+"]",&error);
                Check(error.error==QJsonParseError::NoError && doc.isArray() && doc.array().size()==1 && doc.array()[0].isString());
                return doc.array()[0].toString();
            }
        }
        throw TraceError("recording_json_unclosed_string");
    }
    void Value(int depth) {
        Check(depth<=128);Space();Check(at<raw.size());const auto c=raw[at];
        if(c=='"'){String();return;}
        if(c=='{' || c=='[') {
            ++at;Space();const auto end=c=='{'?'}':']';
            if(at<raw.size() && raw[at]==end){++at;return;}
            std::set<QString> keys;
            while(true) {
                if(c=='{'){const auto key=String();Check(keys.insert(key).second);Space();Check(at<raw.size() && raw[at++]==':');}
                Value(depth+1);Space();Check(at<raw.size());const auto next=raw[at++];
                if(next==end)return;Check(next==',');
            }
        }
        const auto begin=at;
        while(at<raw.size() && raw[at]!=',' && raw[at]!=']' && raw[at]!='}' &&
            raw[at]!=' ' && raw[at]!='\t' && raw[at]!='\r' && raw[at]!='\n')++at;
        Check(at>begin); // The complete Qt parse below validates numbers/literals.
    }
public:
    explicit RecordingJson(const QByteArray& raw):raw(raw){}
    static QJsonObject Decode(const QByteArray& raw) {
        Check(QString::fromUtf8(raw).toUtf8()==raw);
        RecordingJson scan(raw);scan.Value(0);scan.Space();Check(scan.at==raw.size());
        QJsonParseError error;const auto doc=QJsonDocument::fromJson(raw,&error);
        Check(error.error==QJsonParseError::NoError && doc.isObject());return doc.object();
    }
};

// Bounded lifecycle validation over already hash-checked frames. Numeric parts
// stay in their wire types; validation never assembles a wide row or snapshot.
class TraceSemanticReader {
    struct Stream {
        std::uint64_t elements=0,trial=0,revision=0,rows=0,offset=0,snapshotOffset=0,snapshotTotal=0;
        int width=8;
        bool active=false,snapshot=false;
        QByteArray timestamp;
    };
    std::map<std::uint64_t,Stream> streams;
    QString directory;
    ArtifactMemberReader members;
    std::unique_ptr<DiskPathSet> revisions;
    bool run=false,ended=false;
    std::uint64_t lastTrial=0,samples=0,observations=0,schemaBytes=0,schemaBudget=0;
    std::uint32_t chunkBytes=MaximumChunkBytes;
    static void Check(bool v,const char* why){if(!v)throw TraceError(why);}
    static std::uint64_t Get(const QByteArray& raw,int at,int n) {
        std::uint64_t v=0;for(int i=0;i<n;++i)v|=std::uint64_t(static_cast<unsigned char>(raw[at+i]))<<(8*i);return v;
    }
    static std::uint64_t Count(const QJsonValue& value) {
        Check(value.isDouble(),"recording_integer_required");const auto n=value.toDouble();
        Check(std::isfinite(n) && n>=0 && n<=9007199254740991. && std::floor(n)==n,"recording_integer_bound");
        return std::uint64_t(n);
    }
    static void Keys(const QJsonObject& value,std::initializer_list<const char*> names) {
        Check(value.size()==int(names.size()),"recording_field_set");
        for(const auto name:names)Check(value.contains(name),"recording_field_missing");
    }
public:
    explicit TraceSemanticReader(QString temporaryDirectory={}):directory(std::move(temporaryDirectory)),members(directory){}
    std::uint64_t Samples() const{return samples;}
    std::uint64_t Observations() const{return observations;}
    std::uint64_t Artifacts() const{return members.Count();}
    void CheckComplete() const {
        Check(run && ended,"recording_semantic_incomplete");members.CheckComplete();
        for(const auto& item:streams)Check(!item.second.active,"recording_semantic_incomplete");
    }
    void Feed(const Frame& frame) {
        Check(!ended,"recording_after_run_terminal");
        Check(std::uint64_t(frame.payload.size())<=chunkBytes,"recording_policy_chunk_bound");
        if(frame.type==RecordType::Artifact) {
            Check(run,"recording_outside_run");members.Feed(frame);return;
        }
        members.CheckClosed();
        const bool json=frame.type==RecordType::Run || frame.type==RecordType::Schema || frame.type==RecordType::Trial ||
            frame.type==RecordType::Event || frame.type==RecordType::Observation;
        const auto value=json?RecordingJson::Decode(frame.payload):QJsonObject();
        if(frame.type==RecordType::Run) {
            Check(!frame.stream && !frame.trial && !frame.schema && !frame.revision,"recording_run_identity");
            if(!run) {
                Keys(value,{"identity","recording"});Check(value["identity"].isObject() && value["recording"].isObject(),"recording_run_header");
                const auto policy=RecordingPolicy::Decode(value["recording"].toObject());
                Check(!policy.legacy,"binary_reader_requires_nmrec_policy");
                chunkBytes=policy.chunkBytes;schemaBudget=std::min<std::uint64_t>(128*1024,policy.bufferBytes/8);run=true;
                Check(std::uint64_t(frame.payload.size())<=chunkBytes,"recording_policy_chunk_bound");
            } else {
                if(members.Count())Keys(value,{"terminal","samples","observations","artifacts"});
                else Keys(value,{"terminal","samples","observations"});
                Check(value["terminal"].isObject() && Count(value["samples"])==samples && Count(value["observations"])==observations &&
                    (!members.Count() || Count(value["artifacts"])==members.Count()),"recording_run_terminal");
                for(const auto& item:streams)Check(!item.second.active,"recording_open_observation");
                members.Feed(frame);ended=true;
            }
            return;
        }
        Check(run && frame.stream>0 && frame.schema==frame.stream,"recording_stream_identity");
        if(frame.type==RecordType::Schema) {
            Check(frame.stream==streams.size()+1 && !frame.trial && !frame.revision,"recording_schema_sequence");
            schemaBytes+=std::uint64_t(frame.payload.size())+128;
            Check(streams.size()<256 && schemaBytes<=schemaBudget,"recording_schema_memory_budget");
            TraceSchema schema;
            if(value.contains("dimensions")) {
                Keys(value,{"channels","value_type","rest_convention","dimensions","layout"});
                Check(value["layout"]==QJsonValue("row-major") && value["dimensions"].isArray(),"recording_matrix_layout");
                const auto shape=value["dimensions"].toArray();Check(!shape.empty() && shape.size()<=8,"recording_matrix_shape");
                for(const auto& n:shape)schema.dimensions.push_back(Count(n));
            } else Keys(value,{"channels","value_type","rest_convention"});
            Check(value["channels"].isArray() && value["rest_convention"].isString(),"recording_schema");
            schema.channels=value["channels"].toArray();schema.restConvention=value["rest_convention"].toString();
            Check(value["value_type"]==QJsonValue("float64") || value["value_type"]==QJsonValue("int32"),"recording_scalar_type");
            schema.type=value["value_type"]==QJsonValue("float64")?ValueType::Float64:ValueType::Int32;
            schema.Encode();Stream state;state.elements=schema.ElementCount();state.width=schema.type==ValueType::Float64?8:4;
            streams.emplace(frame.stream,std::move(state));return;
        }
        auto found=streams.find(frame.stream);Check(found!=streams.end(),"recording_unknown_stream");auto& s=found->second;
        if(frame.type==RecordType::Trial) {
            Check(!s.active && frame.trial==lastTrial+1,"recording_trial_sequence");lastTrial=frame.trial;
            if(value.contains("model_revision_sha256")) {
                Check(value["model_revision_sha256"].isString(),"recording_model_revision_digest");
                const auto sha=value["model_revision_sha256"].toString().toLatin1(),bytes=QByteArray::fromHex(sha);
                Check(sha.size()==64 && bytes.size()==32 && bytes.toHex()==sha,"recording_model_revision_digest");
                if(!revisions)revisions=std::make_unique<DiskPathSet>(directory);
                Check(revisions->Intern(QString::fromLatin1(sha))==frame.revision,"recording_model_revision_binding");
            }
            s.active=true;s.trial=frame.trial;s.revision=frame.revision;s.rows=s.offset=s.snapshotOffset=s.snapshotTotal=0;
            s.snapshot=false;s.timestamp.clear();return;
        }
        Check(s.active && frame.trial==s.trial && frame.revision==s.revision,"recording_inactive_trial");
        if(frame.type==RecordType::Sample) {
            Check(!frame.payload.isEmpty(),"recording_empty_sample_chunk");int at=0;
            while(at<frame.payload.size()) {
                Check(frame.payload.size()-at>=4,"recording_truncated_sample_length");const auto length=Get(frame.payload,at,4);at+=4;
                Check(length>=36 && length<=std::uint64_t(frame.payload.size()-at),"recording_sample_tile_length");
                const auto row=Get(frame.payload,at,8),offset=Get(frame.payload,at+16,8),total=Get(frame.payload,at+24,8),count=Get(frame.payload,at+32,4);
                Check(count>0 && length==36+count*s.width && row==s.rows && offset==s.offset && total==s.elements &&
                    offset<=total && count<=total-offset,"recording_sample_tile_shape_or_order");
                const auto bits=frame.payload.mid(at+8,8);
                Check(!offset || bits==s.timestamp,"recording_sample_tile_timestamp");s.timestamp=bits;s.offset+=count;
                if(s.offset==total){s.offset=0;++s.rows;++samples;}at+=int(length);
            }
        } else if(frame.type==RecordType::Snapshot) {
            Check(frame.payload.size()>=16,"recording_snapshot_header");
            const auto offset=Get(frame.payload,0,8),total=Get(frame.payload,8,8),size=std::uint64_t(frame.payload.size()-16);
            Check(offset==s.snapshotOffset && offset<=total && size<=total-offset && (size>0 || !total) &&
                (!s.snapshot || total==s.snapshotTotal),"recording_snapshot_part_order_or_length");
            s.snapshot=true;s.snapshotTotal=total;s.snapshotOffset+=size;
            if(s.snapshotOffset==total){s.snapshot=false;s.snapshotTotal=s.snapshotOffset=0;}
        } else if(frame.type==RecordType::Event) {
            if(value.contains("time_binary64_le")) {
                Check(value["time_binary64_le"].isString(),"recording_event_time_bits");
                const auto text=value["time_binary64_le"].toString().toLatin1(),bits=QByteArray::fromHex(text);
                Check(text.size()==16 && bits.size()==8 && bits.toHex()==text,"recording_event_time_bits");
                const auto encoded=Get(bits,0,8);double timestamp;std::memcpy(&timestamp,&encoded,8);
                Check(std::isfinite(timestamp)?value["time"].isDouble() && value["time"].toDouble()==timestamp:value["time"].isNull(),
                    "recording_event_time_disagrees");
            }
        } else if(frame.type==RecordType::Observation) {
            Check(!s.offset && !s.snapshot && value["complete"].isBool() && value["valid"].isBool() && value["reason"].isString() &&
                Count(value["sample_count"])==s.rows,"recording_observation_closure");s.active=false;++observations;
        } else throw TraceError("recording_unknown_record_type");
    }
};

// Whole-container reader. Diagnostic mode returns only verified prefix frames,
// retaining the actual failure; EOF never closes an observation or a run.
class ValidatedTraceReader {
    ChunkTraceReader wire;
    TraceSemanticReader semantics;
    bool diagnostic=false,stopped=false,complete=false;
    std::string error;
public:
    explicit ValidatedTraceReader(std::istream& input,QString temporaryDirectory={},bool diagnostic=false)
        :wire(input),semantics(std::move(temporaryDirectory)),diagnostic(diagnostic){}
    bool Next(Frame& frame) {
        if(stopped)return false;
        try {
            if(wire.Next(frame)){semantics.Feed(frame);return true;}
            semantics.CheckComplete();
            if(!wire.Complete())throw TraceError("recording_physical_incomplete");
            stopped=complete=true;return false;
        }catch(const std::exception& e){stopped=true;error=e.what();if(!diagnostic)throw;return false;}
    }
    bool Complete() const{return complete;}
    bool Diagnostic() const{return diagnostic;}
    const std::string& Error() const{return error;}
};
}
