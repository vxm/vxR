#include "SimulationClock.h"
#include <iostream>

using namespace studio;
using Clock=SimulationClock;
using Time=Clock::Time;

static_assert(Clock::perSecond==3'000'000);
static_assert(Clock::ticks(simulationHz)==Clock::milliseconds(1000));
static_assert(Clock::seconds(Clock::ticks(maxSimulationTick))==3600.);
static_assert(Clock::tick(Clock::milliseconds(8))==0);
static_assert(Clock::tick(Clock::milliseconds(9))==1);
static_assert(Clock::ceilTick(Clock::milliseconds(8))==Clock::ticks(1));
static_assert(Clock::ceilTick(Clock::milliseconds(25))==Clock::ticks(3));
static_assert(Clock::tick(-1)==-1 && Clock::ceilTick(-1)==0);
static_assert(Clock::tick(-Clock::perTick-1)==-2);
static_assert(Clock::ceilTick(-Clock::perTick-1)==-Clock::perTick);

template<class Error,class F> bool rejects(F fn) {
    try { fn(); } catch (const Error &) { return true; }
    return false;
}

#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)
int main() {
    try {
        CHECK(Clock::propagation(0)==0);
        CHECK(Clock::propagation(0.125)==Clock::milliseconds(125));
        CHECK(Clock::propagation(std::nextafter(0.125,1.))==Clock::milliseconds(125)+1);
        CHECK(Clock::propagation(std::nextafter(0.125,0.))==Clock::milliseconds(125));
        CHECK(Clock::propagation(0.5/Clock::perSecond)==1);
        const auto direct=Clock::propagation(0.007583762);
        const auto diverted=Clock::propagation(0.00794334);
        CHECK(direct==22752 && diverted==23831);
        CHECK(Clock::ceilTick(direct)==Clock::ceilTick(diverted));
        CHECK(Clock::ceilTick(Clock::ticks(30)+1)==Clock::ticks(31));

        CHECK(rejects<std::invalid_argument>([]{Clock::propagation(-0.1);}));
        CHECK(rejects<std::invalid_argument>([]{Clock::propagation(std::numeric_limits<double>::quiet_NaN());}));
        CHECK(rejects<std::invalid_argument>([]{Clock::propagation(std::numeric_limits<double>::infinity());}));
        CHECK(rejects<std::overflow_error>([]{Clock::propagation(1e13);}));
        CHECK(rejects<std::overflow_error>([]{Clock::ceilTick(std::numeric_limits<Time>::max());}));
        CHECK(rejects<std::overflow_error>([]{Clock::tick(std::numeric_limits<Time>::min());}));
        CHECK(rejects<std::overflow_error>([]{Clock::tick(std::numeric_limits<Time>::max());}));
        std::cout<<"Shared clock passed at "<<simulationHz<<" Hz and "<<Clock::perTick<<" units per tick.\n";
    } catch (const std::exception &e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
