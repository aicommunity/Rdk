#include "../../../Libraries/Nmsdk-PulseLib/Core/TimeLearner/NativeCalibratedState.h"
#include "../../../Libraries/Nmsdk-PulseLib/Core/TimeLearner/NativeRecognitionRawContext.h"
#include "../../../Libraries/Nmsdk-PulseLib/Core/TimeLearner/ModelIdentity.h"
#include <QJsonDocument>
#include <map>
#include <sstream>
#include <iostream>

using namespace NMSDK::TimeLearner;
static void Check(bool value,const char* why){if(!value)throw std::runtime_error(why);}
template<class Work> static void Reject(Work work) {
    bool rejected=false;try {work();}catch(const std::invalid_argument&){rejected=true;}
    Check(rejected,"compact_matrix_accepted_invalid_content");
}
struct Objects:NativeRecognitionProofStore,NativeRecognitionProofResolver {
    std::map<QString,std::vector<NativeRecognitionTrialSample>> rows;
    std::map<QString,std::string> contexts;
    bool writable=false,changedContext=false;
    QJsonObject Store(const NativeRecognitionTrialObservation& o) override {
        const auto id=NativeRecognitionContentId(o);NativeRecognitionSampleCursor cursor(o);
        auto& values=rows[id];values.clear();while(const auto* sample=cursor.Next())values.push_back(*sample);
        std::ostringstream context;WriteNativeRecognitionRawContext(o,context);contexts[id]=context.str();
        return {{"kind","nmsdk_recorded_recognition_samples"},{"schema_version",2},{"content_id",id}};
    }
    std::shared_ptr<NativeRecognitionRecording> Bind(const QJsonObject& reference,
        const NativeRecognitionTrialRequest&,const QJsonObject&) override {
        const auto found=rows.find(NativeRecognitionReferenceContentId(reference));if(found==rows.end())return {};
        struct Reader:NativeRecognitionSampleReader {
            std::vector<NativeRecognitionTrialSample> rows;std::size_t next=0;
            explicit Reader(std::vector<NativeRecognitionTrialSample> rows):rows(std::move(rows)){}
            bool Next(NativeRecognitionTrialSample& value) override {
                if(next==rows.size())return false;value=rows[next++];return true;
            }
        };
        auto result=std::make_shared<NativeRecognitionRecording>();result->reference=reference;
        result->openSamples=[values=found->second]{return std::make_unique<Reader>(values);};
        if(writable)result->onObservation=[](const NativeRecognitionTrialObservation&){};
        return result;
    }
    void RestoreRawContext(NativeRecognitionTrialObservation& o) override {
        std::istringstream context(contexts.at(NativeRecognitionReferenceContentId(o.request.recording->reference)));
        RestoreNativeRecognitionRawContext(o,context);if(changedContext)o.end+=.1;
    }
};
int main() try {
    // Technical representation fixture; no neural model or certificate.
    NativeCalibrationMatrix matrix;Objects objects;
    for(int trial=0;trial<2;++trial) {
        NativeRecognitionTrialRequest q;q.runId="compact-contract";q.trialId=std::to_string(trial);
        q.sampleId=q.label=trial?"foil":"target";q.duration=.001;q.maximumSamples=3;
        q.pattern.Resize(1,1);q.pattern(0,0)=-0.;q.patternHash=NmsdkTools::CanonicalModelDataSha256(QJsonArray{0.}).toStdString();
        matrix.requests.push_back(q);NativeRecognitionTrialObservation o;o.request=q;
        o.begin=-0.;o.end=o.closedAt=.001;o.frequencyHz=2000;o.armed=o.complete=o.valid=true;
        o.reason="window_closed";o.modelBefore=o.modelAfter="fixture-model";o.stimulusTimes={-0.};
        for(int i=0;i<3;++i) {
            NativeRecognitionTrialSample s;s.time=i/2000.;s.somaPotentials={-0.,double(i)};
            s.stimulusHistory={-0.};o.samples.push_back(s);
        }
        matrix.observations.push_back(std::move(o));
    }
    const auto legacy=EncodeNativeCalibrationMatrix(matrix);
    const auto encoded=EncodeNativeCalibrationMatrix(matrix,&objects);
    const auto compact=QJsonDocument::fromJson(QJsonDocument(encoded).toJson()).object();
    Check(compact["schema_version"]==QJsonValue(2),"compact_matrix_schema");
    for(const auto& row:compact["observations"].toArray())Check(!row.toObject().contains("samples"),"inline_samples_in_compact_matrix");
    Reject([&]{DecodeNativeCalibrationMatrix(compact);});
    auto restored=DecodeNativeCalibrationMatrix(compact,&objects);
    Check(restored.observations.size()==2,"compact_matrix_incomplete");
    for(std::size_t i=0;i<2;++i) {
        Check(restored.observations[i].samples.empty(),"compact_matrix_materialized_samples");
        Check(NativeRecognitionContentId(restored.observations[i])==NativeRecognitionContentId(matrix.observations[i]),"compact_matrix_raw_bits_changed");
    }
    Check(EncodeNativeCalibrationMatrix(restored)==legacy,"compact_matrix_legacy_export_changed");
    Check(EncodeNativeCalibrationMatrix(DecodeNativeCalibrationMatrix(legacy))==legacy,"legacy_matrix_roundtrip_changed");
    auto missing=objects;missing.rows.clear();Reject([&]{DecodeNativeCalibrationMatrix(compact,&missing);});
    auto changed=objects;changed.rows.begin()->second.front().somaPotentials[0]=0.;Reject([&]{DecodeNativeCalibrationMatrix(compact,&changed);});
    changed=objects;changed.rows.begin()->second.pop_back();Reject([&]{DecodeNativeCalibrationMatrix(compact,&changed);});
    changed=objects;changed.writable=true;Reject([&]{DecodeNativeCalibrationMatrix(compact,&changed);});
    changed=objects;changed.changedContext=true;Reject([&]{DecodeNativeCalibrationMatrix(compact,&changed);});
    changed=objects;changed.contexts.begin()->second.pop_back();Reject([&]{DecodeNativeCalibrationMatrix(compact,&changed);});
    std::cout<<"compact_matrix_production_codec_contract_ok\n";return 0;
} catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
