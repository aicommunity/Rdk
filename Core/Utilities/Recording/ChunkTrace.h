#pragma once
#include <QByteArray>
#include <QString>
#include <cstdint>
#include <istream>
#include <ostream>
#include <stdexcept>

namespace RDK::Recording {
inline constexpr std::uint32_t MaximumChunkBytes=1048576;
enum class RecordType: std::uint16_t {
    Run=1, Schema=2, Trial=3, Sample=4, Event=5, Snapshot=6,
    Observation=7, Artifact=8, Terminal=65535
};
struct Frame {
    std::uint64_t sequence=0;
    RecordType type=RecordType::Sample;
    std::uint64_t stream=0,trial=0,schema=0,revision=0;
    QByteArray payload;
    // Verified wire digest, for pinned random-access readers; never serialized
    // from this structure and ignored by writers.
    QByteArray checksum;
};
struct TracePosition {std::uint64_t offset=8,sequence=0,rawBytes=0;};
class TraceError: public std::runtime_error {
public: using std::runtime_error::runtime_error;
};
// Borrowed streams. Errors poison a writer; a valid footer never attests science.
class ChunkTraceWriter {
public:
    explicit ChunkTraceWriter(std::ostream& output,std::ostream* index=nullptr,
                              std::uint32_t bound=MaximumChunkBytes);
    void Append(const Frame& frame);
    void Finish();
    bool Failed() const { return failed; }
    bool Closed() const { return closed; }
    TracePosition Position() const { return {offset,sequence,total}; }
private:
    std::ostream& output;
    std::ostream* index;
    std::uint32_t bound;
    std::uint64_t sequence=0,total=0,offset=0;
    bool failed=false,closed=false;
    void Write(const QByteArray& bytes);
    void AppendInternal(const Frame& frame);
};
class ChunkTraceReader {
public:
    explicit ChunkTraceReader(std::istream& input,bool diagnostic=false);
    ChunkTraceReader(std::istream& input,TracePosition position);
    bool Next(Frame& frame);
    bool Complete() const { return complete; }
    const std::string& Error() const { return error; }
private:
    std::istream& input;
    bool diagnostic,started=false,complete=false,stopped=false;
    std::uint64_t sequence=0,total=0;
    std::string error;
    QByteArray Read(std::size_t count);
    bool NextInternal(Frame& frame);
};
}
