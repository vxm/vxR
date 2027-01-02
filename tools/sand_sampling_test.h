#pragma once

// Included after check() in test_quartz.cpp. Use forward Snell refraction at
// the sphere surface to check the inverse guide without repeating its solve.
v3s grainEscape(const v3s &offset, const v3s &dir, scalar eta)
{
    const scalar b = offset.dot(dir);
    const scalar t = std::sqrt(b*b + 1 - offset.dot(offset)) - b;
    const auto normal = (offset + dir*t).unit();
    const auto tangent = (dir - normal*normal.dot(dir))*eta;
    const auto sine2 = tangent.dot(tangent);
    check(sine2 < 1, "Sun guide chose total internal reflection");
    return tangent + normal*std::sqrt(1 - sine2);
}

void sandSamplingTest()
{
    using namespace SandSampling;
    // Re-entering the same direct-light scope at a different exit must
    // change its descendants without advancing the parent walk.
    PathRng::beginSample(271828, 3115, 1);
    PathRng::setBounce(2);
    const auto parent = PathRng::next();
    PathRng::setBounce(2);
    const auto child = [](unsigned visit) {
        PathRng::ExitStream exit(visit);
        PathRng::Scope direct(PathRng::kDirect);
        PathRng::Scope sky(PathRng::kSky);
        return PathRng::next();
    };
    const auto first = child(0);
    check(first != child(1) && first == child(0), "Repeated exits share a lighting stream");
    {
        PathRng::ExitStream nested(3);
        check(first != child(0), "Nested exits lost the parent stream");
    }
    check(first == child(0) && PathRng::next() == parent, "Exit changed the parent walk");
    PathRng::endSample();

    const Color dim(.2, .3, .1, 1);
    check(survival(15, dim) == 1 && survival(16, dim) == .3 &&
          survival(40, Color(0)) == 0, "Sand roulette ignores threshold or maximum RGB");
    // A phase / PDF of about 1/313 on leg 34 used to make an otherwise
    // successful sun connection survive with probability 0.00465.
    const Color guided(.004653783588838087);
    const auto guidedQ = survival(34, guided, true);
    check(guidedQ > .97 && guidedQ < 1 && guided.r()/guidedQ < .005 &&
          survival(34, guided, false) == guided.r() && survival(34, Color(0), true) == 0,
          "Path roulette undid solar guiding or ignored a zero weight");
    // A lossless survivor carries the reciprocal of the entire probability.
    // The quadratic tail has a closed form and finite expected path length.
    scalar probability = 1;
    Color weight(1);
    for (unsigned leg = 16; leg < 4096; ++leg)
    {
        const auto q = survival(leg, weight);
        check(q > 0 && q < 1, "Invalid sand roulette probability");
        probability *= q;
        weight = weight/q;
    }
    const scalar ratio = 80./(4096+64);
    check(std::abs(probability/(ratio*ratio)-1) < 1e-12 &&
          std::abs(probability*weight.r()-1) < 1e-12, "Sand roulette gained energy or grew exponentially");

    constexpr scalar eta = 1.542, solidAngle = 5.563e-5;
    const auto radial = v3s(.4, -.7, .2).unit();
    const auto across = radial.cross(v3s::constY).unit();
    const auto dark = guide(radial*.3, across, 0, eta, 0);
    check(dark.probability == 0 && dark.relativePdf(across) == 1, "Inactive guide changed isotropic pdf");
    // Check the accessible branch on both sides of the critical radius 1/eta.
    scalar maxError = 0;
    for (scalar radius : {.3, .84})
    for (scalar angle : {.22, .53})
    {
        const auto offset = radial*radius;
        const auto dir = radial*std::cos(angle) + across*std::sin(angle);
        const auto sun = grainEscape(offset, dir, eta);
        const auto cone = guide(offset, sun, solidAngle, eta, 0);
        check(cone.probability > 0 && cone.probability < 1 &&
              std::abs(cone.axis.length()-1) < 1e-12 &&
              cone.cosRadius > -1 && cone.cosRadius < 1, "Invalid sand sun proposal");
        const auto escaped = grainEscape(offset, cone.axis, eta);
        maxError = std::max(maxError, escaped.distance(sun));
        check(cone.axis.dot(dir) > cone.cosRadius && escaped.distance(sun) < 2e-4,
              "Guide misses the refracted sun");
    }

    // Above the critical radius a target between the inward fold and
    // the critical-ray cosine used to be rejected despite a clear escape.
    // Multiple incident directions can refract to the same target.
    auto checkInward = [&](scalar radius, scalar index, scalar cosine) {
        const auto offset = radial*radius;
        const auto dir = radial*cosine + across*std::sqrt(1-cosine*cosine);
        const auto sun = grainEscape(offset,dir,index);
        const auto guideCone = guide(offset,sun,solidAngle,index,0);
        check(guideCone.probability > 0 && guideCone.axis.dot(radial) < 0,
              "Sun guide rejected an accessible inward escape");
        const auto error = grainEscape(offset,guideCone.axis,index).distance(sun);
        maxError = std::max(maxError,error);
        check(error < 2e-6, "Inward proposal missed the refracted sun");
    };
    checkInward(.9,eta,-.9);
    checkInward(.9,eta,-.82205); // near the turning point
    checkInward(.99,1.8,-.832); // exit beyond pi, reversed lateral component
    check(guide(radial*.9,across*.8-radial*.6,solidAngle,eta,0).probability == 0,
          "Sun guide invented a path inside the inaccessible angular gap");

    const auto cone = guide(radial*.3, grainEscape(radial*.3, across, eta), solidAngle, eta, 0);
    const scalar p = cone.probability, area = .5*(1-cone.cosRadius);
    const scalar inside = cone.relativePdf(cone.axis), outside = cone.relativePdf(cone.axis.inverted());
    check(p > 0 && p < 1 && outside == 1-p && std::abs(inside*area + outside*(1-area)-1) < 1e-12,
          "Sand mixture lost support or is not normalized");

    // Estimate unit radiance and a much brighter patch covering half the
    // guide's solid angle. Both isotropic means are exactly one. Draw from
    // both components and always divide by their combined density.
    constexpr unsigned draws = 120000;
    CompensatedSum furnace, patch;
    for (unsigned i = 0; i < draws; ++i)
    {
        PathRng::beginSample(271828, 3115, i);
        const auto d = MU::getRand() < p ? Mis::sampleSphericalCap(cone.axis, cone.cosRadius)
                                        : Subsurface::scatter(v3s::constZ, 0);
        PathRng::endSample();
        const auto w = 1/cone.relativePdf(d);
        furnace.add(w);
        if (d.dot(cone.axis) > 1-area) patch.add(w*2/area);
    }
    const scalar furnaceVar = area/inside + (1-area)/outside - 1;
    const scalar patchVar = 2/(area*inside) - 1;
    check(std::abs(furnace.value()/draws-1) < 6*std::sqrt(furnaceVar/draws) &&
          std::abs(patch.value()/draws-1) < 6*std::sqrt(patchVar/draws),
          "Biased sand furnace or concentrated-light integral");
    std::cout << "Sand guide: max directional error " << maxError << ", furnace "
              << furnace.value()/draws << ", bright patch " << patch.value()/draws << '\n';
}
