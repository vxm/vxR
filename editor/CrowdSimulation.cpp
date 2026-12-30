#include "CrowdSimulation.h"
#include "YieldWeights.h"
#include "BenefitWeights.h"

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

    template<class F> void visit(Vec p,F f,int cells=1) const {
        const auto x=cellIndex(p.x),z=cellIndex(p.z);
        for (int j=std::max(0,z-cells);j<=std::min(side-1,z+cells);++j)
            for (int i=std::max(0,x-cells);i<=std::min(side-1,x+cells);++i)
                for (int k=head[i+side*j];k>=0;k=next[k]) f(std::size_t(k));
    }
};

// Local observations use the preferred direction as the longitudinal axis.
// Reflect the transverse axis towards the door center. Pool threats rather
// than passing agent IDs, solver priority or a variable length neighbor list.
void observe(CrowdDecision &d,const CrowdSettings &s,const Neighborhood &neighbors,
             const std::vector<EvaluatedInstance> &agents,std::size_t i) {
    const auto p=agents[i].position;
    const double stride=s.speed/simulationHz;
    const Vec forward=d.desired*(1./stride);
    const double direction=s.direction(i+1);
    const Vec inward=Vec{-forward.z,0,forward.x}*((p.z<0?1.:-1.)*direction);
    auto &x=d.input;
    x[0]=(s.radius-.14)/.04;
    x[1]=(s.speed-1.45)/.75;
    x[2]=std::clamp(-p.x*direction/2.,-1.,1.);
    x[3]=std::clamp((std::abs(p.z)+s.radius-.5*s.gap)/(4*s.radius),-1.,1.);
    x[4]=std::abs(forward.z);
    x[5]=(s.gap-2.15)/1.25;
    const double diameter=2*s.radius;
    // 100 ms of relative motion can bring initially distant discs together
    // (up to .36 + .44 units). Use a wider search than the contact pass.
    neighbors.visit(p,[&](std::size_t j) {
        if (j==i) return;
        const auto offset=agents[j].position-p;
        const double r2=offset.dot(offset);
        if (r2>=1.) return;
        const double r=std::sqrt(r2), gap=std::max(0.,r-diameter);
        const auto n=offset*(1./r);
        const double ahead=std::max(0.,forward.dot(n));
        const double side=inward.dot(n);
        const double closing=forward.dot(n)-agents[j].velocity.dot(n)/s.speed;
        const double near=1./(1.+gap/diameter);
        x[6]=std::max(x[6],near*ahead);
        x[7]=std::max(x[7],near*side);
        x[8]=std::max(x[8],-near*side);
        x[9]=std::max(x[9],std::max(0.,ahead-gap/stride));
        x[10]=std::max(x[10],std::clamp(closing-gap/(s.speed*.1),0.,1.)*ahead);
        x[11]=std::max(x[11],std::clamp(closing-gap/(s.speed*.025),0.,1.)*ahead);
        x[12]+=near*near/6.;
        x[13]=std::max(x[13],near*std::max(0.,-forward.dot(n)));
    },2);
}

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

CrowdSimulation::CrowdSimulation(const CrowdSettings &settings,CrowdPolicy policy,const std::vector<int> &plan)
    : settings_(settings),policy_(policy) {
    if (settings.prototype.empty() || settings.prototype.size()>1024 ||
        settings.prototype.find_first_not_of(" \t\r\n")==std::string::npos ||
        settings.prototype.find('\0')!=std::string::npos ||
        !settings.count || settings.count>capacity ||
        !(settings.radius>=.10 && settings.radius<=.18 && settings.speed>=.7 && settings.speed<=2.2 &&
          settings.gap>=.9 && settings.gap<=3.4))
        throw std::invalid_argument("Invalid crowd prototype, count, radius, speed or opening.");
    if (policy!=CrowdPolicy::Rules && policy!=CrowdPolicy::Neural && policy!=CrowdPolicy::NoHistory &&
        policy!=CrowdPolicy::Cooperative && policy!=CrowdPolicy::Planned)
        throw std::invalid_argument("Unknown crowd steering policy.");
    if (!plan.empty()) {
        if (policy!=CrowdPolicy::Planned || plan.size()!=offerCount)
            throw std::invalid_argument("Incomplete crowd plan.");
        for (std::size_t i=0;i<plan.size();++i) {
            if (plan[i]<0 || std::size_t(plan[i])>settings.count) throw std::invalid_argument("Invalid agent ID.");
            plan_[i]=plan[i];
        }
    }
    reset();
}

