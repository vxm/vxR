#pragma once

#include "Vector.h"
#include <algorithm>
#include <cstddef>
#include <limits>
#include <vector>

namespace vxCore
{
class Node;
class SceneParser;

// Dry air in a thermal layer above Sun Court. Distances are world metres.
// The optical index is absolute. Outside the layer n is the ambient value.
class HeatedAir
{
public:
	struct Settings
	{
		scalar ambientC = 28, surfaceC = 55, pressurePa = 101325;
		scalar scaleHeight = .01, edgeFade = 1;
	};
	struct Sample
	{
		scalar n;
		v3s gradient; // Cartesian gradient of n in inverse metres
		scalar height; // signed elevation above the thermal terrain in metres
		v3s slope; // gradient of height
	};
	// Flat test layer in [-halfExtent,halfExtent] in X and Z.
	explicit HeatedAir(const Settings &, scalar groundY = 0, scalar halfExtent = 100);
	// Call after the scene has bound its terrain meshes.
	static HeatedAir read(const Node &, SceneParser &);
	Sample sample(const v3s &position, unsigned nm) const;
	scalar ambient(unsigned nm) const;
	v3s lower() const { return m_lower; }
	v3s upper() const { return m_upper; }
	scalar scaleHeight() const { return m_settings.scaleHeight; }
	scalar edgeFade() const { return m_settings.edgeFade; }
	bool uniform() const { return m_settings.surfaceC == m_settings.ambientC; }
	scalar terrainStep() const
	{
		return m_heights.empty() ? std::numeric_limits<scalar>::infinity() : std::min(m_dx,m_dz);
	}
	// Global bound on change in height per metre of geometric travel.
	scalar heightRateBound() const { return m_heightRate; }
	// Upper bound on |gradient(n)|/n, including edges and below-ground
	// continuation. The 380 nm bound covers the whole wavelength range.
	scalar curvatureBound(unsigned nm = 380) const;

private:
	struct Ground { scalar y, dx, dz; };
	Ground ground(scalar x, scalar z) const;
	Settings m_settings;
	v3s m_lower, m_upper;
	scalar m_ambientScale, m_flatY, m_dx = 0, m_dz = 0, m_heightRate = 1;
	std::size_t m_nx = 0, m_nz = 0;
	std::vector<scalar> m_heights;
};
}
