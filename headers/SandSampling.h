#pragma once

#include "Color.h"
#include "Mis.h"
#include <algorithm>
#include <cmath>

namespace vxCore::SandSampling
{
// In a lossless bed the product from leg 16 to k-1 is (80/(k+64))^2.
// Finite expected work even for trapped rays, without an exponential gain.
inline scalar survival(unsigned leg, const Color &weight, bool solarFlight = false)
{
    if (leg < 16) return 1;
    const scalar ratio = (leg+64.)/(leg+65.);
    // A small phase/PDF ratio is expected on a direction aimed at the
    // bright disk. Using it as a survival probability would turn most of
    // those guided paths back into rare unit-weight samples. Retain the
    // length-based limit until the next scatter randomizes the direction.
    const auto peak = std::max({weight.r(), weight.g(), weight.b()});
    return solarFlight && peak > 0 ? ratio*ratio : std::min(ratio*ratio, peak);
}

struct Cone
{
    v3s axis = v3s::constZ;
    scalar cosRadius = 1, probability = 0;

    // PDF divided by the isotropic phase function, both in the mineral.
    scalar relativePdf(const v3s &dir) const
    {
        if (!probability) return 1;
        return 1-probability + (dir.dot(axis) >= cosRadius ? probability*2/(1-cosRadius) : 0);
    }
};

// Solve Snell's law on an isolated spherical grain to aim a proposal, then
// still trace the real packing including contacts, occlusion and Fresnel.
// Offset is the scatter position relative to the grain in units of radius.
// The actual PDF is a cap around the solution in *incident* solid angle.
// No assumption of an unobstructed connection enters the estimator.
inline Cone guide(const v3s &offset, const v3s &sun, scalar sunSolidAngle,
                  scalar eta, unsigned scatterIndex)
{
    const scalar r2 = offset.dot(offset);
    if (!(r2 < 1 && eta > 1 && eta < 2 && sunSolidAngle > 0 && sunSolidAngle < .1))
        return {};
    const scalar cosRadius = Mis::sunCosRadius(6.25*sunSolidAngle);
    if (cosRadius >= 1) return {};
    // Use a summable mixture probability. Even a path that misses every
    // proposal cap has bounded cumulative phase compensation.
    const scalar rate = 1 + scatterIndex/20.;
    const scalar probability = .028/(rate*rate);
    if (r2 < 1e-24) return {sun,cosRadius,probability};
    const scalar r = std::sqrt(r2);
    const auto radial = offset/r;
    const scalar target = std::clamp(radial.dot(sun),-1.,1.);
    const auto lateral = sun-radial*target;
    if (lateral.dot(lateral) < 1e-24) return {sun,cosRadius,probability};

    // c = cos(angle of travel to radial). The impact parameter is
    // r*sqrt(1-c^2). Refract at the forward sphere intersection.
    auto emergent = [&](scalar c) {
        const scalar h2 = r2*(1-c*c);
        const scalar ci = std::sqrt(1-h2);
        const scalar ct = std::sqrt(std::max(0.,1-eta*eta*h2));
        return eta*c + (ct-eta*ci)*(r+(ci-r*c)*c);
    };
    scalar lo = -1, hi = 1;
    if (eta*r > 1)
    {
        // Skip the total internal reflection interval. There can be
        // several solutions. One bracketed root is sufficient for guiding.
        const scalar critical = std::sqrt(1-1/(eta*eta*r2));
        if (target >= emergent(critical)) lo = critical;
        else if (target <= emergent(-critical)) hi = -critical;
        else return {};
    }
    // Only the proposal center needs this inversion. All physical
    // intersections use the renderer's full precision intersection solver.
    for (unsigned i=0; i<34; ++i)
    {
        const scalar c = (lo+hi)*.5;
        if (emergent(c) < target) lo = c;
        else hi = c;
    }
    const scalar c = (lo+hi)*.5;
    const auto axis = (radial*c + lateral.unit()*std::sqrt(std::max(0.,1-c*c))).unit();
    return {axis,cosRadius,probability};
}
}
