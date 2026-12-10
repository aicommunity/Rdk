#pragma once
#include "RecordingSession.h"
#include <optional>
#include <cmath>
#include <set>

namespace RDK::Recording {
// Borrowed native getters are evaluated synchronously at an existing capture
// point. They must neither calculate components nor retain a mutable value copy.
struct DiagnosticNumericSource {
    QString path;
    QString unavailableReason;
    ValueType type=ValueType::Float64;
    std::function<std::optional<std::vector<std::uint64_t>>()> shape;
    std::function<double(std::size_t)> real;
    std::function<std::int32_t(std::size_t)> integer;
};
class AddressedDiagnostics {
    struct Entry {
        DiagnosticNumericSource source;
        std::vector<std::uint64_t> shape;
        std::uint64_t stream=0,skipped=0;
        bool active=false;
    };
    RecordingSession& session;
    RecordingPolicy policy;
    std::function<std::vector<DiagnosticNumericSource>()> resolve;
    std::vector<Entry> entries;
    QJsonObject identity;
    QString revision,reason="enabled";
    std::uint64_t bytes=0,samples=0,unavailable=0;
    double seconds=0.,previous=0.;
    bool hasPrevious=false,stopped=false,inObservation=false;
    void ValidateSources(const std::vector<DiagnosticNumericSource>& sources) const {
        if(sources.empty() || sources.size()>256)throw TraceError("diagnostic_source_count_budget");
        std::set<QString> names;std::size_t metadata=0;
        for(const auto& source:sources) {
            if((source.type!=ValueType::Float64 && source.type!=ValueType::Int32) ||
                source.path.isEmpty() || source.path.toUtf8().size()>4096 || !names.insert(source.path).second || !source.shape ||
                (source.unavailableReason.isEmpty() && !(source.type==ValueType::Float64?bool(source.real):bool(source.integer))))
                throw TraceError("diagnostic_source_contract");
            metadata+=256+4*std::size_t(source.path.toUtf8().size());
            if(metadata>std::min<std::size_t>(128*1024,policy.bufferBytes/8))throw TraceError("diagnostic_source_metadata_budget");
        }
    }
    void EndEntries(bool complete,bool valid,const QString& why) {
        for(auto& e:entries)if(e.active) {
            const bool missing=e.skipped!=0;
            session.EndObservation(e.stream,{{"complete",complete && !missing},{"valid",valid && !missing},
                {"reason",missing?QString("diagnostic_signal_unavailable"):why}});e.active=false;
        }
    }
    void Stop(const QString& why) {
        EndEntries(false,false,why);stopped=true;reason=why;inObservation=false;
    }
    TraceSchema Schema(const DiagnosticNumericSource& source,const std::vector<std::uint64_t>& shape) const {
        TraceSchema schema;schema.type=source.type;schema.dimensions=shape;schema.restConvention="diagnostic_raw_native";
        schema.channels.append(QJsonObject{{"name",source.path},{"units","model_units_SI_unverified"},
            {"source","addressed_component_numeric:"+source.path}});return schema;
    }
public:
    AddressedDiagnostics(RecordingSession& session,RecordingPolicy policy,
        std::function<std::vector<DiagnosticNumericSource>()> resolver)
        :session(session),policy(RecordingPolicy::Decode(policy.Encode())),resolve(std::move(resolver)) {
        if(this->policy.legacy || this->policy.diagnosticComponents.empty() || !resolve)
            throw TraceError("diagnostic_explicit_policy_and_resolver_required");
        // Resolve once before calculation to reject missing/unsupported addresses.
        const auto sources=resolve();
        ValidateSources(sources);
    }
    void Begin(const QJsonObject& value,const QString& modelRevision) {
        if(stopped)return;
        try {
            if(inObservation)End(false,false,"diagnostic_observation_restarted");
            identity=value;revision=modelRevision;
            auto sources=resolve();ValidateSources(sources);
            if(sources.empty() || sources.size()>256){Stop("diagnostic_source_count_budget");return;}
            // Reuse streams by complete typed definition; retained getters bind
            // the newly installed graph instead of a former model's component.
            std::vector<Entry> next;next.reserve(sources.size());
            for(auto& source:sources) {
                Entry item;item.source=std::move(source);
                for(const auto& old:entries)if(old.source.path==item.source.path && old.source.type==item.source.type) {
                    item.stream=old.stream;item.shape=old.shape;break;
                }
                next.push_back(std::move(item));
            }
            entries=std::move(next);inObservation=true;
        }catch(const std::exception&){Stop("diagnostic_source_rebind_failed");}
    }
    void Sample(double timestamp) {
        if(stopped || !inObservation)return;
        try {
            if(!std::isfinite(timestamp)){Stop("diagnostic_timestamp_unavailable");return;}
            // A native Reset may move time backwards. Consumed quota continues;
            // it is never reset with the graph's physical clock.
            if(hasPrevious && timestamp>=previous)seconds+=timestamp-previous;
            previous=timestamp;hasPrevious=true;
            if(seconds>policy.diagnosticModelSeconds){Stop("diagnostic_model_time_budget_exhausted");return;}
            for(auto& e:entries) {
                const auto shape=e.source.shape();
                if(!shape){++e.skipped;++unavailable;continue;}
                const auto schema=Schema(e.source,*shape);const auto count=schema.ElementCount();
                const std::uint64_t width=e.source.type==ValueType::Float64?8:4;
                // Quota is typed value bytes plus actual binary64 timestamps;
                // fixed schema/lifecycle metadata has the session's own budget.
                const auto charge=8+count*width;
                if(charge>policy.diagnosticBytes-bytes){Stop("diagnostic_byte_budget_exhausted");return;}
                if(e.active && e.shape!=*shape) {
                    session.EndObservation(e.stream,{{"complete",false},{"valid",false},{"reason","shape_changed"}});e.active=false;e.stream=0;
                }
                if(!e.active) {
                    if(!e.stream || e.shape!=*shape) {
                        if(!session.CanRegisterOptionalStream(schema)){Stop("diagnostic_schema_budget_exhausted");return;}
                        e.stream=session.RegisterStream(schema);e.shape=*shape;
                    }
                    if(!session.CanBeginAdditionalStreams(9)){Stop("diagnostic_buffer_budget_exhausted");return;}
                    if(revision.isEmpty())session.BeginTrial(e.stream,identity);
                    else session.BeginTrialWithRevision(e.stream,identity,revision);
                    e.active=true;
                }
                if(e.source.type==ValueType::Float64)session.AppendDoubleSource(e.stream,timestamp,std::size_t(count),e.source.real);
                else session.AppendIntSource(e.stream,timestamp,std::size_t(count),e.source.integer);
                bytes+=charge;++samples;
                if(session.Status().invalid)return;
            }
        }catch(const std::exception&){Stop("diagnostic_source_read_failed");}
    }
    void End(bool complete,bool valid,const QString& why) {
        if(stopped)return;EndEntries(complete,valid,why);inObservation=false;
    }
    void Finish(){if(inObservation)End(false,false,"diagnostic_controlled_close");}
    QJsonObject Status() const {
        QJsonArray fields;
        for(const auto& e:entries)if(e.skipped || !e.source.unavailableReason.isEmpty())fields.append(QJsonObject{
            {"path",e.source.path},{"reason",e.source.unavailableReason.isEmpty()?QString("unavailable_at_capture"):e.source.unavailableReason},
            {"skipped_capture_points",double(e.skipped)}});
        return {{"kind","nmsdk_addressed_diagnostic_status"},{"schema_version",1},{"stopped",stopped},{"reason",reason},
            {"value_and_timestamp_bytes",double(bytes)},{"samples",double(samples)},{"unavailable_capture_points",double(unavailable)},
            {"consumed_model_seconds",seconds},{"maximum_bytes",double(policy.diagnosticBytes)},
            {"maximum_model_seconds",policy.diagnosticModelSeconds},{"unavailable_fields",fields},
            {"scientific_verdict",QJsonValue(QJsonValue::Null)}};
    }
};
}
