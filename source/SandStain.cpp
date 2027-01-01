#include "SandStain.h"
#include "Colorimetry.h"
#include "MathUtils.h"
#include "SandPacking.h"

#include <array>
#include <cmath>
#include <stdexcept>

namespace vxCore
{
namespace
{
struct Sample { scalar nm, logK; };
constexpr Sample spectrum[] = {
#include "../data/spectra/limonite.inc"
};
static_assert([] {
	if (spectrum[0].nm > 380 || std::end(spectrum)[-1].nm < 780) return false;
	scalar previous = 0;
	for (auto s : spectrum)
	{
		if (!(s.nm > previous) || !Colorimetry::finitePositive(-s.logK)) return false;
		previous = s.nm;
	}
	return true;
}());

// Cache only the absorption spectrum and the unfiltered white point.
// Convert to display primaries in linear light after the full traversal.
struct VisibleBand
{
	std::array<scalar, std::size(Colorimetry::cieDaylight)> rates;
	Color white;
	VisibleBand()
	{
		white = Colorimetry::integrate([&](std::size_t i, const auto &d) {
			rates[i] = SandStain::absorption(d.nm);
			return d.power;
		});
	}
};
}

const SandStain &SandStain::limonite()
{
	// Stained fraction among Valla quartz grains, SPLITS shell geometry,
	// and an effective loading. Sources and fit in data/spectra/README.md.
	static constexpr SandStain stain{40.4/(40.4 + 55.8), 5./1200, .3057638475439};
	return stain;
}

scalar SandStain::absorption(scalar nm)
{
	if (!(nm >= spectrum[0].nm && nm <= std::end(spectrum)[-1].nm))
		throw std::out_of_range("limonite wavelength outside the tabulated interval");
	const auto *b = std::lower_bound(std::begin(spectrum)+1, std::end(spectrum), nm,
									[](Sample s, scalar wavelength) { return s.nm < wavelength; });
	const auto &a = b[-1];
	const auto logK = a.logK + (b->logK-a.logK)*((nm-a.nm)/(b->nm-a.nm));
	return 4*MU::PI*std::pow(10., logK)/(nm*1e-9);
}

Color SandStain::transmission(scalar pigmentMetres)
{
	if (pigmentMetres == 0) return {1,1,1,1};
	if (!(pigmentMetres > 0)) throw std::invalid_argument("invalid limonite path length");
	static const VisibleBand band;
	const auto rgb = Colorimetry::integrate([&](std::size_t i, const auto &d) {
		return d.power * std::exp(-band.rates[i]*pigmentMetres);
	});
	// A strongly selective spectrum can leave the positive linear-sRGB
	// gamut. Absorption alone may neither add energy nor reverse its sign.
	return {std::clamp(rgb.r()/band.white.r(), 0., 1.), std::clamp(rgb.g()/band.white.g(), 0., 1.),
			std::clamp(rgb.b()/band.white.b(), 0., 1.), 1};
}

bool SandStain::coated(const v3s &site, std::uint32_t seed) const
{
	// A separate hash stream keeps colour independent of site jitter and
	// makes the answer identical on entry, return and reverse traversal.
	const auto id = SandPacking::site(int(std::floor(site.x())), int(std::floor(site.y())),
									 int(std::floor(site.z())), seed ^ 0xb82ba549u);
	return id*0x1p-32 < fraction;
}

scalar SandStain::shellLength(const v3s &origin, const v3s &dir, scalar length, scalar radius) const
{
	// The segment is already inside the outer sphere. Subtract only the
	// portion inside its core. A Voronoi contact may cut the layer short.
	const auto core = radius*(1 - 2*relativeThickness);
	const auto offset = origin.cross(dir);
	const scalar h2 = core*core - offset.dot(offset);
	if (h2 <= 0) return length;
	const scalar mid = -origin.dot(dir), h = std::sqrt(h2);
	return std::clamp(mid-h, 0., length) + std::clamp(length-(mid+h), 0., length);
}
}
