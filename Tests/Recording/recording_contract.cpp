#include "../../Core/Utilities/Recording/ChunkTrace.h"
#include "../../Core/Utilities/Recording/RecordingSession.h"
#include "../../Core/Utilities/Recording/FileRecording.h"
#include "../../Core/Utilities/Recording/AddressedDiagnostics.h"
#include <QTemporaryDir>
#include <QJsonDocument>
#include <fstream>
#include <iostream>
#include <sstream>
#include <cstring>
#if defined(__linux__)
#include <sys/resource.h>
#endif
using namespace RDK::Recording;
void Check(bool value){if(!value)throw std::runtime_error("contract_failed");}
void ReadSemantics(std::istream& input,const QString& directory) {
    ValidatedTraceReader reader(input,directory);Frame frame;
    while(reader.Next(frame)){}
    Check(reader.Complete() && reader.Error().empty());
}
int main(int argc,char** argv) try {
    if(argc==2 && std::string(argv[1])=="diagnostics") {
        const auto schema=[] {TraceSchema s;s.channels.append(QJsonObject{{"name","required"},{"units","raw"},{"source","native"}});return s;};
        const auto scalar=[](QString path) {
            DiagnosticNumericSource s;s.path=path;s.shape=[] {return std::optional<std::vector<std::uint64_t>>(std::vector<std::uint64_t>{});};
            s.real=[](std::size_t){return -0.;};return s;
        };
        const auto close=[](RecordingSession& s,std::uint64_t id) {s.EndObservation(id,{{"complete",true},{"valid",true},{"reason","physical_window_closed"}});};
        {
            std::ostringstream data(std::ios::binary);RecordingPolicy p;p.diagnosticComponents={"$.node"};p.diagnosticBytes=40;p.diagnosticModelSeconds=10.;
            RecordingSession s(data,nullptr,{},p);const auto required=s.RegisterStream(schema());s.BeginTrial(required,{});
            int calls=0;auto real=scalar("$.node:real");real.real=[&](std::size_t){++calls;return -0.;};
            DiagnosticNumericSource integer;integer.path="$.node:matrix";integer.type=ValueType::Int32;
            integer.shape=[] {return std::optional<std::vector<std::uint64_t>>(std::vector<std::uint64_t>{2,2});};
            integer.integer=[&](std::size_t i){++calls;return i%2?std::numeric_limits<std::int32_t>::max():std::numeric_limits<std::int32_t>::min();};
            AddressedDiagnostics d(s,p,[&]{return std::vector<DiagnosticNumericSource>{real,integer};});d.Begin({},{});
            for(int i=0;i<4;++i){s.AppendSample(required,i,{double(i)});d.Sample(i);}
            const auto status=d.Status();Check(status["stopped"]==QJsonValue(true) && status["reason"]==QJsonValue("diagnostic_byte_budget_exhausted"));
            Check(status["value_and_timestamp_bytes"]==QJsonValue(40) && status["samples"]==QJsonValue(2) && calls==5);
            close(s,required);s.EndRun({});Check(!s.Status().invalid && s.Status().samples==6);
            std::istringstream input(data.str(),std::ios::binary);ReadSemantics(input,{});
        }
        {
            std::ostringstream data(std::ios::binary);RecordingPolicy p;p.diagnosticComponents={"$.node"};p.diagnosticBytes=100000;p.diagnosticModelSeconds=.015;
            RecordingSession s(data,nullptr,{},p);const auto required=s.RegisterStream(schema());auto value=scalar("$.node:clock");
            AddressedDiagnostics d(s,p,[&]{return std::vector<DiagnosticNumericSource>{value};});
            for(int reset=0;reset<2;++reset) {
                s.BeginTrial(required,{{"reset",reset}});d.Begin({{"reset",reset}},{});
                for(double t:{0.,.01}){s.AppendSample(required,t,{t});d.Sample(t);}
                d.End(true,true,"physical_window_closed");close(s,required);
            }
            const auto status=d.Status();Check(status["reason"]==QJsonValue("diagnostic_model_time_budget_exhausted") && status["samples"]==QJsonValue(3));
            s.EndRun({});Check(!s.Status().invalid && s.Status().samples==7);
            std::istringstream input(data.str(),std::ios::binary);ReadSemantics(input,{});
        }
        {
            std::ostringstream data(std::ios::binary);RecordingPolicy p;p.diagnosticComponents={"$.node"};p.diagnosticBytes=8*MaximumChunkBytes;p.diagnosticModelSeconds=100.;
            RecordingSession s(data,nullptr,{},p);const auto required=s.RegisterStream(schema());s.BeginTrial(required,{});
            std::uint64_t elements=17;auto value=scalar("$.node:shape");
            value.shape=[&] {return std::optional<std::vector<std::uint64_t>>(std::vector<std::uint64_t>{1,elements});};
            AddressedDiagnostics d(s,p,[&]{return std::vector<DiagnosticNumericSource>{value};});d.Begin({},{});
            s.AppendSample(required,0.,{0.});d.Sample(0.);elements=262145;
            s.AppendSample(required,1.,{1.});d.Sample(1.);d.End(true,true,"physical_window_closed");close(s,required);s.EndRun({});
            Check(!s.Status().invalid && d.Status()["samples"]==QJsonValue(2));
            std::istringstream input(data.str(),std::ios::binary);ReadSemantics(input,{});
        }
        {
            std::ostringstream data(std::ios::binary);RecordingPolicy p;p.diagnosticComponents={"$.node"};p.diagnosticBytes=100000;p.diagnosticModelSeconds=100.;
            RecordingSession s(data,nullptr,{},p);const auto required=s.RegisterStream(schema());s.BeginTrial(required,{});
            std::vector<DiagnosticNumericSource> values;
            for(int i=0;i<256;++i)values.push_back(scalar("$.node:value"+QString::number(i)));
            AddressedDiagnostics d(s,p,[&]{return values;});d.Begin({},{});
            s.AppendSample(required,0.,{0.});d.Sample(0.);s.AppendSample(required,1.,{1.});
            Check(d.Status()["reason"]==QJsonValue("diagnostic_schema_budget_exhausted"));
            // Optional exhaustion leaves room for subsequent mandatory schemas.
            for(int i=0;i<32;++i) {
                auto next=schema();next.channels[0]=QJsonObject{{"name",QString::number(i)},{"units","raw"},{"source","mandatory_shape_revision"}};
                const auto id=s.RegisterStream(next);Check(id!=0);s.BeginTrial(id,{});s.AppendSample(id,1.,{1.});close(s,id);
            }
            close(s,required);s.EndRun({});Check(!s.Status().invalid);
            std::istringstream input(data.str(),std::ios::binary);ReadSemantics(input,{});
        }
        {
            std::ostringstream data(std::ios::binary);RecordingPolicy p;p.diagnosticComponents={"$.node"};p.diagnosticBytes=10000;p.diagnosticModelSeconds=100.;
            RecordingSession s(data,nullptr,{},p);const auto required=s.RegisterStream(schema());s.BeginTrial(required,{});
            bool missing=false;auto value=scalar("$.node:missing");
            value.shape=[&]()->std::optional<std::vector<std::uint64_t>>{if(missing)throw std::runtime_error("gone");return std::vector<std::uint64_t>{};};
            AddressedDiagnostics d(s,p,[&]{return std::vector<DiagnosticNumericSource>{value};});d.Begin({},{});
            s.AppendSample(required,0.,{0.});d.Sample(0.);missing=true;s.AppendSample(required,1.,{1.});d.Sample(1.);
            Check(d.Status()["reason"]==QJsonValue("diagnostic_source_read_failed"));
            close(s,required);s.EndRun({});Check(!s.Status().invalid);
            std::istringstream input(data.str(),std::ios::binary);ReadSemantics(input,{});
        }
        std::cout<<"addressed diagnostics contracts passed\n";return 0;
    }
#if defined(__linux__)
    if(argc==4 && std::string(argv[1])=="memory") {
        const std::string option=argv[2];Check(option=="1" || option=="4" || option=="256");
        const unsigned streams=unsigned(std::stoul(option));
        const auto rss=[](const char* key) {
            QFile status("/proc/self/status");Check(status.open(QIODevice::ReadOnly));
            for(const auto& line:status.readAll().split('\n'))if(line.startsWith(key)) {
                const auto fields=line.simplified().split(' ');Check(fields.size()==3 && fields[2]=="kB");
                bool ok=false;const auto value=fields[1].toULongLong(&ok);Check(ok);return value*1024;
            }
            throw std::runtime_error("rss_counter_missing");
        };
        rusage initial{},finished{};Check(getrusage(RUSAGE_SELF,&initial)==0);
        const std::uint64_t baseline=rss("VmRSS:"),preexistingPeak=rss("VmHWM:");
        FileRecording file(QString::fromUtf8(argv[3]),{{"synthetic_memory_fixture",true}});
        auto& session=file.Session();std::vector<std::uint64_t> ids;
        // Two exactly full wire tiles keep the four stream buffers resident;
        // a tiny final tile would release/replace them and miss the peak case.
        const bool wide=streams<=4;const std::size_t elements=wide?2*131067:17;
        for(unsigned n=0;n<streams;++n) {
            TraceSchema schema;
            schema.dimensions=wide?std::vector<std::uint64_t>{2,131067}:std::vector<std::uint64_t>{1,17};
            schema.channels.append(QJsonObject{{"name","matrix"},{"units","raw"},{"source",QString::number(n)}});
            const auto id=session.RegisterStream(schema);
            if(!id)throw std::runtime_error(session.Status().reason);
            ids.push_back(id);
            session.BeginTrial(id,{{"trial_id",QString::number(n)}});
        }
        const unsigned rows=wide?1:128;
        for(unsigned row=0;row<rows;++row)for(auto id:ids) {
            session.AppendDoubleSource(id,double(row)/20000.,elements,[&](std::size_t i) {
                auto bits=std::uint64_t(i)+id*0x9e3779b97f4a7c15ULL+row;
                bits=(bits^(bits>>30))*0xbf58476d1ce4e5b9ULL;bits=(bits^(bits>>27))*0x94d049bb133111ebULL;
                return double((bits^(bits>>31))>>11)*0x1.0p-53;
            });Check(!session.Status().invalid);
        }
        for(auto id:ids)session.EndObservation(id,{{"complete",false},{"valid",false},{"reason","synthetic_memory_fixture"}});
        file.Close({{"execution","completed"}});Check(session.Status().closed && !session.Status().invalid);
        Check(getrusage(RUSAGE_SELF,&finished)==0);
        const std::uint64_t peak=rss("VmHWM:"),delta=peak>baseline?peak-baseline:0;
        std::cout<<QJsonDocument(QJsonObject{{"kind","nmrec_writer_memory_measurement"},{"schema_version",1},
            {"streams",int(streams)},{"wide_matrix",wide},{"samples",double(session.Status().samples)},
            {"baseline_rss_bytes",double(baseline)},{"preexisting_peak_rss_bytes",double(preexistingPeak)},
            {"inherited_exec_rusage_peak_bytes",double(std::uint64_t(initial.ru_maxrss)*1024)},
            {"final_exec_rusage_peak_bytes",double(std::uint64_t(finished.ru_maxrss)*1024)},
            {"peak_source","proc_self_status_VmHWM_current_exec_image"},
            {"peak_rss_bytes",double(peak)},{"peak_rss_delta_bytes",double(delta)},
            {"includes_codec_allocator_and_readback",true},{"synthetic_fixture",true},
            {"scientific_verdict",QJsonValue(QJsonValue::Null)}}).toJson(QJsonDocument::Compact).constData()<<'\n';
        return 0;
    }
#endif
    if((argc==2 || argc==3) && std::string(argv[1])=="revisions") {
        QTemporaryDir directory;Check(directory.isValid());std::ostringstream bytes(std::ios::binary);
        RecordingSession session(bytes,nullptr,{{"synthetic_codec_fixture",true}},{},directory.path());
        TraceSchema schema;schema.channels.append(QJsonObject{{"name","fixture"},{"units","raw"},{"source","codec_fixture"}});
        const auto stream=session.RegisterStream(schema);
        for(const auto sha:{QString(64,'a'),QString(64,'b'),QString(64,'a')}) {
            session.BeginTrialWithRevision(stream,{},sha);session.AppendSample(stream,-0.,{-0.});
            session.EndObservation(stream,{{"complete",false},{"valid",false},{"reason","codec_fixture"}});
        }
        session.EndRun({});Check(!session.Status().invalid);
        std::istringstream input(bytes.str(),std::ios::binary);ValidatedTraceReader reader(input,directory.path());Frame frame;
        std::vector<std::uint64_t> revisions;while(reader.Next(frame))if(frame.type==RecordType::Trial)revisions.push_back(frame.revision);
        Check(reader.Complete() && revisions==std::vector<std::uint64_t>({1,2,1}));
        if(argc==3){std::ofstream file(std::filesystem::u8path(argv[2]),std::ios::binary);file<<bytes.str();Check(bool(file));}
        std::istringstream original(bytes.str(),std::ios::binary);ChunkTraceReader raw(original);std::vector<Frame> frames;
        while(raw.Next(frame))frames.push_back(frame);
        // Change the full SHA on the final reused revision, then reseal the
        // entire physical stream. The revision dictionary must detect it.
        for(auto& part:frames)if(part.type==RecordType::Trial && part.trial==3)part.payload.replace(QByteArray(64,'a'),QByteArray(64,'c'));
        std::ostringstream corrupt(std::ios::binary);ChunkTraceWriter writer(corrupt);for(const auto& part:frames)writer.Append(part);writer.Finish();
        bool rejected=false;try{std::istringstream bad(corrupt.str(),std::ios::binary);ReadSemantics(bad,directory.path());}catch(const TraceError&){rejected=true;}
        Check(rejected);std::cout<<"full model revisions remain bound to stable disk ordinals\n";return 0;
    }
    if(argc==2 && std::string(argv[1])=="interleaved") {
        std::ostringstream bytes(std::ios::binary);RecordingSession session(bytes,nullptr,{});
        TraceSchema schema;schema.channels.append(QJsonObject{{"name","fixture"},{"units","raw"},{"source","codec_fixture"}});
        const auto first=session.RegisterStream(schema);schema.dimensions={17};const auto second=session.RegisterStream(schema);
        schema.dimensions.clear();schema.type=ValueType::Int32;const auto third=session.RegisterStream(schema);
        for(auto id:{first,second,third})session.BeginTrial(id,{});
        for(int i=0;i<10000;++i) {
            session.AppendSample(first,i/20000.,{double(i)});
            session.AppendDoubleSource(second,i/20000.,17,[&](std::size_t n){return i+double(n);});
            session.AppendIntSource(third,i/20000.,1,[](std::size_t){return std::int32_t(7);});
        }
        for(auto id:{first,second,third})session.EndObservation(id,{{"complete",true},{"valid",true},{"reason","fixture"}});
        session.EndRun({});Check(!session.Status().invalid);
        std::istringstream input(bytes.str(),std::ios::binary);ValidatedTraceReader reader(input);Frame frame;std::size_t samples=0;
        while(reader.Next(frame))if(frame.type==RecordType::Sample)++samples;
        Check(reader.Complete() && samples<20 && session.Status().samples==30000);
        std::cout<<"30000 interleaved samples in "<<samples<<" bounded sample chunks\n";return 0;
    }
    if(argc==3 && std::string(argv[1])=="read-semantic") {
        QTemporaryDir directory;Check(directory.isValid());
        std::ifstream input(std::filesystem::u8path(argv[2]),std::ios::binary);ReadSemantics(input,directory.path());
        std::cout<<"semantic container verified\n";return 0;
    }
    if(argc==2 && std::string(argv[1])=="semantics") {
        QTemporaryDir directory;Check(directory.isValid());RecordingPolicy policy;policy.chunkBytes=4096;
        std::ostringstream bytes(std::ios::binary);RecordingSession session(bytes,nullptr,{},policy);
        TraceSchema schema;schema.channels.append(QJsonObject{{"name","matrix"},{"units","raw"},{"source","fixture"}});
        schema.dimensions={17,100};const auto stream=session.RegisterStream(schema);session.BeginTrial(stream,{});
        for(int i=0;i<2;++i)session.AppendDoubleSource(stream,i/2000.,1700,[](std::size_t n){return double(n);});
        session.AppendSnapshot(stream,QByteArray(6000,'x'));session.AppendEventAt(stream,-0.,{{"kind","fixture"}});
        session.EndObservation(stream,{{"complete",true},{"valid",true},{"reason","fixture"}});
        session.BeginTrial(stream,{{"unprepared",true}});
        session.EndObservation(stream,{{"complete",false},{"valid",false},{"reason","cancelled"}});session.EndRun({});
        Check(!session.Status().invalid);
        std::istringstream closureInput(bytes.str(),std::ios::binary);ChunkTraceReader closureFrames(closureInput);Frame closureFrame;
        std::size_t closedOffset=0;
        while(closureFrames.Next(closureFrame))if(closureFrame.type==RecordType::Observation && !closedOffset)closedOffset=std::size_t(closureInput.tellg());
        Check(closedOffset>8);
        // Prefix ends after a genuinely closed observation, but before the
        // run terminal. That observation can be inspected without claiming a
        // complete run. An interrupted frame is never returned to the caller.
        for(const auto cut:{std::size_t(0),std::size_t(8),closedOffset,bytes.str().size()-1}) {
            std::istringstream prefix(bytes.str().substr(0,cut),std::ios::binary);
            ValidatedTraceReader salvage(prefix,directory.path(),true);Frame part;std::size_t observed=0;
            while(salvage.Next(part))if(part.type==RecordType::Observation)++observed;
            Check(salvage.Diagnostic() && !salvage.Complete() && !salvage.Error().empty());
            if(cut==closedOffset)Check(observed==1);
        }
        std::istringstream original(bytes.str(),std::ios::binary);ReadSemantics(original,directory.path());
        std::istringstream framesInput(bytes.str(),std::ios::binary);ChunkTraceReader reader(framesInput);std::vector<Frame> frames;Frame frame;
        while(reader.Next(frame))frames.push_back(frame);
        const auto find=[&](RecordType type){for(std::size_t i=0;i<frames.size();++i)if(frames[i].type==type)return i;throw std::runtime_error("missing_fixture_frame");};
        const auto sample=find(RecordType::Sample),snapshot=find(RecordType::Snapshot),event=find(RecordType::Event),observation=find(RecordType::Observation);
        const auto reject=[&](std::vector<Frame> damaged) {
            // Recompute every frame checksum and the physical footer. A
            // successful physical reader cannot hide semantic corruption.
            std::ostringstream out(std::ios::binary);ChunkTraceWriter writer(out);for(auto& part:damaged)writer.Append(part);writer.Finish();
            std::istringstream input(out.str(),std::ios::binary);bool rejected=false;
            try{ReadSemantics(input,directory.path());}catch(const TraceError&){rejected=true;}Check(rejected);
        };
        for(int mutation=0;mutation<16;++mutation) {
            auto damaged=frames;
            switch(mutation) {
            case 0:damaged.erase(damaged.begin()+sample);break;
            case 1:damaged.insert(damaged.begin()+sample,damaged[sample]);break;
            case 2:damaged[sample].payload[4]=1;break; // wrong row ordinal
            case 3:damaged[sample].payload[20]=1;break; // missing first elements
            case 4:damaged[sample+1].payload[12]=1;break; // different timestamp bits in one row
            case 5:damaged[sample].payload[28]=1;break; // wrong total
            case 6:damaged[sample].revision=1;break;
            case 7:damaged[snapshot+1].payload[0]=0;break;
            case 8:damaged[snapshot+1].payload[8]=0;break;
            case 9:damaged[observation].payload.replace("\"sample_count\":2","\"sample_count\":3");break;
            case 10:damaged[1].payload.replace("float64","uint128");break;
            case 11:damaged[0].payload.insert(1,"\"identity\":{},");break;
            case 12:damaged[event].payload.replace("0000000000000080","000000000000f03f");break;
            case 13:damaged.back().payload.replace("\"observations\":2","\"observations\":1");break;
            case 14:damaged[2].trial=2;break;
            case 15:damaged[event].type=RecordType::Schema;break;
            }
            reject(std::move(damaged));
        }
        std::cout<<"strict semantic reader and 16 rehashed corruptions passed\n";return 0;
    }
    if((argc==2 || argc==3) && std::string(argv[1])=="artifacts") {
        QTemporaryDir directory;Check(directory.isValid());
        const auto path=argc==3?QString::fromUtf8(argv[2]):directory.filePath("members.nmrec");
        RecordingPolicy policy;policy.chunkBytes=4096;
        FileRecording file(path,{{"synthetic_codec_fixture",true}},policy);auto& session=file.Session();
        const auto append=[&](const QString& name,const std::string& raw,const QString& status="stored") {
            std::istringstream input(raw,std::ios::binary);
            const auto sha=QString::fromLatin1(QCryptographicHash::hash(QByteArray(raw.data(),int(raw.size())),QCryptographicHash::Sha256).toHex());
            session.AppendArtifact(name,input,raw.size(),sha,status);Check(!session.Status().invalid);
        };
        Check(QString::fromUtf8("каталог/packet.json").toUtf8()==QByteArray::fromHex("d0bad0b0d182d0b0d0bbd0bed0b32f7061636b65742e6a736f6e"));
        append(QString::fromUtf8("каталог/packet.json"),"{\"exact\":1.00}\r\n","censored");append("empty",{});
        std::string large;for(int i=0;i<1200000;++i)large.push_back(char(i%256));append("large",large);
        for(int i=0;i<2000;++i)append("tiny/"+QString::number(i),{});
        file.Close({{"execution","completed"}});Check(session.Status().artifacts==2003);
        if(argc==2)Check(QDir(directory.path()).entryList(QDir::Files|QDir::Hidden).size()==2);
        std::ifstream input(std::filesystem::u8path(path.toUtf8().constData()),std::ios::binary);
        ChunkTraceReader reader(input);ArtifactMemberReader members(directory.path());Frame frame;std::uint64_t total=0;
        while(reader.Next(frame))if(members.Feed(frame))total+=members.data.size();
        members.CheckComplete();Check(reader.Complete() && members.Count()==2003 && total==large.size()+16);
        {
            FileRecording duplicate(directory.filePath("duplicate.nmrec"),{});std::istringstream one(""),two("");
            const auto sha=QString::fromLatin1(QCryptographicHash::hash({},QCryptographicHash::Sha256).toHex());
            duplicate.Session().AppendArtifact("same",one,0,sha);Check(!duplicate.Session().Status().invalid);
            duplicate.Session().AppendArtifact("same",two,0,sha);Check(duplicate.Session().Status().invalid);
            duplicate.Session().EndRun({});Check(!duplicate.Session().Status().closed);
        }
        std::cout<<"artifact member contract passed\n";return 0;
    }
    if(argc==3 && std::string(argv[1])=="read-artifacts") {
        QTemporaryDir directory;Check(directory.isValid());
        std::ifstream input(std::filesystem::u8path(argv[2]),std::ios::binary);
        ChunkTraceReader reader(input);ArtifactMemberReader members(directory.path());Frame frame;
        while(reader.Next(frame))members.Feed(frame);
        members.CheckComplete();Check(reader.Complete() && members.Count()>0);
        std::cout<<members.Count()<<" verified members\n";return 0;
    }
    if(argc==2 && std::string(argv[1])=="files") {
        QTemporaryDir directory;Check(directory.isValid());const auto path=directory.filePath(QString::fromUtf8("наблюдение.nmrec"));
        FileRecording file(path,{{"run_id","unicode"}});TraceSchema schema;
        schema.channels.append(QJsonObject{{"name","soma"},{"units","raw"},{"source","native"}});
        auto& session=file.Session();const auto stream=session.RegisterStream(schema);
        session.BeginTrial(stream,{{"trial_id","one"}});
        session.AppendDoubleSource(stream,0.,1,[](std::size_t){return -0.;});
        std::istringstream blob("snapshot");session.AppendSnapshotStream(stream,blob,8);
        session.AppendSnapshot(stream,{});
        session.EndObservation(stream,{{"complete",false},{"valid",false},{"reason","cancelled"}});
        file.Close({{"execution","cancelled"}});
        bool rejected=false;try{FileRecording duplicate(path,{});}catch(const TraceError&){rejected=true;}
        Check(rejected);QFile input(path);Check(input.open(QIODevice::ReadOnly));Check(input.read(8)==QByteArray("NMRREC01"));
        std::cout<<"exclusive Unicode recording passed\n";return 0;
    }
    if(argc==2 && std::string(argv[1])=="faults") {
        std::ostringstream stream(std::ios::binary);ChunkTraceWriter writer(stream);Frame frame;frame.payload="sample";
        writer.Append(frame);writer.Finish();const auto original=stream.str();
        for(std::size_t i=0;i<original.size();++i) {
            auto damaged=original;damaged[i]^=1;std::istringstream input(damaged,std::ios::binary);
            bool rejected=false;try{ChunkTraceReader reader(input);while(reader.Next(frame)){};}catch(const TraceError&){rejected=true;}
            Check(rejected);
        }
        std::ostringstream broken;ChunkTraceWriter failed(broken);broken.setstate(std::ios::badbit);
        bool rejected=false;try{failed.Append(frame);}catch(const TraceError&){rejected=true;}
        Check(rejected && failed.Failed());rejected=false;
        try{failed.Finish();}catch(const TraceError&){rejected=true;}Check(rejected);
        std::cout<<"corruption and poisoned writer passed\n";return 0;
    }
    if(argc==3 && std::string(argv[1])=="matrix") {
        std::ofstream output(argv[2],std::ios::binary);RecordingSession session(output,nullptr,{{"synthetic_codec_fixture",true}});
        TraceSchema schema;schema.channels.append(QJsonObject{{"name","matrix"},{"units","raw"},{"source","fixture"}});
        schema.type=ValueType::Int32;schema.dimensions={1024,1024};const auto stream=session.RegisterStream(schema);Check(stream!=0);
        session.BeginTrial(stream,{{"trial_id","wide"}});
        session.AppendEventAt(stream,-0.,{{"kind","signed_zero_fixture"}});
        std::uint64_t payload=0x7ff8000000000035ULL;double special;std::memcpy(&special,&payload,8);
        session.AppendEventAt(stream,special,{{"kind","nan_payload_fixture"}});
        session.AppendIntSource(stream,-0.,1024*1024,[](std::size_t n){return std::int32_t(n)-524288;});
        session.EndObservation(stream,{{"complete",false},{"valid",false},{"reason","fixture"}});session.EndRun({{"execution","completed"}});
        Check(session.Status().closed && !session.Status().invalid && session.Status().samples==1);return 0;
    }
    if(argc==3 && std::string(argv[1])=="session") {
        std::ofstream output(argv[2],std::ios::binary);
        RecordingSession session(output,nullptr,{{"run_id","contract"}});
        TraceSchema schema;
        for(int i=0;i<17;++i)schema.channels.append(QJsonObject{{"name",QString::number(i)},{"units","model_units_SI_unverified"},{"source","native_after_children"}});
        const auto stream=session.RegisterStream(schema);Check(stream!=0);
        session.BeginTrial(stream,{{"trial_id","first"}});
        for(int i=0;i<20000;++i)session.AppendSample(stream,double(i)/20000.,std::vector<double>(17,double(i)));
        session.EndObservation(stream,{{"complete",true},{"valid",true},{"reason","window_closed"}});
        session.BeginTrial(stream,{{"trial_id","reset"}},1);
        session.AppendSample(stream,-0.,std::vector<double>(17,-0.));
        session.EndObservation(stream,{{"complete",false},{"valid",false},{"reason","cancelled"}});
        session.EndRun({{"execution","cancelled"}});
        Check(session.Status().closed && !session.Status().invalid && session.Status().samples==20001);
        std::cout<<"session contract passed\n";return 0;
    }
    if(argc==3 && std::string(argv[1])=="read") {
        std::ifstream input(argv[2],std::ios::binary);ChunkTraceReader reader(input);Frame frame;
        std::uint64_t count=0;while(reader.Next(frame))++count;
        Check(reader.Complete());std::cout<<count<<'\n';return 0;
    }
    std::ostringstream stream(std::ios::binary),index(std::ios::binary);
    ChunkTraceWriter writer(stream,&index);Frame sample;sample.type=RecordType::Sample;
    sample.stream=2;sample.trial=3;sample.schema=4;sample.revision=5;
    sample.payload=QByteArray("\x00\x80\xff",3);writer.Append(sample);
    sample.payload=QByteArray(MaximumChunkBytes,'x');writer.Append(sample);writer.Finish();
    const auto bytes=stream.str();Check(index.str().size()==48);
    std::istringstream input(bytes,std::ios::binary);ChunkTraceReader reader(input);Frame result;
    Check(reader.Next(result) && result.payload==QByteArray("\x00\x80\xff",3));
    Check(reader.Next(result) && result.payload==sample.payload);
    Check(!reader.Next(result) && reader.Complete());
    for(std::size_t n=0;n<bytes.size();++n) {
        std::istringstream broken(bytes.substr(0,n),std::ios::binary);ChunkTraceReader diagnostic(broken,true);
        while(diagnostic.Next(result)){}Check(!diagnostic.Complete() && !diagnostic.Error().empty());
    }
    if(argc==3 && std::string(argv[1])=="write") {
        std::ofstream output(argv[2],std::ios::binary);output.write(bytes.data(),bytes.size());Check(bool(output));
    }
    std::cout<<"recording contract passed\n";return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
