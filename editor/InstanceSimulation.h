#pragma once

#include "Scene.h"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace studio {

inline constexpr int simulationHz=120;
inline constexpr int maxSimulationTick=3600*simulationHz;
inline constexpr std::size_t maxParticleCount=100000;

struct ParticleEmitter {
    std::string prototype; // Stable scene name, resolved by the caller.
    Vec origin{0,2,0}, velocity{0,2,0};
    Vec spread{1,.5,1}; // Independent uniform velocity offsets within ±spread.
    double radius=.08, gravity=9.81, restitution=.45;
    std::uint64_t seed=271828;
    std::size_t count=96;
    int intervalTicks=2; // First birth at tick zero. Zero interval emits a burst.
};

struct EvaluatedInstance {
    std::uint64_t id; // Stable within this emitter, starting at one.
    Vec position, velocity;
    bool grounded; // Resting on a frictionless plane. Tangential motion continues.
};

// One immutable batch per shared prototype. Consumers need no simulation state.
struct InstanceSnapshot {
    const int tick;
    const std::string prototype;
    const std::vector<EvaluatedInstance> instances;
};

// Random access to absolute ticks, in scene units and seconds. Gravity is a
// positive downward acceleration. The collision plane is y=0. Invalid inputs
// throw std::invalid_argument before allocating any instances.
InstanceSnapshot evaluateParticles(const ParticleEmitter &emitter,int tick);

} // namespace studio
