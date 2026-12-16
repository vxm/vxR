#include "TriRef.h"
#include "PerfStats.h"

#include <cmath>
#include <limits>

using namespace vxCore;

vxCore::TriRef::TriRef(const v3s &a, const v3s &b, const v3s &c, const v3s &in1,
					   const v3s &in2, const v3s &in3, const v2s &iuv1,
					   const v2s &iuv2, const v2s &iuv3)
	: p1(a), p2(b), p3(c), n1(in1), n2(in2), n3(in3), uv1(iuv1), uv2(iuv2),
	  uv3(iuv3)
{
}

TriRef::TriRef(TriRef &&other)
	: p1(other.p1), p2(other.p2), p3(other.p3), n1(other.n1), n2(other.n2),
	  n3(other.n3), uv1(other.uv1), uv2(other.uv2), uv3(other.uv3),
	  ah(other.ah)
{
}

scalar &TriRef::computeArea()
{
	ah = (p2 - p1).cross(p3 - p1).length() * 0.5;
	return ah;
}

scalar TriRef::area() const { return ah; }

scalar &TriRef::area() { return ah; }

v3s TriRef::normal() const { return n1; }

bool TriRef::throwRay(const Ray &ray) const { return hasCollision(ray); }

int TriRef::throwRay(const Ray &ray, Collision &collide) const
{
	PERF_COUNT(kTriTest);
	collide.setValid(false);
	const v3s d = ray.direction();
	if (ray.m_vision != VisionType::kInterior && !n1.follows(d))
	{
		PERF_COUNT(kTriBackfaceReject);
		return 0;
	}

	// Möller–Trumbore. A parallel ray has no unique intersection. Testing
	// the determinant avoids treating the world origin as a fallback hit.
	const v3s e1 = p2 - p1, e2 = p3 - p1;
	const v3s p = d.cross(e2);
	const scalar det = e1.dot(p);
	constexpr scalar eps = 16 * std::numeric_limits<scalar>::epsilon();
	if (std::abs(det) <= eps * 2 * area())
	{
		return 0;
	}

	const scalar inv = 1 / det;
	const v3s offset = ray.origin() - p1;
	const scalar u = offset.dot(p) * inv;
	if (u < -eps || u > 1 + eps)
	{
		return 0;
	}

	const v3s q = offset.cross(e1);
	const scalar v = d.dot(q) * inv;
	const scalar t = e2.dot(q) * inv;
	if (v < -eps || u + v > 1 + eps || !(t > 0))
	{
		return 0;
	}

	const scalar w = 1 - u - v;
	collide.setPosition(ray.origin() + d * t);
	collide.setNormal(n1 * w + n2 * u + n3 * v);
	collide.setUV(uv1 * w + uv2 * u + uv3 * v);
	collide.setValid(true);
	return 1;
}

bool TriRef::hasCollision(const Ray &ray) const
{
	Collision hit;
	return throwRay(ray, hit) == 1;
}
