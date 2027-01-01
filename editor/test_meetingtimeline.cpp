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
