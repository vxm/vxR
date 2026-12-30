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

enum class CrowdPolicy { Rules, Neural, NoHistory, Cooperative, Planned };

inline constexpr int offerInterval=30, brakeTicks=24, benefitTicks=90;
inline constexpr int lastOfferStart=5*simulationHz-benefitTicks;
inline constexpr int offerCount=1+lastOfferStart/offerInterval;

// Positive net means fewer person-ticks until clearance, capped per agent.
struct YieldOffer {
    int tick=0;
    std::size_t actor=0,other=0;
    int before=0,after=0,gain=0,cost=0,net=0,hurt=0,helped=0,censored=0;
    bool actorObserved=false;
    yieldnet::Features input{};
    double score=0;
    bool useful() const { return other && gain>=3 && net>0 && actorObserved; }
};
struct CrowdChoice {
    int tick=0;
    int considered=0,qualified=0;
    YieldOffer selected;
};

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
    explicit CrowdSimulation(const CrowdSettings &,CrowdPolicy policy=CrowdPolicy::Rules,
                             const std::vector<int> &plan={});
    InstanceSnapshot evaluate(int tick);
    const std::vector<CrowdDecision> &decisions() const { return decisions_; }
    const CrowdMetrics &metrics() const { return metrics_; }
    // Diagnostic replay, including the current decision. ID zero averages
    // the whole population. Never feeds the model or advances the timeline.
    std::optional<LossWindow> inspectLoss(std::size_t id) const;
    std::vector<YieldOffer> offers() const;
    const std::vector<CrowdChoice> &choices() const { return choices_; }
    void schedule(int actor);

private:
    CrowdSettings settings_;
    CrowdPolicy policy_;
    std::array<int,offerCount> plan_{};
    std::vector<CrowdChoice> choices_;
    std::size_t braking_=0;
    int remaining_=0;
    double benefitScore_=0;
    bool probe_=false;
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
    void choose();
    void step();
};

} // namespace studio
