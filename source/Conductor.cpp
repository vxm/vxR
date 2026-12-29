#include "Conductor.h"
#include "Colorimetry.h"
#include "MathUtils.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <iterator>
#include <limits>

using namespace vxCore;

namespace
{
constexpr Conductor::Sample copper[] = {
#include "../data/spectra/copper.inc"
};
constexpr Conductor::Sample bronze[] = {
#include "../data/spectra/bronze.inc"
};
constexpr Conductor::Sample gold[] = {
#include "../data/spectra/gold.inc"
};
using Colorimetry::cieDaylight;
using Colorimetry::finitePositive;

template <std::size_t N>
constexpr bool validSpectrum(const Conductor::Sample (&s)[N])
{
	for (std::size_t i = 0; i < N; ++i)
		if (!finitePositive(s[i].nm) || !finitePositive(s[i].n) || !finitePositive(s[i].k) ||
			(i && s[i].nm <= s[i - 1].nm))
			return false;
	return s[0].nm <= 380 && s[N - 1].nm >= 780;
}

static_assert(validSpectrum(copper) && validSpectrum(bronze) && validSpectrum(gold));

struct MineralSample
{
	scalar nm, cuprite, malachite;
};
constexpr MineralSample minerals[] = {
#include "../data/spectra/patina.inc"
};
static_assert([] {
	scalar previous = 0;
	for (const auto &s : minerals)
	{
		if (!finitePositive(s.nm) || s.nm <= previous ||
			!(s.cuprite >= 0 && s.cuprite <= 1 && s.malachite >= 0 && s.malachite <= 1))
			return false;
		previous = s.nm;
	}
	return minerals[0].nm <= cieDaylight[0].nm &&
		   previous >= cieDaylight[std::size(cieDaylight) - 1].nm;
}());

template <class Reflectance>
Color underDaylight(Reflectance f)
{
	return Colorimetry::integrate([&](std::size_t i, const auto &d) {
		return d.power * f(i);
	});
}

// A physical spectrum can project outside the RGB reflectance cube.
// Bound the material coefficient only, never the incident HDR radiance.
Color bounded(const Color &c)
{
	return {std::clamp(c.r(), 0.0, 1.0), std::clamp(c.g(), 0.0, 1.0),
			std::clamp(c.b(), 0.0, 1.0), 1};
}
} // namespace

const PatinaReflectance &PatinaReflectance::usgs()
{
	// Evaluate the two spectra once. Mixing their linear RGB projections
	// is equivalent to mixing their spectra before the linear integral.
	static const PatinaReflectance result = [] {
		const auto white = underDaylight([](std::size_t) { return 1.0; });
		auto integrate = [&](scalar MineralSample::*field) {
			std::size_t j = 1;
			return underDaylight([&](std::size_t i) {
				const scalar nm = cieDaylight[i].nm;
				while (minerals[j].nm < nm) ++j;
				const auto &a = minerals[j-1], &b = minerals[j];
				const scalar t = (nm - a.nm) / (b.nm - a.nm);
				return (1 - t) * (a.*field) + t * (b.*field);
			}) / white;
		};
		return PatinaReflectance{bounded(integrate(&MineralSample::cuprite)),
								bounded(integrate(&MineralSample::malachite))};
	}();
	return result;
}

const Conductor *Conductor::find(std::string_view name)
{
	if (name == "copper")
	{
		static const Conductor cu(copper, std::size(copper));
		return &cu;
	}
	if (name == "bronze")
	{
		static const Conductor cuSn(bronze, std::size(bronze));
		return &cuSn;
	}
	if (name == "gold")
	{
		static const Conductor au(gold, std::size(gold));
		return &au;
	}
	return nullptr;
}

scalar Conductor::fresnel(scalar cosine, scalar n, scalar k)
{
	const scalar c = std::clamp(cosine, 0.0, 1.0);
	if (c == 0)
		return 1;
	const std::complex<scalar> eta(n, k);
	const auto e2 = eta * eta;
	// q is eta times the transmitted cosine. The principal square root
	// gives attenuation into the medium for positive n and k.
	const auto q = std::sqrt(e2 - (1 - c) * (1 + c));
	const auto rs = (c - q) / (c + q);
	const auto rp = (e2 * c - q) / (e2 * c + q);
	return (std::norm(rs) + std::norm(rp)) * 0.5;
}

Color Conductor::integrate(scalar cosine) const
{
	static const auto white = underDaylight([](std::size_t) { return 1.0; });
	return underDaylight([&](std::size_t i) {
		const auto &s = m_spectrum[i];
		return fresnel(cosine, s.n, s.k);
	}) / white;
}

Conductor::Conductor(const Sample *samples, std::size_t count)
{
	static_assert(bands == std::size(cieDaylight));
	std::size_t j = 1;
	for (unsigned i = 0; i < bands; ++i)
	{
		const scalar nm = cieDaylight[i].nm;
		while (j + 1 < count && samples[j].nm < nm)
			++j;
		const auto &a = samples[j - 1], &b = samples[j];
		const scalar t = (nm - a.nm) / (b.nm - a.nm);
		m_spectrum[i] = {nm, (1 - t) * a.n + t * b.n, (1 - t) * a.k + t * b.k};
	}
	m_normal = bounded(integrate(1));

	// Tabulate the smooth, unbounded integral once per metal. Chebyshev
	// interpolation keeps the angular response accurate near grazing and
	// avoids doing hundreds of complex square roots for every light sample.
	std::array<scalar, order + 1> nodes;
	for (unsigned i = 0; i <= order; ++i)
		nodes[i] = std::cos(MU::PI * i / order);
	for (unsigned p = 0; p < intervals; ++p)
	{
		std::array<Color, order + 1> values;
		for (unsigned i = 0; i <= order; ++i)
			values[i] = integrate((p + (1 + nodes[i]) * 0.5) / intervals);
		// Subtract the midpoint to keep rounding of the constant term
		// out of the higher coefficients of the discrete cosine transform.
		const auto center = values[order / 2];
		for (unsigned k = 0; k <= order; ++k)
		{
			RadianceSum sum;
			for (unsigned i = 0; i <= order; ++i)
			{
				const unsigned phase = i * k % (2 * order);
				const scalar basis = nodes[std::min(phase, 2 * order - phase)];
				sum.add((values[i] - center) * (basis * ((i == 0 || i == order) ? 0.5 : 1)));
			}
			m_coefficients[p][k] = sum.value() * ((k == 0 || k == order ? 1.0 : 2.0) / order);
		}
		m_coefficients[p][0] += center;
	}
	RadianceSum average;
	constexpr int steps = 4096;
	for (int i = 0; i < steps; ++i)
	{
		const scalar mu = (i + .5) / steps;
		average.add(reflectance(mu) * (2 * mu / steps));
	}
	m_average = average.value();
}

Color Conductor::reflectance(scalar cosine) const
{
	if (!(cosine > 0))
		return Color(1);
	if (cosine >= 1)
		return m_normal;
	const scalar position = cosine * intervals;
	const unsigned p = static_cast<unsigned>(position);
	const scalar x = 2 * (position - p) - 1;
	const auto &a = m_coefficients[p];
	// Clenshaw recurrence on this interval, x in [-1, 1].
	Color b1, b2;
	for (unsigned k = order; k > 0; --k)
	{
		const auto next = a[k] + b1 * (2 * x) - b2;
		b2 = b1;
		b1 = next;
	}
	return bounded(a[0] + b1 * x - b2);
}
