#include "MeetingTimeline.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <tuple>

namespace studio {
namespace {
using Clock=SimulationClock;
using Time=Clock::Time;
constexpr auto ms=Clock::milliseconds;

void checkRange(int value,int limit) {
    if (value<0 || value>limit) throw std::invalid_argument(
        "Reaction times must be 0–3000 ms and early starts 0–1000 ms.");
}
}

MeetingTimeline scheduleMeeting(const MeetingTiming &timing,const MeetingSignals &signals,double threshold) {
    checkRange(timing.maraMs,3000);
    checkRange(timing.beaMs,3000);
    checkRange(timing.ivoEarlyMs,1000);
    checkRange(timing.nicoEarlyMs,1000);
    MeetingTimeline timeline;
    auto &speech=timeline.windows;
    auto delay=[&](int i,int seat) -> Time {
        if (seat==i%4) return 0; // A listener's own speech starts locally.
        const auto &signal=signals[i][seat];
        if (!std::isfinite(signal.snrDb) || signal.travelSeconds>.1)
            throw std::invalid_argument("Expected an indoor speech path and finite signal level.");
        return Clock::propagation(signal.travelSeconds);
    };
    // A synthetic script shared by all conditions. The first four reports
    // last two seconds with 500 ms gaps. Ivo and Nico can take the floor
    // early, keeping their original end times fixed.
    auto fixed=[&](int i,int start,int end) {
        auto &w=speech[i];
        w.start=w.ready=Clock::ceilTick(ms(start));
        w.end=ms(end);
    };
    for (int i=0;i<4;++i) fixed(i,2500*i,2500*i+2000);
    fixed(5,11500-timing.ivoEarlyMs,13000);
    fixed(7,15800-timing.nicoEarlyMs,18300);
    auto respond=[&](int i,int reaction,int duration) {
        auto &w=speech[i];
        w.deadline=speech[i+1].start;
        // First process the final sound on a physics tick, then wait for
        // the agent. A response that has begun runs to completion even if
        // another voice joins. At the deadline the incoming speaker wins.
        const Time perceived=Clock::ceilTick(speech[i-1].end+delay(i-1,i%4));
        w.ready=Clock::ceilTick(perceived+ms(reaction));
        w.start=std::min(w.ready,w.deadline);
        w.end=w.start+(w.ready<w.deadline?ms(duration):0);
    };
    respond(4,timing.maraMs,1200);
    respond(6,timing.beaMs,2000);

    for (int i=0;i<8;++i) {
        auto &w=speech[i];
        const int speaker=i%4;
        timeline.events.push_back({w.start,MeetingEvent::begin,i,speaker});
        Time finish=w.end;
        if (w.spoken()) {
            timeline.events.push_back({w.end,MeetingEvent::stop,i,speaker});
            for (int j=0;j<4;++j) if (j!=speaker) {
                auto &r=w.listeners[j];
                const auto lag=delay(i,j);
                r.first=w.start+lag;
                r.last=w.end+lag;
                const double snr=signals[i][j].snrDb;
                const Time duration=w.end-w.start;
                r.clear=snr>=threshold?duration:0;
                // Intersect half-open intervals at the listener after
                // propagation. The schedule only permits
                // two voices at once. Either can mask the other.
                for (int k=0;k<8;++k) if (i!=k && speech[k].spoken()) {
                    const auto otherLag=delay(k,j);
                    const auto overlap=std::min(r.last,speech[k].end+otherLag)-
                                       std::max(r.first,speech[k].start+otherLag);
                    if (overlap<=0) continue;
                    if (r.other!=-1) throw std::logic_error("Unexpected third voice.");
                    r.other=k;
                    r.overlap=overlap;
                    // Both signal levels use the same listener noise
                    // floor during the two allowed pairs of interruptions.
                    const bool talking=k%4==j;
                    const double noise=10*std::log10(1+std::pow(10.,signals[k][j].snrDb/10));
                    if (talking || snr-noise<threshold) r.clear=std::max<Time>(0,r.clear-overlap);
                }
                // At least four fifths must be clear. Integer comparison
                // keeps the exact boundary audible with no epsilon.
                r.heard=r.clear*5>=duration*4;
                timeline.events.push_back({r.first,MeetingEvent::arrive,i,j});
                const auto commit=Clock::ceilTick(r.last);
                timeline.events.push_back({commit,MeetingEvent::perceive,i,j});
                finish=std::max(finish,commit);
            }
        }
        timeline.events.push_back({finish,MeetingEvent::finish,i,speaker});
    }
    std::sort(timeline.events.begin(),timeline.events.end(),[](const auto &a,const auto &b){
        return std::tie(a.time,a.kind,a.turn,a.seat)<std::tie(b.time,b.kind,b.turn,b.seat);
    });
    return timeline;
}
} // namespace studio
