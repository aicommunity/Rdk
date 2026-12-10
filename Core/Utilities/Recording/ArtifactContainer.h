#pragma once
#include "TraceSemanticReader.h"
#include <QFile>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QDateTime>
#include <filesystem>
#include <fstream>
#include <limits>
#include <functional>

namespace RDK::Recording {
// One verified, pinned source. All growing indexes are temporary disk files in
// the caller's explicitly owned scratch directory. Import memory is separate
// from trace buffering; ReadMember refuses its allocation before reading data.
class ArtifactContainer {
    QString path;
    std::ifstream input;
    DiskPathSet names;
    QTemporaryFile positions,pins;
    qint64 fileBytes=0,modified=0;
    static void Check(bool ok,const char* why){if(!ok)throw TraceError(why);}
    static QByteArray Put(std::uint64_t n) {
        QByteArray b;for(int i=0;i<8;++i)b.append(char((n>>(8*i))&255));return b;
    }
    static std::uint64_t Get(const QByteArray& b,int at) {
        std::uint64_t n=0;for(int i=0;i<8;++i)n|=std::uint64_t(static_cast<unsigned char>(b[at+i]))<<(8*i);return n;
    }
    void Unchanged() const {
        const QFileInfo info(path);Check(info.isFile() && !info.isSymLink() && info.size()==fileBytes &&
            info.lastModified().toMSecsSinceEpoch()==modified,"artifact_container_changed");
    }
    static QByteArray Read(QFile& file,qint64 at,qint64 count) {
        Check(file.seek(at),"artifact_index_seek");const auto b=file.read(count);
        Check(b.size()==count,"artifact_index_read");return b;
    }
public:
    ArtifactContainer(QString path,const QString& scratch,const QString& expectedSha={})
        :path(std::move(path)),input(std::filesystem::u8path(this->path.toUtf8().constData()),std::ios::binary),
         names(scratch),positions(QDir(scratch).filePath(".nmrec-members-XXXXXX")),
         pins(QDir(scratch).filePath(".nmrec-pins-XXXXXX")) {
        Check(input.is_open() && positions.open() && pins.open(),"artifact_container_open");
        const QFileInfo info(this->path);fileBytes=info.size();modified=info.lastModified().toMSecsSinceEpoch();Unchanged();
        QFile source(this->path);Check(source.open(QIODevice::ReadOnly),"artifact_container_open");
        QCryptographicHash sha(QCryptographicHash::Sha256);Check(sha.addData(&source),"artifact_container_hash");
        const auto before=sha.result();Check(expectedSha.isEmpty() || before.toHex()==expectedSha.toLatin1(),"artifact_container_digest");
        ValidatedTraceReader reader(input,scratch);ArtifactMemberReader members(scratch);Frame frame;
        std::uint64_t preceding=0;
        for(;;) {
            const auto offset=input.tellg();
            if(!reader.Next(frame))break;
            Check(frame.sequence<=std::uint64_t(std::numeric_limits<qint64>::max()/32) && frame.checksum.size()==32,
                  "artifact_container_index_bound");
            Check(pins.write(frame.checksum)==32,"artifact_index_write");
            if(members.Feed(frame) && members.partOffset==0) {
                const auto ordinal=names.Intern(members.metadata["path"].toString(),false);
                Check(ordinal==members.member,"artifact_member_index_order");
                const auto row=Put(offset==std::streampos(0)?8:std::uint64_t(std::streamoff(offset)))+
                    Put(frame.sequence)+Put(preceding)+Put(members.bytes);
                Check(positions.write(row)==32,"artifact_index_write");
            }
            preceding+=std::uint64_t(frame.payload.size());
        }
        Check(reader.Complete(),"artifact_container_incomplete");members.CheckComplete();
        Check(pins.flush() && positions.flush(),"artifact_index_flush");
        Check(source.seek(0),"artifact_container_seek");sha.reset();Check(sha.addData(&source) && sha.result()==before,
            "artifact_container_changed_during_verification");Unchanged();
    }
    // Bind observation readers to the exact frames admitted during the whole
    // container/SHA check. Re-signing a changed frame must not create a new
    // accepted input under an existing source context. The growing checksum
    // ledger remains on disk; callers supply frames from ChunkTraceReader.
    void VerifyFrame(const Frame& frame) {
        Unchanged();
        Check(frame.sequence<std::uint64_t(pins.size()/32) && frame.checksum.size()==32,
              "artifact_container_frame_not_admitted");
        Check(Read(pins,qint64(frame.sequence)*32,32)==frame.checksum,"artifact_container_frame_changed");
    }
private:
    void VisitMember(const QString& name,std::uint64_t bytes,const QString& sha256,std::uint64_t maximum,
        const QJsonObject& reference,const std::function<void(const QByteArray&)>& consume) {
        Check(bytes<=maximum,"artifact_read_budget");Unchanged();
        const auto id=names.Find(name);Check(id>0,"artifact_member_missing");
        const auto row=Read(positions,qint64(id-1)*32,32);Check(Get(row,24)==bytes,"artifact_member_size");
        const TracePosition position{Get(row,0),Get(row,8),Get(row,16)};
        if(!reference.isEmpty())for(const auto key:{"member","offset","sequence","preceding_raw_bytes"}) {
            const std::uint64_t expected=QString(key)=="member"?id:QString(key)=="offset"?position.offset:
                QString(key)=="sequence"?position.sequence:position.rawBytes;
            Check(reference[key].isDouble() && reference[key].toDouble()==double(expected),"artifact_member_position_changed");
        }
        input.clear();input.seekg(0);ChunkTraceReader reader(input,position);
        // One selected member cannot contain a duplicate logical path; its
        // complete source already passed global uniqueness above.
        ArtifactMemberReader member(QFileInfo(positions.fileName()).absolutePath(),id-1);
        std::uint64_t consumed=0;Frame frame;
        while(reader.Next(frame)) {
            Check(Read(pins,qint64(frame.sequence)*32,32)==frame.checksum,"artifact_member_source_changed");
            Check(frame.type==RecordType::Artifact && member.Feed(frame) && member.member==id && member.bytes==bytes,
                  "artifact_member_binding_changed");
            Check(member.metadata["path"]==QJsonValue(name) && member.metadata["sha256"]==QJsonValue(sha256),
                  "artifact_member_binding_changed");
            if(!reference.isEmpty())Check(member.metadata["source_status"]==reference["source_status"],"artifact_member_binding_changed");
            Check(consumed<=bytes && std::uint64_t(member.data.size())<=bytes-consumed,"artifact_member_incomplete");
            consume(member.data);consumed+=std::uint64_t(member.data.size());
            if(!member.Active())break;
        }
        member.CheckClosed();Check(member.Count()==id && consumed==bytes,"artifact_member_incomplete");
        Unchanged();
    }
public:
    QByteArray ReadMember(const QString& name,std::uint64_t bytes,const QString& sha256,std::uint64_t maximum,const QJsonObject& reference={}) {
        Check(bytes<=maximum && bytes<=std::uint64_t(std::numeric_limits<int>::max()),"artifact_read_budget");
        QByteArray result;result.reserve(int(bytes));
        VisitMember(name,bytes,sha256,maximum,reference,[&](const QByteArray& data){result.append(data);});
        return result;
    }
    // The destination is caller-owned staging output. A late source/destination
    // failure leaves an incomplete staging file, never a published artifact.
    // Close/flush and publication checks remain the caller's responsibility.
    void CopyMember(const QString& name,std::uint64_t bytes,const QString& sha256,std::ostream& output,
        std::uint64_t maximum,const QJsonObject& reference={}) {
        VisitMember(name,bytes,sha256,maximum,reference,[&](const QByteArray& data){
            output.write(data.constData(),data.size());Check(bool(output),"artifact_copy_write_failed");
        });
    }
};
}
