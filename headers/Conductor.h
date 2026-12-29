#ifndef VXCONDUCTOR_H
#define VXCONDUCTOR_H

#include "Color.h"

#include <array>
#include <string_view>

namespace vxCore
{

/// Linear RGB equivalents of measured mineral reflectances under D65.
/// These describe the deposits separately from the conductor's n and k.
struct PatinaReflectance
{
	Color cuprite, malachite;
	static const PatinaReflectance &usgs();
};

/// Measured optical constants for a bare metal in air. Named profiles
/// are immutable and shared by all shaders and render workers.
class Conductor
{
public:
	struct Sample
	{
		scalar nm, n, k;
	};

	static const Conductor *find(std::string_view name);
	static scalar fresnel(scalar cosine, scalar n, scalar k);
	/// Direct 1 nm integration under D65, before RGB gamut bounds.
	Color integrate(scalar cosine) const;
	/// Bounded linear RGB reflectance at the microfacet incidence angle.
	Color reflectance(scalar cosine) const;
	const Color &normalReflectance() const { return m_normal; }

const Color &averageReflectance() const { return m_average; }

private:
	Color m_average;
	Conductor(const Sample *samples, std::size_t count);
	static constexpr unsigned bands = 401, intervals = 16, order = 12;
	std::array<Sample, bands> m_spectrum;
	std::array<std::array<Color, order + 1>, intervals> m_coefficients;
	Color m_normal;
};

} // namespace vxCore
#endif
