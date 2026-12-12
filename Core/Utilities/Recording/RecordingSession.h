#pragma once
#include "ChunkTrace.h"
#include "DiskPathSet.h"
#include <QJsonObject>
#include <QJsonArray>
#include <map>
#include <memory>
#include <vector>
#include <functional>

namespace RDK::Recording {
class RecordingSession;
// Explicit, scoped ownership bridge. The job must keep the graph alive until
// clients have been finished and detached from its shared session.
class IRecordingSessionClient {
public:
    virtual ~IRecordingSessionClient()=default;
    virtual bool RecordingRequested()=0;
    virtual void ValidateRawRecording()=0;
    virtual void SetRecordingSession(std::shared_ptr<RecordingSession>)=0;
    virtual void FinishRecording()=0;
    virtual void DetachRecordingSession() noexcept=0;
};
class IRecordingComponent {
public:
    virtual ~IRecordingComponent()=default;
    virtual bool IsRecordingParameter(const std::string& name) const=0;
};
struct RecordingPolicy {
    bool legacy=false;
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
    std::uint64_t samples=0,observations=0,artifacts=0;
};
enum class ValueType { Float64, Int32 };
struct TraceSchema {
    QJsonArray channels;
    ValueType type=ValueType::Float64;
    QString restConvention="raw_native";
    std::vector<std::uint64_t> dimensions;
    std::uint64_t ElementCount() const;
    QJsonObject Encode() const;
};
class ITraceSink {
public:
    virtual ~ITraceSink()=default;
    virtual void AppendSample(std::uint64_t stream,double timestamp,const std::vector<double>& values)=0;
    virtual void AppendEvent(std::uint64_t stream,const QJsonObject& event)=0;
    virtual void AppendEventAt(std::uint64_t stream,double timestamp,const QJsonObject& event)=0;
    virtual void EndObservation(std::uint64_t stream,const QJsonObject& status)=0;
};
// One bounded buffer pool for the entire job. No process-global registration.
// Callers observe Status and stop their own job at a safe native boundary.
class RecordingSession: public ITraceSink {
public:
    RecordingSession(std::ostream& output,std::ostream* index,const QJsonObject& run,
                     RecordingPolicy policy={},QString temporaryDirectory={});
    std::uint64_t RegisterStream(const TraceSchema& schema);
    // Admission for optional diagnostics must not poison mandatory recording.
    bool CanRegisterStream(const TraceSchema& schema) const;
    bool CanRegisterOptionalStream(const TraceSchema& schema) const;
    bool CanBeginAdditionalStreams(std::size_t count) const;
    void BeginTrial(std::uint64_t stream,const QJsonObject& identity,std::uint64_t revision=0);
    void BeginTrialWithRevision(std::uint64_t stream,const QJsonObject& identity,const QString& semanticSha256);
    void AppendSample(std::uint64_t stream,double timestamp,const std::vector<double>& values) override;
    void AppendIntSample(std::uint64_t stream,double timestamp,const std::vector<std::int32_t>& values);
    void AppendDoubleSource(std::uint64_t stream,double timestamp,std::size_t count,
                            const std::function<double(std::size_t)>& source);
    void AppendIntSource(std::uint64_t stream,double timestamp,std::size_t count,
                         const std::function<std::int32_t(std::size_t)>& source);
    void AppendEvent(std::uint64_t stream,const QJsonObject& event) override;
    void AppendEventAt(std::uint64_t stream,double timestamp,const QJsonObject& event) override;
    void AppendSnapshot(std::uint64_t stream,const QByteArray& bytes);
    void AppendSnapshotStream(std::uint64_t stream,std::istream& source,std::uint64_t bytes);
    TracePosition AppendArtifact(const QString& path,std::istream& source,std::uint64_t bytes,
                                 const QString& sha256,const QString& sourceStatus="stored");
    void EndObservation(std::uint64_t stream,const QJsonObject& status) override;
    void EndRun(const QJsonObject& status);
    const RecordingStatus& Status() const { return status; }
    std::uint32_t ChunkBytes() const {return policy.chunkBytes;}
    void Invalidate(const std::string& reason) {if(!status.invalid){status.invalid=true;status.reason=reason;}}
    TracePosition TrialPosition(std::uint64_t stream) const {return streams.at(stream).position;}
    std::uint64_t TrialId(std::uint64_t stream) const {return streams.at(stream).trial;}
private:
    struct Stream {
        TraceSchema schema;
        std::uint64_t trial=0,revision=0,samples=0;
        bool active=false;
        TracePosition position;
    };
    RecordingPolicy policy;
    ChunkTraceWriter writer;
    RecordingStatus status;
    std::map<std::uint64_t,Stream> streams;
    std::uint64_t trials=0;
    std::size_t activeStreams=0;
    std::size_t schemaBytes=0;
    QString artifactDirectory;
    std::unique_ptr<DiskPathSet> artifactPaths;
    std::unique_ptr<DiskPathSet> modelRevisions;
    std::map<std::uint64_t,Frame> batches;
    void Fail(const std::exception& error);
    void Flush();
    void FlushBatch(Frame& batch);
    std::uint32_t BatchBound() const;
    Stream& Active(std::uint64_t id);
    void Json(RecordType type,std::uint64_t id,const QJsonObject& value);
    void Sample(std::uint64_t id,double timestamp,const void* values,std::size_t count,ValueType type);
    void SampleSource(std::uint64_t id,double timestamp,std::size_t count,ValueType type,
                      const std::function<std::uint64_t(std::size_t)>& source);
};
}
