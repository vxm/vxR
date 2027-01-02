#import "MeetingListener.h"
#include "MeetingNoise.h"
#include "InteractionSound.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace studio::voice {
namespace {
using Clock=SimulationClock;
using Time=Clock::Time;
constexpr Time units=Clock::perSecond/sampleRate;
constexpr double referenceDb=60., roomDb=37.; // meeting.py reception()
int ceilFrame(Time time) { return int((time+units-1)/units); }
double level(double db) { return std::pow(10.,(db-referenceDb)/20.); }

// Each listener faces the centre. Stereo separation is an equal-power
// azimuth cue, with the listener's own voice centred and no self delay.
double panAt(const InteractionStage &stage,int actor,int seat) {
    if (seat==actor) return 0;
    const auto &a=stage.seats[actor], &b=stage.seats[seat];
    const double dx=a.x-b.x,dz=a.z-b.z;
    return .85*(dx*b.z-dz*b.x)/(std::hypot(b.x,b.z)*std::hypot(dx,dz));
}

// Sample the wave at the first frame at or after each arrival. A path
// change can be much shorter than one sample. Retain that fractional
// displacement with a windowed sinc, zero-padded across handback gaps.
std::vector<double> shift(const std::vector<double> &src,NSArray *segments,Time delay) {
    if (delay%units==0) return src;
    constexpr int radius=8;
    constexpr double pi=3.14159265358979323846;
    const double fraction=double(ceilFrame(delay)*units-delay)/units;
    auto sinc=[](double x) { return x==0?1.:std::sin(pi*x)/(pi*x); };
    double weights[2*radius],sum=0;
    for (int k=1-radius;k<=radius;++k) {
        const double x=k-fraction;
        sum+=weights[k+radius-1]=sinc(x)*sinc(x/radius);
    }
    for (double &w:weights) w/=sum;
    std::vector<double> out(src.size());
    for (NSDictionary *s in segments) {
        int begin=[s[@"offset"] intValue], end=begin+[s[@"end"] intValue]-[s[@"first"] intValue];
        for (int i=begin;i<end;++i)
            for (int k=std::max(1-radius,begin-i);k<=std::min(radius,end-i-1);++k)
                out[i]+=src[i+k]*weights[k+radius-1];
    }
    return out;
}

struct Room {
    std::array<SpeechWindow,8> windows{};
    MeetingSignals signals{};
    std::vector<double> stereo;
    NSMutableArray *turns;
};
}

