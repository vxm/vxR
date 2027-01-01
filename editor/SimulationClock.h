#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace studio {

inline constexpr int simulationHz=120;
inline constexpr int maxSimulationTick=3600*simulationHz;

// Absolute timestamps and signed durations share one integer scale. Keep
// sub-tick arrivals until a decision actually needs a tick boundary.
struct SimulationClock {
    using Time=std::int64_t;
    static constexpr Time perSecond=3'000'000;
    static_assert(perSecond%simulationHz==0 && perSecond%1000==0);
    static constexpr Time perTick=perSecond/simulationHz;
    static constexpr Time perMs=perSecond/1000;

    static constexpr Time ticks(int n) { return n*perTick; }
    static constexpr Time milliseconds(int n) { return n*perMs; }
    static constexpr double seconds(Time t) { return double(t)/perSecond; }

    static Time propagation(double delay) {
        if (!std::isfinite(delay) || delay<0)
            throw std::invalid_argument("Expected a finite nonnegative propagation delay.");
        const double units=delay*perSecond;
        if (units>=double(std::numeric_limits<Time>::max()))
            throw std::overflow_error("Propagation delay exceeds the clock range.");
        // A rounded product can hide a fraction just above an integer.
        // Round the exact binary64 duration upward, never delivering early.
        const Time whole=static_cast<Time>(units);
        return whole+static_cast<Time>(std::ceil(std::fma(delay,perSecond,-double(whole))));
    }

    static constexpr Time ceilTick(Time t) {
        const Time remainder=t%perTick;
        const Time advance=remainder>0?perTick-remainder:-remainder;
        if (t>std::numeric_limits<Time>::max()-advance)
            throw std::overflow_error("Next tick exceeds the clock range.");
        return t+advance;
    }

    static constexpr int tick(Time t) {
        const Time index=t/perTick-(t%perTick<0);
        if (index<std::numeric_limits<int>::min() || index>std::numeric_limits<int>::max())
            throw std::overflow_error("Tick index exceeds the simulation range.");
        return static_cast<int>(index);
    }
};

} // namespace studio
