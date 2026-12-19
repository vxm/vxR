#pragma once
#include "Color.h"
#include "Ray.h"
#include <limits>
#include <array>
#include <vector>

namespace vxCore
{
class Node;

// A bounded medium is independent of surface intersections. Distances are
// measured in world units, absorption coefficients in inverse world units.
class Volume
{
	v3s m_low, m_high, m_extinction;
	scalar m_density;
	v3s m_scattering = v3s::zero;
	scalar m_g = 0;
	int m_orders = 1;
	std::array<int,3> m_size{};
	std::vector<scalar> m_cells;
	scalar integrate(const Ray &ray, scalar limit, scalar *target) const;

public:
	Volume(v3s low, v3s high, v3s absorption, scalar density = 1);
	void setScattering(v3s coefficient, scalar g);
	int orders() const { return m_orders; }
	bool scatters() const { return m_scattering.dot(m_scattering) > 0; }
	scalar anisotropy() const { return m_g; }
	scalar phase(scalar cosine) const;
	// Conditional single-scattering estimator. Includes the scattering
	// coefficient and transmittance to the sample, divided by distance PDF.
	Color sample(const Ray &ray, scalar limit, scalar total, scalar u, scalar &distance) const;
	static Volume read(const Node &node);
	void setGrid(std::array<int,3> size, std::vector<scalar> densities);
	scalar column(const Ray &ray, scalar limit = std::numeric_limits<scalar>::infinity()) const
	{
		return integrate(ray, limit, nullptr);
	}
	Color transmit(const Color &energy, scalar columnDensity) const;
};
}
