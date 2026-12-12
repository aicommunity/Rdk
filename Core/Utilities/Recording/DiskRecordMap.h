#pragma once
#include "ChunkTrace.h"
#include "DiskPathSet.h"
#include <QTemporaryFile>
#include <functional>
#include <limits>

namespace RDK::Recording {
// Job-owned immutable object metadata. Keys, hash buckets, positions and values
// all live on disk; RAM does not grow with the number of registered objects.
// Scratch files are not a published wire format. Export through ForEach into a
// signed logical artifact before publishing the enclosing recording.
class DiskRecordMap {
    DiskPathSet keys;
    QTemporaryFile positions,records;
    std::uint64_t count=0;
    std::uint32_t maximum;
    bool iterating=false;
    static void Check(bool ok,const char* why){if(!ok)throw TraceError(why);}
    static QByteArray Encode(std::uint64_t value,int bytes) {
        QByteArray result;for(int i=0;i<bytes;++i)result.append(char((value>>(8*i))&255));return result;
    }
    static std::uint64_t Decode(const QByteArray& bytes,int offset,int size) {
        std::uint64_t value=0;for(int i=0;i<size;++i)value|=std::uint64_t(static_cast<unsigned char>(bytes[offset+i]))<<(8*i);return value;
    }
    static QByteArray Read(QFile& file,qint64 at,int bytes) {
        Check(file.seek(at),"recording_object_index_seek");const auto result=file.read(bytes);
        Check(result.size()==bytes,"recording_object_index_read");return result;
    }
    static void Write(QFile& file,const QByteArray& bytes) {
        Check(file.write(bytes)==bytes.size(),"recording_object_index_write");
    }
    std::pair<QString,QByteArray> At(std::uint64_t ordinal) {
        Check(ordinal>0 && ordinal<=count && ordinal<=std::uint64_t(std::numeric_limits<qint64>::max()/8),
            "recording_object_index_ordinal");
        const auto offset=Decode(Read(positions,qint64(ordinal-1)*8,8),0,8);
        Check(records.size()>=40 && offset<=std::uint64_t(records.size()-40),"recording_object_index_offset");
        const auto header=Read(records,qint64(offset),40);
        const auto keyBytes=Decode(header,0,4),valueBytes=Decode(header,4,4);
        Check(keyBytes>0 && keyBytes<=4096 && valueBytes<=maximum &&
            keyBytes+valueBytes<=std::uint64_t(records.size())-offset-40,"recording_object_index_length");
        const auto key=Read(records,qint64(offset+40),int(keyBytes));
        const auto value=Read(records,qint64(offset+40+keyBytes),int(valueBytes));
        QCryptographicHash sha(QCryptographicHash::Sha256);sha.addData(header.constData(),8);sha.addData(key);sha.addData(value);
        Check(sha.result()==header.mid(8,32),"recording_object_index_digest");
        const auto name=QString::fromUtf8(key);Check(CheckedMemberPath(name)==key,"recording_object_index_key");
        Check(keys.Find(name)==ordinal,"recording_object_index_binding");return {name,value};
    }
public:
    explicit DiskRecordMap(const QString& scratch,std::uint32_t maximumValueBytes=MaximumChunkBytes)
        :keys(scratch),positions(QDir(scratch).filePath(".nmrec-object-positions-XXXXXX")),
         records(QDir(scratch).filePath(".nmrec-object-records-XXXXXX")),maximum(maximumValueBytes) {
        Check(maximum>0 && maximum<=MaximumChunkBytes && positions.open() && records.open(),"recording_object_index_open");
    }
    std::uint64_t Count() const{return count;}
    bool Contains(const QString& key){return keys.Find(key)!=0;}
    QByteArray Get(const QString& key) {
        const auto ordinal=keys.Find(key);Check(ordinal>0,"recording_object_index_missing");
        auto entry=At(ordinal);Check(entry.first==key,"recording_object_index_binding");return entry.second;
    }
    void Put(const QString& key,const QByteArray& value) {
        Check(!iterating,"recording_object_index_iteration_mutation");
        Check(std::uint64_t(value.size())<=maximum,"recording_object_index_value_budget");
        const auto raw=CheckedMemberPath(key);const auto ordinal=keys.Find(key);
        if(ordinal){Check(Get(key)==value,"recording_object_index_conflict");return;}
        Check(count<std::uint64_t(std::numeric_limits<qint64>::max()/8),"recording_object_index_count");
        Check(keys.Intern(key,false)==count+1,"recording_object_index_order");
        const auto header=Encode(raw.size(),4)+Encode(value.size(),4);
        QCryptographicHash sha(QCryptographicHash::Sha256);sha.addData(header);sha.addData(raw);sha.addData(value);
        const auto offset=records.size();Check(offset>=0 && records.seek(offset),"recording_object_index_seek");
        Write(records,header);Write(records,sha.result());Write(records,raw);Write(records,value);
        Check(positions.seek(positions.size()),"recording_object_index_seek");Write(positions,Encode(std::uint64_t(offset),8));++count;
    }
    void ForEach(const std::function<void(const QString&,const QByteArray&)>& visit) {
        Check(!iterating,"recording_object_index_recursive_iteration");iterating=true;
        struct Guard {bool& value;~Guard(){value=false;}} guard{iterating};
        for(std::uint64_t ordinal=1;ordinal<=count;++ordinal){const auto entry=At(ordinal);visit(entry.first,entry.second);}
    }
};
}
