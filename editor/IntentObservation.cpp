#include "IntentObservation.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace studio {
namespace {
using Clock=SimulationClock;
using Time=Clock::Time;
struct Activity { FloorCue cue; Time onset, offset; };

// Only the first local interval of activity is observable before a gap.
// Speech content, goals, repair scores and subsequent events stay private.
Activity activity(const SpeechWindow &line,const SpeechSignal &path,bool self,
                  bool speaking,double competitorDb) {
    if (!line.spoken()) return {};
    const auto end=line.pause()?line.pauseStart:line.end;
    if (self) return {FloorCue::self,line.start,end};
    if (path.visible) return {FloorCue::sight,line.start,end};
    // Use the same self-masking threshold as the continuation detector.
    // A third party must distinguish this voice over the concurrent one.
    const double floor=speaking?ownVoiceDetectionDb:
        voiceDetectionDb+10.*std::log10(1.+std::pow(10.,competitorDb/10.));
    if (path.snrDb<floor) return {};
    const auto lag=Clock::propagation(path.travelSeconds);
    return {FloorCue::voice,line.start+lag,end+lag};
}
}

IntentObservation observeFloor(const MeetingTimeline &timeline,const MeetingSignals &signals,
                               int incoming,int observer) {
    if ((incoming!=5 && incoming!=7) || observer<0 || observer>=4 || observer==incoming%4)
        throw std::invalid_argument("Expected an incoming speaker and a different observing seat.");
    const auto &actor=signals[incoming][observer], &prior=signals[incoming-1][observer];
    const bool self=(incoming-1)%4==observer;
    const auto a=activity(timeline.windows[incoming],actor,false,self,prior.snrDb);
    const auto p=activity(timeline.windows[incoming-1],prior,self,false,actor.snrDb);
    IntentObservation result{a.cue,p.cue};
    if (a.cue==FloorCue::none || p.cue==FloorCue::none ||
        p.onset>=a.onset || p.offset<=a.onset) return result;
    // Wait until one locally observed voice stops. When the incumbent
    // finishes first, the observation establishes only a lower bound on
    // how long the other speaker was prepared to keep talking.
    const auto end=std::min(a.offset,p.offset);
    result.overlap=end-a.onset;
    if (result.overlap<Clock::milliseconds(firstRepairMs)) return result;
    result.at=Clock::ceilTick(end);
    result.stopped=a.offset<p.offset;
    result.bin=std::min(16,int((result.overlap+Clock::milliseconds(25))/Clock::milliseconds(50)));
    return result;
}
} // namespace studio
