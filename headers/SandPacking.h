#pragma once

#include "Vector.h"
#include <cstdint>
#include <optional>

namespace vxCore::SandPacking
{
// Coordinates are measured in grain spacings in the dry shader's lattice.
inline v3s rotate(const v3s &p, scalar frequency = 1)
{
	return v3s(2 * p.x() - 2 * p.y() + p.z(),
			   p.x() + 2 * p.y() + 2 * p.z(),
			   -2 * p.x() - p.y() + 2 * p.z()) * (frequency / 3.0);
}

inline v3s unrotate(const v3s &g)
{
	return v3s(2 * g.x() + g.y() - 2 * g.z(),
			   -2 * g.x() + 2 * g.y() - g.z(),
			   g.x() + 2 * g.y() + 2 * g.z()) * (1.0 / 3.0);
}

inline std::uint32_t grainHash(std::uint32_t h)
{
	h = (h ^ (h >> 16)) * 0x7feb352du;
	h = (h ^ (h >> 15)) * 0x846ca68bu;
	return h ^ (h >> 16);
}

inline std::uint32_t site(int x, int y, int z, std::uint32_t seed)
{
	return grainHash((std::uint32_t(x)*374761393u + std::uint32_t(y)*668265263u +
					  std::uint32_t(z)*2146121005u) ^ seed);
}

inline scalar jitter(std::uint32_t id, unsigned shift)
{
	return .3 + .4 * ((id >> shift) & 1023u) / 1023;
}

// Equal-radius spheres clipped to their Voronoi cells. Overlaps form
// planar contacts instead of double extinction. Empty space is pore air.
using Grain = std::optional<v3s>; // centre, or empty for air
struct Crossing
{
	scalar distance;
	Grain beyond;
	v3s normal; // towards the next medium, zero for a free advance
};

struct Packing
{
	scalar radius; // (0, 0.7] in lattice units
	std::uint32_t seed;

	static bool inRange(const v3s &p);
	Grain at(const v3s &p) const;
	// Unit direction. Intersect exact caps and contact planes within the
	// next two spacings. A free advance never skips a boundary.
	Crossing next(const v3s &p, const v3s &d, const Grain &current) const;
};
}
