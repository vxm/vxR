#pragma once

#include "HeatedAir.h"
#include "Mis.h"
#include "Scene.h"
#include "SpectralPath.h"
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>

// Visibility and arrival directions only. No camera, lights or render.
inline void airVisibilityTest()
{
    using namespace vxCore;
    auto require = [](bool ok, const char *why) {
        if (!ok) throw std::runtime_error(why);
    };
    struct FlatScene final : Scene
    {
        FlatScene() : Scene(std::make_shared<ImageProperties>(1,1),"bvh")
        {
            HeatedAir::Settings settings;
            settings.scaleHeight = .01;
            m_heatedAir = std::make_shared<HeatedAir>(settings,0,6);
            m_planes.push_back(std::make_shared<Plane>(Plane::type::kY0));
        }
        SphereHandle ball(const v3s &center, scalar radius)
        {
            auto sphere = std::make_shared<Sphere>();
            sphere->transform().setOrigin(center);
            sphere->setRadius(radius);
            sphere->updateBoundingBox();
            m_accel->addVisible(sphere);
            return sphere;
        }
        void finish() { m_accel->updateCache(); }
    } scene;
    constexpr unsigned nm = 550;
    SpectralPath::Scope band(SpectralPath::at(nm));
    const auto &air = *scene.heatedAir();
    const Ray launch({0,.005,0},{1,.001,0});
    const scalar y0 = launch.origin().y(), y1 = .015;
    const auto index = [&](scalar y) { return air.sample({0,y,0},nm).n; };

    // Independent quadrature in height, without the ray ODE or its gradient.
    // p = n dx/ds stays constant in a layered medium. For ascending rays
    // (dx, ds, dOPL)/dy = (p, n, n^2)/sqrt(n^2-p^2).
    const auto p = index(y0)*launch.direction().x();
    const auto verticalMomentum = [p](scalar n) { return std::sqrt((n-p)*(n+p)); };
    constexpr int intervals = 4096;
    const scalar dy = (y1-y0)/intervals;
    v3s integral = v3s::zero;
    for (int i = 0; i <= intervals; ++i)
    {
        const auto n = index(y0+dy*i);
        const scalar weight = i == 0 || i == intervals ? 1 : i%2 ? 4 : 2;
        integral += v3s(p,n,n*n)*(weight/verticalMomentum(n));
    }
    integral = integral*(dy/3);
    const v3s point(integral.x(),y1,0);
    const v3s tangent = v3s(p,verticalMomentum(index(y1)),0)/index(y1);
    const auto arc = integral.y();
    require(point.x() > 3 && point.x() < 5, "Reference ray left the stratified test region");

    // A straight ray hits the low obstacle. The hot-air trajectory clears
    // that obstacle and meets a different sphere head-on at the reference.
    constexpr scalar radius = .001;
    const auto low = scene.ball(launch.origin()+launch.direction()*2,radius);
    const auto high = scene.ball(point+tangent*radius,radius);
    scene.finish();
    Collision hit;
    require(scene.throwStraight(launch,hit) && hit.m_geo == low.get() &&
            !scene.throwStraight(launch,hit,1.99) && !hit.isValid(),
            "Straight BVH visibility did not respect the distance bound");
    const auto end = scene.traceAir(launch,hit,arc+.001,1e-9);
    require(hit.isValid() && hit.m_geo == high.get() && hit.position().distance(point) < 5e-9 &&
            end.position.distance(point) < 5e-9 && end.tangent.distance(tangent) < 1e-9 &&
            std::abs(end.length-arc) < 5e-9 && std::abs(end.optical-integral.z()) < 5e-9,
            "Curved BVH collision disagrees with independent layered-air quadrature");
    const scalar cutoff = arc-5e-7;
    const auto shortRay = scene.traceAir(launch,hit,cutoff);
    require(!hit.isValid() && !hit.m_geo && std::abs(shortRay.length-cutoff) < 1e-11,
            "Curved visibility overshot a finite arc or reused a stale hit");
    Ray segment(launch);
    segment.setLength(cutoff);
    require(!scene.hasCollision(segment),"A finite shadow ray saw an object beyond its endpoint");
    segment.setLength(arc+.001);
    require(scene.hasCollision(segment),"Curved shadow missed a nearby object");
    Ray arrival(launch);
    require(scene.traceIncoming(arrival,hit) && hit.m_geo == high.get() &&
            arrival.direction().distance(tangent) < 1e-8,
            "Shading did not receive the tangent at the curved hit");
    Ray internal(launch), glass(launch);
    internal.m_vision = VisionType::kInterior;
    glass.setIor(1.52);
    for (Ray *ray : {&internal,&glass})
        require(scene.traceIncoming(*ray,hit) && hit.m_geo == low.get() &&
                ray->direction().distance(launch.direction()) < 1e-14,
                "Air refraction leaked into a solid");
    const auto solid = scene.traceAir(glass,hit,1);
    require(!hit.isValid() && solid.length == 1 && solid.optical == glass.ior(),
            "Air replaced the optical path in a solid");

    // Enter from ambient air. Normal incidence cannot bend, but the delay
    // must include both the exterior segment and the heated boundary layer.
    constexpr scalar height = .25;
    const Ray down({0,height,0},v3s::constMinusY);
    const auto floor = scene.traceAir(down,hit);
    scalar verticalOptical = 0;
    for (int i = 0; i < intervals; ++i)
        verticalOptical += index(height*(i+.5)/intervals)*height/intervals;
    require(hit.isValid() && hit.m_plane && floor.position.length() < 1e-11 &&
            floor.tangent == down.direction() && std::abs(floor.length-height) < 1e-11 &&
            std::abs(floor.optical-verticalOptical) < 1e-10,
            "Vertical ray missed the floor or accumulated the wrong optical length");

    // Exit through the soft side of the field, then travel in ambient air.
    const Ray side(launch.origin(),v3s::constZ);
    const auto near = scene.traceAir(side,hit,7);
    const auto far = scene.traceAir(side,hit,9);
    require(!hit.isValid() && near.position.z() > air.upper().z() && near.tangent.y() > .001 &&
            near.tangent.distance(far.tangent) < 1e-10 &&
            (near.position+near.tangent*2).distance(far.position) < 1e-9 &&
            std::abs(far.optical-near.optical-2*air.ambient(nm)) < 1e-9,
            "Air exit did not continue along the emergent tangent at ambient index");
    Ray sky(side);
    require(!scene.traceIncoming(sky,hit) && !hit.isValid() && sky.direction().distance(far.tangent) < 1e-9,
            "Environment lookup lost the direction of an escaping ray");

    // Test a solar disk with the Sun Court solid angle at a non-axial
    // direction. The PDF and the terminal lookup share this support test.
    constexpr scalar omega = 5.563e-5;
    const auto axis = far.tangent.unit();
    const auto lateral = axis.cross(v3s::constX).unit();
    const auto edgePdf = [&](scalar offset) {
        const auto cosine = 1 - omega/(2*MU::PI) + offset;
        const auto dir = axis*cosine + lateral*std::sqrt((1-cosine)*(1+cosine));
        return Mis::sunDiskPdf(dir,axis,omega);
    };
    require(edgePdf(0) == 1/omega && edgePdf(5e-12) == 1/omega &&
            edgePdf(-5e-12) == 0 && edgePdf(-5e-9) == 0,
            "Solar disk density extends beyond the sampled cap or misses its edge");

    // Check that the scene actually reads the path wavelength. The index
    // and bending near the sand are both slightly larger for blue light.
    const auto dispersed = [&](unsigned wavelength) {
        SpectralPath::Scope path(SpectralPath::at(wavelength));
        return scene.traceAir(side,hit,1);
    };
    const auto blue = dispersed(450), red = dispersed(650);
    require(blue.optical > red.optical && blue.tangent.y() > red.tangent.y() &&
            blue.position.y() > red.position.y(), "Scene ignored heated-air dispersion");

    // A tangent to the coarse chord can pass above a real surface crossing.
    // Choose the launch slope to turn after about 2.5 mm. The first 5 mm
    // chord stays above the floor while the actual path dips ~2 nm below.
    const Ray skim({0,4e-9,0},{1,-5e-6,0});
    const auto coarse = GradedRay::advance({skim.origin(),skim.direction()},.005,.005,
        [&](const v3s &p) { return air.sample(p,nm); });
    require(coarse.distance == .005 && coarse.end.position.y() > 0, "Invalid grazing control");
    const auto grazing = scene.traceAir(skim,hit,.005);
    require(hit.isValid() && hit.m_plane && grazing.tangent.y() < 0 &&
            grazing.length > .0008 && grazing.length < .0025,"Missed a sub-chord crossing");

    // Same direction and a little more clearance. The continuous gradient
    // now turns the ray in air without a surface interaction.
    const Ray mirage({0,.002,0},{0,-.002,1});
    const auto turn = scene.traceAir(mirage,hit,3);
    require(!hit.isValid() && turn.tangent.y() > 0 && turn.position.y() > 0 &&
            std::abs(index(mirage.origin().y())*mirage.direction().z() -
                     index(turn.position.y())*turn.tangent.z()) < 1e-11,
            "Heat layer failed to turn a shallow ray before the floor");
    std::cout << "Mirage: tangent y " << mirage.direction().y() << " to " << turn.tangent.y()
              << ", height " << turn.position.y() << " m at 3 m\n";
    std::cout << "Air visibility passed, layered reference arc " << arc
              << " m, first-hit error " << end.position.distance(point) << " m\n";
}
