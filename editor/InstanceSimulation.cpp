#include "InstanceSimulation.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace studio {
namespace {

void validate(const ParticleEmitter &e,int tick) {
    if (e.prototype.empty() || e.prototype.size()>1024 ||
        e.prototype.find_first_not_of(" \t\r\n")==std::string::npos ||
        e.prototype.find('\0')!=std::string::npos)
        throw std::invalid_argument("Choose a named prototype.");
    if (!e.count || e.count>maxParticleCount || tick<0 || tick>maxSimulationTick ||
        e.intervalTicks<0 || e.intervalTicks>maxSimulationTick)
        throw std::invalid_argument("Invalid particle count, emission interval or simulation tick.");
    auto inside=[](double v,double lo,double hi) { return v>=lo && v<=hi; };
    auto vector=[&](Vec v,double lo,double hi) {
        return inside(v.x,lo,hi) && inside(v.y,lo,hi) && inside(v.z,lo,hi);
    };
    if (!vector(e.origin,-1e6,1e6) || !vector(e.velocity,-1e4,1e4) || !vector(e.spread,0,1e4) ||
        !inside(e.radius,1e-6,1e4) || e.origin.y<e.radius || !inside(e.gravity,.001,1e3) ||
        !inside(e.restitution,0,1))
        throw std::invalid_argument("Invalid particle parameters or emitter below the floor.");
}

// Address SplitMix64 directly by birth ordinal and axis. No random stream
// or implementation-dependent distribution has to be replayed when seeking.
double offset(std::uint64_t seed,std::uint64_t lane) {
    auto x=seed+0x9e3779b97f4a7c15ULL*(lane+1);
    x=(x^(x>>30))*0xbf58476d1ce4e5b9ULL;
    x=(x^(x>>27))*0x94d049bb133111ebULL;
    x^=x>>31;
    return double(x>>11)*0x1p-52-1.;
}

struct Vertical { double y, vy; bool grounded; };

Vertical flight(const ParticleEmitter &e,double vy,double age) {
    const double h=e.origin.y-e.radius, g=e.gravity, r=e.restitution;
    const double impactSpeed=std::hypot(vy,std::sqrt(2*g*h));
    // Solve h + vy*t - g*t²/2 = 0 without subtracting two nearly equal
    // numbers when the initial velocity points down.
    const double impact=vy<0 ? 2*h/(impactSpeed-vy) : (vy+impactSpeed)/g;
    // A collision exactly on a tick owns its outgoing velocity. Allow for
    // roundoff in the roots and inverse series at these discontinuities.
    const double tolerance=8*std::numeric_limits<double>::epsilon()*age;
    if (age+tolerance<impact)
        return {std::max(e.radius,e.origin.y+age*(vy-.5*g*age)),vy-g*age,false};

    double elapsed=std::max(0.,age-impact);
    double speed=r*impactSpeed;
    const double period=2*speed/g;
    if (period==0) return {e.radius,0,true};
    if (elapsed+tolerance>=period) {
        if (r==1) {
            elapsed=std::fmod(elapsed,period);
            if (elapsed+tolerance>=period) elapsed=0;
        }
        else {
            // Successive arcs last T, T*r, T*r², ... . Skip straight to
            // the current arc, including the finite end of the whole series.
            const double end=period/(1-r);
            if (elapsed+tolerance>=end) return {e.radius,0,true};
            const double logR=std::log(r);
            double n=std::floor(std::log1p(-elapsed/end)/logR);
            auto start=[&](double k) { return -end*std::expm1(k*logR); };
            if (start(n+1)<=elapsed+tolerance) ++n;
            elapsed=std::max(0.,elapsed-start(n));
            speed*=std::exp(n*logR);
        }
    }
    if (elapsed<=tolerance) elapsed=0;
    return {std::max(e.radius,e.radius+elapsed*(speed-.5*g*elapsed)),speed-g*elapsed,false};
}

} // namespace

InstanceSnapshot evaluateParticles(const ParticleEmitter &e,int tick) {
    validate(e,tick);
    const auto count=e.intervalTicks ? std::min(e.count,std::size_t(tick/e.intervalTicks)+1) : e.count;
    std::vector<EvaluatedInstance> instances;
    instances.reserve(count);
    for (std::size_t i=0;i<count;++i) {
        const double age=double(tick-int(i)*e.intervalTicks)/simulationHz;
        const Vec v=e.velocity+Vec{e.spread.x*offset(e.seed,3*i),
                                   e.spread.y*offset(e.seed,3*i+1),
                                   e.spread.z*offset(e.seed,3*i+2)};
        const auto y=flight(e,v.y,age);
        instances.push_back({i+1,{e.origin.x+age*v.x,y.y,e.origin.z+age*v.z},
                             {v.x,y.vy,v.z},y.grounded});
    }
    return {tick,e.prototype,std::move(instances)};
}

} // namespace studio
