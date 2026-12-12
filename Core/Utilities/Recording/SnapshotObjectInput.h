#pragma once
#include "TraceSemanticReader.h"
#include <streambuf>
#include <functional>

namespace RDK::Recording {
// Borrowed, seekable input for one dedicated snapshot-only observation. The
// caller binds an owned live prefix or an independently verified closed source.
// This reader proves neither whole-container completeness nor scientific truth.
// At most one bounded wire payload is exposed at a time; no wide snapshot is
// assembled. Its observation must close explicitly after exactly one snapshot.
class SnapshotObjectInput:public std::streambuf {
    ChunkTraceReader reader;
    std::uint64_t stream,trial,revision=0,maximum,total=0,offset=0;
    bool seen=false,finished=false,closed=false;
    QByteArray block;
    std::function<void(const Frame&)> verifyFrame;
    static void Check(bool value,const char* why){if(!value)throw TraceError(why);}
    static std::istream& Rewind(std::istream& input) {
        Check(!input.bad(),"snapshot_object_source_io_error");input.clear();input.seekg(0);
        Check(bool(input),"snapshot_object_source_seek");return input;
    }
    static std::uint64_t Get(const QByteArray& bytes,int at) {
        std::uint64_t result=0;for(int i=0;i<8;++i)result|=std::uint64_t(static_cast<unsigned char>(bytes[at+i]))<<(8*i);return result;
    }
protected:
    int_type underflow() override {
        if(gptr() && gptr()<egptr())return traits_type::to_int_type(*gptr());
        if(closed)return traits_type::eof();
        setg(nullptr,nullptr,nullptr);block.clear();
        for(;;) {
            Frame frame;Check(reader.Next(frame),"snapshot_object_observation_not_closed");
            if(verifyFrame)verifyFrame(frame);
            if(frame.stream!=stream || frame.trial!=trial)continue;
            Check(frame.schema==stream && frame.revision==revision,"snapshot_object_schema_or_revision_changed");
            if(frame.type==RecordType::Snapshot) {
                Check(!finished && frame.payload.size()>=16,"snapshot_object_part_header");
                const auto partOffset=Get(frame.payload,0),partTotal=Get(frame.payload,8);
                const auto bytes=std::uint64_t(frame.payload.size()-16);
                Check(partTotal<=maximum && partOffset==offset && offset<=partTotal && bytes<=partTotal-offset &&
                    (bytes>0 || partTotal==0) && (!seen || total==partTotal),"snapshot_object_part_order_or_length");
                total=partTotal;offset+=bytes;seen=true;finished=offset==total;
                block=std::move(frame.payload);
                if(bytes) {
                    auto* begin=block.data()+16;setg(begin,begin,begin+bytes);
                    return traits_type::to_int_type(*gptr());
                }
            } else if(frame.type==RecordType::Observation) {
                const auto status=RecordingJson::Decode(frame.payload);
                Check(seen && finished && status["sample_count"]==QJsonValue(0) &&
                    status["complete"]==QJsonValue(true) && status["valid"]==QJsonValue(true) &&
                    status["reason"].isString(),"snapshot_object_invalid_closure");
                closed=true;return traits_type::eof();
            } else throw TraceError("snapshot_object_unexpected_record");
        }
    }
public:
    SnapshotObjectInput(std::istream& input,TracePosition position,std::uint64_t stream,std::uint64_t trial,
        const QJsonObject& expectedIdentity,std::uint64_t maximumBytes,std::function<void(const Frame&)> verifyFrame={})
        :reader(Rewind(input),position),stream(stream),trial(trial),maximum(maximumBytes),verifyFrame(std::move(verifyFrame)) {
        Check(stream>0 && trial>0 && !expectedIdentity.isEmpty(),"snapshot_object_identity_required");
        Frame first;Check(reader.Next(first),"snapshot_object_trial_missing");if(this->verifyFrame)this->verifyFrame(first);
        Check(first.type==RecordType::Trial && first.stream==stream &&
            first.schema==stream && first.trial==trial && RecordingJson::Decode(first.payload)==expectedIdentity,
            "snapshot_object_trial_identity_changed");revision=first.revision;
    }
    void CheckComplete() {
        Check(underflow()==traits_type::eof() && closed,"snapshot_object_not_consumed_or_closed");
    }
    bool Closed() const{return closed;}
};
}
