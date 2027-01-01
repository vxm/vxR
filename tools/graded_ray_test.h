#pragma once

#include "GradedRay.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

// Ray ODE checks only. No geometry, camera, illumination or images.
inline void gradedRayTest()
{
    using namespace vxCore;
    using namespace vxCore::GradedRay;
    auto require = [](bool ok, const char *why) {
        if (!ok) throw std::runtime_error(why);
    };
    struct Index { scalar n; v3s gradient; };
    const auto uniform = [](const v3s &) { return Index{1.000278, {}}; };
    const State initial{{1.,2.,3.},v3s(.3,-.5,1).unit(),.25,.27};
    const auto straight = advance(initial,9,12,uniform);
    require(straight.distance == 9 && straight.sag == 0 &&
            straight.end.position.distance(initial.position+initial.tangent*9) < 4e-15 &&
            straight.end.tangent.distance(initial.tangent) < 3e-16 && straight.end.length == 9.25 &&
            std::abs(straight.end.optical-(.27+9*uniform({}).n)) < 2e-15,
            "Constant-index ray changed direction, length or optical path");
    // With gradient parallel to the ray the curvature is zero, but the
    // optical length still needs the integral of the varying index.
    const auto axial = [](const v3s &p) { return Index{1.+.04*p.z(), {0,0,.04}}; };
    const auto axialEnd = integrate(State{{},v3s::constZ},3,3,axial);
    require(axialEnd.position == v3s(0,0,3) && std::abs(axialEnd.optical-3.18) < 1e-14,
            "Axial GRIN path lost optical delay");

    // For n=n0 exp(g y), t_y=tanh(g s), t_x=sech(g s). Starting
    // horizontally at y=0 gives closed-form position and optical length.
    constexpr scalar n0 = 1.00026, g = .65, distance = 2.5;
    const auto layers = [](const v3s &p) {
        const auto n = n0*std::exp(g*p.y());
        return Index{n, {0,g*n,0}};
    };
    const auto exact = [](scalar s) {
        return State{{std::atan(std::sinh(g*s))/g,std::log(std::cosh(g*s))/g,0},
                      {1/std::cosh(g*s),std::tanh(g*s),0},s,n0*std::sinh(g*s)/g};
    };
    const auto error = [](const State &a, const State &b) {
        return std::max({a.position.distance(b.position),a.tangent.distance(b.tangent),
                         std::abs(a.length-b.length),std::abs(a.optical-b.optical)});
    };
    const auto origin = exact(0), target = exact(distance);
    const Tolerance loose{1e-4,1e-4,1e-4,10}, tight{1e-12,1e-12,1e-12,10};
    const auto coarse = integrate(origin,distance,distance,layers,loose);
    const auto fine = integrate(origin,distance,distance,layers,tight);
    require(error(fine,target) < 1e-10 && error(fine,target) < error(coarse,target)*.001,
            "Tightening GRIN tolerances did not converge to the layered solution");

    const auto reverse = integrate(State{fine.position,fine.tangent.inverted()}, distance,distance,layers,tight);
    require(reverse.position.length() < 1e-10 && reverse.tangent.distance(v3s::constMinusX) < 1e-10 &&
            std::abs(reverse.optical-fine.optical) < 1e-10, "GRIN ray is not reversible");
    // An inferior mirage has a smooth turning point. The trajectory
    // crosses t_y=0 and returns to its launch height without a bounce.
    const auto down = exact(-distance/2), up = exact(distance/2);
    const auto turned = integrate(State{down.position,down.tangent},distance,.32,layers,tight);
    require(turned.position.distance(up.position) < 1e-10 && turned.tangent.distance(up.tangent) < 1e-10 &&
            std::abs(turned.optical-2*up.optical) < 1e-10, "GRIN ray lost a smooth turning point");
    const Tolerance bounded{1e-10,1e-11,1e-10,5e-6,g};
    State walk = origin;
    scalar proposal = distance, invariantError = 0;
    unsigned steps = 0;
    while (walk.length < distance)
    {
        const auto left = distance-walk.length;
        const auto segment = advance(walk,left,proposal,layers,bounded);
        const auto &end = segment.end;
        require(++steps < 5000 && segment.distance > 0 && segment.distance <= left &&
                segment.sag <= bounded.sag && std::abs(end.tangent.length()-1) < 4e-16,
                "Invalid arc length, unit tangent or sag control");
        const auto mid = exact(walk.length+.5*segment.distance);
        require(mid.position.distance((walk.position+end.position)*.5) <= segment.sag+1e-12,
                "Actual GRIN midpoint deviates beyond the curvature bound");
        invariantError = std::max(invariantError,std::abs(layers(end.position).n*end.tangent.x()-n0));
        if (steps == 1)
        {
            const auto replay = integrate(walk,segment.distance*.15,segment.distance,layers,bounded);
            require(error(replay,exact(.15*segment.distance)) < 1e-12, "Short segment replay lost accuracy");
        }
        walk = end;
        proposal = segment.next;
        if (segment.distance == left) break;
    }
    require(invariantError < 1e-11 && error(walk,target) < 1e-11, "Layered Snell invariant drifted");

    // Cylindrical rod, n(r)=N sech(a r). In a meridional plane the
    // invariant n t_z implies sinh(a x)=sinh(a A) cos(a z), for launch
    // radius A and axial initial tangent. The first axis crossing has
    // s=K(tanh(a A))/a, OPL=N pi/(2a). Evaluate K by the AGM.
    constexpr scalar N = 1.67, a = 12, A = .027;
    const auto rod = [](const v3s &p) {
        const scalar r = std::hypot(p.x(),p.y()), n = N/std::cosh(a*r);
        const auto slope = r > 0 ? -a*n*std::tanh(a*r)/r : 0;
        return Index{n,{p.x()*slope,p.y()*slope,0}};
    };
    scalar arithmetic = 1, geometric = 1/std::cosh(a*A);
    for (unsigned i = 0; i < 8; ++i)
    {
        const auto mean = (arithmetic+geometric)*.5;
        geometric = std::sqrt(arithmetic*geometric);
        arithmetic = mean;
    }
    const scalar quarter = std::acos(-1.)/(2*a), arc = quarter/arithmetic;
    const State focus{{0,0,quarter},{-std::tanh(a*A),0,1/std::cosh(a*A)},arc,N*quarter};
    const auto crossed = integrate(State{{A,0,0},v3s::constZ},arc,.015,rod,tight);
    require(error(crossed,focus) < 1e-10, "GRIN rod failed its analytic quarter-pitch focus");

    bool badField = false, badTolerance = false;
    try { advance(origin,1,1,[](const v3s &) { return Index{0,{}}; }); }
    catch (const std::domain_error &) { badField = true; }
    try { advance(origin,1,1,layers,Tolerance{0}); }
    catch (const std::invalid_argument &) { badTolerance = true; }
    require(badField && badTolerance, "Invalid optical inputs were silently accepted");
    std::cout << "GRIN integrator: layered error " << error(coarse,target) << " -> " << error(fine,target)
              << ", reverse position " << reverse.position.length() << " m, max invariant drift "
              << invariantError << ", rod focus error " << crossed.position.distance(focus.position) << " m\n";
}