void CrowdSimulation::reset() {
    tick_=0;
    choices_.clear();
    remaining_=0;
    braking_=0;
    benefitScore_=0;
    metrics_={};
    memory_.assign(settings_.count,{});
    decisions_.assign(settings_.count,{});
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
        if (s.opposing) {
            // Stagger the two incoming files around the center. Inner agents
            // must change line before entering, outer agents merge at the jamb.
            const double dir=s.direction(i+1), flank=i%2?-1.:1.;
            const double lane=(i%8)/2;
            const double z=flank*(.45*lane-.09)+jitter();
            Vec start{dir*(-1.15-.45*row+jitter()),s.radius,z};
            agents_.push_back({i+1,start,{},true});
            goals_.push_back({dir*(4.30-.45*row),s.radius,flank*(.20+.45*lane)});
            continue;
        }
        const double z=.45*(.5+((i%8)/2))*(i%2?-1:1)+jitter();
        Vec start{-1.15-.45*row+jitter(),s.radius,z};
        agents_.push_back({i+1,start,{},true});
        goals_.push_back({4.30-.45*row,s.radius,z});
    }
}

void CrowdSimulation::step() {
    const auto &s=settings_;
    if (!probe_ && (policy_==CrowdPolicy::Cooperative || policy_==CrowdPolicy::Planned)
        && tick_<=lastOfferStart && tick_%offerInterval==0) choose();
    const double stride=s.speed/simulationHz,edge=s.gap*.5;
    const Neighborhood neighbors(agents_);
    // Finish every observation and proposal before resolving any contacts.
    for (std::size_t i=0;i<agents_.size();++i) {
        auto &agent=agents_[i];
        const auto p=agent.position;
        const double dir=s.direction(i+1);
        Vec target=goals_[i];
        if (dir*p.x<s.radius) {
            const double opening=edge-s.radius-.025;
            // Aim into the opening before reaching the posts. Agents already
            // near the wall sidestep rather than pressing into a jamb.
            if (s.opposing) {
                const double flank=i%2?-1.:1.;
                target.z=flank*std::clamp(flank*p.z,s.radius+.015,opening);
                const double approach=std::abs(target.z-p.z)>.01?-3*s.radius:0.;
                target.x=dir*std::max(approach,dir*p.x+stride);
            } else {
                const double approach=std::abs(p.z)>opening+.01 ? -3*s.radius : 0.;
                target.x=std::max(approach,p.x+stride);
                target.z=std::clamp(p.z,-opening,opening);
            }
        }
        auto delta=target-p;
        const double d=std::hypot(delta.x,delta.z);
        if (d>stride) delta=delta*(stride/d);
        auto &decision=decisions_[i];
        decision={};
        decision.desired=decision.requested=delta;
        if (dir*p.x>=s.radius) continue;
        decision.eligible=true;
        if (remaining_ && braking_==i+1) {
            decision.brake=.4;
            decision.requested=delta*(1.-decision.brake);
            decision.probability=benefitScore_;
        }
        if (probe_) continue;
        observe(decision,s,neighbors,agents_,i);
        const auto &past=memory_[i].recent;
        if (policy_!=CrowdPolicy::NoHistory)
            std::copy(past.begin(),past.end(),decision.input.begin()+14);
        if (policy_!=CrowdPolicy::Neural && policy_!=CrowdPolicy::NoHistory) continue;
        double score=yieldnet::predict(policy_==CrowdPolicy::Neural?yieldnet::full:yieldnet::instant,decision.input);
        if (!std::isfinite(score) || score<0 || score>1) {
            decision.fallback=true;
            ++metrics_.fallbacks;
            continue;
        }
        decision.probability=score;
        // Keep the existing heading. Do not brake a solitary agent.
        if (decision.input[6]>0) {
            decision.brake=.40*std::max(0.,(score-.50)/.50);
            decision.requested=delta*(1.-decision.brake);
        }
    }
    // Stable ID priority lets a leader release space for followers. Both
    // agents use the same separating line from the start of the tick, so
    // linear interpolation between their snapshots also stays collision free.
    std::array<Vec,capacity> displacements{};
    for (std::size_t i=0;i<agents_.size();++i) {
        const auto p=agents_[i].position;
        Motion motion(decisions_[i].requested,stride);
        // The closest point on either half-wall defines its support plane.
        // At most one wall can be within reach for the permitted openings.
        const double closest=std::copysign(std::max(std::abs(p.z),edge),p.z);
        motion.avoid({p.x,0,p.z-closest},s.radius);
        neighbors.visit(p,[&](std::size_t j) {
            if (i!=j) motion.avoid(p-agents_[j].position,2*s.radius,displacements[j]);
        });
        displacements[i]=motion.move();
    }
    metrics_.through=metrics_.left=metrics_.right=0;
    for (std::size_t i=0;i<agents_.size();++i) {
        auto &agent=agents_[i];
        agent.position=agent.position+displacements[i];
        agent.velocity=displacements[i]*simulationHz;
        const auto dir=s.direction(i+1);
        if (dir*agent.position.x>=s.radius) {
            ++metrics_.through;
            ++(dir>0?metrics_.right:metrics_.left);
        }
        auto &d=decisions_[i];
        d.accepted=displacements[i];
        if (!d.eligible) continue;
        const double norm=d.requested.dot(d.requested);
        d.forcedLoss=norm>0?std::clamp(1.-d.accepted.dot(d.requested)/norm,0.,1.):0.;
        auto &memory=memory_[i];
        auto &recent=memory.recent;
        recent[0]=d.forcedLoss;
        recent[1]+=(d.forcedLoss-recent[1])/6.;
        recent[2]+=(d.forcedLoss-recent[2])/24.;
        const bool waiting=d.accepted.dot(d.accepted)<.01*stride*stride;
        recent[3]+=(double(waiting)-recent[3])/12.;
        ++metrics_.approachSteps;
        const auto correction=d.requested-d.accepted;
        const double distance=std::hypot(correction.x,correction.z);
        metrics_.corrections+=distance>.05*stride;
        metrics_.correctionDistance+=distance;
        metrics_.brakeDistance+=stride*d.brake;
        metrics_.yields+=d.brake>0;
        if (waiting) {
            ++memory.waitingTicks;
            metrics_.waitSeconds+=1./simulationHz;
            metrics_.worstWait=std::max(metrics_.worstWait,double(memory.waitingTicks)/simulationHz);
        }
    }
    if (remaining_) --remaining_;
    ++tick_;
}