std::array<Mix,2> listenerMixes(const Performance &take,int seat) {
    auto run=take.run;
    NSString *name=run.trace.names[seat];
    NSArray *turns=run.report[@"branches"][@"both"][@"turns"];
    NSDictionary *mask=run.trace.start[@"masked"];
    const int masked=run.settings.trolley && [name isEqual:mask[@"listener"]] ? [mask[@"turn"] intValue]-1 : -1;
    const double floor=roomDb+run.settings.noiseDb, threshold=[run.trace.start[@"hearing_threshold_db"] doubleValue];
    const double elevated=floor+(masked>=0?[run.report[@"settings"][@"trolleyDb"] doubleValue]:0.);
    int first=0,end=0,frames=[take.report[@"frames"] intValue];
    Room pair[2]{}; // A uses the simulation paths. B bypasses only the divider.
    for (int i=0;i<8;++i) {
        NSDictionary *turn=turns[i];
        if (![turn[@"spoken"] boolValue]) continue;
        // Pad through the last sound in flight for every seat, keeping
        // A/B lengths and ambient noise identical across the table.
        for (NSDictionary *ear in [turn[@"listeners"] allValues])
            frames=std::max(frames,ceilFrame([ear[@"lastSound"] longLongValue]));
        NSDictionary *path=turn[@"listeners"][name];
        for (int b=0;b<2;++b) {
            auto &w=pair[b].windows[i];
            w.start=[turn[@"start"] longLongValue];
            w.end=[turn[@"end"] longLongValue];
            if (turn[@"pauseStart"]!=NSNull.null) {
                w.pauseStart=[turn[@"pauseStart"] longLongValue];
                w.resume=[turn[@"resume"] longLongValue];
            }
            if (i%4==seat) continue;
            const double distance=[path[@"distanceM"] doubleValue]+(b?0.:[path[@"detourM"] doubleValue]);
            pair[b].signals[i][seat]={[path[b?@"openSnrDb":@"snrDb"] doubleValue],distance/soundSpeed,false};
            if (b && i==masked) {
                // The trolley is local. Anchor it to the unoccluded report
                // in both versions, independent of the screen detour.
                const Time lag=Clock::propagation(distance/soundSpeed);
                first=ceilFrame(w.start+lag);
                end=ceilFrame(w.end+lag);
            }
        }
    }
    pair[0].stereo.resize(2*frames);
    addNoise(pair[0].stereo,first,end,level(floor),level(elevated));
    pair[1].stereo=pair[0].stereo;
    double peak=0;
    for (int b=0;b<2;++b) {
        Room &room=pair[b];
        room.turns=[NSMutableArray array];
        for (int i=0;i<8;++i) @autoreleasepool {
            const bool own=i%4==seat;
            const auto &w=room.windows[i];
            NSMutableDictionary *t=[take.report[@"turns"][i] mutableCopy];
            [room.turns addObject:t];
            const double pan=panAt(run.stage,i%4,seat);
            t[@"pan"]=@(pan);
            if (!w.spoken()) continue;
            NSDictionary *path=turns[i][@"listeners"][name];
            const auto &signal=room.signals[i][seat];
            const Time lag=own?0:Clock::propagation(signal.travelSeconds);
            const double noise=i==masked?elevated:floor;
            // Open-room SNR already contains distance loss. Restore its
            // original noise reference exactly once to get speech level.
            const double db=own?referenceDb:noise+signal.snrDb;
            t[@"path"]=own?@"self":b?@"direct":path[@"path"];
            t[@"lossDb"]=own || b?@0:path[@"lossDb"];
            t[@"delayUnits"]=@(lag);
            t[@"levelDb"]=@(db);
            t[@"noiseDb"]=@(noise);
            if (!own) {
                const auto r=meetingReception(room.windows,room.signals,i,seat,threshold);
                if (!b && (r.first!=[path[@"arrival"] longLongValue] || r.last!=[path[@"lastSound"] longLongValue] ||
                           r.clear!=[path[@"clear"] longLongValue] || r.overlap!=[path[@"overlap"] longLongValue]))
                    throw std::logic_error("Listening replay disagrees with the simulated sound path.");
                t[@"snrDb"]=@(signal.snrDb);
                t[@"heard"]=@(r.heard);
                t[@"clearUnits"]=@(r.clear);
                t[@"overlapUnits"]=@(r.overlap);
                t[@"overlapTurn"]=r.other<0?NSNull.null:@(r.other+1);
                t[@"overlapSnrDb"]=r.other<0 || r.other%4==seat?NSNull.null:@(r.overlapSnrDb);
            }
            // A missed sentence remains audible. Only the physical level,
            // timing and competing signals contribute to this preview.
            NSArray *source=t[@"segments"];
            auto y=shift(take.clips[i],source,lag);
            double power=0;
            for (double x:y) power+=x*x;
            if (!(power>0)) throw std::runtime_error("Silent listener clip.");
            const double gain=level(db)/std::sqrt(power/y.size());
            const double left=gain*std::sqrt((1.-pan)/2.),right=gain*std::sqrt((1.+pan)/2.);
            auto received=[NSMutableArray array];
            for (NSDictionary *s in source) {
                int offset=[s[@"offset"] intValue];
                Time arrival=[s[@"first"] longLongValue]*units+lag;
                Time finish=[s[@"end"] longLongValue]*units+lag;
                int a=ceilFrame(arrival),z=ceilFrame(finish);
                if (z>frames) throw std::logic_error("Truncated sound in flight.");
                [received addObject:@{@"first":@(a),@"end":@(z),@"offset":@(offset),
                                       @"arrivalUnits":@(arrival),@"endUnits":@(finish)}];
                for (int f=a;f<z;++f) {
                    room.stereo[2*f]+=left*y[offset];
                    room.stereo[2*f+1]+=right*y[offset++];
                }
            }
            t[@"segments"]=[received copy];
        }
        for (double x:room.stereo) peak=std::max(peak,std::abs(x));
    }
    // Use a common reference across seats. If necessary apply the same
    // additional headroom to both recordings, never auto-level a divider.
    const double gain=std::min(.10,.88/peak);
    std::array<Mix,2> output{};
    for (int b=0;b<2;++b) {
        NSMutableDictionary *doc=[take.report mutableCopy];
        [doc addEntriesFromDictionary:@{@"format":@"vxRStudio.MeetingAudio.2",@"perspective":@"listener",
            @"listener":name,@"bypassDivider":@(bool(b)),@"dividerCm":@(run.settings.dividerCm),
            @"frames":@(frames),@"gain":@(gain),@"levelReferenceDb":@(referenceDb),
            @"roomDb":@(floor),@"trolleyDb":@(elevated),@"trolleyFirst":@(first),@"trolleyEnd":@(end),
            @"thresholdDb":@(threshold),@"turns":[pair[b].turns copy]}];
        output[b]={encodeWave(pair[b].stereo,gain),[doc copy]};
    }
    return output;
}
} // namespace studio::voice
