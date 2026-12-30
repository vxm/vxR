#include "CrowdSimulation.h"

#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>

namespace studio {
namespace {

constexpr int capacity=64;
// Larger than the maximum diameter plus the distance two agents can
// travel in one tick. A single grid at the start of the tick suffices.
constexpr double cell=.5;
static_assert(cell>.36+2*2.2/simulationHz);
constexpr int side=24;
int cellIndex(double coordinate) {
    return std::clamp(int(std::floor(coordinate/cell))+side/2,0,side-1);
}

struct Neighborhood {
    std::array<int,side*side> head;
    std::array<int,capacity> next;
    explicit Neighborhood(const std::vector<EvaluatedInstance> &agents) {
        head.fill(-1);
        for (int i=int(agents.size())-1;i>=0;--i) {
            const auto p=agents[i].position;
            auto &bin=head[cellIndex(p.x)+side*cellIndex(p.z)];
            next[i]=bin;
            bin=i;
        }
    }

    template<class F> void visit(Vec p,F f) const {
        const auto x=cellIndex(p.x),z=cellIndex(p.z);
        for (int j=std::max(0,z-1);j<=std::min(side-1,z+1);++j)
            for (int i=std::max(0,x-1);i<=std::min(side-1,x+1);++i)
                for (int k=head[i+side*j];k>=0;k=next[k]) f(std::size_t(k));
    }
};

// Project the desired displacement onto the convex set allowed by nearby
// footprints. Each constraint bounds approach along a separating normal.
// Stopping is always feasible. On a new violation the closest solution lies
// on that line, where previous constraints reduce to a single interval.
class Motion {
    struct Limit { Vec normal; double clearance; };
    std::array<Limit,capacity> limits_;
    int used_=0;
    Vec desired_,allowed_;
    double step_;
public:
    Motion(Vec desired,double step) : desired_(desired),allowed_(desired),step_(step) {}
    void avoid(Vec offset,double separation,Vec otherStep={}) {
        const double distance=std::hypot(offset.x,offset.z);
        Vec n=offset*(1./distance);
        const double slack=std::max(0.,distance-separation-n.dot(otherStep)-1e-10);
        if (slack>step_) return;
        if (n.dot(allowed_) < -slack) {
            Vec tangent{-n.z,0,n.x},base=n*(-slack);
            double hi=std::numeric_limits<double>::infinity(),lo=-hi;
            for (int i=0;i<used_;++i) {
                const auto &[normal,clearance]=limits_[i];
                const double a=normal.dot(tangent), b=-clearance-normal.dot(base);
                if (a>0) lo=std::max(lo,b/a);
                if (a<0) hi=std::min(hi,b/a);
            }
            allowed_=lo<=hi ? base+tangent*std::clamp(tangent.dot(desired_),lo,hi) : Vec{};
        }
        limits_[used_++]={n,slack};
    }
    Vec move() const {
        // A roundoff-sized correction is safe toward the feasible origin.
        double length=std::hypot(allowed_.x,allowed_.z);
        if (!std::isfinite(length)) return {};
        auto result=length>step_?allowed_*(step_/length):allowed_;
        for (int i=0;i<used_;++i)
            if (limits_[i].normal.dot(result)<-limits_[i].clearance-1e-12) return {};
        return result;
    }
};

} // namespace

CrowdSimulation::CrowdSimulation(const CrowdSettings &settings) : settings_(settings) {
    if (settings.prototype.empty() || settings.prototype.size()>1024 ||
        settings.prototype.find_first_not_of(" \t\r\n")==std::string::npos ||
        settings.prototype.find('\0')!=std::string::npos ||
        !settings.count || settings.count>capacity ||
        !(settings.radius>=.10 && settings.radius<=.18 && settings.speed>=.7 && settings.speed<=2.2 &&
          settings.gap>=.9 && settings.gap<=3.4))
        throw std::invalid_argument("Invalid crowd prototype, count, radius, speed or opening.");
    reset();
}

void CrowdSimulation::reset() {
    tick_=0;
    agents_.clear();
    goals_.clear();
    const auto &s=settings_;
    agents_.reserve(s.count);
    goals_.reserve(s.count);
    std::uint64_t seed=s.seed;
    // SplitMix64 in stable ID order. The minimum spacing including jitter
    // exceeds the largest accepted footprint diameter.
    auto jitter=[&] {
        auto v=(seed+=0x9e3779b97f4a7c15ULL);
        v=(v^(v>>30))*0xbf58476d1ce4e5b9ULL;
        v=(v^(v>>27))*0x94d049bb133111ebULL;
        return .035*(double((v^(v>>31))>>11)*0x1p-52-1.);
    };
    for (std::size_t i=0;i<s.count;++i) {
        const double row=i/8;
        const double z=.45*(.5+((i%8)/2))*(i%2?-1:1)+jitter();
        Vec start{-1.15-.45*row+jitter(),s.radius,z};
        agents_.push_back({i+1,start,{},true});
        goals_.push_back({4.30-.45*row,s.radius,z});
    }
}

void CrowdSimulation::step() {
    const auto &s=settings_;
    const double stride=s.speed/simulationHz,edge=s.gap*.5;
    const Neighborhood neighbors(agents_);
    // Stable ID priority lets a leader release space for followers. Both
    // agents use the same separating line from the start of the tick, so
    // linear interpolation between their snapshots also stays collision free.
    std::array<Vec,capacity> displacements{};
    for (std::size_t i=0;i<agents_.size();++i) {
        auto &agent=agents_[i];
        const auto p=agent.position;
        Vec target=goals_[i];
        if (p.x<s.radius) {
            const double opening=edge-s.radius-.025;
            // Aim into the opening before reaching the posts. Agents already
            // near the wall sidestep rather than pressing into a jamb.
            const double approach=std::abs(p.z)>opening+.01 ? -3*s.radius : 0.;
            target.x=std::max(approach,p.x+stride);
            target.z=std::clamp(p.z,-opening,opening);
        }
        auto delta=target-p;
        const double d=std::hypot(delta.x,delta.z);
        if (d>stride) delta=delta*(stride/d);
        Motion motion(delta,stride);
        // The closest point on either half-wall defines its support plane.
        // At most one wall can be within reach for the permitted openings.
        const double closest=std::copysign(std::max(std::abs(p.z),edge),p.z);
        motion.avoid({p.x,0,p.z-closest},s.radius);
        neighbors.visit(p,[&](std::size_t j) {
            if (i!=j) motion.avoid(p-agents_[j].position,2*s.radius,displacements[j]);
        });
        displacements[i]=motion.move();
    }
    for (std::size_t i=0;i<agents_.size();++i) {
        auto &agent=agents_[i];
        agent.position=agent.position+displacements[i];
        agent.velocity=displacements[i]*simulationHz;
    }
    ++tick_;
}

InstanceSnapshot CrowdSimulation::evaluate(int tick) {
    if (tick<0 || tick>5*simulationHz) throw std::invalid_argument("Choose a crowd tick from 0 to 600.");
    if (tick<tick_) reset();
    while (tick_ < tick) step();
    return {tick_,settings_.prototype,agents_};
}

} // namespace studio
