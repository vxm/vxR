#pragma once

// Included after check() in test_quartz.cpp. No camera or illumination.
void spectralMineralTest()
{
    using M = MineralOptics;
    for (unsigned nm : {0u, 379u, 781u})
    {
        unsigned rejected = 0;
        try { M::quartzIor(nm); } catch (const std::out_of_range &) { ++rejected; }
        try { M::spectralQuartz(nm); } catch (const std::out_of_range &) { ++rejected; }
        try { M::spectralSand(nm); } catch (const std::out_of_range &) { ++rejected; }
        check(rejected == 3, "mineral data extrapolated outside visible grid");
    }

    // Exercise simultaneous requests before the first 550 nm phase lookup.
    std::array<std::future<const M *>, 3> first;
    for (auto &f : first)
        f = std::async(std::launch::async, [] { return &M::spectralQuartz(550); });
    const auto *green = first.front().get();
    for (unsigned j = 1; j < first.size(); ++j)
        check(first[j].get() == green, "spectral phase cache duplicated a wavelength");

    const auto &anchor = M::spectralSand(550);
    const auto grain = QuartzSandFit::check(anchor.absorption[0], anchor.scattering[0], M::quartzIor(550));
    check(std::abs(grain.albedo - QuartzSandFit::target.albedo) < .003 &&
          std::abs(grain.cosine - QuartzSandFit::target.cosine) < .008, "spectral QS550 fit changed");
    scalar previous = 2;
    for (unsigned nm = 380; nm <= 780; ++nm)
    {
        const auto &sand = M::spectralSand(nm);
        const auto n = M::quartzIor(nm);
        check(n > 1.54 && n < previous, "invalid quartz dispersion");
        previous = n;
        check(sand.absorption[0] > 0 && sand.scattering == anchor.scattering && sand.meanCosine(0) == 0,
              "sand host changed its scattering model");
    }
    const auto k550 = (2*5.57196e-6 + 9*5.54056e-6)/11; // 18181.818... cm^-1
    check(std::abs(green->absorption[0] - 4*MU::PI*k550/550e-9) < 1e-10 &&
          std::abs(M::spectralQuartz(400).absorption[0] - 4*MU::PI*3.99747e-6/400e-9) < 1e-10,
          "wrong S1 absorption units or wavenumber interpolation");

    struct Reference { unsigned nm; scalar index, scattering, cosine; };
    constexpr Reference cases[] = {
        {380, 1.56368587842688, 6573.92606701708, .947602741103977},
        {450, 1.55561461397700, 5399.65639886190, .937851601883159},
        {550, 1.54900772373086, 6653.71640834086, .951084678129814},
        {650, 1.54506246662820, 6018.15761160275, .946846517288258},
        {780, 1.54171894342656, 4189.93716153011, .925919232878465}
    };
    for (const auto &test : cases)
    {
        const auto &chip = M::spectralQuartz(test.nm);
        const auto &sand = M::spectralSand(test.nm);
        const auto a = chip.absorption[0], s = chip.scattering[0];
        check(std::abs(M::quartzIor(test.nm) - test.index) < 1e-12 && chip.monochrome && !chip.phase &&
              std::abs(s-test.scattering) < 1e-7 && std::abs(chip.meanCosine(0)-test.cosine) < 1e-10,
              "wrong dispersive quartz rate or phase moment");
        for (unsigned c = 0; c < 3; ++c)
            check(chip.absorption[c] == a && chip.scattering[c] == s &&
                  std::abs(sand.absorption[c]/anchor.absorption[c] - a/green->absorption[0]) < 1e-13,
                  "monochromatic absorption or scattering mismatch");
        const auto &cdf = chip.monochrome->cdf;
        const auto &grid = QuartzPhase::grid();
        check(cdf.front() == 0 && cdf.back() == 1 && std::is_sorted(cdf.begin(), cdf.end()),
              "invalid monochromatic phase CDF");
        CompensatedSum moment;
        for (unsigned j = 1; j < cdf.size(); ++j)
            moment.add((cdf[j]-cdf[j-1])*.5*(grid[j]+grid[j-1]));
        check(std::abs(moment.value()-test.cosine) < 1e-8, "phase bins lost forward scattering");

        // The free flight samples only scattering. Attenuation acts on
        // the entire segment, including the final clipped segment.
        constexpr unsigned count = 120000;
        CompensatedSum ballistic, scattered, angular;
        const scalar depth = 1/s;
        for (unsigned j = 0; j < count; ++j)
        {
            PathRng::beginSample(782, test.nm, j);
            Color w(1,.5,0,1);
            auto dir = v3s::constZ;
            scalar distance;
            const bool hit = chip.advance(depth, distance, dir, w);
            PathRng::endSample();
            check(std::abs(w.r()-std::exp(-a*distance)) < 1e-14 && w.g() == .5*w.r() && w.b() == 0 &&
                  std::abs(dir.length()-1) < 1e-12, "invalid monochromatic flight");
            if (hit)
            {
                scattered.add(w.r());
                angular.add(w.r()*dir.z());
            }
            else ballistic.add(w.r());
        }
        const auto expected = std::exp(-(a+s)*depth);
        check(std::abs(ballistic.value()/count-expected) < .008 &&
              std::abs(scattered.value()/count-s/(s+a)*(1-expected)) < .008 &&
              std::abs(angular.value()/scattered.value()-test.cosine) < .004,
              "monochromatic free flight, survival or sampled phase error");
    }
    std::cout << "Spectral minerals: 401 host wavelengths, five Mie bands, 600000 flight probes passed\n";
}
