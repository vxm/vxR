#include "InteractionSound.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace studio;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

int main() {
    try {
        InteractionStage s{{{"Mara",0,1.3,0},{"Ivo",1.1,0,0},{"Bea",-1.1,0,0},{"Nico",0,-1.3,0}}};
        auto hear=[&](int source,int listener,int cm) {
            s.speaker=source;
            s.dividerCm=cm;
            return interactionSound(s,listener);
        };
        const auto open=hear(0,3,0), low=hear(0,3,137), grazing=hear(0,3,138);
        CHECK(!open.blocked && open.lossDb==0 && open.detour==0);
        CHECK(!low.blocked && low.lossDb==0);
        CHECK(grazing.blocked && grazing.overTop && grazing.lossDb>0 && grazing.lossDb<.01);
        CHECK(std::abs(open.distance-std::hypot(2.6,.08))<1e-12);
        const auto half=hear(0,3,142), tall=hear(0,3,178);
        CHECK(half.blocked && half.overTop && tall.blocked && tall.overTop);
        CHECK(std::abs(half.detour-.0012966419631883497)<1e-12);
        CHECK(std::abs(tall.detour-.12333516184123638)<1e-12);
        CHECK(std::abs(tall.lossDb-13.639217235647985)<1e-10);
        CHECK(14.7-half.lossDb>=6 && 14.7-tall.lossDb<6);

        // Long-axis crossing escapes around the thin side. A model of
        // an infinitely wide vertical wall would bury this signal.
        const auto slim=hear(1,2,178);
        CHECK(slim.blocked && !slim.overTop);
        CHECK(std::abs(slim.detour-.001911371326381861)<1e-12);
        CHECK(16.15-slim.lossDb>=6);
        CHECK(!hear(2,0,178).blocked); // Bea can still relay to Mara.
        for (int a=0;a<4;++a) for (int b=0;b<4;++b) if (a!=b) {
            double last=0;
            for (int cm=90;cm<=178;++cm) {
                auto sample=hear(a,b,cm);
                CHECK(sample.lossDb>=last && sample.lossDb<20);
                CHECK(sample.lossDb==hear(b,a,cm).lossDb);
                last=sample.lossDb;
            }
        }
        // Endpoint order matters with an asymmetrically placed divider.
        s.seats[0].z=2;
        s.seats[3].z=-.8;
        CHECK(!hear(0,3,138).blocked && hear(3,0,138).blocked);
        s.seats[3].z=1; // The infinite line crosses, but the segment does not.
        CHECK(!hear(0,3,178).blocked);
        bool invalid=false;
        try { hear(0,0,142); } catch (const std::invalid_argument &) { invalid=true; }
        CHECK(invalid);
        std::cout<<"Speech proxy passed. Loss in dB at 142 and 178 cm across table: "
                 <<half.lossDb<<", "<<tall.lossDb<<". Along narrow edge at 178 cm: "
                 <<slim.lossDb<<'\n';
    } catch (const std::exception &e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
