#ifndef VXBEVEL_H
#define VXBEVEL_H

#include "Vector.h"
#include <cmath>
#include <limits>

namespace vxCore::Bevel
{
// A round is a convex core swept by a sphere. Starting at the entry to
// the sharp solid, advance to the tangent plane of the nearest point on
// the round. Convexity keeps this plane on the near side of the first hit.
// Work relative to the entry point to resolve small radii far from the eye.
template <class Separation>
bool intersect(const v3s &start, const v3s &direction, scalar limit, scalar radius,
			   scalar extent, Separation separation, scalar &travel, v3s &normal)
{
	const scalar tolerance = 32 * std::numeric_limits<scalar>::epsilon() * extent;
	travel = 0;
	for (int i = 0; i < 64; ++i)
	{
		const v3s delta = separation(start + direction * travel);
		const scalar length = delta.length();
		if (length <= radius + tolerance)
		{
			if (length > 0)
				normal = delta / length;
			return true;
		}
		const scalar approach = -direction.dot(delta);
		if (!(approach > 0))
			return false;
		travel += (length - radius) * length / approach;
		if (travel > limit + tolerance)
			return false;
	}
	return false;
}
} // namespace vxCore::Bevel
#endif
