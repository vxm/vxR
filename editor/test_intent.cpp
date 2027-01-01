#include "IntentObservation.h"
#include "IntentPolicy.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace studio;
using Clock=SimulationClock;
constexpr auto ms=Clock::milliseconds;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

int main() {
    try {
        MeetingTimeline t;
        MeetingSignals signals{};
        for (auto &turn:signals)
            for (auto &seat:turn) seat={18,.005,true};
        auto &prior=t.windows[4], &actor=t.windows[5];
        prior.start=ms(100); prior.end=ms(1800);
        actor.start=ms(1000); actor.end=ms(3200);
        actor.pauseStart=ms(1150); actor.resume=ms(1900);
        auto see=[&](int seat) { return observeFloor(t,signals,5,seat); };
        const auto view=see(2);
        CHECK(view.bin==3 && view.stopped && view.overlap==ms(150) && view.at==ms(1150));
        CHECK(see(0).incumbentCue==FloorCue::self);
        bool rejected=false;
        try { see(1); } catch (const std::invalid_argument &) { rejected=true; }
        CHECK(rejected);
        // No change when we alter private recognition or the future
        // resumption. Both versions have the same visible prefix.
        t.floor[0].detectedAt=ms(1100);
        actor.resume=ms(2200);
        prior.end=ms(2000);
        CHECK(see(2).bin==view.bin && see(2).at==view.at && see(2).stopped);
        // Sound only for the incoming speaker. Equal competing levels
        // obscure the voice. A stronger signal arrives one tick later.
        signals[5][2].visible=false;
        CHECK(see(2).actorCue==FloorCue::none && !see(2).bin);
        signals[5][2].snrDb=25;
        CHECK(see(2).actorCue==FloorCue::voice && see(2).at==view.at+Clock::perTick);
        CHECK(see(2).overlap==ms(150));
        signals[4][2].visible=false;
        CHECK(see(2).incumbentCue==FloorCue::none && !see(2).bin);
        signals[5][0]={ownVoiceDetectionDb-1.,.005,false};
        CHECK(!see(0).bin && see(3).bin==3);
        signals[5][0].snrDb=ownVoiceDetectionDb;
        CHECK(see(0).bin==3 && see(0).actorCue==FloorCue::voice);
        // When the incumbent finishes first the end of the observable
        // overlap censors the actor's possible eventual stop.
        prior.end=ms(1120);
        CHECK(!see(3).stopped && see(3).at==Clock::ceilTick(ms(1120)));
        actor.pauseStart=actor.resume=0;
        CHECK(see(3).bin==2 && !see(3).stopped);
        prior.end=ms(1099);
        CHECK(!see(3).bin && !see(3).at);
        prior.end=actor.start;
        CHECK(!see(3).bin && !see(3).overlap);

        // Exercise the decision gates independently of the frozen model.
        intent::Counts counts{};
        counts[20]={8,0,0};
        CHECK(intent::infer(counts,3,true).choice<0); // rare, despite a high score
        counts[20]={9,8,0};
        CHECK(intent::infer(counts,3,true).choice<0); // ambiguous
        counts[20]={2,36,0};
        auto guess=intent::infer(counts,3,true);
        CHECK(guess.choice==1 && guess.probabilities[1]==37./41);
        CHECK(intent::infer(counts,3,false).choice<0);
        auto unknown=intent::infer(counts,0,false);
        CHECK(unknown.choice<0 && unknown.probabilities[0]==1./3);
        std::cout<<"Local observations, propagation, masking, abstention and support checks passed\n";
    } catch (const std::exception &e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
