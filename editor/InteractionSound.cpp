#include "InteractionSound.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace studio {
namespace {
constexpr double w=stageScreenHalfWidth, h=stageScreenHalfDepth;
struct Corner { double x,z; };
constexpr Corner corners[]={{-w,-h},{-w,h},{w,h},{w,-h}};

// Either outward half-plane of a corner admits a clear segment to it.
bool visible(const StageSeat &s,Corner c) {
    return (s.x-c.x)*c.x>=0 || (s.z-c.z)*c.z>=0;
}

double aroundSide(const StageSeat &a,const StageSeat &b) {
    // Shortest horizontal path via a corner or two adjacent corners.
    // Unfold it to a straight, sloping line between the mouth and ear.
    double best=std::numeric_limits<double>::infinity();
    for (auto i:corners) for (auto j:corners) {
        if ((i.x!=j.x && i.z!=j.z) || !visible(a,i) || !visible(b,j)) continue;
        double path=std::hypot(a.x-i.x,a.z-i.z)+std::hypot(i.x-j.x,i.z-j.z)
                   +std::hypot(b.x-j.x,b.z-j.z);
        best=std::min(best,path);
    }
    return std::hypot(best,stageEyeY-stageMouthY);
}
} // namespace

InteractionSound interactionSound(const InteractionStage &stage,int listener) {
    const auto &a=stage.seats.at(stage.speaker), &b=stage.seats.at(listener);
    const double dx=b.x-a.x,dz=b.z-a.z,span=std::hypot(dx,dz);
    if (!std::isfinite(span) || span<=2*stageHeadRadius)
        throw std::invalid_argument("Choose distinct, separated seats.");
    constexpr double rise=stageEyeY-stageMouthY;
    static_assert(rise>0 && stageMouthY>stageScreenBottom);
    InteractionSound result;
    result.distance=std::hypot(span,rise);
    if (!stage.dividerCm) return result;
    const double top=stage.dividerTop();
    if (!(top>stageScreenBottom && top<=stageScreenTop))
        throw std::invalid_argument("Divider height outside the stage.");

    // Clip the finite segment against the divider footprint. A tangent
    // that never enters the interior has no obstruction in this model.
    double enter=0,exit=1;
    auto clip=[&](double start,double delta,double extent) {
        if (delta==0) return std::abs(start)<extent;
        const double t0=(-extent-start)/delta,t1=(extent-start)/delta;
        enter=std::max(enter,std::min(t0,t1));
        exit=std::min(exit,std::max(t0,t1));
        return enter<exit;
    };
    if (!clip(a.x,dx,w) || !clip(a.z,dz,h) || stageMouthY+rise*enter>=top)
        return result;
    result.blocked=true;

    // Top route in the vertical plane of the two seats. When the ear
    // clears the top, a ray from the first edge can go straight to it.
    // The table closes the underside of the divider.
    const double last=stageEyeY>=top?enter:exit;
    const double above=std::hypot(span*enter,top-stageMouthY)+span*(last-enter)
                      +std::hypot(span*(1-last),stageEyeY-top);
    const double around=aroundSide(a,b);
    result.overTop=above<=around;
    result.detour=std::max(0.0,std::min(above,around)-result.distance);

    // A bounded, single-band heuristic for speech energy. Growing excess
    // path length in wavelengths reduces the diffracted contribution. The
    // leakage floor limits loss to 20 dB. No phase or room reflections.
    const double fresnel=2*result.detour*speechProxyHz/soundSpeed;
    const double energy=soundLeakEnergy+(1-soundLeakEnergy)/(1+soundFresnelScale*fresnel);
    result.lossDb=-10*std::log10(energy);
    return result;
}
} // namespace studio
