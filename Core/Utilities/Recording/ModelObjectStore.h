#pragma once
#include "ChunkTrace.h"
#include "ArtifactContainer.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <functional>
#include <set>
#include <map>
#include <vector>
#include <cmath>
#include <zlib.h>

namespace RDK::Recording {
// Model import/export memory is a separate job reservation. This class does not
// use, or increase, the trace writer's bounded per-tick buffer.
class ModelObjectStore {
    QString directory;
    using ObjectSink=std::function<QJsonObject(const QString&,const QByteArray&)>;
    ObjectSink sink;
    static constexpr qint64 MaximumObject=256ll*1024*1024, MaximumTotal=1024ll*1024*1024;
    using Parser=std::function<QJsonObject(const QByteArray&)>;
    static void Check(bool value,const char* why){if(!value)throw TraceError(why);}
    static QString Sha(const QByteArray& raw) {
        return QString::fromLatin1(QCryptographicHash::hash(raw,QCryptographicHash::Sha256).toHex());
    }
    static void Keys(const QJsonObject& o,std::initializer_list<const char*> names) {
        Check(o.size()==int(names.size()),"model_transport_fields");
        for(auto name:names)Check(o.contains(name),"model_transport_fields");
    }
    QString ObjectPath(const QString& name) const {
        Check(QRegularExpression("^model-objects/[0-9a-f]{64}\\.qz$").match(name).hasMatch(),"model_transport_object_path");
        Check(!QFileInfo(directory).isSymLink() && !QFileInfo(QDir(directory).filePath("model-objects")).isSymLink(),"model_transport_symlink");
        const auto path=QDir(directory).filePath(name);Check(!QFileInfo(path).isSymLink(),"model_transport_symlink");return path;
    }
    static QByteArray Serialize(const QJsonValue& value) {
        auto raw=QJsonDocument(QJsonObject{{"value",value}}).toJson(QJsonDocument::Compact);
        Check(raw.size()<=MaximumObject,"model_transport_object_budget");return raw;
    }
    static QByteArray Inflate(const QByteArray& compressed,qint64 bytes) {
        Check(compressed.size()>=4 && bytes>0 && bytes<=MaximumObject,"model_transport_uncompressed_size");
        std::uint32_t declared=0;for(int i=0;i<4;++i)declared=(declared<<8)|std::uint8_t(compressed[i]);
        Check(declared==std::uint64_t(bytes),"model_transport_uncompressed_size");
        QByteArray decoded(int(bytes),char(0));uLongf out=uLongf(bytes);uLong in=uLong(compressed.size()-4);
        Check(uncompress2(reinterpret_cast<Bytef*>(decoded.data()),&out,reinterpret_cast<const Bytef*>(compressed.constData()+4),&in)==Z_OK &&
            out==uLongf(bytes) && in==uLong(compressed.size()-4),"model_transport_object_digest");
        return decoded;
    }
    QJsonObject Store(const QJsonValue& value) {
        const auto raw=Serialize(value);auto compressed=qCompress(raw,1);const auto sha=Sha(raw);
        const auto name="model-objects/"+sha+".qz";const auto path=ObjectPath(name);
        if(sink) {
            const auto artifact=sink(name,compressed);
            return {{"path",name},{"bytes",double(raw.size())},{"sha256",sha},
                    {"stored_bytes",double(compressed.size())},{"stored_sha256",Sha(compressed)},{"artifact",artifact}};
        }
        QFile file(path);
        if(file.exists()) {
            Check(file.open(QIODevice::ReadOnly),"model_transport_object_open");const auto length=file.size();
            Check(length>0 && length<=MaximumObject+1024*1024,"model_transport_object_budget");
            auto existing=file.read(length+1);
            Check(existing.size()==length && file.atEnd() && file.size()==length,"model_transport_object_changed");
            Check(Inflate(existing,raw.size())==raw,"model_transport_object_collision");
            compressed=std::move(existing);
        } else {
            Check(file.open(QIODevice::WriteOnly|QIODevice::NewOnly),"model_transport_object_create");
            Check(file.write(compressed)==compressed.size() && file.flush(),"model_transport_object_write");
            file.close();Check(file.error()==QFileDevice::NoError,"model_transport_object_close");
        }
        return {{"path",name},{"bytes",double(raw.size())},{"sha256",sha},
                {"stored_bytes",double(compressed.size())},{"stored_sha256",Sha(compressed)}};
    }
    static QJsonValue Set(QJsonValue root,const QJsonArray& path,int at,const QJsonValue& replacement) {
        if(at==path.size()){Check(root.isNull(),"model_transport_nonempty_slot");return replacement;}
        const auto key=path[at];
        if(root.isObject()) {
            Check(key.isString(),"model_transport_field_path");auto object=root.toObject();
            Check(object.contains(key.toString()),"model_transport_missing_path");
            object[key.toString()]=Set(object[key.toString()],path,at+1,replacement);return object;
        }
        Check(root.isArray() && key.isDouble(),"model_transport_field_path");auto array=root.toArray();const auto n=key.toDouble();
        Check(n>=0 && n<array.size() && std::floor(n)==n,"model_transport_missing_path");
        array[int(n)]=Set(array[int(n)],path,at+1,replacement);return array;
    }
public:
    explicit ModelObjectStore(QString directory,ObjectSink sink={}):directory(std::move(directory)),sink(std::move(sink)){}
    QJsonObject Encode(const QJsonObject& value) {
        Check(!QFileInfo(directory).isSymLink(),"model_transport_symlink");
        if(!sink)Check(!QFileInfo(QDir(directory).filePath("model-objects")).isSymLink() && QDir(directory).mkpath("model-objects"),"model_transport_objects_directory");
        QJsonArray refs;const std::set<QString> boundaries={"native_xml","identity","class_definitions","storage_images","primary_blobs","graph"};
        std::function<QJsonValue(const QJsonValue&,QJsonArray)> visit=[&](const QJsonValue& item,QJsonArray path)->QJsonValue {
            Check(path.size()<=128,"model_transport_depth_budget");
            if(item.isObject()) {
                QJsonObject result;const auto object=item.toObject();
                for(auto it=object.begin();it!=object.end();++it) {
                    auto child=path;child.append(it.key());
                    if(boundaries.count(it.key()) && Serialize(it.value()).size()>=4096) {
                        Check(refs.size()<4096,"model_transport_reference_budget");
                        refs.append(QJsonObject{{"path",child},{"object",Store(it.value())}});result[it.key()]=QJsonValue(QJsonValue::Null);
                    } else result[it.key()]=visit(it.value(),child);
                }
                return result;
            }
            if(item.isArray()) {QJsonArray result;for(const auto& v:item.toArray()){auto child=path;child.append(result.size());result.append(visit(v,child));}return result;}
            return item;
        };
        const auto skeleton=visit(value,{});
        const auto payload=QJsonDocument(QJsonObject{{"root",Store(skeleton)},{"references",refs},
            {"source_sha256",value.contains("sha256")?value.value("sha256"):QJsonValue(QJsonValue::Null)}}).toJson(QJsonDocument::Compact);
        Check(payload.size()<=12*1024*1024,"model_transport_metadata_budget");
        return {{"kind","nmsdk_model_transport"},{"schema_version",sink?2:1},{"payload_base64",QString::fromLatin1(payload.toBase64())},
                {"payload_sha256",Sha(payload)}};
    }
    QJsonObject Decode(const QJsonObject& envelope,const Parser& parse,const QString& scratch={}) const {
        Keys(envelope,{"kind","schema_version","payload_base64","payload_sha256"});
        const bool packed=envelope["schema_version"]==QJsonValue(2);
        Check(envelope["kind"]==QJsonValue("nmsdk_model_transport") && (packed || envelope["schema_version"]==QJsonValue(1)),"model_transport_schema");
        Check(envelope["payload_base64"].isString() && envelope["payload_base64"].toString().size()<=16*1024*1024,"model_transport_metadata_budget");
        const auto encoded=envelope["payload_base64"].toString().toLatin1(), raw=QByteArray::fromBase64(encoded);
        Check(raw.toBase64()==encoded && envelope["payload_sha256"]==QJsonValue(Sha(raw)),"model_transport_metadata_changed");
        const auto metadata=parse(raw);Keys(metadata,{"root","references","source_sha256"});
        Check(metadata["references"].isArray() && metadata["references"].toArray().size()<=4096,"model_transport_metadata");
        qint64 total=0;std::map<QString,std::pair<QJsonObject,QJsonValue>> cache;
        std::unique_ptr<ArtifactContainer> container;
        const auto restore=[&](const QJsonObject& ref)->QJsonValue {
            if(packed)Keys(ref,{"path","bytes","sha256","stored_bytes","stored_sha256","artifact"});
            else Keys(ref,{"path","bytes","sha256","stored_bytes","stored_sha256"});
            for(const auto key:{"sha256","stored_sha256"})Check(ref[key].isString() &&
                QRegularExpression("^[0-9a-f]{64}$").match(ref[key].toString()).hasMatch(),"model_transport_digest");
            for(const auto key:{"bytes","stored_bytes"}) {const auto n=ref[key].toDouble(-1);Check(ref[key].isDouble() &&
                n>0 && n<=MaximumObject+1024*1024 && std::floor(n)==n,"model_transport_size");}
            const auto bytes=qint64(ref["bytes"].toDouble());total+=bytes;
            Check(bytes<=MaximumObject && total<=MaximumTotal,"model_transport_total_budget");
            const auto name=ref["path"].toString();Check(name=="model-objects/"+ref["sha256"].toString()+".qz","model_transport_object_name");
            ObjectPath(name); // Validate the same root/path/symlink contract for packed objects.
            const auto found=cache.find(name);if(found!=cache.end()){Check(found->second.first==ref,"model_transport_reference_changed");return found->second.second;}
            QByteArray compressed;
            if(packed) {
                Check(ref["artifact"].isObject(),"model_transport_artifact");const auto a=ref["artifact"].toObject();
                Keys(a,{"kind","schema_version","storage","path","bytes","sha256","container","member","offset","sequence","preceding_raw_bytes","source_status"});
                Check(a["kind"]==QJsonValue("nmsdk_artifact_ref") && a["schema_version"]==QJsonValue(1) &&
                    a["storage"]==QJsonValue("nmrec-member") && a["container"]==QJsonValue("recording.nmrec") &&
                    a["path"]==ref["path"] && a["bytes"]==ref["stored_bytes"] && a["sha256"]==ref["stored_sha256"] &&
                    a["source_status"]==QJsonValue("model_object"),"model_transport_artifact");
                if(!container) {
                    Check(!scratch.isEmpty() && QDir(scratch).exists(),"model_transport_scratch_required");
                    container=std::make_unique<ArtifactContainer>(QDir(directory).filePath("recording.nmrec"),scratch);
                }
                compressed=container->ReadMember(name,std::uint64_t(ref["stored_bytes"].toDouble()),ref["stored_sha256"].toString(),MaximumObject+1024*1024,a);
            } else {
                QFile file(ObjectPath(name));Check(file.open(QIODevice::ReadOnly) && file.size()==qint64(ref["stored_bytes"].toDouble()),"model_transport_stored_size");
                compressed=file.read(qint64(ref["stored_bytes"].toDouble())+1);
                Check(file.atEnd() && compressed.size()==file.size(),"model_transport_stored_digest");
            }
            Check(compressed.size()==qint64(ref["stored_bytes"].toDouble()) && ref["stored_sha256"]==QJsonValue(Sha(compressed)),"model_transport_stored_digest");
            const auto decoded=Inflate(compressed,bytes);
            Check(ref["sha256"]==QJsonValue(Sha(decoded)),"model_transport_object_digest");
            const auto item=parse(decoded);Keys(item,{"value"});cache.emplace(name,std::make_pair(ref,item["value"]));return item["value"];
        };
        QJsonValue result=restore(metadata["root"].toObject());Check(result.isObject(),"model_transport_root");
        std::vector<QJsonArray> paths;
        for(const auto& v:metadata["references"].toArray()) {
            Check(v.isObject(),"model_transport_reference");const auto entry=v.toObject();Keys(entry,{"path","object"});
            Check(entry["path"].isArray() && entry["object"].isObject(),"model_transport_field_path");const auto path=entry["path"].toArray();
            Check(!path.empty() && path.size()<=128,"model_transport_field_path");
            for(const auto& previous:paths) {bool prefix=true;for(int i=0;i<std::min(path.size(),previous.size());++i)if(path[i]!=previous[i])prefix=false;
                Check(!prefix,"model_transport_overlapping_path");}
            paths.push_back(path);result=Set(result,path,0,restore(entry["object"].toObject()));
        }
        const auto object=result.toObject();Check((object.contains("sha256")?object.value("sha256"):QJsonValue(QJsonValue::Null))==metadata["source_sha256"],"model_transport_source_changed");return object;
    }
};
}
