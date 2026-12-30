#include "CrowdSimulation.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace studio;
namespace {

void check(bool ok,const char *why) { if (!ok) throw std::runtime_error(why); }
bool same(Vec a,Vec b) { return a.x==b.x && a.y==b.y && a.z==b.z; }

void identical(const InstanceSnapshot &a,const InstanceSnapshot &b) {
    check(a.tick==b.tick && a.prototype==b.prototype && a.instances.size()==b.instances.size(),"Different snapshot");
    for (std::size_t i=0;i<a.instances.size();++i) {
        const auto &u=a.instances[i], &v=b.instances[i];
        check(u.id==v.id && same(u.position,v.position) && same(u.velocity,v.velocity) &&
              u.grounded==v.grounded,"Replay differed");
    }
}

void replay(CrowdPolicy policy) {
    CrowdSettings settings{"Copper",32,.14,1.4,.9,271828};
    CrowdSimulation simulation(settings,policy),direct(settings,policy);
    const auto start=simulation.evaluate(0);
    simulation.evaluate(116);
    const auto middle=simulation.evaluate(271);
    const auto metrics=simulation.metrics();
    const auto decisions=simulation.decisions();
    simulation.evaluate(600);
    identical(middle,simulation.evaluate(271));
    const auto &replayed=simulation.metrics();
    check(metrics.through==replayed.through && metrics.approachSteps==replayed.approachSteps &&
          metrics.corrections==replayed.corrections && metrics.yields==replayed.yields &&
          metrics.waitSeconds==replayed.waitSeconds && metrics.worstWait==replayed.worstWait &&
          metrics.correctionDistance==replayed.correctionDistance && metrics.brakeDistance==replayed.brakeDistance,
          "Different metrics after rewind");
    check(decisions.size()==settings.count && simulation.decisions().size()==settings.count,"Missing decisions");
    for (std::size_t i=0;i<decisions.size();++i) {
        const auto &a=decisions[i], &b=simulation.decisions()[i];
        check(same(a.desired,b.desired) && same(a.requested,b.requested) && same(a.accepted,b.accepted) &&
              a.input==b.input && a.probability==b.probability && a.brake==b.brake &&
              a.forcedLoss==b.forcedLoss && a.eligible==b.eligible && a.fallback==b.fallback,
              "Different decision after rewind");
    }
    identical(middle,direct.evaluate(271));
    identical(simulation.evaluate(380),direct.evaluate(380));
    identical(start,simulation.evaluate(0));
    ++settings.seed;
    const auto other=CrowdSimulation(settings,policy).evaluate(0);
    check(!same(other.instances.front().position,start.instances.front().position),"Seed ignored");
}

// The endpoints can clear the wall even though an interpolated disc hits
// a jamb. Check the whole segment, including a crossing outside the gap.
void wallClearance(Vec a,Vec b,const CrowdSettings &s) {
    if (std::min(a.x,b.x)>=s.radius || std::max(a.x,b.x)<=-s.radius) return;
    const double edge=s.gap*.5;
    check(std::hypot(b.x,std::max(0.,edge-std::abs(b.z)))>=s.radius-1e-12,"Wall penetration");
    const auto step=b-a;
    if (step.x!=0 && a.x*b.x<=0)
        check(std::abs(a.z-step.z*a.x/step.x)<=edge-s.radius+1e-12,"Missed doorway");
    const double norm=step.dot(step);
    if (!norm) return;
    for (double z:{-edge,edge}) {
        const auto offset=Vec{0,s.radius,z}-a;
        const auto near=offset-step*std::clamp(offset.dot(step)/norm,0.,1.);
        check(near.length()>=s.radius-1e-12,"Interpolated contact with jamb");
    }
}

// Check all pairs independently of the spatial bins, including the exact
// closest approach during linear interpolation between adjacent snapshots.
int traverse(const CrowdSettings &s,CrowdPolicy policy=CrowdPolicy::Rules) {
    CrowdSimulation simulation(s,policy);
    auto prior=simulation.evaluate(0).instances;
    int crossed=0;
    bool braked=false;
    for (int t=0;t<=600;++t) {
        auto frame=simulation.evaluate(t);
        check(frame.prototype==s.prototype && frame.instances.size()==s.count && frame.tick==t,"Recipe mismatch");
        const auto &decisions=simulation.decisions();
        if (t) check(decisions.size()==s.count,"Missing steering decisions");
        crossed=0;
        for (std::size_t i=0;i<s.count;++i) {
            const auto &agent=frame.instances[i];
            const auto p=agent.position;
            check(agent.id==i+1 && p.y==s.radius && agent.grounded,"Foot contact or identity changed");
            check(agent.velocity.length()<=s.speed+1e-12,"Speed exceeded");
            check((p-prior[i].position-agent.velocity*(1./simulationHz)).length()<1e-12,"Velocity mismatch");
            check(std::abs(p.x)<5 && std::abs(p.z)<5,"Left the experiment");
            if (t==0) check(p.x<0,"Agent started across wall");
            // Match Studio's counter. The entire disc has to clear the wall.
            if (p.x>=s.radius) ++crossed;
            wallClearance(prior[i].position,p,s);
            if (t) {
                const auto &d=decisions[i];
                check(!d.fallback && d.probability>=0 && d.probability<=1,"Invalid prediction or fallback");
                check(d.brake>=0 && d.brake<=.4,"Braking exceeded the bound");
                check(d.eligible==(prior[i].position.x<s.radius),"Eligibility used a future state");
                if (policy==CrowdPolicy::NoHistory)
                    for (std::size_t k=14;k<d.input.size();++k) check(!d.input[k],"History input leaked");
                check((p-prior[i].position-d.accepted).length()<1e-12,"Wrong accepted motion");
                check(d.desired.length()<=s.speed/simulationHz+1e-12 &&
                      d.requested.length()<=d.desired.length()+1e-12,"Policy accelerated beyond preference");
                check(d.desired.dot(d.requested)>=0 && d.desired.cross(d.requested).length()<1e-12,
                      "Braking changed heading");
                if (policy==CrowdPolicy::Rules || !d.eligible || prior[i].position.x>=s.radius)
                    check(same(d.desired,d.requested),"Unexpected braking");
                if (d.requested.length()+1e-6<d.desired.length()) {
                    check(d.probability>0,"Braking without a prediction");
                    braked=true;
                }
            }
            for (std::size_t j=0;j<i;++j) {
                const auto offset=prior[i].position-prior[j].position;
                const auto relative=(p-frame.instances[j].position)-offset;
                const auto norm=relative.dot(relative);
                const double u=norm>0 ? std::clamp(-offset.dot(relative)/norm,0.,1.) : 0.;
                const auto near=offset+relative*u;
                check(near.dot(near)>=4*s.radius*s.radius-1e-12,"Agents intersect");
            }
        }
        const auto &metrics=simulation.metrics();
        check(metrics.through==std::size_t(crossed) && metrics.fallbacks==0,"Inconsistent crowd metrics");
        check(metrics.correctionPercent()>=0 && metrics.correctionPercent()<=100 &&
              metrics.waitSeconds>=0 && metrics.worstWait>=0,"Out of range crowd metrics");
        prior=frame.instances;
    }
    if (policy!=CrowdPolicy::Rules && s.count==64 && s.gap==.9)
        check(braked,"Dense crowd never requested a yield");
    return crossed;
}

void comparePolicies() {
    const CrowdSettings single{"Copper",1,.14,1.4,.9,271828};
    const CrowdSettings queue{"Copper",64,.14,1.4,.9,271828};
    CrowdSimulation alone(single),rules(queue),full(queue,CrowdPolicy::Neural),noHistory(queue,CrowdPolicy::NoHistory);
    auto start=rules.evaluate(0);
    identical(start,full.evaluate(0));
    identical(start,noHistory.evaluate(0));
    const auto reference=rules.evaluate(240);
    const auto a=full.evaluate(240), b=noHistory.evaluate(240);
    auto distinct=[](const InstanceSnapshot &u,const InstanceSnapshot &v) {
        for (std::size_t i=0;i<u.instances.size();++i)
            if ((u.instances[i].position-v.instances[i].position).length()>1e-6) return true;
        return false;
    };
    check(distinct(a,b) && distinct(a,reference) && distinct(b,reference),"Policies produced the same motion");
    for (auto policy:{CrowdPolicy::Neural,CrowdPolicy::NoHistory}) {
        CrowdSimulation free(single,policy);
        for (int t=0;t<=600;++t) identical(alone.evaluate(t),free.evaluate(t));
        check(traverse(queue,policy)>0,"Learned policy stalled");
        check(traverse({"Copper",64,.18,2.2,.9,73},policy)>0,"Dense flow stalled");
    }
}

void inspection(CrowdPolicy policy) {
    const CrowdSettings s{"Copper",64,.14,1.4,.9,271828};
    CrowdSimulation live(s,policy),reference(s,policy);
    check(!live.inspectLoss(4),"Tick zero has no decision");
    auto frame=live.evaluate(29);
    auto before=live.metrics();
    const auto one=live.inspectLoss(4),all=live.inspectLoss(0);
    check(one && all && !live.inspectLoss(65),"Unexpected inspection availability");
    double mean=0,overall=0;
    for (int i=0;i<yieldHorizon;++i) {
        reference.evaluate(29+i);
        double total=0;
        for (const auto &d:reference.decisions()) total+=d.forcedLoss;
        const auto &d=reference.decisions()[3];
        check(one->forced[i]==d.forcedLoss && all->forced[i]==total/s.count,
              "Diagnostic replay differs from timeline");
        check(std::abs(one->total[i]-(d.brake+(1.-d.brake)*d.forcedLoss))<1e-12,
              "Braking and solver loss double-counted");
        mean+=one->forced[i]/yieldHorizon;
        overall+=one->total[i]/yieldHorizon;
    }
    check((mean>=yieldThreshold)==(policy==CrowdPolicy::Rules),"First bottleneck forecast changed");
    check(policy==CrowdPolicy::Rules?mean==overall:overall>mean,"Voluntary braking ignored");
    check(live.metrics().approachSteps==before.approachSteps &&
          live.decisions()[3].forcedLoss==one->forced.front(),"Inspection mutated live decisions");
    identical(frame,live.evaluate(29));
    identical(live.evaluate(240),reference.evaluate(240));
    live.evaluate(589);
    check(bool(live.inspectLoss(1)),"Last complete window missing");
    live.evaluate(590);
    check(!live.inspectLoss(1),"Partial window reported as complete");
}

void invalid() {
    auto reject=[](CrowdSettings settings,int tick=0) {
        try { CrowdSimulation(settings).evaluate(tick); }
        catch (const std::invalid_argument &) { return; }
        throw std::runtime_error("Accepted invalid crowd settings or time");
    };
    reject({});
    reject({"Mesh"},-1); reject({"Mesh"},601);
    reject({"Mesh",0}); reject({"Mesh",65});
    reject({"Mesh",1,.099}); reject({"Mesh",2,.181});
    reject({"Mesh",2,.15,.69}); reject({"Mesh",2,.15,2.21});
    reject({"Mesh",2,.15,1.4,.89}); reject({"Mesh",2,.15,1.4,3.41});
    reject({"Mesh",2,std::numeric_limits<double>::quiet_NaN()});
}
} // namespace

int main() {
    for (auto policy:{CrowdPolicy::Rules,CrowdPolicy::Neural,CrowdPolicy::NoHistory}) {
        replay(policy);
        inspection(policy);
    }
    comparePolicies();
    invalid();
    check(traverse({"Copper",1,.10,.7,.9,0})==1,"Single transit");
    check(traverse({"Copper"})==32,"Default crowd did not clear");
    check(traverse({"Copper",64,.14,1.4,.9,271828})==48,"Narrow passage regression");
    auto narrow=traverse({"Copper",64,.18,1.4,.9,271828});
    auto wide=traverse({"Copper",64,.18,1.4,3.4,271828});
    check(narrow>0 && narrow<wide && wide==64,"Doorway throughput");
    check(traverse({"Copper",64,.14,2.2,.9,271828})>0,"Fast transit");
    check(traverse({"Copper",64,.10,2.2,3.4,~std::uint64_t(0)})==64,"Blast through goals");
    std::cout<<"Crowd simulation tests passed. Narrow "<<narrow<<", wide "<<wide<<" of 64.\n";
}
