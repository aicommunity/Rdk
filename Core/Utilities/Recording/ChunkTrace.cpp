#include "ChunkTrace.h"
#include <QCryptographicHash>
#include <zlib.h>
#include <limits>

namespace RDK::Recording {
namespace {
const QByteArray Magic("NMRREC01",8);
void Require(bool value,const char* why) { if(!value)throw TraceError(why); }
void Put(QByteArray& out,std::uint64_t value,int bytes) {
    for(int i=0;i<bytes;++i)out.append(char((value>>(8*i))&255));
}
std::uint64_t Get(const QByteArray& in,int& position,int bytes) {
    Require(position+bytes<=in.size(),"truncated_recording_value");
    std::uint64_t value=0;
    for(int i=0;i<bytes;++i)value|=std::uint64_t(static_cast<unsigned char>(in[position++]))<<(8*i);
    return value;
}
QByteArray Digest(const QByteArray& header,const QByteArray& payload) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(header);hash.addData(payload);return hash.result();
}
bool Known(std::uint64_t type) { return (type>=1 && type<=8) || type==65535; }
}
ChunkTraceWriter::ChunkTraceWriter(std::ostream& output,std::ostream* index,std::uint32_t bound)
    :output(output),index(index),bound(bound) {
    Require(bound>=4096 && bound<=MaximumChunkBytes,"invalid_chunk_bound");Write(Magic);
}
void ChunkTraceWriter::Write(const QByteArray& bytes) {
    try {
        output.write(bytes.constData(),bytes.size());
        Require(bool(output),"recording_write_failed");offset+=std::uint64_t(bytes.size());
    } catch(...) { failed=true;throw; }
}
void ChunkTraceWriter::Append(const Frame& frame) {
    Require(frame.type!=RecordType::Terminal && Known(std::uint16_t(frame.type)),"recording_frame_type");
    AppendInternal(frame);
}
void ChunkTraceWriter::AppendInternal(const Frame& frame) {
    Require(!failed && !closed,"recording_not_writable");
    Require(frame.payload.size()<=int(bound),"recording_payload_bound");
    try {
        uLongf compressedSize=compressBound(uLong(frame.payload.size()));
        QByteArray compressed(int(compressedSize),'\0');
        Require(compress2(reinterpret_cast<Bytef*>(compressed.data()),&compressedSize,
                          reinterpret_cast<const Bytef*>(frame.payload.constData()),
                          uLong(frame.payload.size()),1)==Z_OK,"recording_compression_failed");
        compressed.resize(int(compressedSize));
        const bool zipped=compressed.size()<frame.payload.size();
        const auto& stored=zipped?compressed:frame.payload;
        QByteArray header;header.reserve(52);
        Put(header,sequence,8);Put(header,std::uint16_t(frame.type),2);Put(header,zipped?1:0,2);
        for(auto id:{frame.stream,frame.trial,frame.schema,frame.revision})Put(header,id,8);
        Put(header,std::uint64_t(frame.payload.size()),4);Put(header,std::uint64_t(stored.size()),4);
        const auto begin=offset;
        Write(header);Write(Digest(header,frame.payload));Write(stored);
        if(index) {
            QByteArray entry;Put(entry,sequence,8);Put(entry,begin,8);
            index->write(entry.constData(),entry.size());Require(bool(*index),"recording_index_write_failed");
        }
        Require(sequence<std::numeric_limits<std::uint64_t>::max() &&
                total<=std::numeric_limits<std::uint64_t>::max()-std::uint64_t(frame.payload.size()),
                "recording_counter_overflow");
        ++sequence;total+=std::uint64_t(frame.payload.size());
    } catch(...) { failed=true;throw; }
}
void ChunkTraceWriter::Finish() {
    Require(!closed && !failed,"recording_not_writable");
    Frame terminal;terminal.type=RecordType::Terminal;
    Put(terminal.payload,sequence,8);Put(terminal.payload,total,8);
    AppendInternal(terminal);
    try {
        output.flush();Require(bool(output),"recording_flush_failed");
        if(index){index->flush();Require(bool(*index),"recording_index_flush_failed");}
        closed=true;
    } catch(...) {failed=true;throw;}
}
ChunkTraceReader::ChunkTraceReader(std::istream& input,bool diagnostic):input(input),diagnostic(diagnostic) {}
ChunkTraceReader::ChunkTraceReader(std::istream& input,TracePosition position):input(input),diagnostic(false) {
    Require(position.offset>=8 && Read(8)==Magic,"invalid_recording_position");
    input.seekg(std::streamoff(position.offset),std::ios::beg);
    Require(bool(input),"recording_seek_failed");started=true;sequence=position.sequence;total=position.rawBytes;
}
QByteArray ChunkTraceReader::Read(std::size_t count) {
    Require(count<=MaximumChunkBytes,"recording_read_bound");
    QByteArray bytes(int(count),'\0');input.read(bytes.data(),std::streamsize(count));
    Require(std::size_t(input.gcount())==count,"truncated_recording");return bytes;
}
bool ChunkTraceReader::Next(Frame& frame) {
    if(stopped)return false;
    try { return NextInternal(frame); }
    catch(const std::exception& e){error=e.what();stopped=true;if(!diagnostic)throw;return false;}
}
bool ChunkTraceReader::NextInternal(Frame& frame) {
    if(!started){Require(Read(8)==Magic,"unknown_recording_magic");started=true;}
    const auto header=Read(52);int at=0;
    Frame next;next.sequence=Get(header,at,8);
    const auto type=Get(header,at,2),codec=Get(header,at,2);
    Require(next.sequence==sequence && Known(type) && codec<=1,"recording_sequence_type_or_codec");
    next.type=RecordType(type);next.stream=Get(header,at,8);next.trial=Get(header,at,8);
    next.schema=Get(header,at,8);next.revision=Get(header,at,8);
    const auto raw=Get(header,at,4),stored=Get(header,at,4);
    Require(raw<=MaximumChunkBytes && stored<=MaximumChunkBytes && (codec || raw==stored),"recording_frame_length");
    const auto digest=Read(32);auto payload=Read(std::size_t(stored));
    if(codec) {
        QByteArray expanded(int(raw+1),'\0');z_stream decoder{};
        Require(inflateInit(&decoder)==Z_OK,"recording_decompression_init");
        decoder.next_in=reinterpret_cast<Bytef*>(payload.data());decoder.avail_in=uInt(payload.size());
        decoder.next_out=reinterpret_cast<Bytef*>(expanded.data());decoder.avail_out=uInt(expanded.size());
        const auto result=inflate(&decoder,Z_FINISH);
        const bool correct=result==Z_STREAM_END && decoder.total_out==raw && decoder.avail_in==0;
        inflateEnd(&decoder);Require(correct,"recording_compressed_length");
        expanded.resize(int(raw));payload=std::move(expanded);
    }
    Require(Digest(header,payload)==digest,"recording_checksum");
    next.checksum=digest;
    if(next.type==RecordType::Terminal) {
        Require(!next.stream && !next.trial && !next.schema && !next.revision && payload.size()==16,
                "recording_terminal_counts");
        int pos=0;const auto expectedSequence=Get(payload,pos,8),expectedTotal=Get(payload,pos,8);
        Require(expectedSequence==sequence && expectedTotal==total,"recording_terminal_counts");
        Require(input.peek()==std::char_traits<char>::eof() && !input.bad(),"recording_trailing_bytes_or_io_failure");
        complete=true;stopped=true;return false;
    }
    Require(sequence<std::numeric_limits<std::uint64_t>::max() && total<=std::numeric_limits<std::uint64_t>::max()-raw,
            "recording_counter_overflow");
    ++sequence;total+=raw;next.payload=std::move(payload);frame=std::move(next);return true;
}
}
