#include "MeetingTimeline.h"
#include "RepairPolicy.h"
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

Time travel(const MeetingSignals &signals,int i,int seat) {
    if (seat==i%4) return 0; // A listener's own speech starts locally.
    const auto &signal=signals[i][seat];
    if (!std::isfinite(signal.snrDb) || signal.travelSeconds>.1)
        throw std::invalid_argument("Expected an indoor speech path and finite signal level.");
    return Clock::propagation(signal.travelSeconds);
}
}

SpeechReception meetingReception(const std::array<SpeechWindow,8> &speech,const MeetingSignals &signals,
                                  int i,int j,double threshold) {
    if (i<0 || i>=8 || j<0 || j>=4 || i%4==j)
        throw std::invalid_argument("Expected a valid turn and a different listening seat.");
    SpeechReception r;
    const auto &w=speech[i];
    if (!w.spoken()) return r;
    const Time lag=travel(signals,i,j);
    r.first=w.start+lag;
    r.last=w.end+lag;
    const double snr=signals[i][j].snrDb;
    const Time duration=w.duration();
    r.clear=snr>=threshold?duration:0;
    // Intersect half-open intervals at the listener after
    // propagation. The schedule only permits
    // two voices at once. Either can mask the other.
    for (int k=0;k<8;++k) if (i!=k && speech[k].spoken()) {
        const auto otherLag=travel(signals,k,j);
        Time overlap=0;
        w.segments([&](Time a,Time b) {
            speech[k].segments([&](Time c,Time d) {
                overlap+=std::max<Time>(0,std::min(b+lag,d+otherLag)-std::max(a+lag,c+otherLag));
            });
        });
        if (overlap<=0) continue;
        if (r.other!=-1) throw std::logic_error("Unexpected third voice.");
        r.other=k;
        r.overlap=overlap;
        // Both signal levels use the same listener noise
        // floor during the two allowed pairs of interruptions.
        const bool talking=k%4==j;
        const double noise=10*std::log10(1+std::pow(10.,signals[k][j].snrDb/10));
        if (!talking) r.overlapSnrDb=snr-noise;
        if (talking || r.overlapSnrDb<threshold) r.clear=std::max<Time>(0,r.clear-overlap);
    }
    // At least four fifths must be clear. Integer comparison
    // keeps the exact boundary audible with no epsilon.
    r.heard=r.clear*5>=duration*4;
    return r;
}

