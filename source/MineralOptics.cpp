#include "MineralOptics.h"
#include "MathUtils.h"
#include "QuartzPhase.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace vxCore
{
const MineralOptics &MineralOptics::veinQuartz()
{
	// Herbin et al. S1, ARIA table. Kinnunen (1989) specimen 3 for
	// aqueous inclusion geometry. See data/spectra/README.md for scope.
	static const auto profile = [] {
		constexpr RGB k{6.28332e-6, 5.54056e-6, 4.62559e-6};
		const auto &p = QuartzPhase::get();
		MineralOptics result{{}, {}, &p};
		for (unsigned i = 0; i < 3; ++i)
		{
			result.absorption[i] = 4 * MU::PI * 100 * QuartzPhase::wavenumber[i] * k[i];
			result.scattering[i] = QuartzPhase::fraction / QuartzPhase::chord * p.bands[i].efficiency;
		}
		return result;
	}();
	return profile;
}

const MineralOptics &MineralOptics::quartzQS550()
{
	// Inverse fit to two whole-grain moments under explicit Fresnel
	// reflection/refraction. Reproduce with vxr_quartz_test --fit-sand.
	constexpr scalar a = 107.54813157, s = 7259.73834289;
	static const MineralOptics profile{{a,a,a}, {s,s,s}, nullptr};
	return profile;
}

namespace
{
unsigned choose(const Color &w)
{
	const auto u = MU::getRand(w.r() + w.g() + w.b());
	if (u < w.r()) return 0;
	if (u < w.r() + w.g()) return 1;
	return w.b() > 0 ? 2 : w.g() > 0 ? 1 : 0;
}

// Draw one channel with probability w_i / sum(w), then sample its
// distribution. Divide by the mixture density, including on clipped legs.
// A common scale on the three likelihoods cancels in this expression.
void reweight(Color &w, const MineralOptics::RGB &likelihood)
{
	const auto sum = w.r() + w.g() + w.b();
	const auto r = w.r()*likelihood[0], g = w.g()*likelihood[1], b = w.b()*likelihood[2];
	const auto norm = r + g + b;
	if (!(norm > 0))
		w.set(0, 0, 0, w.alpha());
	else
		w.set(sum*(r/norm), sum*(g/norm), sum*(b/norm), w.alpha());
}
}

scalar MineralOptics::flight(const Color &weight) const
{
	const auto channel = phase ? choose(weight) : 0;
	return -std::log1p(-MU::getRand()) / scattering[channel];
}

void MineralOptics::apply(scalar distance, bool collision, v3s &dir, Color &weight) const
{
	if (!phase)
	{
		const auto t = std::exp(-absorption[0]*distance);
		weight.set(weight.r()*t, weight.g()*t, weight.b()*t, weight.alpha());
		if (collision)
		{
			const auto z = 2*MU::getRand()-1;
			const auto phi = 2*MU::PI*MU::getRand();
			const auto r = std::sqrt(std::max(0., 1-z*z));
			dir = {r*std::cos(phi), r*std::sin(phi), z};
		}
		return;
	}

	// Factor out the smallest active rate before exponentiation so a
	// long free flight cannot turn all three likelihoods into zero.
	const RGB w{weight.r(), weight.g(), weight.b()};
	auto slow = std::numeric_limits<scalar>::infinity();
	for (unsigned i = 0; i < 3; ++i)
		if (w[i] > 0) slow = std::min(slow, scattering[i]);
	if (!std::isfinite(slow)) return;
	RGB density{};
	for (unsigned i = 0; i < 3; ++i)
		if (w[i] > 0)
			density[i] = std::exp((slow-scattering[i])*distance) * (collision ? scattering[i] : 1);
	reweight(weight, density);
	weight *= Color(std::exp(-absorption[0]*distance), std::exp(-absorption[1]*distance),
					std::exp(-absorption[2]*distance), 1);
	if (!collision || !(weight.r() + weight.g() + weight.b() > 0)) return;

	// Tabulated bin mass is linear in cosine within each interval.
	// The common interval width and uniform azimuth cancel in the ratio.
	const auto &cdf = phase->bands[choose(weight)].cdf;
	const auto u = MU::getRand();
	const auto j = std::upper_bound(cdf.begin(), cdf.end()-1, u) - cdf.begin();
	const auto t = (u - cdf[j-1]) / (cdf[j] - cdf[j-1]);
	const auto mu = phase->cosine[j-1] + t*(phase->cosine[j] - phase->cosine[j-1]);
	for (unsigned i = 0; i < 3; ++i)
		density[i] = phase->bands[i].cdf[j] - phase->bands[i].cdf[j-1];
	reweight(weight, density);
	const auto phi = 2*MU::PI*MU::getRand();
	const auto r = std::sqrt(std::max(0., 1-mu*mu));
	const auto axis = dir.cross(std::abs(dir.z()) < .9 ? v3s::constZ : v3s::constY).unit();
	dir = (dir*mu + axis*(r*std::cos(phi)) + dir.cross(axis)*(r*std::sin(phi))).unit();
}

bool MineralOptics::advance(scalar limit, scalar &distance, v3s &dir, Color &weight) const
{
	const auto sample = flight(weight);
	distance = std::min(sample, limit);
	apply(distance, sample < limit, dir, weight);
	return sample < limit;
}

Color MineralOptics::guide() const
{
	// Use the transport mean free path only for the denoiser guide.
	auto diffuse = [&](unsigned i) {
		const auto reduced = scattering[i] * (phase ? 1-phase->bands[i].meanCosine : 1);
		const auto loss = std::sqrt(absorption[i] / (absorption[i] + reduced));
		return (1-loss)/(1+loss);
	};
	return {diffuse(0), diffuse(1), diffuse(2), 1};
}
}
