#include "QuartzPhase.h"
#include "CompensatedSum.h"
#include "MathUtils.h"
#include <cmath>
#include <complex>
#include <vector>

namespace vxCore
{
namespace
{
// Daimon & Masumura (2007), distilled water at 20 C, wavelength in microns.
// https://doi.org/10.1364/AO.46.003811
// Pure water approximates the variable brine and vapour in natural quartz.
scalar waterIor(scalar wavelength)
{
	const scalar t = wavelength * wavelength;
	return std::sqrt(1 + .5684027565 * t / (t - .005101829712)
					   + .1726177391 * t / (t - .01821153936)
					   + .02086189578 * t / (t - .02620722293)
					   + .1130748688 * t / (t - 10.69792721));
}

using Complex = std::complex<scalar>;
struct Mode { Complex a, b; };

// Bohren & Huffman, eq. 4.88, for real relative index m. The volume walk
// already handles host absorption independently of inclusion scattering.
std::vector<Mode> modes(scalar x, scalar m)
{
	const unsigned count = unsigned(std::ceil(x + 4 * std::cbrt(x) + 4));
	// Downward logarithmic derivative of the internal Riccati-Bessel
	// function. Start well above the last retained mode (mx < x here).
	std::vector<scalar> d(count + 1);
	scalar derivative = 0;
	for (unsigned n = count + 50; n > 1; --n)
	{
		const scalar t = n / (m * x);
		derivative = t - 1 / (derivative + t);
		if (n <= count + 1) d[n-1] = derivative;
	}

	std::vector<Mode> result;
	result.reserve(count);
	Complex previous(std::sin(x), -std::cos(x));
	Complex current = previous / x - Complex(std::cos(x), std::sin(x));
	for (unsigned n = 1; n <= count; ++n)
	{
		// Include the angular series prefactor once per mode.
		const scalar factor = (2.0 * n + 1) / (n * (n + 1));
		auto coefficient = [&](scalar t) {
			const Complex z = (t + n / x) * current - previous;
			return factor * z.real() / z;
		};
		result.push_back({coefficient(d[n] / m), coefficient(m * d[n])});
		const auto next = ((2 * n + 1) / x) * current - previous;
		previous = current;
		current = next;
	}
	return result;
}

// Sum both polarizations (Bohren & Huffman, eq. 4.74). The recurrence
// avoids divisions by sin(theta) on the forward and backward axes.
scalar intensity(const std::vector<Mode> &series, scalar mu)
{
	Complex perpendicular{}, parallel{};
	scalar prior = 0, pi = 1;
	scalar n = 1;
	for (const auto &mode : series)
	{
		const scalar tau = n * mu * pi - (n + 1) * prior;
		perpendicular += mode.a * pi + mode.b * tau;
		parallel += mode.a * tau + mode.b * pi;
		const scalar next = ((2*n + 1) * mu * pi - (n + 1) * prior) / n;
		prior = pi;
		pi = next;
		++n;
	}
	return std::norm(perpendicular) + std::norm(parallel);
}
}

const std::array<scalar, QuartzPhase::bins + 1> &QuartzPhase::grid()
{
	static const auto nodes = [] {
		std::array<scalar, bins+1> result{};
		for (unsigned i = 0; i <= bins; ++i)
			result[i] = std::cos(MU::PI * i / bins);
		return result;
	}();
	return nodes;
}

QuartzPhase::QuartzPhase()
{
	for (unsigned c = 0; c < bands.size(); ++c)
		tabulate(bands[c], wavenumber[c], hostIor);
}

void QuartzPhase::tabulate(Band &band, scalar waveNumber, scalar host)
{
	const auto &cosine = grid();
	// For spheres, the mean intercept is 4r/3. Matching the observed
	// volume fraction and intercept preserves the geometrical hit rate.
	constexpr scalar radius = .75 * chord;
	const scalar x = 2 * MU::PI * host * radius * (100 * waveNumber);
	const auto series = modes(x, waterIor(1e4 / waveNumber) / host);
	CompensatedSum area, moment;
	band.cdf[0] = 0;
	for (unsigned i = 1; i <= bins; ++i)
	{
		// Four-point Gauss-Legendre integration over d(cos theta).
		const scalar half = (cosine[i-1] - cosine[i]) * .5;
		const scalar mid = (cosine[i-1] + cosine[i]) * .5;
		auto pair = [&](scalar node, scalar weight) {
			for (const scalar mu : {mid - node * half, mid + node * half})
			{
				const scalar mass = half * weight * intensity(series, mu);
				area.add(mass);
				moment.add(mu * mass);
			}
		};
		pair(.339981043584856265, .652145154862546143);
		pair(.861136311594052575, .347854845137453857);
		band.cdf[i] = area.value();
	}
	band.efficiency = area.value() / (x*x);
	band.meanCosine = moment.value() / area.value();
	for (auto &p : band.cdf) p /= area.value();
}

const QuartzPhase &QuartzPhase::get()
{
	static const QuartzPhase table;
	return table;
}
}
