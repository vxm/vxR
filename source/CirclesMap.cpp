#include "CirclesMap.h"

#include <algorithm>
#include <cmath>

using namespace vxCore;

Color CirclesMap::compute(const Collision &collision, const Color &innerColor,
						  const Color &outerColor) const
{
	const auto &uv = collision.uv();
	const scalar dx = uv.x() - scalar(0.5);
	const scalar dy = uv.y() - scalar(0.5);
	// The 2019 disk has one boundary and no perimeter seam.
	if (m_pattern == Pattern::Disk)
		return dx * dx + dy * dy < 0.35 * 0.35 ? innerColor : outerColor;

	const scalar edge = std::min(std::min(uv.x(), scalar(1.0) - uv.x()),
								 std::min(uv.y(), scalar(1.0) - uv.y()));
	const scalar dist = std::sqrt(dx * dx + dy * dy);
	if (m_pattern == Pattern::Rings)
	{
		// The 2015 radii with the face pigment in place of black and white.
		if (edge < 0.01) return outerColor * 0.74;
		if (dist < 0.075) return outerColor * 0.68;
		if (dist < 0.30) return outerColor;
		if (dist < 0.31) return outerColor * 0.60;
		if (dist < 0.40) return innerColor;
		if (dist < 0.41) return outerColor * 0.60;
		return outerColor * 0.94;
	}
	if (edge < scalar(0.08))
	{
		return outerColor * scalar(0.72);
	}

	if (dist < scalar(0.22))
	{
		return innerColor;
	}
	if (dist < scalar(0.28))
	{
		return innerColor * scalar(0.82);
	}
	return outerColor;
}

Color CirclesMap::compute(const Collision &collision) const
{
	return compute(collision, Color::white, Color(0.72, 0.72, 0.68, 1.0));
}
