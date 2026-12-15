#include "CirclesMap.h"

#include <algorithm>
#include <cmath>

using namespace vxCore;

Color CirclesMap::compute(const Collision &collision, const Color &innerColor,
						  const Color &outerColor) const
{
	const auto &uv = collision.uv();
	const scalar edge = std::min(std::min(uv.x(), scalar(1.0) - uv.x()),
								 std::min(uv.y(), scalar(1.0) - uv.y()));
	// The seam around the brick. It was left as the plain outer color.
	if (edge < scalar(0.08))
	{
		return outerColor * scalar(0.72);
	}

	const scalar dx = uv.x() - scalar(0.5);
	const scalar dy = uv.y() - scalar(0.5);
	const scalar dist = std::sqrt(dx * dx + dy * dy);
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
