#pragma once
#include "DiskPathSet.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <set>
#include <memory>
#include <cmath>

namespace RDK::Recording {
class ArtifactMemberReader {
    QString directory;
    std::unique_ptr<DiskPathSet> paths;
    std::unique_ptr<QCryptographicHash> hash;
    std::uint64_t count=0,current=0,offset=0,total=0;
    QByteArray expected;
    bool footer=false;
    static void Check(bool value,const char* why){if(!value)throw TraceError(why);}
    static std::uint64_t Get(const QByteArray& raw,int at,int n) {
        std::uint64_t value=0;for(int i=0;i<n;++i)value|=std::uint64_t(static_cast<unsigned char>(raw[at+i]))<<(i*8);
        return value;
    }
    // Metadata is a flat object of three strings. Decode each lexical string
    // through Qt, while rejecting repeated keys (including escaped aliases).
    static QJsonObject Metadata(const QByteArray& raw) {
        Check(QString::fromUtf8(raw).toUtf8()==raw,"recording_member_metadata_utf8");
        int at=0;const auto space=[&]{while(at<raw.size() && (raw[at]==' ' || raw[at]=='\t' || raw[at]=='\r' || raw[at]=='\n'))++at;};
        const auto token=[&]() {
            space();Check(at<raw.size() && raw[at]=='"',"recording_member_metadata_json");const auto first=at++;
            while(at<raw.size()) {
                const auto c=raw[at++];
                if(c=='\\'){Check(at<raw.size(),"recording_member_metadata_json");++at;}
                else if(c=='"') {
                    QJsonParseError error;const auto doc=QJsonDocument::fromJson("["+raw.mid(first,at-first)+"]",&error);
                    Check(error.error==QJsonParseError::NoError && doc.isArray() && doc.array().size()==1 && doc.array()[0].isString(),
                          "recording_member_metadata_json");return doc.array()[0].toString();
                }
            }
            throw TraceError("recording_member_metadata_json");
        };
        space();Check(at<raw.size() && raw[at++]=='{',"recording_member_metadata_json");
        QJsonObject result;std::set<QString> keys;
        for(int i=0;i<3;++i) {
            const auto key=token();Check(keys.insert(key).second,"recording_member_duplicate_metadata_key");
            space();Check(at<raw.size() && raw[at++]==':',"recording_member_metadata_json");result[key]=token();
            space();Check(at<raw.size() && raw[at++]==(i==2?'}':','),"recording_member_metadata_json");
        }
        space();Check(at==raw.size() && result.contains("path") && result.contains("sha256") && result.contains("source_status"),
                      "recording_member_metadata_fields");return result;
    }
public:
    QJsonObject metadata;
    QByteArray data;
    std::uint64_t member=0,partOffset=0,bytes=0;
    explicit ArtifactMemberReader(QString directory,std::uint64_t precedingMembers=0)
        :directory(std::move(directory)),count(precedingMembers){}
    std::uint64_t Count() const{return count;}
    bool Active() const{return current!=0;}
    void CheckClosed() const {Check(!current,"recording_member_incomplete");}
    void CheckComplete() const {CheckClosed();Check(!count || footer,"recording_member_footer_missing");}
    bool Feed(const Frame& frame) {
        if(frame.type!=RecordType::Artifact) {
            CheckClosed();
            if(count && frame.type==RecordType::Run) {
                QJsonParseError error;const auto doc=QJsonDocument::fromJson(frame.payload,&error);
                Check(error.error==QJsonParseError::NoError && doc.isObject(),"recording_member_footer");
                const auto value=doc.object();
                if(value.contains("terminal")) {
                    const auto n=value["artifacts"];
                    Check(!footer && n.isDouble() && std::isfinite(n.toDouble()) && n.toDouble()==double(count),"recording_member_footer");
                    footer=true;
                }
            }
            return false;
        }
        Check(!footer && frame.stream==0 && frame.schema==0 && frame.revision==0 && frame.payload.size()>=20,
              "recording_member_identity_or_header");
        const auto begin=Get(frame.payload,0,8),size=Get(frame.payload,8,8),length=Get(frame.payload,16,4);
        Check(size<=9007199254740991ULL && length<=16384 && length<=std::uint64_t(frame.payload.size()-20),"recording_member_length");
        if(!current) {
            Check(count<9007199254740991ULL && frame.trial==count+1 && begin==0 && length>0,"recording_member_order");
            metadata=Metadata(frame.payload.mid(20,int(length)));
            const auto path=metadata["path"].toString(),status=metadata["source_status"].toString();
            CheckedMemberPath(path);Check(!status.isEmpty() && status.toUtf8().size()<=4096 &&
                QString::fromUtf8(status.toUtf8())==status,"recording_member_status");
            const auto text=metadata["sha256"].toString().toLatin1();expected=QByteArray::fromHex(text);
            Check(text.size()==64 && expected.size()==32 && expected.toHex()==text,"recording_member_digest");
            if(!paths)paths=std::make_unique<DiskPathSet>(directory);paths->Add(path);
            current=frame.trial;offset=0;total=size;hash=std::make_unique<QCryptographicHash>(QCryptographicHash::Sha256);
        } else Check(frame.trial==current && length==0,"recording_member_interleaved");
        data=frame.payload.mid(20+int(length));
        Check(begin==offset && size==total && std::uint64_t(data.size())<=total-offset && (!data.isEmpty() || total==0),
              "recording_member_order_or_length");
        member=frame.trial;partOffset=offset;bytes=total;hash->addData(data);offset+=std::uint64_t(data.size());
        if(offset==total) {
            Check(hash->result()==expected,"recording_member_digest");hash.reset();current=0;++count;
        }
        return true;
    }
};
}
