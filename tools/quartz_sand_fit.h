#pragma once

#include "CompensatedSum.h"
#include "Ggx.h"
#include <algorithm>
#include <cmath>
#include <random>
#include <stdexcept>
#include <vector>

// Shepard & Helfenstein (2007), doi:10.1029/2005JE002625, Tables 1–2.
// QS 550 baseline Hapke fit, forward-positive cosine = -b*c.
// The two fitted rates describe a surrogate sphere, not pure quartz.
namespace QuartzSandFit
{
struct Moments { double albedo, cosine; };
struct Coefficients { double absorption, scattering; }; // m^-1
constexpr Moments target{.95, -.21 * (-.55)};

namespace detail
{
struct Flight
{
    double transmission, length, cosine;
    unsigned collisions;
};
struct Reflected { double power, moment; };

// Uniform illumination of a projected disk. Split the first Fresnel event
// analytically, then follow the transmitted branch until it leaves the sphere.
template<class Record>
inline Reflected sample(double scattering, unsigned seed, unsigned count, double n, Record record)
{
    using namespace vxCore;
    constexpr double radius = .000155;
    if (!(n >= 1 && std::isfinite(n)))
        throw std::invalid_argument("invalid sand index");
    if (!(scattering > 0 && std::isfinite(scattering)))
        throw std::invalid_argument("expected positive scattering");
    std::mt19937_64 rng(seed);
    auto draw = [&] { return (double(rng() >> 12) + .5) * 0x1p-52; };
    CompensatedSum power, moment;
    for (unsigned i = 0; i < count; ++i)
    {
        const double u = (i + .5) / count;
        const double ci = std::sqrt(1 - u);
        double ct;
        const double f = GgxBrdf::dielectricFresnel(ci, 1/n, ct);
        power.add(f);
        moment.add(f * (1 - 2*ci*ci));
        v3s p(std::sqrt(u), 0, -ci); // work in units of sphere radius
        auto d = v3s::constZ / n + p * (ci/n - ct);
        Flight path{1 - f, 0, 0, 0};
        for (;;)
        {
            const double h = p.dot(d);
            const double toWall = std::sqrt(h*h + std::max(0., 1 - p.dot(p))) - h;
            const double step = -std::log(draw()) / (scattering * radius);
            const double distance = std::min(step, toWall);
            path.length += radius * distance;
            p = p + d * distance;
            if (step < toWall)
            {
                ++path.collisions;
                const double z = 2*draw() - 1, phi = 6.283185307179586 * draw();
                const double r = std::sqrt(1 - z*z);
                d = {r*std::cos(phi), r*std::sin(phi), z};
                continue;
            }
            p = p.unit();
            const double c = d.dot(p);
            const double reflection = GgxBrdf::dielectricFresnel(c, n, ct);
            if (draw() >= reflection)
            {
                path.cosine = n*d.z() + p.z()*(ct - n*c);
                record(path);
                break;
            }
            d = (d - p*(2*c)).unit();
        }
    }
    return {power.value(), moment.value()};
}
} // namespace detail

// Independent seed, fresh free flights and no fit weights.
inline Moments check(double absorption, double scattering, double index = 1.542)
{
    if (!(absorption >= 0 && std::isfinite(absorption)))
        throw std::invalid_argument("expected nonnegative absorption");
    vxCore::CompensatedSum power, moment;
    constexpr unsigned count = 131072;
    const auto reflected = detail::sample(scattering, 7351, count, index, [&](const detail::Flight &p) {
        const double w = p.transmission * std::exp(-absorption * p.length);
        power.add(w);
        moment.add(w * p.cosine);
    });
    const double total = reflected.power + power.value();
    return {total / count, (reflected.moment + moment.value()) / total};
}

// Opt-in recalibration. Fixed samples make the Newton solve deterministic.
// N isotropic scatters along total distance L have likelihood proportional
// to s^N exp(-sL). Reweighting includes the final flight to the interface.
inline Coefficients fit(double index = 1.542)
{
    constexpr unsigned count = 1048576;
    constexpr double proposal = 7000;
    std::vector<detail::Flight> paths;
    paths.reserve(count);
    const auto reflected = detail::sample(proposal, 1729, count, index, [&](auto p) { paths.push_back(p); });
    double a = 100, s = proposal;
    for (unsigned k = 0; k < 8; ++k)
    {
        vxCore::CompensatedSum power, moment, da, ds, ma, ms;
        const double logRatio = std::log(s / proposal);
        for (const auto &p : paths)
        {
            const double w = p.transmission * std::exp(p.collisions*logRatio - (a+s-proposal)*p.length);
            const double wa = -p.length*w, ws = (p.collisions/s - p.length)*w;
            power.add(w); moment.add(w*p.cosine);
            da.add(wa); ma.add(wa*p.cosine);
            ds.add(ws); ms.add(ws*p.cosine);
        }
        const double x = count*target.albedo - reflected.power - power.value();
        const double y = count*target.albedo*target.cosine - reflected.moment - moment.value();
        if (std::max(std::abs(x), std::abs(y)) < 1e-10*count) return {a,s};
        const double det = da.value()*ms.value() - ds.value()*ma.value();
        a += (x*ms.value() - y*ds.value()) / det;
        s += (y*da.value() - x*ma.value()) / det;
        if (!(a >= 0 && s > 0)) break;
    }
    throw std::runtime_error("quartz sand calibration did not converge");
}
} // namespace QuartzSandFit
