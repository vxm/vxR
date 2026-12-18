#pragma once
#include "MathUtils.h"
#include <cmath>

namespace vxCore
{
// Uniform solid angle of a sphere as seen from an exterior receiver.
struct CausticCone
{
	v3s axis = v3s::zero;
	scalar width = 0;

	// Keep the largest nearby silhouette that intersects the receiver hemisphere.
	bool consider(const v3s &delta, scalar radius, const v3s &normal)
	{
		const scalar d2 = delta.dot(delta);
		if (!(radius > 0 && d2 > radius * radius && d2 <= 64 * radius * radius))
			return false;
		const scalar s2 = radius * radius / d2;
		const scalar w = s2 / (1 + std::sqrt(1 - s2));
		if (w <= width || normal.dot(delta) <= -radius)
			return false;
		axis = delta.unit();
		width = w;
		return true;
	}

	scalar pdf(const v3s &dir) const
	{
		return width > 0 && dir.dot(axis) >= 1 - width ?
			1 / (2 * MathUtils::PI * width) : 0;
	}

	v3s sample(scalar u, scalar v) const
	{
		const scalar h = u * width;
		const scalar r = std::sqrt(h * (2 - h));
		const scalar phi = 2 * MathUtils::PI * v;
		const auto t = axis.cross(std::abs(axis.z()) < .9 ? v3s::constZ : v3s::constY).unit();
		return (axis * (1 - h) + t * (r * std::cos(phi)) +
				axis.cross(t) * (r * std::sin(phi))).unit();
	}
};
}
