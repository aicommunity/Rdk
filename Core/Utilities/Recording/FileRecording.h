#pragma once
#include "RecordingSession.h"
#include "TraceSemanticReader.h"
#include <QFile>
#include <QFileInfo>
#include <streambuf>
#include <filesystem>
#include <fstream>

namespace RDK::Recording {
class FileWriteBuffer: public std::streambuf {
    QFile& file;
public:
    explicit FileWriteBuffer(QFile& file):file(file){}
protected:
    std::streamsize xsputn(const char* data,std::streamsize size) override {
        return std::streamsize(file.write(data,qint64(size)));
    }
    int_type overflow(int_type value) override {
        if(traits_type::eq_int_type(value,traits_type::eof()))return traits_type::not_eof(value);
        const char byte=traits_type::to_char_type(value);
        return file.write(&byte,1)==1?value:traits_type::eof();
    }
    int sync() override {return file.flush()?0:-1;}
};
// Exclusive Unicode-safe files. No destructor can manufacture a run footer.
class FileRecording {
    QFile data,index;
    FileWriteBuffer dataBuffer,indexBuffer;
    std::ostream dataStream,indexStream;
    std::unique_ptr<RecordingSession> session;
public:
    FileRecording(const QString& path,const QJsonObject& identity,RecordingPolicy policy={})
        :data(path),index(path+".index"),dataBuffer(data),indexBuffer(index),
         dataStream(&dataBuffer),indexStream(&indexBuffer) {
        if(policy.legacy)throw TraceError("binary_writer_requires_nmrec_policy");
        if(!data.open(QIODevice::WriteOnly|QIODevice::NewOnly))throw TraceError("recording_file_exists_or_unwritable");
        if(!index.open(QIODevice::WriteOnly|QIODevice::NewOnly))throw TraceError("recording_index_exists_or_unwritable");
        session=std::make_unique<RecordingSession>(dataStream,&indexStream,identity,std::move(policy),QFileInfo(path).absolutePath());
    }
    RecordingSession& Session(){return *session;}
    void Flush() {
        try {
        dataStream.flush();indexStream.flush();
        if(!dataStream || !indexStream)throw TraceError("recording_file_flush_failed");
        }catch(const std::exception& e){session->Invalidate(e.what());throw;}
    }
    void Close(const QJsonObject& terminal) {
        try {
        session->EndRun(terminal);
        if(session->Status().invalid)throw TraceError(session->Status().reason);
        if(!data.flush() || !index.flush())throw TraceError("recording_file_flush_failed");
        data.close();index.close();
        if(data.error()!=QFile::NoError || index.error()!=QFile::NoError)throw TraceError("recording_file_close_failed");
        std::ifstream input(std::filesystem::u8path(data.fileName().toUtf8().constData()),std::ios::binary);
        std::ifstream lookup(std::filesystem::u8path(index.fileName().toUtf8().constData()),std::ios::binary);
        if(!input || !lookup)throw TraceError("recording_readback_open_failed");
        ChunkTraceReader reader(input);Frame frame;std::uint64_t sequence=0;
        TraceSemanticReader semantics(QFileInfo(data.fileName()).absolutePath());
        // The index includes the terminal frame. Check each offset before
        // publication, without retaining an in-memory frame dictionary.
        while(true) {
            const auto offset=sequence?std::uint64_t(input.tellg()):8;
            const bool more=reader.Next(frame);unsigned char raw[16];
            lookup.read(reinterpret_cast<char*>(raw),16);
            if(lookup.gcount()!=16)throw TraceError("recording_index_readback_failed");
            std::uint64_t actualSequence=0,actualOffset=0;
            for(int i=0;i<8;++i){actualSequence|=std::uint64_t(raw[i])<<(8*i);actualOffset|=std::uint64_t(raw[i+8])<<(8*i);}
            if(actualSequence!=sequence++ || actualOffset!=offset)throw TraceError("recording_index_readback_failed");
            if(!more)break;
            semantics.Feed(frame);
        }
        semantics.CheckComplete();
        if(!reader.Complete() || lookup.peek()!=std::char_traits<char>::eof())throw TraceError("recording_readback_incomplete");
        }catch(const std::exception& e){session->Invalidate(e.what());throw;}
    }
};
}
