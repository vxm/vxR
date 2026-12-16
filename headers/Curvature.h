#ifndef VXCURVATURE_H
#define VXCURVATURE_H

#include "Vector.h"
#include <algorithm>
#include <cmath>

namespace vxCore::Curvature
{
// Positive on exposed surfaces. A sphere of radius scale has a mask of 0.5.
inline scalar smooth(scalar mean, scalar scale)
{
	const scalar x = mean * scale;
	if (!std::isfinite(x))
		return std::isinf(x) ? std::copysign(scalar(1), x) : 0;
	return x / (1 + std::abs(x));
}

// Sharp corners have no finite point curvature. Spread their influence
// over a world-space band, with zero slope at both ends.
inline scalar edge(scalar distance, scalar width)
{
	if (!(width > 0) || distance >= width)
		return 0;
	const scalar t = 1 - std::max(distance, scalar(0)) / width;
	return t * t * (3 - 2 * t);
}

// Local origin at the base. A standing stud joins the flat top of a brick
// at a concave seam, whereas a freestanding cylinder has two convex rims.
inline scalar cylinder(const v3s &p, const v3s &normal, scalar radius, scalar height,
					   scalar scale, bool stud)
{
	if (!(radius > 0 && height > 0 && scale > 0))
		return 0;
	if (normal.y() != 0)
		return edge(radius - std::hypot(p.x(), p.z()), std::min(scale, radius));
	const scalar width = std::min(scale, height * 0.5);
	const scalar top = edge(height - p.y(), width);
	const scalar base = edge(p.y(), width);
	return (1 - top - base) * smooth(0.5 / radius, scale) + top + (stud ? -base : base);
}
} // namespace vxCore::Curvature
#endif
