#pragma once
#include "ChunkTrace.h"
#include <QJsonObject>
#include <QJsonArray>
#include <map>
#include <memory>
#include <vector>

namespace RDK::Recording {
struct RecordingPolicy {
    std::uint32_t chunkBytes=MaximumChunkBytes,bufferBytes=8*MaximumChunkBytes;
    std::vector<QString> diagnosticComponents;
    std::uint64_t diagnosticBytes=0;
    double diagnosticModelSeconds=0.;
    static RecordingPolicy Decode(const QJsonObject& value);
    QJsonObject Encode() const;
};
struct RecordingStatus {
    bool invalid=false,closed=false;
    std::string reason;
    std::uint64_t samples=0,observations=0;
};
enum class ValueType { Float64, Int32 };
struct TraceSchema {
    QJsonArray channels;
    ValueType type=ValueType::Float64;
    QString restConvention="raw_native";
    QJsonObject Encode() const;
};
class ITraceSink {
public:
    virtual ~ITraceSink()=default;
    virtual void AppendSample(std::uint64_t stream,double timestamp,const std::vector<double>& values)=0;
    virtual void AppendEvent(std::uint64_t stream,const QJsonObject& event)=0;
    virtual void EndObservation(std::uint64_t stream,const QJsonObject& status)=0;
};
// One bounded buffer for the entire job. No process-global registration.
// Callers observe Status and stop their own job at a safe native boundary.
class RecordingSession: public ITraceSink {
public:
    RecordingSession(std::ostream& output,std::ostream* index,const QJsonObject& run,
                     RecordingPolicy policy={});
    std::uint64_t RegisterStream(const TraceSchema& schema);
    void BeginTrial(std::uint64_t stream,const QJsonObject& identity,std::uint64_t revision=0);
    void AppendSample(std::uint64_t stream,double timestamp,const std::vector<double>& values) override;
    void AppendIntSample(std::uint64_t stream,double timestamp,const std::vector<std::int32_t>& values);
    void AppendEvent(std::uint64_t stream,const QJsonObject& event) override;
    void AppendSnapshot(std::uint64_t stream,const QByteArray& bytes);
    void EndObservation(std::uint64_t stream,const QJsonObject& status) override;
    void EndRun(const QJsonObject& status);
    const RecordingStatus& Status() const { return status; }
private:
    struct Stream {
        TraceSchema schema;
        std::uint64_t trial=0,revision=0,samples=0;
        bool active=false;
    };
    RecordingPolicy policy;
    ChunkTraceWriter writer;
    RecordingStatus status;
    std::map<std::uint64_t,Stream> streams;
    std::uint64_t trials=0;
    Frame batch;
    void Fail(const std::exception& error);
    void Flush();
    Stream& Active(std::uint64_t id);
    void Json(RecordType type,std::uint64_t id,const QJsonObject& value);
    void Sample(std::uint64_t id,double timestamp,const void* values,std::size_t count,ValueType type);
};
}
