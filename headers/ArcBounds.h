#pragma once
#include "Vector.h"

namespace vxCore
{
class Plane;

// Enclose an arc in the box of its two endpoints expanded by its sag.
struct ArcBounds
{
	v3s a, b, lo, hi;
	scalar radius;
	ArcBounds(const v3s &start, const v3s &end, scalar sag);
	bool mayIntersect(const Plane &plane) const;
};
}