std::vector<YieldOffer> CrowdSimulation::offers() const {
    if (tick_>lastOfferStart || tick_%offerInterval || remaining_) return {};
    const auto &s=settings_;
    auto distance=[&](std::size_t i){ return s.radius-s.direction(i+1)*agents_[i].position.x; };
    std::vector<std::size_t> candidates;
    for (std::size_t i=0;i<s.count;++i)
        if (distance(i)>0 && distance(i)<s.speed*benefitTicks/simulationHz) candidates.push_back(i);
    if (candidates.size()<2) return {};
    std::stable_sort(candidates.begin(),candidates.end(),[&](auto a,auto b){return distance(a)<distance(b);});
    if (candidates.size()>8) candidates.resize(8);

    // A disposable rules step captures only the pre-motion features. No
    // crossing outcome or current solver response enters the learned score.
    auto observation=*this;
    observation.policy_=CrowdPolicy::Rules;
    observation.step();
    auto arrivals=[&](std::size_t actor) {
        auto branch=*this;
        branch.probe_=true;
        branch.remaining_=brakeTicks;
        branch.braking_=actor;
        std::array<int,capacity> first{};
        for (int t=1;t<=benefitTicks;++t) {
            branch.step();
            for (std::size_t i=0;i<s.count;++i)
                if (!first[i] && s.direction(i+1)*branch.agents_[i].position.x>=s.radius) first[i]=t;
        }
        return first;
    };
    const auto baseline=arrivals(0);
    std::vector<YieldOffer> result;
    for (auto i:candidates) {
        auto &proposal=observation.decisions_[i];
        if (proposal.input[12]==0) continue;
        auto &o=result.emplace_back();
        o.tick=tick_+1;
        o.actor=i+1;
        o.input=proposal.input;
        // Direct observations of traffic, heading and remaining distance.
        o.input[2]=distance(i)/(s.speed*benefitTicks/simulationHz);
        o.input[13]=s.opposing?1.:0.;
        o.score=yieldnet::predict(yieldnet::benefit,o.input);
        const auto alternative=arrivals(o.actor);
        o.actorObserved=baseline[i] && alternative[i];
        for (std::size_t j=0;j<s.count;++j) {
            if (distance(j)<=0) continue;
            const int a=baseline[j],b=alternative[j];
            const int delta=(a?a:benefitTicks)-(b?b:benefitTicks);
            o.net+=delta;
            o.helped+=delta>0;
            o.hurt+=delta<0;
            o.censored+=!a || !b;
            if (i==j) o.cost=-delta;
            else if (a && b && delta>o.gain) {
                o.gain=delta;
                o.other=j+1;
                o.before=a;
                o.after=b;
            }
        }
    }
    std::stable_sort(result.begin(),result.end(),[](auto &a,auto &b){return a.score>b.score;});
    return result;
}

