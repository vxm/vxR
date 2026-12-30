#pragma once

#include "InstanceSimulation.h"

namespace studio {

struct CrowdSettings {
    std::string prototype;
    std::size_t count=32;
    double radius=.14, speed=1.4, gap=1.6;
    std::uint64_t seed=271828;
};

// Fixed five-second doorway experiment. Upright agents use circular footprints
// on y=0. A zero-thickness wall at x=0 leaves an opening |z| < gap/2.
// Each evaluator owns one recipe. Rewinding restarts from the same seeded layout.
class CrowdSimulation {
public:
    explicit CrowdSimulation(const CrowdSettings &);
    InstanceSnapshot evaluate(int tick);

private:
    CrowdSettings settings_;
    std::vector<EvaluatedInstance> agents_;
    std::vector<Vec> goals_;
    int tick_=0;
    void reset();
    void step();
};

} // namespace studio
