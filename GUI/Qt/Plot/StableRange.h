#pragma once
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

// The caller owns a range for each view and unit. Only completed, distinct
// acquisition windows count towards contraction. Painting is a read operation.
namespace RDK::Plot
{
struct Extent {
    enum Role { Primary, Aggregate, Guide };
    Role role=Primary;
    double lo=std::numeric_limits<double>::infinity(), hi=-std::numeric_limits<double>::infinity();
    void add(double y) {
        if(std::isfinite(y)){lo=std::min(lo,y);hi=std::max(hi,y);}
    }
    double amplitude() const { return lo<=hi?std::max(std::abs(lo),std::abs(hi)):0.; }
};
struct Range {
    double lo=0., hi=1.;
    bool excludes(double v) const {return v<lo || v>hi;}
};
class StableRange {
    Range current;
    bool initialized=false;
    int lowWindows=0;
    static double outward(double value) {
        if(value==0) return 0.;
        const double step=std::pow(10.,std::floor(std::log10(std::abs(value))))*.2;
        if(!std::isfinite(step) || step==0.)return value;
        const double padded=std::ceil(std::abs(value)*1.1/step)*step;
        return std::isfinite(padded)?std::copysign(padded,value):value;
    }
public:
    Range get() const {return current;}
    static Range fit(const std::vector<Extent>& data,bool robust,double noiseFloor=0.) {
        std::vector<double> sizes;
        double largest=0;
        for(const auto& e:data){
            const auto v=e.amplitude();
            if(e.role!=Extent::Guide)largest=std::max(largest,v);
            if(e.role==Extent::Primary && v>0.)sizes.push_back(v);
        }
        // A sparse spike counts as one signal, regardless of record length.
        // Use the signal floor when known. A large aggregate must
        // not exclude equally useful primary signals from the consensus.
        std::sort(sizes.begin(),sizes.end());
        const double floor=noiseFloor>0.?noiseFloor:(sizes.empty()?0.:sizes.back()*.01);
        auto first=std::lower_bound(sizes.begin(),sizes.end(),floor);
        const auto count=sizes.end()-first;
        double cap=std::numeric_limits<double>::infinity();
        if(robust && count>0 && (noiseFloor>0. || sizes.back()>=largest*.01)){
            const double typical=first[count/2];
            cap=typical*4.;
        }
        Range result{0,0};
        for(const auto& e:data){
            // Thresholds annotate the measurement. They must never determine
            // the stable limits, even while the signal is still at rest.
            if(e.lo>e.hi || (robust && e.role==Extent::Guide))continue;
            if(e.hi<=cap)result.hi=std::max(result.hi,e.hi);
            if(e.lo>=-cap)result.lo=std::min(result.lo,e.lo);
        }
        return {outward(result.lo),outward(result.hi)};
    }
    Range update(const std::vector<Extent>& data,bool completed,double noiseFloor=0.){
        auto next=fit(data,true,noiseFloor);
        if(next.hi==next.lo || std::max(-next.lo,next.hi)<noiseFloor){
            if(completed)lowWindows=0;
            return current;
        }
        if(!initialized){current=next;initialized=true;return current;}
        const double width=current.hi-current.lo;
        const bool shrunk=next.hi-next.lo<.25*width;
        if(completed)lowWindows=shrunk?lowWindows+1:0;
        if(lowWindows>=3){current=next;lowWindows=0;}
        else {
            // Expand when the main group reaches a boundary. The original
            // values remain available even for a rejected outlier.
            for(const auto& e:data){
                if(e.lo>e.hi || e.role==Extent::Guide)continue;
                if(e.hi>current.hi && e.hi<=next.hi)current.hi=next.hi;
                if(e.lo<current.lo && e.lo>=next.lo)current.lo=next.lo;
            }
        }
        return current;
    }
};
}
