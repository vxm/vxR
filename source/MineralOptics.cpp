#include "MineralOptics.h"
#include "MathUtils.h"
#include "QuartzPhase.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>

namespace vxCore
{
namespace
{
constexpr unsigned firstNm = 380, lastNm = 780, wavelengths = lastNm - firstNm + 1;
constexpr scalar quartzK[] = {
#include "../data/spectra/quartz-s1.inc"
};
static_assert(std::size(quartzK) == (26400 - 12800)/100 + 1);

unsigned indexOf(unsigned nm)
{
	if (nm < firstNm || nm > lastNm)
		throw std::out_of_range("quartz wavelength outside 380 to 780 nm");
	return nm-firstNm;
}

// Interpolate the retrieved k on its native wavenumber grid.
scalar quartzAbsorption(unsigned nm)
{
	const auto waveNumber = 1e7/nm; // cm^-1
	const auto u = (waveNumber-12800)/100;
	const auto i = static_cast<unsigned>(u);
	const auto k = quartzK[i] + (u-i)*(quartzK[i+1]-quartzK[i]);
	return 4*MU::PI*100*waveNumber*k;
}
}

scalar MineralOptics::quartzIor(unsigned nm)
{
	// Ghosh (1999), alpha quartz at room temperature, lambda in microns.
	// Trace one isotropic dielectric with the mean principal permittivity.
	static const auto indices = [] {
		std::array<scalar, wavelengths> n{};
		for (unsigned j = 0; j < wavelengths; ++j)
		{
			const scalar lambda = (firstNm+j)*.001, t = lambda*lambda;
			const auto ordinary = 1.28604141 + 1.07044083*t/(t-.0100585997) + 1.10202242*t/(t-100);
			const auto extraordinary = 1.28851804 + 1.09509924*t/(t-.0102101864) + 1.15662475*t/(t-100);
			n[j] = std::sqrt((2*ordinary + extraordinary)/3);
		}
		return n;
	}();
	return indices[indexOf(nm)];
}

const MineralOptics &MineralOptics::spectralQuartz(unsigned nm)
{
	// Distinct wavelengths may build concurrently. The first ray at a
	// wavelength pays for its phase table. All later rays share it.
	struct Row
	{
		QuartzPhase::Band band;
		MineralOptics optics;
	};
	struct Slot
	{
		std::once_flag ready;
		std::unique_ptr<Row> row;
	};
	static std::array<Slot, wavelengths> cache;
	auto &slot = cache[indexOf(nm)];
	std::call_once(slot.ready, [&] {
		auto row = std::make_unique<Row>();
		QuartzPhase::tabulate(row->band, 1e7/nm, quartzIor(nm));
		row->optics.absorption.fill(quartzAbsorption(nm));
		row->optics.scattering.fill(QuartzPhase::fraction / QuartzPhase::chord * row->band.efficiency);
		row->optics.monochrome = &row->band;
		slot.row = std::move(row);
	});
	return slot.row->optics;
}

const MineralOptics &MineralOptics::spectralSand(unsigned nm)
{
	// Fit the same whole-grain QS550 observations with the dispersive
	// host index at 550 nm. Reproduce with --fit-spectral-sand.
	static const auto profiles = [] {
		std::array<MineralOptics, wavelengths> result;
		constexpr scalar absorption = 106.5532170594494;
		constexpr scalar scattering = 7230.32231424602;
		const auto reference = quartzAbsorption(550);
		for (unsigned j = 0; j < wavelengths; ++j)
		{
			const auto relative = quartzAbsorption(firstNm+j)/reference;
			result[j].absorption.fill(absorption*relative);
			result[j].scattering.fill(scattering);
		}
		return result;
	}();
	return profiles[indexOf(nm)];
}

scalar MineralOptics::meanCosine(unsigned channel) const
{
	if (monochrome) return monochrome->meanCosine;
	return phase ? phase->bands.at(channel).meanCosine : 0;
}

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
		if (!collision) return;
		if (!monochrome)
		{
			const auto z = 2*MU::getRand()-1;
			const auto phi = 2*MU::PI*MU::getRand();
			const auto r = std::sqrt(std::max(0., 1-z*z));
			dir = {r*std::cos(phi), r*std::sin(phi), z};
			return;
		}
	}
	else
	{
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
	}

	// Tabulated bin mass is linear in cosine within each interval.
	// The common interval width and uniform azimuth cancel in the ratio.
	const auto &cdf = monochrome ? monochrome->cdf : phase->bands[choose(weight)].cdf;
	const auto u = MU::getRand();
	const auto j = std::upper_bound(cdf.begin(), cdf.end()-1, u) - cdf.begin();
	const auto t = (u - cdf[j-1]) / (cdf[j] - cdf[j-1]);
	const auto &cosine = QuartzPhase::grid();
	const auto mu = cosine[j-1] + t*(cosine[j] - cosine[j-1]);
	if (phase)
	{
		RGB density{};
		for (unsigned i = 0; i < 3; ++i)
			density[i] = phase->bands[i].cdf[j] - phase->bands[i].cdf[j-1];
		reweight(weight, density);
	}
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
		const auto reduced = scattering[i] * (1-meanCosine(i));
		const auto loss = std::sqrt(absorption[i] / (absorption[i] + reduced));
		return (1-loss)/(1+loss);
	};
	return {diffuse(0), diffuse(1), diffuse(2), 1};
}
}