MeetingTimeline scheduleMeeting(const MeetingTiming &timing,const MeetingSignals &signals,double threshold,
                                FloorPolicy policy,SpeechLengths lengths,EndPrediction prediction,
                                FloorIntentions intentions) {
    checkRange(timing.maraMs,3000);
    checkRange(timing.beaMs,3000);
    checkRange(timing.ivoEarlyMs,1000);
    checkRange(timing.nicoEarlyMs,1000);
    if (lengths.requestMs<700 || lengths.requestMs>2100 || lengths.relayMs<1100 || lengths.relayMs>3000 ||
        lengths.seed<0 || lengths.seed>1'000'000'000)
        throw std::invalid_argument("Expected 700–2100 ms request, 1100–3000 ms relay and seed 0–1000000000.");
    MeetingTimeline timeline;
    auto &speech=timeline.windows;
    auto delay=[&](int i,int seat) { return travel(signals,i,seat); };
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
        Time last=speech[i-1].end+delay(i-1,i%4);
        // A long request can outlast Ivo's interruption. Bea processes
        // both arrivals before responding, even if Ivo finished first.
        if (i==6 && speech[4].spoken()) last=std::max(last,speech[4].end+delay(4,2));
        const Time perceived=Clock::ceilTick(last);
        w.ready=Clock::ceilTick(perceived+ms(reaction));
        w.start=std::min(w.ready,w.deadline);
        w.end=w.start+(w.ready<w.deadline?ms(duration):0);
    };
    // Only the two incoming speakers can interrupt a response. Once they
    // decide to defer, sample their own cues on successive ticks. Preserve
    // each speech duration and shift later slots, including their deadlines.
    auto takeFloor=[&](int i,int nominalMs,FloorDecision &d) {
        const auto &prior=speech[i-1];
        const int seat=i%4;
        const auto &signal=signals[i-1][seat];
        const auto lag=delay(i-1,seat);
        d.at=speech[i].start;
        d.observation.expected=ms(nominalMs);
        timeline.events.push_back({d.at,MeetingEvent::floor,i,seat});
        auto active=[&](Time now,Time offset) {
            return prior.start+offset<=now && now<prior.end+offset;
        };
        auto audible=[&](Time now){return signal.snrDb>=voiceDetectionDb && active(now,lag);};
        auto visible=[&](Time now){return signal.visible && active(now,0);};
        // Only the synthetic sender uses its plan. Neither classifier
        // receives the duration or any future samples.
        auto observe=[&](Time now,bool a,bool v) {
            return ending::observe(int(prior.duration()/Clock::perMs),
                a?Clock::seconds(now-prior.start-lag):-1.,v?Clock::seconds(now-prior.start):-1.,
                2u*unsigned(lengths.seed)+(i==7));
        };
        d.observation.audible=audible(d.at);
        d.observation.visible=visible(d.at);
        if (!d.observation.audible && !d.observation.visible) return;
        const Time first=prior.start+(signal.visible?0:lag);
        d.observation.elapsed=d.at-first;
        if (prediction==EndPrediction::none) {
            if (!policy) return;
            d.choice=policy(d.observation);
            if (!d.choice.wait) return;
        } else d.choice.wait=true;
        // Check for silence every tick as in the always-yield control.
        // A temporary mid-phrase dip can produce two high forecasts.
        // Waiting another tick is cheaper than masking a whole line.
        // Require stronger confirmation and reject a fading forecast.
        static_assert(ms(checkIntervalMs)%Clock::perTick==0);
        Time now=d.at;
        while (audible(now) || visible(now)) {
            if (prediction!=EndPrediction::none && (now-d.at)%ms(checkIntervalMs)==0) {
                const bool a=audible(now), v=visible(now);
                const double elapsed=Clock::seconds(now-first), estimate=nominalMs/1000.;
                ending::Cues cues{};
                double score;
                if (prediction==EndPrediction::cues || prediction==EndPrediction::repair) {
                    cues=observe(now,a,v);
                    score=ending::predict(a,v,elapsed,estimate,cues);
                } else score=ending::predictElapsed(a,v,elapsed,estimate);
                const double previous=d.checks.empty()?0.:d.checks.back().score;
                const bool take=previous>=endingThreshold && score>=confirmationThreshold && score>=previous &&
                                now-first>=ms(minimumSpeechMs);
                // Score against the first currently available modality,
                // as in training. This label never enters the prediction.
                const Time endAtSeat=prior.end+(v?0:lag);
                timeline.events.push_back({now,MeetingEvent::endingCheck,i,seat,int(d.checks.size())});
                d.checks.push_back({now,now-first,a,v,cues.pitchDrop,cues.slowing,cues.mouthClosing,
                                    score,take,endAtSeat-now<=ms(horizonMs)});
                if (take) break;
            }
            now+=Clock::perTick;
        }
        d.waited=now-d.at+(d.anticipated()?0:Clock::perTick);
        auto &own=speech[i];
        own.start+=d.waited;
        own.end+=d.waited;
        if (prediction==EndPrediction::repair && d.anticipated()) {
            // The choice to enter has already happened. Check only cues
            // still observable over the incoming speaker's own voice.
            const auto &at=d.checks.back();
            const ending::Cues entry{at.pitchDrop,at.slowing,at.mouthClosing};
            const auto hold=ms(confirmationMs(i==5?intentions.ivo:intentions.nico));
            Time strongSince=0;
            for (Time t=own.start+ms(firstRepairMs);t<own.end;t+=ms(checkIntervalMs)) {
                const bool a=signal.snrDb>=ownVoiceDetectionDb && audible(t), v=visible(t);
                if (!a && !v) break;
                const auto cues=observe(t,a,v);
                const double score=repair::predict(a,v,Clock::seconds(t-own.start),entry,cues);
                if (score<repairThreshold) strongSince=0;
                else {
                    if (!strongSince) strongSince=t;
                    if (!d.detectedAt) d.detectedAt=t;
                }
                const bool stop=strongSince && t-strongSince>=hold;
                timeline.events.push_back({t,MeetingEvent::repairCheck,i,seat,int(d.repairs.size())});
                d.repairs.push_back({t,a,v,cues.pitchDrop,cues.slowing,cues.mouthClosing,score,stop});
                if (!stop) continue;
                own.pauseStart=t;
                // Once silent the ordinary local voice threshold applies
                // again. Resume the unfinished line after a quiet tick.
                Time quiet=t;
                while (audible(quiet) || visible(quiet)) quiet+=Clock::perTick;
                own.resume=quiet+Clock::perTick;
                own.end+=own.pause();
                timeline.events.push_back({t,MeetingEvent::pause,i,seat});
                timeline.events.push_back({own.resume,MeetingEvent::resume,i,seat});
                break;
            }
        }
        if (i==5) {
            // Bea follows Ivo's actual finish. Move Nico's deadline too.
            const auto shift=d.waited+own.pause();
            speech[7].start+=shift;
            speech[7].end+=shift;
            speech[7].ready+=shift;
        }
    };
    respond(4,timing.maraMs,lengths.requestMs);
    takeFloor(5,1200,timeline.floor[0]);
    respond(6,timing.beaMs,lengths.relayMs);
    takeFloor(7,2000,timeline.floor[1]);

    Time snapshot=0;
    for (int i=0;i<8;++i) {
        auto &w=speech[i];
        const int speaker=i%4;
        timeline.events.push_back({w.start,MeetingEvent::begin,i,speaker});
        Time finish=w.end;
        if (w.spoken()) {
            timeline.events.push_back({w.end,MeetingEvent::stop,i,speaker});
            for (int j=0;j<4;++j) if (j!=speaker) {
                auto &r=w.listeners[j];
                r=meetingReception(speech,signals,i,j,threshold);
                const auto lag=r.first-w.start;
                if (w.pause()) {
                    timeline.events.push_back({w.pauseStart+lag,MeetingEvent::gapArrive,i,j});
                    timeline.events.push_back({w.resume+lag,MeetingEvent::resumeArrive,i,j});
                }
                timeline.events.push_back({r.first,MeetingEvent::arrive,i,j});
                const auto commit=Clock::ceilTick(r.last);
                timeline.events.push_back({commit,MeetingEvent::perceive,i,j});
                finish=std::max(finish,commit);
            }
        }
        // A turn snapshot represents the completed prefix of the script.
        // Long utterances may finish after the speaker who interrupted.
        // Keep individual arrivals and perception events at their real times.
        snapshot=std::max(snapshot,finish);
        timeline.events.push_back({snapshot,MeetingEvent::finish,i,speaker});
    }
    // A sound already in flight may arrive exactly when an incoming
    // speaker checks for a cue. A zero-lag onset follows its own begin.
    auto order=[&](const MeetingEvent &e) {
        int rank=2*e.kind;
        if (e.kind==MeetingEvent::arrive && e.time>speech[e.turn].start) rank=2*MeetingEvent::floor-1;
        return std::make_tuple(e.time,rank,e.turn,e.seat);
    };
    std::sort(timeline.events.begin(),timeline.events.end(),[&](const auto &a,const auto &b){
        return order(a)<order(b);
    });
    return timeline;
}
} // namespace studio
