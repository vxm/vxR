#include "ThermalLayer.h"
#include "Colorimetry.h"
#include "MathUtils.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

using namespace vxCore;

namespace
{
// Integrate the emitter itself, without multiplying by daylight. The common
// 1 nm integration step cancels in the ratio of the two Planck spectra.
Color blackbody(scalar kelvin)
{
	constexpr scalar h = 6.62607015e-34, c = 299792458, k = 1.380649e-23;
	const auto rgb = Colorimetry::integrate([=](std::size_t, const auto &d) {
		const scalar l = d.nm * 1e-9;
		const scalar l2 = l * l;
		return (2 * h * c * c) / (l2 * l2 * l * std::expm1((h * c / k) / (l * kelvin)));
	});
	for (const scalar channel : {rgb.r(), rgb.g(), rgb.b()})
		if (!(channel > 0) || !std::isfinite(channel))
			throw std::invalid_argument("emissionLayer spectrum lies outside positive linear RGB");
	return rgb;
}

// Double-exponential quadrature on [0,1] resolves the edge of a thin layer.
template <class F>
scalar integral(F f)
{
	CompensatedSum sum;
	constexpr int steps = 32;
	for (int i = -4 * steps; i <= 4 * steps; ++i)
	{
		const scalar t = scalar(i) / steps;
		const scalar q = std::exp(-MU::PI * std::abs(std::sinh(t)));
		const scalar u = (i < 0 ? q : 1) / (1 + q);
		sum.add(f(u) * (MU::PI * std::cosh(t) * q / ((1 + q) * (1 + q))));
	}
	return sum.value() / steps;
}
}

scalar ThermalLayer::transmission(scalar mu) const
{
	return mu > 0 ? std::exp(-m_tau / mu) : 0;
}

ThermalLayer::ThermalLayer(scalar coreKelvin, scalar skinKelvin, scalar opticalDepth)
	: m_tau(opticalDepth)
{
	if (!(coreKelvin >= skinKelvin && skinKelvin > 0 && opticalDepth > 0) ||
		!std::isfinite(coreKelvin) || !std::isfinite(opticalDepth))
		throw std::invalid_argument("emissionLayer requires core K >= skin K > 0 and positive optical depth");
	const auto hot = blackbody(coreKelvin);
	m_ratio = blackbody(skinKelvin) / hot;
	if (coreKelvin == skinKelvin) return;

	// Mean transmission under the projected geometric hemisphere. For a
	// smooth normal tilted by alpha, integrate the azimuth of max(ng.w,0)
	// analytically. The overlap correction only spans mu < sin(alpha).
	const scalar aligned = integral([&](scalar mu) { return 2 * mu * transmission(mu); });
	// Sample uniformly in sqrt(1-cos(alpha)) to resolve nearly aligned normals.
	constexpr int count = 4096;
	m_means.resize(count + 1);
	m_means[0] = aligned;
	for (int i = 1; i <= count; ++i)
	{
		const scalar x = scalar(i) / count;
		const scalar c = 1 - x * x, s = x * std::sqrt(1 + c);
		// mu = s sin(pi u/2). The Jacobian cancels 2/pi.
		m_means[i] = c * aligned + integral([&](scalar u) {
			const scalar angle = (MU::PI / 2) * u;
			const scalar mu = s * std::sin(angle), a = s * std::cos(angle), b = c * mu;
			return transmission(mu) * a * (a - b * std::atan2(a, b));
		});
	}
}

scalar ThermalLayer::meanTransmission(scalar cosine) const
{
	const scalar x = (m_means.size() - 1) * std::sqrt(1 - std::clamp(cosine, 0.0, 1.0));
	const int i = std::clamp(int(x) - 1, 0, int(m_means.size()) - 4);
	const scalar t = x - i;
	const auto *v = &m_means[i];
	// Cubic interpolation of four consecutive samples, including the endpoints.
	return std::clamp(((3 - t) * (2 - t) * ((1 - t) * v[0] + 3 * t * v[1]) +
					   t * (t - 1) * (3 * (3 - t) * v[2] + (t - 2) * v[3])) / 6, 0.0, 1.0);
}

Color ThermalLayer::apply(const Color &radiance, scalar mu, scalar normalCosine) const
{
	if (m_means.empty()) return radiance;
	const scalar tr = transmission(mu), mean = meanTransmission(normalCosine);
	const auto gain = [&](scalar a) {
		return (a + (1 - a) * tr) / (a + (1 - a) * mean);
	};
	return {radiance.r() * gain(m_ratio.r()), radiance.g() * gain(m_ratio.g()),
			radiance.b() * gain(m_ratio.b()), 0};
}
