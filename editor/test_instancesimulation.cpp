#include "InstanceSimulation.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace studio;
namespace {

void check(bool ok,const char *why) { if (!ok) throw std::runtime_error(why); }
bool near(double a,double b) { return std::abs(a-b)<1e-11; }
bool same(Vec a,Vec b) { return a.x==b.x && a.y==b.y && a.z==b.z; }
bool same(const EvaluatedInstance &a,const EvaluatedInstance &b) {
    return a.id==b.id && same(a.position,b.position) && same(a.velocity,b.velocity) && a.grounded==b.grounded;
}

void trajectories() {
    ParticleEmitter e;
    e.prototype="Copper";
    e.count=1;
    e.origin={-1,1.25,3};
    e.velocity={2,0,-4};
    e.spread={};
    e.gravity=2;
    e.radius=.25;
    e.restitution=.5;
    auto at=[&](int tick) { return evaluateParticles(e,tick).instances.at(0); };
    auto p=at(60);
    check(same(p.position,{0,1,1}) && same(p.velocity,{2,-1,-4}) && !p.grounded,"Free flight");
    p=at(120);
    check(same(p.position,{1,.25,-1}) && same(p.velocity,{2,1,-4}) && !p.grounded,"First impact");
    check(near(at(180).position.y,.5) && near(at(180).velocity.y,0),"Rebound apex");
    check(near(at(240).velocity.y,.5) && near(at(300).velocity.y,.25),"Repeated impacts");
    check(!at(359).grounded && at(360).grounded,"Exact geometric settling time");
    p=at(maxSimulationTick);
    check(p.grounded && p.position.y==e.radius && same(p.velocity,{2,0,-4}),"Frictionless rest");

    e.restitution=1;
    check(same(at(360).velocity,{2,2,-4}) && near(at(480).position.y,1.25),"Elastic bounce");
    e.restitution=0;
    check(at(120).grounded && same(at(120).velocity,{2,0,-4}),"Inelastic impact");

    // The particle hits between ticks and uses all the time left in the tick.
    e.origin.y=e.radius+.5;
    e.restitution=.5;
    const double t=1.-std::sqrt(.5);
    p=at(120);
    check(near(p.position.y,e.radius+t*(std::sqrt(.5)-t)) &&
          near(p.velocity.y,std::sqrt(.5)-2*t),"Rounded impact to a frame boundary");
    e.origin.y=e.radius;
    e.velocity.y=-4;
    check(at(0).velocity.y==2,"Downward launch at contact");
    e.velocity.y=2;
    check(at(0).velocity.y==2 && at(120).position.y>e.radius,"Upward launch at contact");
    e.velocity.y=0;
    check(at(0).grounded && at(1).grounded,"Static contact");
    // The logarithmic inverse of the arc series can land just below an
    // integer even for exact input times. Check both sides of that tick.
    e.velocity.y=-128;
    e.restitution=9./16;
    check(at(13499).velocity.y<0 && near(at(13500).velocity.y,22.78125) &&
          at(13500).position.y==e.radius,"Wrong velocity at later impact");
}

void replay() {
    ParticleEmitter e;
    e.prototype="Stone";
    auto birth=evaluateParticles(e,0);
    check(birth.instances.size()==1 && birth.instances[0].id==1 && birth.prototype==e.prototype,"First birth");
    auto s=evaluateParticles(e,121);
    check(s.tick==121 && s.instances.size()==61,"Emission schedule");
    for (int t=0;t<=600;++t) {
        auto current=evaluateParticles(e,t);
        for (std::size_t i=0;i<current.instances.size();++i) {
            const auto &p=current.instances[i];
            check(p.id==i+1 && p.position.y>=e.radius,"Identity or floor penetration");
            if (int(i)*e.intervalTicks==t) check(same(p.position,e.origin),"Birth position");
        }
    }
    e.count=80;
    auto rewound=evaluateParticles(e,121);
    for (std::size_t i=0;i<s.instances.size();++i)
        check(same(s.instances[i],rewound.instances.at(i)),"Seek, order or capacity changed replay");
    ++e.seed;
    check(!same(birth.instances[0].velocity,evaluateParticles(e,0).instances[0].velocity),"Seed ignored");
    e.intervalTicks=0;
    auto burst=evaluateParticles(e,0);
    check(burst.instances.size()==e.count && !same(burst.instances[0].velocity,burst.instances[1].velocity),
          "Burst emission or independent sample");
    e.restitution=std::nextafter(1.,0.);
    auto late=evaluateParticles(e,maxSimulationTick);
    for (const auto &p:late.instances)
        check(p.position.y>=e.radius && std::isfinite(p.position.y) && std::isfinite(p.velocity.y),
              "Unstable near-elastic flight");
}

void invalidInputs() {
    ParticleEmitter e;
    auto reject=[](ParticleEmitter emitter,int tick=0) {
        try { evaluateParticles(emitter,tick); }
        catch (const std::invalid_argument &) { return; }
        throw std::runtime_error("Accepted invalid emitter or time");
    };
    reject(e);
    e.prototype="Mesh";
    reject(e,-1);
    reject(e,maxSimulationTick+1);
    auto bad=[&](auto edit) { auto copy=e; edit(copy); reject(copy); };
    bad([](auto &v){ v.count=0; });
    bad([](auto &v){ v.count=maxParticleCount+1; });
    bad([](auto &v){ v.intervalTicks=-1; });
    bad([](auto &v){ v.origin.y=v.radius/2; });
    bad([](auto &v){ v.radius=0; });
    bad([](auto &v){ v.gravity=0; });
    bad([](auto &v){ v.restitution=1.01; });
    bad([](auto &v){ v.restitution=-.1; });
    bad([](auto &v){ v.spread.z=-1; });
    bad([](auto &v){ v.velocity.x=std::numeric_limits<double>::infinity(); });
    bad([](auto &v){ v.origin.z=std::numeric_limits<double>::quiet_NaN(); });
}
} // namespace

int main() {
    trajectories();
    replay();
    invalidInputs();
    std::cout<<"Instance simulation tests passed\n";
}
