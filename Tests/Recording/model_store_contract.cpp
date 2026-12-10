#include "../../Core/Utilities/Recording/ModelObjectStore.h"
#include <QTemporaryDir>
#include <iostream>

using namespace RDK::Recording;
static QJsonObject Parse(const QByteArray& raw) {
    QJsonParseError error;const auto value=QJsonDocument::fromJson(raw,&error);
    if(error.error!=QJsonParseError::NoError || !value.isObject())throw TraceError("fixture_json");return value.object();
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
    QTemporaryDir directory;ModelObjectStore store(directory.path());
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
