#pragma once

#include "InstanceSimulation.h"
#include "YieldNetwork.h"
#include <optional>

namespace studio {

struct CrowdSettings {
    std::string prototype;
    std::size_t count=32;
    double radius=.14, speed=1.4, gap=1.6;
    std::uint64_t seed=271828;
    bool opposing=false,mirror=false;
    // Stable IDs start at one. Mirroring flips x without changing solver order.
    double direction(std::size_t id) const {
        return opposing && ((id%2==0)!=mirror)?-1.:1.;
    }
};

enum class CrowdPolicy { Rules, Neural, NoHistory };

inline constexpr int yieldHorizon=simulationHz/10;
inline constexpr double yieldThreshold=.25;
struct LossWindow {
    std::array<double,yieldHorizon> forced{},total{};
};

// At tick t>0 these describe the step from t-1 to t. The observation
// precedes all motion and contact resolution. Vectors are displacements.
struct CrowdDecision {
    yieldnet::Features input{};
    Vec desired, requested, accepted;
    double probability=0, brake=0, forcedLoss=0;
    bool eligible=false, fallback=false;
};

struct CrowdMetrics {
    std::size_t through=0, approachSteps=0, corrections=0, yields=0, fallbacks=0;
    std::size_t right=0,left=0;
    double waitSeconds=0, worstWait=0, correctionDistance=0, brakeDistance=0;
    double correctionPercent() const { return approachSteps ? 100.*corrections/approachSteps : 0.; }
};

// Fixed five-second doorway experiment. Upright agents use circular footprints
// on y=0. A zero-thickness wall at x=0 leaves an opening |z| < gap/2.
// Each evaluator owns one recipe. Rewinding restarts from the same seeded layout.
class CrowdSimulation {
public:
    explicit CrowdSimulation(const CrowdSettings &,CrowdPolicy policy=CrowdPolicy::Rules);
    InstanceSnapshot evaluate(int tick);
    const std::vector<CrowdDecision> &decisions() const { return decisions_; }
    const CrowdMetrics &metrics() const { return metrics_; }
    // Diagnostic replay, including the current decision. ID zero averages
    // the whole population. Never feeds the model or advances the timeline.
    std::optional<LossWindow> inspectLoss(std::size_t id) const;

private:
    CrowdSettings settings_;
    CrowdPolicy policy_;
    CrowdMetrics metrics_;
    struct Memory {
        std::array<double,4> recent{};
        int waitingTicks=0;
    };
    std::vector<Memory> memory_;
    std::vector<CrowdDecision> decisions_;
    std::vector<EvaluatedInstance> agents_;
    std::vector<Vec> goals_;
    int tick_=0;
    void reset();
    void step();
};

} // namespace studio
