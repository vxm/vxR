#include "CrowdSimulation.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace studio;
namespace {
constexpr int endTick=5*simulationHz;
constexpr double tolerance=1e-11;
void check(bool ok,const char *why) { if (!ok) throw std::runtime_error(why); }

// Test swept footprints independently of the solver's bins and priorities.
// Pair motion reduces to the minimum distance of a segment from the origin.
void clearSegment(Vec a,Vec b,double radius) {
    const auto delta=b-a;
    const double norm=delta.dot(delta);
    const double t=norm>0?std::clamp(-a.dot(delta)/norm,0.,1.):0;
    const auto near=a+delta*t;
    check(near.dot(near)>=(radius-tolerance)*(radius-tolerance),"Swept footprint overlap");
}

void clearWall(Vec a,Vec b,const CrowdSettings &s) {
    const double edge=s.gap*.5;
    // Test endpoints against the half-walls, a possible crossing of the wall
    // plane, then the closest approach to either end of the opening.
    for (auto p:{a,b})
        check(std::hypot(p.x,std::max(0.,edge-std::abs(p.z)))>=s.radius-tolerance,"Hit wall");
    if (a.x*b.x<0) {
        const double z=a.z+(b.z-a.z)*(-a.x/(b.x-a.x));
        check(std::abs(z)<=edge-s.radius+tolerance,"Crossed outside gap");
    }
    for (double z:{-edge,edge}) {
        const Vec post{0,s.radius,z};
        clearSegment(a-post,b-post,s.radius);
    }
}

void compare(const InstanceSnapshot &a,const InstanceSnapshot &b,bool mirror) {
    check(a.tick==b.tick && a.instances.size()==b.instances.size(),"Snapshot mismatch");
    auto match=[&](Vec u,Vec v) {
        if (mirror) u.x=-u.x;
        return (u-v).length()<=(mirror?1e-9:0.);
    };
    for (std::size_t i=0;i<a.instances.size();++i) {
        const auto &u=a.instances[i], &v=b.instances[i];
        check(u.id==v.id && match(u.position,v.position) && match(u.velocity,v.velocity),
              mirror?"Directional bias under reflection":"Rewind changed trajectory");
    }
}

void traverse(CrowdSettings s,CrowdPolicy policy,bool checkMirror) {
    CrowdSimulation sim(s,policy);
    const auto middle=sim.evaluate(233);
    const auto end=sim.evaluate(endTick);
    auto prior=sim.evaluate(0).instances;
    auto reflected=s;
    reflected.mirror=!s.mirror;
    CrowdSimulation other(reflected,policy);
    std::size_t right=0,left=0;
    for (int tick=0;tick<=endTick;++tick) {
        const auto frame=sim.evaluate(tick);
        check(frame.tick==tick && frame.instances.size()==s.count,"Lost agents or ticks");
        if (tick==middle.tick) compare(frame,middle,false);
        if (tick==end.tick) compare(frame,end,false);
        right=left=0;
        for (std::size_t i=0;i<s.count;++i) {
            const auto &agent=frame.instances[i];
            const auto p=agent.position, q=prior[i].position;
            const int direction=(i%2?-1:1)*(s.mirror?-1:1);
            check(agent.id==i+1 && agent.grounded && p.y==s.radius,"Lost identity or floor contact");
            check(agent.velocity.length()<=s.speed+tolerance,"Speed cap exceeded");
            check((p-q-agent.velocity*(1./simulationHz)).length()<tolerance,"Incorrect velocity");
            if (!tick) check(direction*p.x<=-s.radius,"Incorrect starting side");
            else check(sim.decisions().at(i).eligible==(direction*q.x<s.radius),"Wrong approach direction");
            if (direction*p.x>=s.radius) ++(direction>0?right:left);
            clearWall(q,p,s);
            for (std::size_t j=0;j<i;++j)
                clearSegment(q-prior[j].position,p-frame.instances[j].position,2*s.radius);
        }
        const auto &m=sim.metrics();
        check(m.through==left+right && m.left==left && m.right==right && !m.fallbacks,
              "Crossing or fallback count mismatch");
        if (checkMirror) {
            compare(frame,other.evaluate(tick),true);
            const auto &r=other.metrics();
            check(m.left==r.right && m.right==r.left && m.through==r.through &&
                  m.approachSteps==r.approachSteps && m.yields==r.yields &&
                  std::abs(m.correctionDistance-r.correctionDistance)<1e-8 &&
                  std::abs(m.waitSeconds-r.waitSeconds)<tolerance,"Mirrored outcomes differ");
        }
        prior=frame.instances;
    }
    // A packed single gap may jam. Require traffic in both directions in
    // the mirrored moderate-density cases instead of hard-coding capacity.
    if (checkMirror) check(right && left,"Traffic stalled in one direction");
    std::cout<<"Opposing policy "<<int(policy)<<", seed "<<s.seed<<", gap "<<s.gap
             <<", count "<<s.count<<", cleared right "<<right<<", left "<<left<<'\n';
}
} // namespace

int main() {
    for (auto policy:{CrowdPolicy::Rules,CrowdPolicy::Neural,CrowdPolicy::Cooperative})
        traverse({"Copper",17,.14,1.4,1.6,271828,true,false},policy,true);
    traverse({"Copper",64,.18,2.2,.9,73,true,true},CrowdPolicy::Cooperative,false);
    traverse({"Copper",8,.10,.7,3.4,0,true,true},CrowdPolicy::Rules,true);
}
