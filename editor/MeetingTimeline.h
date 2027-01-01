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

struct SpeechSignal { double snrDb=0, travelSeconds=0; };
using MeetingSignals=std::array<std::array<SpeechSignal,4>,8>; // turn, listener
struct SpeechReception {
    using Time=SimulationClock::Time;
    Time first=0, last=0, overlap=0, clear=0;
    int other=-1; // index of overlapping turn, if any
    bool heard=false;
};

struct SpeechWindow {
    using Time=SimulationClock::Time;
    Time start=0, end=0, ready=0, deadline=0;
    bool spoken() const { return end>start; }
    std::array<SpeechReception,4> listeners{};
};

struct MeetingEvent {
    // Ties consume arrivals before deciding whether to speak. 'finish'
    // freezes a turn's state once all its listeners have processed it.
    enum Kind { stop, perceive, begin, arrive, finish };
    SimulationClock::Time time;
    Kind kind;
    int turn, seat;
};

struct MeetingTimeline {
    std::array<SpeechWindow,8> windows{};
    std::vector<MeetingEvent> events;
};

// Speakers in the validated v1 fixture repeat in seat order twice.
MeetingTimeline scheduleMeeting(const MeetingTiming &,const MeetingSignals &,double hearingThresholdDb);
} // namespace studio
