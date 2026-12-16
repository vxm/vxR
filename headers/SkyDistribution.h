#ifndef VXSKYDISTRIBUTION_H
#define VXSKYDISTRIBUTION_H

#include "Vector.h"

#include <vector>

namespace vxCore
{

/// A bounded, solid-angle weighted CDF for a latitude-longitude light map.
/// An empty distribution uses the uniform hemisphere sampler.
class SkyDistribution
{
public:
	SkyDistribution() = default;
	SkyDistribution(const scalar *rgba, unsigned width, unsigned height,
					scalar gamma, scalar gain, scalar intensity, scalar lightClamp);

	bool empty() const { return m_cdf.empty(); }
	v3s sample(const v3s &normal) const;
	/// Density per steradian of sample(normal), including the hemisphere fold.
	scalar pdf(const v3s &dir, const v3s &normal) const;

private:
	scalar spherePdf(scalar u, scalar v) const;
	unsigned columnWidth(unsigned column) const;

	unsigned m_width{0}, m_height{0};
	unsigned m_stepX{1}, m_stepY{1}, m_columns{0};
	std::vector<scalar> m_cdf;
	std::vector<scalar> m_rowCos;
};

} // namespace vxCore
#endif
