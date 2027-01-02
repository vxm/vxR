#pragma once

#include "Color.h"
#include "Mis.h"
#include <algorithm>
#include <cmath>
#include <limits>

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
    struct Exit { scalar cosine, lateralScale, slope; };
    auto emergent = [&](scalar c) {
        const scalar h2 = r2*(1-c*c);
        const scalar ci = std::sqrt(1-h2);
        const scalar ct = std::sqrt(std::max(0.,1-eta*eta*h2));
        const scalar k = ct-eta*ci;
        // For incident polar angle t and impact parameter b=r sin(t),
        // the exit angle is t + asin(eta*b) - asin(b). Scale its
        // derivative by ci*ct to avoid dividing by zero at criticality.
        return Exit{eta*c + k*(r+(ci-r*c)*c), eta+k*(ci-r*c), ci*ct-c*r*k};
    };
    scalar lo = -1, hi = 1, critical = 0;
    bool inward = false;
    if (eta*r > 1)
    {
        critical = std::sqrt(1-1/(eta*eta*r2));
        if (target >= emergent(critical).cosine) lo = critical;
        else if (target <= -critical)
        {
            inward = true;
            hi = -critical;
        }
        else return {};
    }
    // On the inward branch the exit cosine reaches its maximum BEFORE
    // the critical ray. Keep the first monotone interval by testing the
    // slope during the solve. An unreachable target converges to the fold.
    for (unsigned i=0; i<34; ++i)
    {
        const scalar c = (lo+hi)*.5;
        const auto ray = emergent(c);
        if (ray.cosine < target && (!inward || ray.slope > 0)) lo = c;
        else hi = c;
    }
    scalar sign = 1;
    if (inward && emergent(hi).cosine + 32*std::numeric_limits<scalar>::epsilon() < target)
    {
        // High indices can bend a near-critical ray past pi. On this
        // final interval the lateral component has the opposite sign.
        const auto edge = emergent(-critical);
        if (edge.lateralScale >= 0 || edge.cosine < target) return {};
        hi = -critical;
        sign = -1;
        for (unsigned i=0; i<34; ++i)
        {
            const scalar c = (lo+hi)*.5;
            const auto ray = emergent(c);
            if (ray.lateralScale >= 0 || ray.cosine < target) lo = c;
            else hi = c;
        }
    }
    const scalar c = (lo+hi)*.5;
    const auto axis = (radial*c + lateral.unit()*(sign*std::sqrt(std::max(0.,1-c*c)))).unit();
    return {axis,cosRadius,probability};
}
}
