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

void replay() {
    CrowdSettings settings{"Copper"};
    CrowdSimulation simulation(settings),direct(settings);
    const auto start=simulation.evaluate(0);
    simulation.evaluate(116);
    const auto middle=simulation.evaluate(271);
    simulation.evaluate(600);
    identical(middle,simulation.evaluate(271));
    identical(middle,direct.evaluate(271));
    identical(start,simulation.evaluate(0));
    ++settings.seed;
    const auto other=CrowdSimulation(settings).evaluate(0);
    check(!same(other.instances.front().position,start.instances.front().position),"Seed ignored");
}

// Check all pairs independently of the spatial bins, including the exact
// closest approach during linear interpolation between adjacent snapshots.
int traverse(const CrowdSettings &s) {
    CrowdSimulation simulation(s);
    auto prior=simulation.evaluate(0).instances;
    int crossed=0;
    for (int t=0;t<=600;++t) {
        auto frame=simulation.evaluate(t);
        check(frame.prototype==s.prototype && frame.instances.size()==s.count && frame.tick==t,"Recipe mismatch");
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
            check(std::hypot(p.x,std::max(0.,s.gap*.5-std::abs(p.z)))>=s.radius-1e-12,"Wall penetration");
            if (p.x>=0 && prior[i].position.x<0) check(std::abs(p.z)<s.gap/2,"Missed doorway");
            for (std::size_t j=0;j<i;++j) {
                const auto offset=prior[i].position-prior[j].position;
                const auto relative=(p-frame.instances[j].position)-offset;
                const auto norm=relative.dot(relative);
                const double u=norm>0 ? std::clamp(-offset.dot(relative)/norm,0.,1.) : 0.;
                const auto near=offset+relative*u;
                check(near.dot(near)>=4*s.radius*s.radius-1e-12,"Agents intersect");
            }
        }
        prior=frame.instances;
    }
    return crossed;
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
    replay();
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
