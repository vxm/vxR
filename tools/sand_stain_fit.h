#pragma once

// Included after check() in test_quartz.cpp.
void stainOpticsTest()
{
    const auto &stain = SandStain::limonite();
    const auto rate = [](scalar nm, scalar logK) {
        return 4*std::acos(-1.)*std::pow(10., logK)/(nm*1e-9);
    };
    check(std::abs(stain.absorption(433)/rate(433,-1.52)-1) < 1e-13 &&
          std::abs(stain.absorption(449.5)/rate(449.5,-1.57)-1) < 1e-13 &&
          std::abs(stain.absorption(700)/rate(700,-2.51)-1) < 1e-13, "wrong limonite rates");
    bool rejected = false;
    try { stain.absorption(350); } catch (const std::out_of_range &) { rejected = true; }
    check(rejected, "extrapolated missing limonite data");
    const auto clear = stain.transmission(0);
    check(clear.r() == 1 && clear.g() == 1 && clear.b() == 1, "pore attenuated");
    // Independently integrated against daylight.inc for 1 µm equivalent pigment.
    const auto t = stain.transmission(1e-6);
    check(std::abs(t.r()-.98227936671907) < 1e-12 && std::abs(t.g()-.82946838868606) < 1e-12 &&
          std::abs(t.b()-.45221745193268) < 1e-12, "wrong limonite daylight reduction");
    for (scalar depth : {5e-6, 80e-6, .1})
    {
        const auto tail = stain.transmission(depth);
        check(tail.r() >= 0 && tail.r() <= t.r() && tail.g() >= 0 && tail.g() <= t.g() &&
              tail.b() >= 0 && tail.b() <= t.b(), "unphysical long-path transmission");
    }
    constexpr scalar radius = .5, h = 5./1200;
    auto shell = [&](scalar x, scalar y, scalar length, bool reverse = false) {
        return stain.shellLength({x,y,0}, reverse ? v3s::constMinusX : v3s::constX, length, radius);
    };
    check(std::abs(shell(-radius,0,1)-2*h) < 1e-14 &&
          std::abs(shell(-radius,0,h/3)-h/3) < 1e-14 &&
          std::abs(shell(-radius,0,radius)-h) < 1e-14 &&
          shell(-.25,0,.5) == 0, "incorrect coating clipping at core, contact or scatter");
    const auto grazing = shell(-.02,radius-h/2,.04);
    check(grazing == .04 && std::abs(shell(-.4,.3,.4)-shell(0,.3,.4,true)) < 1e-14 &&
          shell(-.4,.3,.4) > h, "wrong grazing or reverse coating path");
    unsigned count = 0;
    for (int x = -50000; x < 50000; ++x)
    {
        const auto a = stain.coated({x+.3,-.3,.7},319);
        check(a == stain.coated({x+.7,-.7,.3},319), "stain varied within a site");
        count += a;
    }
    check(std::abs(count/100000. - 40.4/96.2) < .006, "incorrect fraction of stained quartz");
}

