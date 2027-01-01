#pragma once

#include "CompensatedSum.h"
#include "SceneParser.h"
#include "TripletLens.h"
#include <cmath>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>

// Reconstruct the prescribed lens for explicit pupil coordinates, without
// the pixel jitter and random draws made by Camera::ray.
inline vxCore::TripletLens::Settings sunCourtLensSettings(vxCore::SceneParser &db, const std::string &dir)
{
    using namespace vxCore;
    const auto cameras = db.getNodesByType("vxCamera");
    if (cameras.size() != 1 || cameras.front()->getString("lensModel") != "spherical")
        throw std::runtime_error("Expected the Sun Court spherical camera");
    const auto &camera = cameras.front();
    TripletLens::Settings s;
    s.lensFile = camera->getString("lensFile");
    if (s.lensFile.empty()) throw std::runtime_error("Missing Sun Court lens file");
    if (s.lensFile.front() != '/') s.lensFile = dir+s.lensFile;
    s.mmPerUnit = camera->getScalar("lensMmPerUnit");
    s.sensorWidth = camera->getScalar("sensorWidthMM");
    s.stopDiameter = camera->getScalar("stopDiameterMM");
    s.stopZ = camera->getScalar("stopZMM");
    s.blades = camera->getInt("apertureBlades");
    s.rotation = camera->getScalar("bladeRotation");
    s.bladeCurvature = camera->getScalar("bladeCurvature");
    s.exposure = camera->getScalar("sensorGain");
    if (const auto *sampling = camera->attribute("pupilSampling"))
        s.fullPupil = sampling->asString() == "full";
    return s;
}

// Flat-field response at points on the Sun Court sensor. Only trace the
// optical prescription. No scene geometry, pixel sampling, or image output.
inline void airLensTest()
{
    using namespace vxCore;
    const std::string dir = std::string(VXR_SOURCE_DIR)+"/scenes/brutalist/";
    SceneParser db(dir+"heat.vx");
    if (db.procesScene() != VS::kSuccess) throw std::runtime_error("Sun Court camera parse");
    auto s = sunCourtLensSettings(db,dir);
    const auto camera = db.getNodesByType("vxCamera").front();
    const auto focus = camera->getScalar("focusDistance");
    s.fullPupil = false;
    const TripletLens guided(s,focus);
    s.fullPupil = true;
    const TripletLens full(s,focus);
    const auto halfX = .5*s.sensorWidth;
    const auto halfY = halfX*std::tan(.5*camera->getScalar("horizontalAperture")) /
                            std::tan(.5*camera->getScalar("verticalAperture"));
    if (std::abs(halfY/halfX-9./16) > 1e-9)
        throw std::runtime_error("Unexpected Sun Court sensor aspect ratio");

    // Independent random shifts of a Fibonacci lattice estimate uncertainty
    // across replicates. Pupil proposals and PDFs come from the actual lens.
    constexpr unsigned runs = 16, count = 28657, stride = 17711;
    std::mt19937_64 rng(44);
    auto shift = [&] { return scalar(rng() >> 11)*0x1p-53; };
    struct Measurement { scalar mean, error, acceptance; };
    auto measure = [&](const TripletLens &lens, scalar x, scalar y) {
        unsigned passed = 0;
        scalar mean = 0, m2 = 0;
        for (unsigned run = 1; run <= runs; ++run)
        {
            const scalar du = shift(), dv = shift();
            CompensatedSum flux;
            for (unsigned i = 0; i < count; ++i)
            {
                const scalar a = du+scalar(i)/count, b = dv+scalar((stride*i)%count)/count;
                // Garden 44i uses fixed glass indices at all wavelengths.
                const auto w = lens.trace(x,y,a-std::floor(a),b-std::floor(b),550).weight;
                if (!(w >= 0 && std::isfinite(w))) throw std::runtime_error("Invalid lens weight");
                passed += w > 0;
                flux.add(w);
            }
            const auto trial = flux.value()/count; // Blocked trials contribute zero.
            const auto delta = trial-mean;
            mean += delta/run;
            m2 += delta*(trial-mean);
        }
        return Measurement{mean,std::sqrt(m2/(runs*(runs-1))),scalar(passed)/(runs*count)};
    };

    std::cout << "Sun Court unit radiance, " << runs*count << " pupil trials per point per method\n";
    // Both proposals share the transmission and projected solid angle.
    // Pin the absolute response too, so a common scaling bug cannot pass.
    struct Point { scalar x, y, expected; };
    const Point points[] = {{0,0,.80184},{halfX,0,.44353},{halfX,halfY,.36965}};
    scalar center = 0;
    for (const auto &film : points)
    {
        const auto g = measure(guided,film.x,film.y);
        const auto f = measure(full,film.x,film.y);
        if (!(std::abs(g.mean-film.expected) < .005*film.expected &&
              g.acceptance > f.acceptance && std::abs(g.mean-f.mean) < .005*f.mean))
            throw std::runtime_error("Sun Court pupil response or illumination falloff changed");
        if (!center) center = g.mean;
        std::cout << "  Sensor (" << film.x << ", " << film.y << ") mm, guided "
                  << g.mean << " (SE " << g.error << "), full " << f.mean << " (SE " << f.error
                  << "), acceptance " << g.acceptance << " / " << f.acceptance
                  << ", relative " << g.mean/center << ", stops " << std::log2(g.mean/center) << '\n';
    }
}
