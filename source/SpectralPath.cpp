#include "SpectralPath.h"
#include "Colorimetry.h"
#include "MineralOptics.h"
#include "SandStain.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace vxCore
{
namespace
{
// D65 linear-sRGB metamer. The three smooth, nonnegative curves form a
// partition of unity and integrate back to the three unit RGB primaries.
// See tools/fit_spectral_basis.py for the six-variable fit.
Color response(unsigned nm)
{
	const auto u = (scalar(nm)-550)/100;
	const auto r = std::exp(-4.870857870829835 + u*(6.259113938978573 + u*12.846489839406088));
	const auto b = std::exp(-4.067520858885338 + u*(-.9273048675110729 + u*8.924968323073688));
	const auto sum = r+1+b;
	return {r/sum, 1/sum, b/sum, 1};
}

struct Sensor
{
	static constexpr auto count = std::size(Colorimetry::cieDaylight);
	std::array<SpectralPath, count> bands;
	std::array<scalar, count> cdf;
	Sensor()
	{
		const auto white = Colorimetry::integrate([](auto, const auto &d) { return d.power; });
		CompensatedSum mass;
		for (std::size_t i = 0; i < count; ++i)
		{
			const auto &d = Colorimetry::cieDaylight[i];
			const unsigned nm = unsigned(d.nm);
			const auto power = d.power * (i == 0 || i+1 == count ? .5 : 1.);
			const auto c = Colorimetry::linearRgb({d.x*power, d.y*power, d.z*power, 1});
			const Color rgb(c.r()/white.r(), c.g()/white.g(), c.b()/white.b(), 1);
			const auto p = std::abs(rgb.r()) + std::abs(rgb.g()) + std::abs(rgb.b());
			bands[i] = {nm, p, MineralOptics::quartzIor(nm), SandStain::absorption(nm), response(nm), rgb};
			mass.add(p);
			cdf[i] = mass.value();
		}
		for (std::size_t i = 0; i < count; ++i)
		{
			cdf[i] /= mass.value();
			auto &band = bands[i];
			band.probability /= mass.value();
			band.sensor = band.sensor / band.probability;
		}
	}
};

const Sensor &sensorTable()
{
	static const Sensor data;
	return data;
}
}

const SpectralPath &SpectralPath::at(unsigned nm)
{
	if (nm < 380 || nm > 780) throw std::out_of_range("Expected 380 to 780 nm");
	return sensorTable().bands[nm-380];
}

const SpectralPath &SpectralPath::draw(scalar uniform)
{
	if (!(uniform >= 0 && uniform < 1)) throw std::out_of_range("Expected uniform wavelength variate in [0,1)");
	const auto &table = sensorTable();
	const auto it = std::upper_bound(table.cdf.begin(), table.cdf.end(), uniform);
	return table.bands[it-table.cdf.begin()];
}

Color SpectralPath::project(const Color &c) const
{
	const auto l = c.r()*basis.r() + c.g()*basis.g() + c.b()*basis.b();
	// Keep negative primary contributions until integration. Clipping the
	// single-wavelength response here would bias even a white source.
	return {l*sensor.r(), l*sensor.g(), l*sensor.b(), c.alpha()};
}
}