// Approximate the 45°/nadir measurement by reciprocity, averaging
// the outgoing 40–50° annulus.
void sandStainTest(bool fit)
{
    auto stain = SandStain::limonite();
    // Record shell lengths once and replay only extinction for the fit.
    // On the held-out run also compare the real walk to the replay.
    if (fit) stain.loading = 0;
    GgxMaterial sand{.48, 0, 1.542};
    sand.sandOptics = &MineralOptics::quartzQS550();
    sand.sandStain = &stain;
    sand.sandSurfaceTransport = true;
    sand.sandGrainSize = .00031;
    sand.sandGrainRadius = .000155;
    sand.sandSeed = 319;
    sand.sandQuartzFraction = .2;
    sand.sandRelief = .385;
    sand.bumpStrength = .056;
    sand.bumpScale = .023;
    sand.bumpSeed = 473;
    auto shader = std::make_shared<Lambert>();
    shader->setGgx(sand);
    auto bed = std::make_shared<TriangleMesh>();
    bed->open();
    for (auto p : {v3s(-1,0,-1), v3s(-1,0,1), v3s(1,0,1), v3s(1,0,-1)})
        bed->addVertexTransformed(p);
    bed->addTriangle(0,1,2).computeArea();
    bed->addTriangle(0,2,3).computeArea();
    bed->close();
    bed->updateBoundingBox();
    bed->setColor(Color(1));
    bed->setShader(shader);
    MeshInstance support(bed, Matrix44::identity44);
    support.addSubsurfaceBed(bed);
    Bvh noChips;

    struct Exit { scalar distance, flux; };
    std::vector<Exit> exits;
    CompensatedSum reflection;
    const unsigned count = fit ? 80000 : 20000;
    const scalar lo = std::cos(50*MU::PI/180), hi = std::cos(40*MU::PI/180);
    for (unsigned i = 0; i < count; ++i)
    {
        PathRng::beginSample(fit ? 1271 : 3091, 821, i);
        const v3s point{MU::getRand()-.5, -.0001, MU::getRand()-.5};
        SandContact contact;
        check(!support.subsurfaceExposed(point, &contact) && contact.bed, "missing sand sample");
        const auto frame = Subsurface::sandBoundary(contact, v3s::constY, v3s::constY);
        // This term is already cosine weighted. Integrate over solid angle.
        if (!frame.indexMatched())
        {
            const scalar mu = lo + (hi-lo)*MU::getRand(), phi = 2*MU::PI*MU::getRand();
            const scalar r = std::sqrt(1-mu*mu);
            const auto e = frame.evaluate({r*std::cos(phi), mu, r*std::sin(phi)});
            reflection.add(e.projected.r()*2*MU::PI*(hi-lo));
        }
        PathRng::Scope branch(PathRng::kWalk);
        const auto entry = frame.enter();
        if (entry.weight > 0)
        {
            Color weight(entry.weight);
            Subsurface::SandStats stats;
            Subsurface::RoughWalk walk{{}, &noChips, {}, &stats};
            walk.estimate = [&](const Visible &, const Collision &, const v3s &, const Color &w,
                                const GgxBrdf &, const GgxBrdf::BoundarySample &event) {
                // This bed has no chips. The live weight in fromSurface
                // remains neutral even after repeated internal reflections.
                const auto d = stats.shellMetres.value();
                const auto expected = weight*stain.transmission(d*stain.loading);
                check(std::abs(w.r()-expected.r()) < 1e-11 && std::abs(w.g()-expected.g()) < 1e-11 &&
                      std::abs(w.b()-expected.b()) < 1e-11, "exit did not apply the whole stain path once");
                const auto mu = event.direction.y();
                if (!event.reflected && event.weight > 0 && mu >= lo && mu <= hi)
                    exits.push_back({d, weight.r()*event.weight});
            };
            walk.fromSurface(support, contact, entry.direction, weight);
        }
        PathRng::endSample();
    }
    check(!exits.empty(), "no exits in sand measurement annulus");
    // Lambertian unit reflectance integrated over the same annulus.
    const scalar reference = count*(hi*hi-lo*lo);
    auto bands = [&](scalar loading) {
        std::array<scalar,3> result{};
        for (unsigned b = 0; b < 3; ++b)
        {
            // Rectangular R, G, B bands in wavelength, not display RGB.
            CompensatedSum flux;
            for (unsigned j = 0; j < 100; ++j)
            {
                const auto rate = loading*SandStain::absorption(600.5 - 100*b + j);
                for (const auto &p : exits) flux.add(p.flux*std::exp(-rate*p.distance));
            }
            result[b] = (reflection.value() + flux.value()/100)/reference;
        }
        return result;
    };
    auto redness = [&](scalar loading) {
        const auto c = bands(loading);
        return c[0]/(c[0]+c[1]+c[2]);
    };
    const auto neutral = redness(0);
    scalar loading = SandStain::limonite().loading;
    if (fit)
    {
        // Seek the first crossing. At very high loadings the neutral
        // reflection can dominate again and r may cease to increase.
        // Pale end of the field range in Bullard & White (2002), §14.
        constexpr scalar target = .404;
        scalar left = 0, best = neutral;
        loading = 0;
        for (scalar right = 0x1p-20; right <= 1; right *= 2)
        {
            const auto r = redness(right);
            if (r > best) { best = r; loading = right; }
            if (r >= target)
            {
                for (unsigned j = 0; j < 30; ++j)
                {
                    const scalar mid = (left + right)*.5;
                    if (redness(mid) < target) left = mid;
                    else right = mid;
                }
                loading = (left + right)*.5;
                break;
            }
            left = right;
        }
        check(best >= target, "pale 10YR redness outside the tested loading range");
    }
    const auto c = bands(loading);
    RadianceSum rgb;
    CompensatedSum total;
    rgb.add(Color(reflection.value()));
    total.add(reflection.value());
    for (const auto &p : exits)
    {
        rgb.add(SandStain::transmission(loading*p.distance)*p.flux);
        total.add(p.flux);
    }
    const auto relative = rgb.value()/total.value();
    const auto r = c[0]/(c[0]+c[1]+c[2]);
    check(std::abs(neutral - 1./3) < 1e-12 && std::abs(r - .404) < .006,
          "stain response outside numerical tolerance for pale 10YR sand");
    check(c[0] > c[1] && c[1] > c[2] && c[2] > 0 && 1 > relative.r() &&
          relative.r() > relative.g() && relative.g() > relative.b() && relative.b() > 0,
          "invalid red, green or blue response to staining");
    std::cout << (fit ? "Sand fit" : "Sand holdout") << ": " << count << " launches, "
              << exits.size() << " annulus exits, loading " << loading << ", BRF "
              << c[0] << ' ' << c[1] << ' ' << c[2] << ", r " << r
              << ", neutral " << neutral << ", full " << redness(1) << ", relative D65 RGB "
              << relative.r() << ' ' << relative.g() << ' ' << relative.b() << '\n';
}
