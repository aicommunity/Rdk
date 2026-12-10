#include "../../Core/Utilities/Recording/ModelObjectStore.h"
#include <QTemporaryDir>
#include <iostream>
#include <sstream>
#include "../../Core/Utilities/Recording/FileRecording.h"
#include "../../Core/Utilities/Recording/DiskRecordMap.h"
#include "../../Core/Utilities/Recording/SnapshotObjectInput.h"

using namespace RDK::Recording;
static QJsonObject Parse(const QByteArray& raw) {
    QJsonParseError error;const auto value=QJsonDocument::fromJson(raw,&error);
    if(error.error!=QJsonParseError::NoError || !value.isObject())throw TraceError("fixture_json");return value.object();
}
static void SnapshotObjects(const QString& directory) {
    std::string data(3*4096+17,'\0');for(std::size_t i=0;i<data.size();++i)data[i]=char(i%251);
    std::ostringstream wire(std::ios::binary);RecordingPolicy policy;policy.chunkBytes=4096;
    RecordingSession session(wire,nullptr,{},policy,directory);TraceSchema schema;
    schema.channels.append(QJsonObject{{"name","raw_context"},{"units","bytes"},{"source","codec_fixture"}});
    const auto stream=session.RegisterStream(schema),other=session.RegisterStream(schema);
    const QJsonObject identity{{"content_id","snapshot-fixture"}};session.BeginTrial(stream,identity,17);
    const auto position=session.TrialPosition(stream);const auto trial=session.TrialId(stream);
    std::istringstream source(data);session.AppendSnapshotStream(stream,source,data.size());
    session.BeginTrial(other,{{"trial_id","interleaved"}});session.AppendSample(other,0.,{1.});
    session.EndObservation(other,{{"complete",true},{"valid",true},{"reason","fixture"}});
    session.EndObservation(stream,{{"complete",true},{"valid",true},{"reason","raw_context_stored"}});
    session.EndRun({{"execution","completed"}});if(session.Status().invalid)throw TraceError("snapshot_fixture_write");
    const auto read=[&](const std::string& bytes,const QJsonObject& expected,std::uint64_t maximum) {
        std::istringstream input(bytes,std::ios::binary);SnapshotObjectInput buffer(input,position,stream,trial,expected,maximum);
        std::istream raw(&buffer);const std::string result((std::istreambuf_iterator<char>(raw)),std::istreambuf_iterator<char>());
        buffer.CheckComplete();if(!buffer.Closed() || result!=data)throw std::runtime_error("snapshot_object_bytes_changed");
    };
    read(wire.str(),identity,data.size());
    const auto reject=[&](const std::string& bytes,const QJsonObject& expected,std::uint64_t maximum) {
        bool rejected=false;try {read(bytes,expected,maximum);}catch(const TraceError&){rejected=true;}
        if(!rejected)throw TraceError("invalid_snapshot_object_accepted");
    };
    reject(wire.str(),{{"content_id","changed"}},data.size());reject(wire.str(),identity,data.size()-1);
    std::istringstream framesInput(wire.str(),std::ios::binary);ChunkTraceReader reader(framesInput);
    std::vector<Frame> frames;Frame frame;std::uint64_t closure=0;
    for(;;) {
        const auto before=framesInput.tellg();if(!reader.Next(frame))break;
        if(frame.type==RecordType::Observation && frame.stream==stream)closure=std::uint64_t(std::streamoff(before));
        frames.push_back(frame);
    }
    if(!closure)throw TraceError("snapshot_fixture_missing_closure");
    reject(wire.str().substr(0,std::size_t(closure)),identity,data.size());
    for(int mutation=0;mutation<5;++mutation) {
        auto damaged=frames;std::size_t first=damaged.size(),last=damaged.size();
        for(std::size_t i=0;i<damaged.size();++i)if(damaged[i].type==RecordType::Snapshot && damaged[i].stream==stream) {
            if(first==damaged.size())first=i;last=i;
        }
        if(first==damaged.size() || first==last)throw TraceError("snapshot_fixture_not_tiled");
        if(mutation==0)damaged[first].payload[0]=1;
        else if(mutation==1)damaged[first+1].payload[8]=char(static_cast<unsigned char>(damaged[first+1].payload[8])^1);
        else if(mutation==2)damaged.erase(damaged.begin()+last);
        else if(mutation==3)damaged.insert(damaged.begin()+first+1,damaged[first]);
        else ++damaged[first].revision;
        std::ostringstream changed(std::ios::binary);ChunkTraceWriter writer(changed);
        for(const auto& item:damaged)writer.Append(item);writer.Finish();
        reject(changed.str(),identity,data.size());
    }
}
static void DiskObjectMetadata(const QString& directory) {
    DiskRecordMap index(directory,128);const QString unicode=QString::fromUtf8("objects/\xCE\xBB");
    const QByteArray binary("a\0b",3);index.Put(unicode,binary);index.Put(unicode,binary);
    if(index.Count()!=1 || index.Get(unicode)!=binary)throw TraceError("disk_object_metadata_identity");
    bool rejected=false;try {index.Put(unicode,"changed");}catch(const TraceError&){rejected=true;}
    if(!rejected || index.Get(unicode)!=binary)throw TraceError("disk_object_metadata_conflict_accepted");
    for(int i=0;i<512;++i)index.Put("objects/"+QString::number(i),QByteArray::number(i));
    std::uint64_t visited=0;
    index.ForEach([&](const QString& name,const QByteArray& value){
        if(index.Get(name)!=value)throw TraceError("disk_object_metadata_iteration_changed");++visited;
    });
    if(visited!=513 || index.Count()!=513)throw TraceError("disk_object_metadata_iteration_count");
    rejected=false;try {index.Put("too-large",QByteArray(129,'x'));}catch(const TraceError&){rejected=true;}
    if(!rejected || index.Contains("too-large"))throw TraceError("disk_object_metadata_budget_admission");
    rejected=false;try {index.ForEach([&](const QString&,const QByteArray&){index.Put("forbidden","value");});}
    catch(const TraceError&){rejected=true;}
    if(!rejected || index.Contains("forbidden"))throw TraceError("disk_object_metadata_iteration_mutation");
    index.Put("after-aborted-iteration","value");
    if(index.Count()!=514)throw TraceError("disk_object_metadata_iteration_guard_not_released");
    rejected=false;try {index.Get("missing");}catch(const TraceError&){rejected=true;}
    if(!rejected)throw TraceError("disk_object_metadata_missing_accepted");
}
static void StreamedArtifactCopy(const QString& directory) {
    std::string data(3*MaximumChunkBytes+17,'\0');
    for(std::size_t i=0;i<data.size();++i)data[i]=char(i%251);
    const auto sha=QString::fromLatin1(QCryptographicHash::hash(
        QByteArray::fromRawData(data.data(),int(data.size())),QCryptographicHash::Sha256).toHex());
    const auto path=QDir(directory).filePath("streamed-members.nmrec");
    {
        FileRecording file(path,{{"synthetic_artifact_fixture",true}});std::istringstream input(data);
        file.Session().AppendArtifact("recording-objects/fixture",input,data.size(),sha);
        file.Close({{"execution","completed"}});
    }
    ArtifactContainer container(path,directory);
    {
        std::ifstream original(std::filesystem::u8path(path.toUtf8().constData()),std::ios::binary);
        ChunkTraceReader reader(original);Frame first;if(!reader.Next(first))throw TraceError("frame_pin_fixture_empty");
        container.VerifyFrame(first);
        first.payload=QJsonDocument(QJsonObject{{"different_source",true}}).toJson(QJsonDocument::Compact);
        std::ostringstream wire(std::ios::binary);ChunkTraceWriter writer(wire);writer.Append(first);writer.Finish();
        std::istringstream replacement(wire.str(),std::ios::binary);ChunkTraceReader signedReader(replacement);Frame changed;
        if(!signedReader.Next(changed))throw TraceError("frame_pin_signed_replacement_missing");
        bool rejected=false;try {container.VerifyFrame(changed);}catch(const TraceError&){rejected=true;}
        if(!rejected)throw TraceError("resigned_frame_accepted_under_original_source");
    }
    struct HashBuffer:std::streambuf {
        QCryptographicHash hash{QCryptographicHash::Sha256};std::uint64_t bytes=0;
        std::streamsize xsputn(const char* source,std::streamsize count) override {
            if(count<0 || count>MaximumChunkBytes)throw TraceError("unbounded_member_copy");
            hash.addData(source,int(count));bytes+=std::uint64_t(count);return count;
        }
    } buffer;
    std::ostream output(&buffer);container.CopyMember("recording-objects/fixture",data.size(),sha,output,data.size());
    if(buffer.bytes!=data.size() || buffer.hash.result().toHex()!=sha.toLatin1())throw TraceError("streamed_member_copy_changed");
    struct RefuseBuffer:std::streambuf {std::streamsize xsputn(const char*,std::streamsize) override{return 0;}} refused;
    std::ostream failure(&refused);bool rejected=false;
    try {container.CopyMember("recording-objects/fixture",data.size(),sha,failure,data.size());}
    catch(const TraceError&){rejected=true;}
    if(!rejected)throw TraceError("member_copy_ignored_destination_failure");
    HashBuffer untouched;std::ostream limited(&untouched);rejected=false;
    try {container.CopyMember("recording-objects/fixture",data.size(),sha,limited,data.size()-1);}
    catch(const TraceError&){rejected=true;}
    if(!rejected || untouched.bytes)throw TraceError("member_copy_ignored_admission_budget");
    if(container.ReadMember("recording-objects/fixture",data.size(),sha,data.size())!=
        QByteArray::fromRawData(data.data(),int(data.size())))throw TraceError("legacy_member_read_changed");
}
int main(int argc,char** argv) try {
    if(argc==4) {
        QFile input(QString::fromUtf8(argv[2]));if(!input.open(QIODevice::ReadOnly))throw TraceError("input");
        ModelObjectStore store(QFileInfo(input).absolutePath());
        auto value=Parse(input.readAll());
        if(std::string(argv[1])=="decode")value=store.Decode(value,Parse,QFileInfo(QString::fromUtf8(argv[3])).absolutePath());
        else if(std::string(argv[1])=="encode") {ModelObjectStore output(QFileInfo(QString::fromUtf8(argv[3])).absolutePath());value=output.Encode(value);}
        else throw TraceError("mode");
        QFile output(QString::fromUtf8(argv[3]));if(!output.open(QIODevice::WriteOnly|QIODevice::NewOnly))throw TraceError("output");
        const auto raw=QJsonDocument(value).toJson(QJsonDocument::Compact);if(output.write(raw)!=raw.size() || !output.flush())throw TraceError("write");return 0;
    }
    QTemporaryDir directory;SnapshotObjects(directory.path());DiskObjectMetadata(directory.path());StreamedArtifactCopy(directory.path());ModelObjectStore store(directory.path());
    const QJsonObject object{{"sha256","fixture_not_native_proof"},{"before",QJsonObject{{"identity",QString(9000,QChar(0x03b1))}}},
        {"after",QJsonObject{{"identity",QString(9000,QChar(0x03b1))}}},{"graph",QJsonArray{1.,-0.,QString::fromUtf8("модель 😀")}}};
    const auto envelope=store.Encode(object);if(store.Decode(envelope,Parse)!=object)throw TraceError("roundtrip");
    const auto objects=QDir(directory.filePath("model-objects")).entryList(QDir::Files);
    if(objects.size()!=2)throw TraceError("deduplication");
    // Existing exact content may have been compressed by a different producer.
    // Reuse its representation and bind the actual stored bytes, not a newly
    // generated compressor output which need not be byte-identical.
    QFile alternate(directory.filePath("model-objects/"+objects.front()));
    if(!alternate.open(QIODevice::ReadWrite))throw TraceError("alternate_open");
    const auto original=alternate.readAll();const auto different=qCompress(qUncompress(original),9);
    if(original==different || !alternate.resize(0) || !alternate.seek(0) ||
       alternate.write(different)!=different.size())throw TraceError("alternate_compression");
    alternate.close();
    const auto reused=store.Encode(object);
    if(store.Decode(reused,Parse)!=object)throw TraceError("alternate_representation_roundtrip");
    if(!alternate.open(QIODevice::ReadOnly) || alternate.readAll()!=different)throw TraceError("existing_object_rewritten");
    alternate.close();
    auto tampered=envelope;tampered["payload_sha256"]="bad";
    bool rejected=false;try{store.Decode(tampered,Parse);}catch(const TraceError&){rejected=true;}
    if(!rejected)throw TraceError("metadata_tampering_accepted");
    QFile corrupted(directory.filePath("model-objects/"+objects.front()));if(!corrupted.open(QIODevice::ReadWrite))throw TraceError("open");
    corrupted.write("broken");corrupted.close();rejected=false;
    try{store.Decode(reused,Parse);}catch(const TraceError&){rejected=true;}
    if(!rejected)throw TraceError("corruption_accepted");
    std::cout<<"model_object_store_contract_ok\n";return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
