#pragma once

// Included in test_quartz.cpp after check(). No scene, camera or lighting.
void opticsTest()
{
    using RGB = std::array<scalar, 3>;
    constexpr RGB waveNumber{16100, 18200, 21700}; // cm^-1
    constexpr RGB k{6.28332e-6, 5.54056e-6, 4.62559e-6};
    constexpr RGB q{2.143840115112503, 2.301127076403873, 1.9305859427886696};
    constexpr RGB g{.950160304435519, .9540161740333402, .9457921410028652};
    const auto &chip = MineralOptics::veinQuartz();
    const auto &sand = MineralOptics::quartzQS550();
    for (unsigned i = 0; i < 3; ++i)
    {
        const auto &band = QuartzPhase::get().bands[i];
        check(std::abs(band.efficiency - q[i]) < 1e-10 && std::abs(band.meanCosine - g[i]) < 1e-10,
              "wrong inclusion scattering efficiency or phase moment");
        check(band.cdf.front() == 0, "inclusion phase CDF must start at zero");
        scalar last = 0;
        for (scalar p : band.cdf)
        {
            check(last <= p && p <= 1, "invalid inclusion phase CDF");
            last = p;
        }
        check(std::abs(last - 1) < 1e-12, "unnormalized inclusion phase CDF");
        check(std::abs(chip.absorption[i] - 4*std::acos(-1.)*100*waveNumber[i]*k[i]) < 1e-9 &&
              std::abs(chip.scattering[i] - .00917/3.13e-6*q[i]) < 1e-6, "wrong quartz rates in m^-1");
        check(sand.absorption[i] == sand.absorption[0] && sand.scattering[i] == sand.scattering[0] &&
              sand.absorption[i] > 0 && sand.scattering[i] > 0, "QS550 must be a grey proxy");
    }

    // All unscaled likelihoods underflow here. The slowest channel (B)
    // has no energy and must stay dark. The surviving ratio favours R.
    Color tail(.3, .7, 0, 1);
    auto straight = v3s::constX;
    chip.apply(1, false, straight, tail);
    check(std::abs(tail.r()/std::exp(-chip.absorption[0]) - 1) < 1e-12 &&
          tail.g() < 1e-100 && tail.b() == 0, "lost the long-flight likelihood ratio");

    // Compare absolute weighted masses, including zero contributions. Counting
    // events alone tests the RGB proposal, not the physical distribution.
    struct Moment
    {
        CompensatedSum sum, squares;
        void add(scalar x) { sum.add(x); squares.add(x*x); }
        bool agrees(scalar exact, unsigned count) const
        {
            const scalar mean = sum.value()/count;
            const scalar variance = std::max(0., squares.value()/count - mean*mean);
            return std::abs(mean - exact) <= 6*std::sqrt(variance/count) + 1e-10;
        }
    };
    auto probe = [](const MineralOptics &medium, scalar limit, RGB initial, RGB cosine, unsigned stream) {
        constexpr unsigned count = 200000;
        std::array<Moment, 3> ballistic{}, collisions{}, early{}, angular{};
        const auto axis = v3s(-3, 1, 2).unit();
        for (unsigned n = 0; n < count; ++n)
        {
            PathRng::beginSample(7169, stream, n);
            auto dir = axis;
            Color w(initial[0], initial[1], initial[2], 1);
            scalar d = 0;
            const bool hit = medium.advance(limit, d, dir, w);
            PathRng::endSample();
            check(d >= 0 && (hit ? d < limit : d == limit && dir.distance(axis) < 1e-12) &&
                  std::abs(dir.length() - 1) < 1e-12, "invalid mineral flight");
            const RGB out{w.r(), w.g(), w.b()};
            for (unsigned i = 0; i < 3; ++i)
            {
                check(std::isfinite(out[i]) && out[i] >= 0 && (initial[i] || out[i] == 0),
                      "invalid throughput or leaked light into a dark channel");
                if (!hit) ballistic[i].add(out[i]);
                else
                {
                    collisions[i].add(out[i]);
                    if (d < limit/2) early[i].add(out[i]);
                    angular[i].add(out[i]*(axis.dot(dir) - cosine[i]));
                }
            }
        }
        for (unsigned i = 0; i < 3; ++i)
        {
            const scalar s = medium.scattering[i], t = medium.absorption[i] + s;
            auto mass = [&](scalar d) { return initial[i]*(s/t)*-std::expm1(-t*d); };
            check(ballistic[i].agrees(initial[i]*std::exp(-t*limit), count), "wrong ballistic transmission");
            check(collisions[i].agrees(mass(limit), count) && early[i].agrees(mass(limit/2), count),
                  "wrong integrated scattering or flight length");
            check(angular[i].agrees(0, count), "wrong sampled mineral phase moment");
        }
    };
    probe(chip, .00009, {1,1,1}, g, 0);
    probe(chip, .00026, {.83,0,.32}, g, 1);
    probe(sand, .000155, {.6,1,.4}, {}, 2);
    std::cout << "Mineral optics: RGB transmission, first scatter and phase moments passed\n";
}
