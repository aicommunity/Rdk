#pragma once
#include "ChunkTrace.h"
#include <QCryptographicHash>
#include <QDir>
#include <QTemporaryFile>

namespace RDK::Recording {
inline QByteArray CheckedMemberPath(const QString& path) {
    const auto raw=path.toUtf8();
    if(raw.isEmpty() || raw.size()>4096 || QString::fromUtf8(raw)!=path || path.contains('\\') || path.contains(':'))
        throw TraceError("recording_member_path");
    for(const auto part:path.split('/')) {
        if(part.isEmpty() || part=="." || part=="..")throw TraceError("recording_member_path");
        for(const auto c:part)if(c.unicode()<32)throw TraceError("recording_member_path");
    }
    return raw;
}

// Exact paths in a chained on-disk hash table. The 65536 bucket heads live on
// disk too; no path dictionary grows in the sink's RAM. This temporary file is
// created in the explicitly supplied job directory and is visible to monitors.
class DiskPathSet {
    QTemporaryFile table;
    std::uint64_t count=0;
    static constexpr qint64 HeaderBytes=65536*8;
    static QByteArray Encode(std::uint64_t value,int n) {
        QByteArray result;for(int i=0;i<n;++i)result.append(char((value>>(8*i))&255));return result;
    }
    static std::uint64_t Decode(const QByteArray& raw,int at,int n) {
        std::uint64_t result=0;for(int i=0;i<n;++i)result|=std::uint64_t(static_cast<unsigned char>(raw[at+i]))<<(i*8);
        return result;
    }
    QByteArray Read(qint64 at,int bytes) {
        if(!table.seek(at))throw TraceError("recording_member_dictionary_seek");
        const auto raw=table.read(bytes);if(raw.size()!=bytes)throw TraceError("recording_member_dictionary_read");return raw;
    }
    void Write(qint64 at,const QByteArray& raw) {
        if(!table.seek(at) || table.write(raw)!=raw.size())throw TraceError("recording_member_dictionary_write");
    }
public:
    explicit DiskPathSet(const QString& directory):table(QDir(directory).filePath(".nmrec-paths-XXXXXX")) {
        if(directory.isEmpty() || !QDir(directory).exists() || !table.open())
            throw TraceError("recording_member_dictionary_open");
        const QByteArray zeros(65536,'\0');
        for(qint64 offset=0;offset<HeaderBytes;offset+=zeros.size())Write(offset,zeros);
    }
    std::uint64_t Intern(const QString& path,bool allowExisting=true,bool insert=true) {
        const auto raw=CheckedMemberPath(path),sha=QCryptographicHash::hash(raw,QCryptographicHash::Sha256);
        const auto bucket=qint64(static_cast<unsigned char>(sha[0])+256u*static_cast<unsigned char>(sha[1]))*8;
        const auto head=Decode(Read(bucket,8),0,8);auto link=head;std::uint64_t steps=0;
        while(link) {
            if(++steps>count || link<std::uint64_t(HeaderBytes) || link>std::uint64_t(table.size()) ||
               std::uint64_t(table.size())-link<52)throw TraceError("recording_member_dictionary_corrupt");
            const auto header=Read(qint64(link),52);const auto ordinal=Decode(header,40,8),length=Decode(header,48,4);
            if(!ordinal || ordinal>count || length>4096 || length>std::uint64_t(table.size())-link-52)
                throw TraceError("recording_member_dictionary_corrupt");
            if(header.mid(8,32)==sha && Read(qint64(link)+52,int(length))==raw) {
                if(!allowExisting)throw TraceError("recording_member_duplicate_path");return ordinal;
            }
            link=Decode(header,0,8);
        }
        if(!insert)return 0;
        const auto at=table.size();if(at<HeaderBytes)throw TraceError("recording_member_dictionary_corrupt");
        Write(at,Encode(head,8)+sha+Encode(count+1,8)+Encode(std::uint64_t(raw.size()),4)+raw);
        Write(bucket,Encode(std::uint64_t(at),8));return ++count;
    }
    void Add(const QString& path){Intern(path,false);}
    std::uint64_t Find(const QString& path){return Intern(path,true,false);}
};
}
