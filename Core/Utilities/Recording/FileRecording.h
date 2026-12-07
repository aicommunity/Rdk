#pragma once
#include "RecordingSession.h"
#include <QFile>
#include <streambuf>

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
        if(!data.open(QIODevice::WriteOnly|QIODevice::NewOnly))throw TraceError("recording_file_exists_or_unwritable");
        if(!index.open(QIODevice::WriteOnly|QIODevice::NewOnly))throw TraceError("recording_index_exists_or_unwritable");
        session=std::make_unique<RecordingSession>(dataStream,&indexStream,identity,std::move(policy));
    }
    RecordingSession& Session(){return *session;}
    void Close(const QJsonObject& terminal) {
        session->EndRun(terminal);
        if(session->Status().invalid)throw TraceError(session->Status().reason);
        if(!data.flush() || !index.flush())throw TraceError("recording_file_flush_failed");
        data.close();index.close();
        if(data.error()!=QFile::NoError || index.error()!=QFile::NoError)throw TraceError("recording_file_close_failed");
    }
};
}
