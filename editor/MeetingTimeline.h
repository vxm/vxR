#pragma once
#include "SimulationClock.h"
#include <array>
#include <vector>

namespace studio {

// Controlled timing intervention in the eight-turn meeting. These are
// experimental settings, independent of inference and playback speed.
struct MeetingTiming {
    int maraMs=250, beaMs=250; // response latency after the previous voice ends at this seat
    int ivoEarlyMs=0, nicoEarlyMs=0; // advance the onset of turns 6 and 8
    bool operator==(const MeetingTiming &b) const {
        return maraMs==b.maraMs && beaMs==b.beaMs &&
               ivoEarlyMs==b.ivoEarlyMs && nicoEarlyMs==b.nicoEarlyMs;
    }
};

// Synthetic speech production is separate from the timing controls and
// the incoming speakers' fixed 1.2 s and 2 s duration estimates.
struct SpeechLengths {
    int requestMs=1200, relayMs=2000, seed=47000000;
    bool operator==(const SpeechLengths &b) const {
        return requestMs==b.requestMs && relayMs==b.relayMs && seed==b.seed;
    }
};

// Detecting a voice does not imply understanding its words.
inline constexpr double voiceDetectionDb=0.;
struct SpeechSignal { double snrDb=0, travelSeconds=0; bool visible=false; };
using MeetingSignals=std::array<std::array<SpeechSignal,4>,8>; // turn, listener

// Only cues available at the incoming speaker's seat at their planned onset.
// No other seat's reception, privileged timestamps or dialogue content.
struct FloorObservation {
    bool audible=false, visible=false;
    SimulationClock::Time elapsed=0, expected=0;
};
struct FloorChoice {
    bool wait=false;
    double score=0;
};
using FloorPolicy=FloorChoice (*)(const FloorObservation &);
enum class EndPrediction { none, elapsed, cues, repair };
// Only the speaker choosing whether to stop can use this private preference.
enum class FloorIntent { neutral, protect, press };
struct FloorIntentions {
    FloorIntent ivo=FloorIntent::neutral, nico=FloorIntent::neutral;
    bool operator==(const FloorIntentions &b) const { return ivo==b.ivo && nico==b.nico; }
};
constexpr int confirmationMs(FloorIntent intent) {
    return intent==FloorIntent::protect?0:intent==FloorIntent::press?500:50;
}
inline constexpr double ownVoiceDetectionDb=12., repairThreshold=.50;
inline constexpr int firstRepairMs=100;
inline constexpr double endingThreshold=.8, confirmationThreshold=.98;
inline constexpr int checkIntervalMs=50, minimumSpeechMs=900, horizonMs=200;
struct EndingCheck {
    SimulationClock::Time at, elapsed;
    bool audible, visible;
    double pitchDrop, slowing, mouthClosing, score;
    bool confirmed, endedWithinHorizon;
};
struct RepairCheck {
    SimulationClock::Time at;
    bool audible, visible;
    double pitchDrop, slowing, mouthClosing, score;
    bool returned;
};
struct FloorDecision {
    SimulationClock::Time at=0, waited=0;
    FloorObservation observation;
    FloorChoice choice;
    std::vector<EndingCheck> checks;
    std::vector<RepairCheck> repairs;
    SimulationClock::Time detectedAt=0;
    bool anticipated() const { return !checks.empty() && checks.back().confirmed; }
};
struct SpeechReception {
    using Time=SimulationClock::Time;
    Time first=0, last=0, overlap=0, clear=0;
    int other=-1; // index of overlapping turn, if any
    bool heard=false;
    double overlapSnrDb=0; // applies when another seat masks the speaker
};

struct SpeechWindow {
    using Time=SimulationClock::Time;
    Time start=0, end=0, ready=0, deadline=0;
    // A speaker may stop once, then complete the unsaid part. The other
    // speaker's line and the sound already emitted remain unchanged.
    Time pauseStart=0, resume=0;
    Time pause() const { return resume-pauseStart; }
    Time duration() const { return end-start-pause(); }
    bool spoken() const { return end>start; }
    template<class F> void segments(F visit) const {
        if (!spoken()) return;
        if (pause()) { visit(start,pauseStart); visit(resume,end); }
        else visit(start,end);
    }
    std::array<SpeechReception,4> listeners{};
};

struct MeetingEvent {
    // Ties consume arrivals before deciding whether to speak. 'finish'
    // freezes a turn's state once all its listeners have processed it.
    enum Kind { stop, perceive, floor, endingCheck, begin, arrive,
                repairCheck, pause, resume, gapArrive, resumeArrive, finish };
    SimulationClock::Time time;
    Kind kind;
    int turn, seat;
    int checkIndex=-1;
};

struct MeetingTimeline {
    std::array<SpeechWindow,8> windows{};
    std::array<FloorDecision,2> floor{};
    std::vector<MeetingEvent> events;
};

// Evaluate a fixed performance at one seat. A listening comparison can
// change the sound path without changing anyone's speech or actions.
SpeechReception meetingReception(const std::array<SpeechWindow,8> &,const MeetingSignals &,
                                  int turn,int seat,double hearingThresholdDb);

// Speakers in the validated v1 fixture repeat in seat order twice.
MeetingTimeline scheduleMeeting(const MeetingTiming &,const MeetingSignals &,double hearingThresholdDb,
                                FloorPolicy policy=nullptr,SpeechLengths lengths={},
                                EndPrediction prediction=EndPrediction::none,FloorIntentions intentions={});
} // namespace studio
