#ifndef VXR_COLORIMETRY_H
#define VXR_COLORIMETRY_H

#include "CompensatedSum.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <stdexcept>

namespace vxCore::Colorimetry
{
struct Daylight
{
	int nm;
	scalar x, y, z, power;
};
inline constexpr Daylight cieDaylight[] = {
#include "../data/spectra/daylight.inc"
};

constexpr bool finitePositive(scalar v)
{
	return v > 0 && v <= std::numeric_limits<scalar>::max();
}

constexpr bool validDaylight()
{
	int nm = 380;
	for (const auto &d : cieDaylight)
		if (d.nm != nm++ || !finitePositive(d.power) || !finitePositive(d.x) ||
			!finitePositive(d.y) || !(d.z == 0 || finitePositive(d.z)))
			return false;
	return nm == 781;
}
static_assert(validDaylight());

// XYZ to linear sRGB, D65 white point.
inline Color linearRgb(const Color &xyz)
{
	const scalar x = xyz.r(), y = xyz.g(), z = xyz.b();
	return {(12831 * x - 1974 * z) / 3959 - 329 * y / 214,
			(-851781 * x + 1648619 * y + 36519 * z) / 878810,
			(705 * x - 2585 * y) / 12673 + 705 * z / 667, 1};
}

template <class Spectrum>
Color integrate(Spectrum f)
{
	RadianceSum xyz;
	for (std::size_t i = 0; i < std::size(cieDaylight); ++i)
	{
		const auto &d = cieDaylight[i];
		const scalar weight = (i == 0 || i + 1 == std::size(cieDaylight)) ? 0.5 : 1;
		const scalar power = weight * f(i, d);
		xyz.add({power * d.x, power * d.y, power * d.z, 1});
	}
	return linearRgb(xyz.value());
}

// Slow visible-range slope of tungsten emissivity. The absolute scale
// cancels when the spectrum is reduced to a luminance-normalized colour.
inline scalar tungstenEmissivity(int nm)
{
	return 0.470 - 0.055 * (scalar(nm) - 380) / 400;
}

// Planck spectral radiance of a thermal radiator, integrated against the
// CIE 1931 observer. Daylight is omitted: this is the emitter itself.
inline Color planckRgb(scalar kelvin, bool tungsten)
{
	if (!(kelvin > 0) || !std::isfinite(kelvin))
		throw std::invalid_argument("temperature requires a finite positive kelvin value");
	constexpr scalar h = 6.62607015e-34, c = 299792458, k = 1.380649e-23;
	auto rgb = integrate([=](std::size_t, const auto &d) {
		const scalar l = d.nm * 1e-9;
		const scalar l2 = l * l;
		const scalar planck =
			(2 * h * c * c) / (l2 * l2 * l * std::expm1((h * c / k) / (l * kelvin)));
		return tungsten ? planck * tungstenEmissivity(d.nm) : planck;
	});
	rgb.setR(std::max(rgb.r(), scalar(0)));
	rgb.setG(std::max(rgb.g(), scalar(0)));
	rgb.setB(std::max(rgb.b(), scalar(0)));
	const scalar y = 0.2126 * rgb.r() + 0.7152 * rgb.g() + 0.0722 * rgb.b();
	if (!(y > 0) || !std::isfinite(y))
		throw std::invalid_argument("temperature spectrum lies outside positive linear RGB");
	return rgb / y;
}

inline Color blackbody(scalar kelvin) { return planckRgb(kelvin, false); }

// Incandescent tungsten: Planck radiance times the filament emissivity.
inline Color incandescent(scalar kelvin) { return planckRgb(kelvin, true); }

}
#endif
