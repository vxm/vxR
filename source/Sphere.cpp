#include "Sphere.h"
#include "Curvature.h"
#include "MathUtils.h"
#include "PerfStats.h"

#include <cmath>

using namespace vxCore;

scalar Sphere::radius() const { return m_radius; }

scalar Sphere::curvatureMask(const Collision &, scalar scale) const
{
	return m_radius > 0 && scale > 0 ? Curvature::smooth(1 / m_radius, scale) : 0;
}

void Sphere::setRadius(const scalar &radius) { m_radius = radius; }

void Sphere::updateBoundingBox()
{
	const auto &t = m_transform.origin();

	m_bb->clear();
	m_bb->extend({m_radius + t.x(), m_radius + t.y(), m_radius + t.z()});
	m_bb->extend({-m_radius + t.x(), -m_radius + t.y(), -m_radius + t.z()});
}

namespace
{

// Project the center onto the ray and intersect the chord. This works
// even for a zero Z direction and avoids subtracting two squared distances
// of the order of the camera distance to recover a small radius.
scalar sphereHit(const Ray &ray, const v3s &center, scalar radius)
{
	const v3s d = ray.direction();
	const v3s toCenter = center - ray.origin();
	const scalar a = d.dot(d);
	if (radius <= 0 || a <= 0)
	{
		return -1;
	}
	const scalar t = toCenter.dot(d) / a;
	const v3s offset = toCenter - d * t;
	const scalar chord2 = radius * radius - offset.dot(offset);
	if (chord2 < 0)
	{
		return -1;
	}
	const scalar halfChord = std::sqrt(chord2 / a);
	const scalar entry = t - halfChord;
	// Refraction and subsurface rays can start inside the sphere.
	if (entry >= 0)
	{
		return entry;
	}
	const scalar exit = t + halfChord;
	return exit > 0 ? exit : -1;
}

} // namespace

bool Sphere::throwRay(const Ray &ray) const { return hasCollision(ray); }

int Sphere::throwRay(const Ray &ray, Collision &col) const
{
	PERF_COUNT(kSphereTest);
	const auto center = m_transform.origin();
	const scalar t = sphereHit(ray, center, m_radius);
	if (t < 0)
	{
		col.setValid(false);
		return 0;
	}

	const v3s point = ray.origin() + ray.direction() * t;
	const v3s normal = (point - center).unit();
	col.setPosition(point);
	col.setNormal(normal);
	col.setUV(MU::normalToCartesian(normal));
	col.setColor(m_color);
	col.setValid(true);
	return 1;
}

bool Sphere::hasCollision(const Ray &ray) const
{
	return sphereHit(ray, m_transform.origin(), m_radius) >= 0;
}
