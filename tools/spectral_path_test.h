#pragma once

// Included after check() in test_quartz.cpp. Integrate every outcome
// with its sampling probability to test the estimator without an image.
void spectralPathTest()
{
    check(!SpectralPath::current(), "spectral state leaked into RGB");
    std::array<RadianceSum,3> primary;
    RadianceSum filter;
    CompensatedSum cdf;
    const std::array<Color,3> unit{Color(1,0,0,1), Color(0,1,0,1), Color(0,0,1,1)};
    auto close = [](Color a, Color b) {
        return std::max({std::abs(a.r()-b.r()), std::abs(a.g()-b.g()), std::abs(a.b()-b.b())}) < 1e-12;
    };
    for (unsigned nm = 380; nm <= 780; ++nm)
    {
        const auto &band = SpectralPath::at(nm);
        const auto p = band.probability;
        check(p > 0 && &SpectralPath::draw(cdf.value()+.5*p) == &band, "wavelength CDF mismatch");
        cdf.add(p);
        const auto &b = band.basis;
        check(std::min({b.r(),b.g(),b.b()}) >= 0 && std::abs(b.r()+b.g()+b.b()-1) < 1e-14,
              "invalid RGB spectrum");
        for (unsigned c = 0; c < 3; ++c) primary[c].add(band.project(unit[c])*p);
        const auto t = std::exp(-band.limoniteRate*1e-6);
        filter.add(band.project(Color(t))*p);

        SpectralPath::Scope scope(band);
        PathPixel pixel;
        PathSums pass;
        const Color sky(.23, 2.1, 7.3, 1), body(.48, .14, .35, 1);
        pass[indexOf(LightPath::Emission)].add(sky);
        pass[indexOf(LightPath::Subsurface)].add(body*t);
        pixel.add(pass, .25);
        RadianceSum all;
        for (const auto &sum : pixel.sums) all.add(sum.value());
        check(close(all.value(), band.project(sky+body*t)*.25), "path layers disagree with spectral beauty");
        check(band.project(Color(7,2,3,.21)).alpha() == .21, "spectral projection changed opacity");
    }
    check(std::abs(cdf.value()-1) < 1e-13 && SpectralPath::draw(0).nm == 380 &&
          SpectralPath::draw(std::nextafter(1.,0.)).nm == 780, "invalid spectral endpoints");
    for (unsigned i = 0; i < 3; ++i)
        check(close(primary[i].value(), unit[i]), "RGB primary changed through an achromatic path");
    check(close(filter.value(), SandStain::transmission(1e-6)), "monochromatic Beer law disagrees with D65 integral");

    GgxMaterial grain{.1, 0, 1.542}, chip{.1, 0, 1.542};
    chip.subsurfaceOptics = &MineralOptics::veinQuartz();
    chip.roughBoundary = true;
    grain.sandOptics = &MineralOptics::quartzQS550();
    const auto n = v3s::constY;
    {
        SpectralPath::Scope blue(SpectralPath::at(450));
        auto worker = std::async(std::launch::async, [&] {
            check(!SpectralPath::current(), "another worker inherited the wavelength");
            SpectralPath::Scope red(SpectralPath::at(650));
            return grain.interfaceIor();
        });
        check(worker.get() < chip.interfaceIor(), "missing dispersion or wavelength shared across workers");
        for (auto nm : {450u,550u,650u})
        {
            SpectralPath::Scope inner(SpectralPath::at(nm));
            const auto eta = MineralOptics::quartzIor(nm);
            const GgxBrdf frame(chip, Color(1), n, n);
            const auto f = (eta-1)/(eta+1);
            check(std::abs(frame.transmission() - (1-f*f)) < 1e-14, "wrong spectral Fresnel response");
            const auto exit = frame.sampleExit(grain.interfaceIor());
            check(!exit.reflected && exit.weight == 1 && exit.direction == n,
                  "quartz to quartz contact produced an interface");
        }
        check(SpectralPath::current()->nm == 450, "inner wavelength leaked");
    }
    check(!SpectralPath::current() && chip.interfaceIor() == 1.542, "RGB index was not restored");
    std::cout << "Spectral sensor: 401 wavelengths, RGB primaries, Beer law, path layers and TLS passed\n";
}