void CrowdSimulation::schedule(int actor) {
    if (policy_!=CrowdPolicy::Planned || tick_>lastOfferStart || tick_%offerInterval ||
        actor<0 || std::size_t(actor)>settings_.count)
        throw std::invalid_argument("Invalid crowd planning step.");
    plan_[tick_/offerInterval]=actor;
}

void CrowdSimulation::choose() {
    const auto options=offers();
    CrowdChoice &choice=choices_.emplace_back();
    choice.tick=tick_+1;
    choice.considered=int(options.size());
    const auto requested=std::size_t(plan_[tick_/offerInterval]);
    for (const auto &o:options) {
        if (!o.useful()) continue;
        ++choice.qualified;
        if (policy_==CrowdPolicy::Planned && o.actor!=requested) continue;
        if (!choice.selected.actor) choice.selected=o;
    }
    if (!choice.selected.actor) {
        if (requested) throw std::invalid_argument("Plan no longer matches a verified yield.");
        return;
    }
    braking_=choice.selected.actor;
    benefitScore_=choice.selected.score;
    remaining_=brakeTicks;
}

std::optional<LossWindow> CrowdSimulation::inspectLoss(std::size_t id) const {
    if (id>settings_.count || !tick_ || tick_+yieldHorizon-1>5*simulationHz) return {};
    CrowdSimulation replay=*this;
    LossWindow result{};
    for (int i=0;i<yieldHorizon;++i) {
        if (i) replay.step();
        const auto first=id?id-1:0, end=id?id:settings_.count;
        for (auto j=first;j<end;++j) {
            const auto &d=replay.decisions_[j];
            result.forced[i]+=d.forcedLoss;
            // The solver removes a fraction of the already shortened step.
            // Measure against the original heading and stride for total loss.
            const double norm=d.desired.dot(d.desired);
            if (d.eligible && norm>0)
                result.total[i]+=std::clamp(1.-d.accepted.dot(d.desired)/norm,0.,1.);
        }
        result.forced[i]/=end-first;
        result.total[i]/=end-first;
    }
    return result;
}

InstanceSnapshot CrowdSimulation::evaluate(int tick) {
    if (tick<0 || tick>5*simulationHz) throw std::invalid_argument("Choose a crowd tick from 0 to 600.");
    if (tick<tick_) reset();
    while (tick_ < tick) step();
    return {tick_,settings_.prototype,agents_};
}

} // namespace studio
