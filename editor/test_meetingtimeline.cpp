#include "MeetingTimeline.h"
#include <iostream>
#include <stdexcept>

using namespace studio;
using C=SimulationClock;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

int main() {
    try {
        MeetingSignals signals{};
        for (auto &turn:signals) for (auto &signal:turn) signal.snrDb=18;
        auto plan=[&](MeetingTiming timing) { return scheduleMeeting(timing,signals,6); };
        // With zero path delays a 1200 ms request ending exactly at Ivo's
        // onset is untouched. His voice masks it only after that boundary.
        CHECK(plan({800}).windows[4].listeners[2].overlap==0);
        CHECK(plan({801}).windows[4].listeners[2].overlap==C::perTick);
        CHECK(plan({2000}).windows[4].spoken()==false);
        CHECK(plan({1999}).windows[4].spoken()==false); // rounded to the deadline
        CHECK(plan({1990}).windows[4].spoken());
        // 20% of a 2 s relay is tolerated. One tick beyond is not.
        auto exact=plan({250,1200}).windows[6].listeners[0];
        CHECK(exact.heard && exact.clear==C::milliseconds(1600));
        CHECK(!plan({250,1201}).windows[6].listeners[0].heard);
        // Listener-specific propagation. A later emitter can still mask
        // the last few milliseconds of a signal in flight.
        signals[4][2].travelSeconds=.007;
        signals[5][2].travelSeconds=.002;
        auto touching=plan({800});
        CHECK(touching.windows[4].listeners[2].overlap==C::milliseconds(5));
        CHECK(touching.windows[4].listeners[3].overlap==0);
        CHECK(touching.windows[4].listeners[2].other==5);
        // A dominant target can be understood through a quiet interruption,
        // but Ivo cannot hear the same segment over his own voice.
        signals[5][2].snrDb=4;
        auto dominant=plan({1250});
        CHECK(dominant.windows[4].listeners[2].heard);
        CHECK(!dominant.windows[4].listeners[1].heard);
        CHECK(!dominant.windows[5].listeners[2].heard);
        CHECK(dominant.windows[5].listeners[2].clear==0);
        signals[3][0].travelSeconds=.00758;
        auto tie=plan({0});
        CHECK(tie.windows[4].start==tie.windows[3].end+C::perTick);
        bool processed=false;
        C::Time previous=-1;
        for (const auto &e:tie.events) {
            CHECK(previous<=e.time);
            previous=e.time;
            if (e.kind==MeetingEvent::perceive && e.turn==3 && e.seat==0) processed=true;
            if (e.kind==MeetingEvent::begin && e.turn==4) CHECK(processed);
        }
        CHECK(processed && previous==C::milliseconds(18300));
        // Decisions at local arrival times. Waiting preserves speech lengths,
        // shifts subsequent deadlines and cannot resurrect a forfeited slot.
        const auto defer=[](const FloorObservation &x) {
            CHECK(x.visible || x.audible);
            return FloorChoice{true,1.};
        };
        const MeetingTiming early{600,250,500,1000};
        const auto base=plan(early);
        const auto held=scheduleMeeting(early,signals,6,defer);
        auto first=held.floor[0].waited, second=held.floor[1].waited;
        CHECK(first>0 && second>0);
        CHECK(held.floor[0].at==base.windows[5].start);
        CHECK(held.windows[5].start==held.windows[4].end+C::perTick);
        CHECK(held.windows[6].start==base.windows[6].start+first);
        CHECK(held.windows[6].deadline==base.windows[6].deadline+first);
        CHECK(held.windows[7].end==base.windows[7].end+first+second);
        for (int i=0;i<8;++i)
            CHECK(held.windows[i].end-held.windows[i].start==base.windows[i].end-base.windows[i].start);
        CHECK(held.windows[4].listeners[2].overlap==0 && held.windows[6].listeners[0].overlap==0);
        CHECK(!scheduleMeeting({2250},signals,6,defer).floor[0].waited);
        signals[4][1].snrDb=-1;
        CHECK(!scheduleMeeting(early,signals,6,defer).floor[0].waited);
        signals[4][1].visible=true;
        CHECK(scheduleMeeting(early,signals,6,defer).floor[0].waited==first);
        signals[4][1]={18,.020,false};
        CHECK(!scheduleMeeting({1980},signals,6,defer).floor[0].waited); // sound still in flight
        signals[4][1].travelSeconds=1./simulationHz;
        const auto justArrived=scheduleMeeting({1980},signals,6,defer);
        bool arrived=false;
        CHECK(justArrived.floor[0].waited && justArrived.floor[0].observation.elapsed==0);
        for (auto &event:justArrived.events) {
            if (event.turn==4 && event.kind==MeetingEvent::arrive && event.seat==1) arrived=true;
            if (event.turn==5 && event.kind==MeetingEvent::floor) CHECK(arrived);
        }
        signals[4][1].travelSeconds=.020;
        signals[4][2].snrDb=-20; // Bea's level cannot influence Ivo's choice
        const auto delayed=scheduleMeeting(early,signals,6,defer);
        CHECK(delayed.floor[0].waited==first+3*C::perTick);
        CHECK(delayed.floor[0].observation.elapsed+C::propagation(.020)==held.floor[0].observation.elapsed);
        CHECK(!delayed.windows[4].listeners[2].heard);
        // Vary production independently. Ivo and Nico still have the
        // same nominal priors, even with speech longer than their own.
        MeetingSignals clear{};
        for (auto &turn:clear) for (auto &signal:turn) signal.snrDb=18;
        const SpeechLengths longest{2100,3000};
        auto longTurn=scheduleMeeting({1990,0},clear,6,nullptr,longest);
        CHECK(longTurn.windows[4].end>longTurn.windows[5].end);
        CHECK(longTurn.windows[6].start>=longTurn.windows[4].end);
        int snapshots=0;
        for (const auto &e:longTurn.events)
            if (e.kind==MeetingEvent::finish) CHECK(e.turn==snapshots++);
        CHECK(snapshots==8);
        auto patient=scheduleMeeting({1990,2790},clear,6,defer,longest);
        CHECK(patient.floor[0].observation.expected==C::milliseconds(1200));
        CHECK(patient.floor[1].observation.expected==C::milliseconds(2000));
        CHECK(patient.floor[1].waited>C::milliseconds(2900));
        CHECK(patient.windows[7].start>patient.windows[6].end);
        CHECK(patient.windows[4].listeners[2].heard && patient.windows[6].listeners[0].heard);
        auto shorter=scheduleMeeting({600,250,500,1000},clear,6,defer,{700,1100});
        CHECK(shorter.floor[0].waited==0 && shorter.floor[1].waited==0);
        for (SpeechLengths bad:{SpeechLengths{699},SpeechLengths{2101},SpeechLengths{700,1099},
                                SpeechLengths{700,3001},SpeechLengths{700,1100,-1}}) {
            bool rejected=false;
            try { scheduleMeeting({},clear,6,nullptr,bad); } catch (const std::invalid_argument &) { rejected=true; }
            CHECK(rejected);
        }
        for (MeetingTiming bad:{MeetingTiming{-1},MeetingTiming{250,3001},MeetingTiming{250,250,1001}}) {
            bool rejected=false;
            try { plan(bad); } catch (const std::invalid_argument &) { rejected=true; }
            CHECK(rejected);
        }
        std::cout<<"Speech timing, receiver overlap, masking and deadlines passed\n";
    } catch (const std::exception &e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
