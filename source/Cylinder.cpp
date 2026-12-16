#include "Cylinder.h"
#include "Bevel.h"
#include "Curvature.h"
#include "PerfStats.h"

#include <cmath>
#include <limits>

using namespace vxCore;

scalar Cylinder::height() const { return m_height; }

scalar Cylinder::curvatureMask(const Collision &hit, scalar scale) const
{
	const auto base = m_transform.origin() - v3s(0, m_height * 0.5, 0);
	return Curvature::cylinder(hit.position() - base, hit.normal(), m_radius, m_height, scale, false);
}

void Cylinder::setHeight(const scalar &height) { m_height = height; }

scalar Cylinder::radius() const { return m_radius; }

void Cylinder::setRadius(const scalar &radius) { m_radius = radius; }

namespace
{

// Clip to the sharp cylinder. Its side, planar caps and quarter-torus
// transitions are the offset surface of a smaller coaxial cylinder.
int intersectRounded(const Ray &ray, const v3s &base, scalar radius, scalar height,
					 bool closedBase, scalar bevel, Collision &col)
{
	const auto o = ray.origin() - base, d = ray.direction();
	const scalar r = std::min({bevel, radius, height * (closedBase ? 0.5 : 1)});
	const scalar inner = radius - r;
	const auto separation = [&](const v3s &p) {
		const scalar rho = std::sqrt(p.x() * p.x() + p.z() * p.z());
		const scalar k = rho > inner ? (rho - inner) / rho : 0;
		const scalar y = std::clamp(p.y(), closedBase ? r : scalar(0), height - r);
		return v3s(k * p.x(), p.y() - y, k * p.z());
	};
	scalar lo = -maxScalar, hi = maxScalar;
	const scalar a = d.x() * d.x() + d.z() * d.z();
	if (a > 0)
	{
		const scalar mid = -(d.x() * o.x() + d.z() * o.z()) / a;
		const scalar x = o.x() + d.x() * mid, z = o.z() + d.z() * mid;
		const scalar chord = radius * radius - x * x - z * z;
		if (chord < 0)
			return 0;
		const scalar half = std::sqrt(chord / a);
		lo = mid - half;
		hi = mid + half;
	}
	else if (o.x() * o.x() + o.z() * o.z() > radius * radius)
		return 0;
	bool entersBase = false, leavesBase = false;
	if (d.y() != 0)
	{
		const scalar bottom = -o.y() / d.y(), top = (height - o.y()) / d.y();
		entersBase = d.y() > 0 && bottom >= lo;
		leavesBase = d.y() < 0 && bottom <= hi;
		lo = std::max(lo, std::min(bottom, top));
		hi = std::min(hi, std::max(bottom, top));
	}
	else if (o.y() < 0 || o.y() > height)
		return 0;
	if (!(hi > 0 && hi >= lo))
		return 0;

	// Inside the round, trace back from the far end to find the exit.
	const bool exit = (lo <= 0 && separation(o).length() <= r) || (!closedBase && entersBase);
	if (exit && !closedBase && leavesBase)
		return 0;
	lo = std::max(lo, scalar(0));
	const scalar start = exit ? hi : lo;
	scalar travel;
	v3s n;
	if (!Bevel::intersect(o + d * start, exit ? d.inverted() : d, hi - lo, r,
						  std::max(radius, height), separation, travel, n))
		return 0;
	const scalar t = exit ? start - travel : start + travel;
	if (!(t > 0 && n.dot(n) > 0))
		return 0;
	col.setPosition(ray.origin() + d * t);
	col.setNormal(n);
	col.setValid();
	return 1;
}

int intersectCylinder(const Ray &ray, const v3s &baseCenter, scalar radius,
					  scalar height, bool closedBase, Collision &col, scalar bevel)
{
	col.setValid(false);
	if (radius <= scalar(0.0) || height <= scalar(0.0))
	{
		return 0;
	}

	if (bevel > 0)
		return intersectRounded(ray, baseCenter, radius, height, closedBase, bevel, col);

	const v3s o = ray.origin();
	const v3s d = ray.direction();
	const scalar y0 = baseCenter.y();
	const scalar y1 = y0 + height;
	const scalar r2 = radius * radius;
	const scalar ox = o.x() - baseCenter.x();
	const scalar oz = o.z() - baseCenter.z();
	const scalar dx = d.x();
	const scalar dz = d.z();

	scalar bestT = std::numeric_limits<scalar>::max();
	v3s bestN;
	bool hit = false;
	const auto consider = [&](scalar t, const v3s &n) {
		if (t < scalar(1e-8) || t >= bestT)
		{
			return;
		}
		bestT = t;
		bestN = n;
		hit = true;
	};

	const scalar a = dx * dx + dz * dz;
	if (a > scalar(1e-12))
	{
		const scalar b = scalar(2.0) * (ox * dx + oz * dz);
		const scalar c = ox * ox + oz * oz - r2;
		scalar disc = b * b - scalar(4.0) * a * c;
		if (disc >= scalar(0.0))
		{
			disc = std::sqrt(disc);
			const scalar inv = scalar(1.0) / (scalar(2.0) * a);
			const scalar ts[2] = {(-b - disc) * inv, (-b + disc) * inv};
			for (const scalar t : ts)
			{
				const scalar y = o.y() + t * d.y();
				if (y < y0 || y > y1)
				{
					continue;
				}
				const scalar hx = ox + t * dx;
				const scalar hz = oz + t * dz;
				const scalar len = std::sqrt(hx * hx + hz * hz);
				const v3s n = len > scalar(1e-8) ? v3s(hx / len, 0.0, hz / len)
												  : v3s(1.0, 0.0, 0.0);
				consider(t, n);
			}
		}
	}

	if (std::abs(d.y()) > scalar(1e-12))
	{
		const auto cap = [&](scalar y, const v3s &normal) {
			const scalar t = (y - o.y()) / d.y();
			const scalar x = ox + t * dx;
			const scalar z = oz + t * dz;
			if (x * x + z * z <= r2)
			{
				consider(t, normal);
			}
		};
		cap(y1, v3s::constY);
		if (closedBase)
		{
			cap(y0, v3s::constMinusY);
		}
	}

	if (!hit)
	{
		return 0;
	}
	col.setPosition(o + d * bestT);
	col.setNormal(bestN);
	col.setValid(true);
	return 1;
}

} // namespace

int Cylinder::intersectStanding(const Ray &ray, const v3s &baseCenter,
								scalar radius, scalar height, Collision &col, scalar bevelRadius)
{
	return intersectCylinder(ray, baseCenter, radius, height, false, col, bevelRadius);
}

bool Cylinder::throwRay(const Ray &ray) const { return hasCollision(ray); }

int Cylinder::throwRay(const Ray &ray, Collision &col) const
{
	PERF_COUNT(kCylinderTest);
	const auto base = m_transform.origin() - v3s(0, m_height * 0.5, 0);
	if (!intersectCylinder(ray, base, m_radius, m_height, true, col, m_bevelRadius))
	{
		return 0;
	}

	const auto p = col.position() - base;
	if (col.normal().y() == 0)
	{
		col.setUV({(std::atan2(p.z(), p.x()) + MU::PI) / (2 * MU::PI),
				   p.y() / m_height});
	}
	else
	{
		col.setUV({0.5 + p.x() / (2 * m_radius), 0.5 + p.z() / (2 * m_radius)});
	}
	col.setColor(m_color);
	return 1;
}

bool Cylinder::hasCollision(const Ray &ray) const
{
	Collision hit;
	const auto base = m_transform.origin() - v3s(0, m_height * 0.5, 0);
	return intersectCylinder(ray, base, m_radius, m_height, true, hit, m_bevelRadius) == 1;
}

void Cylinder::updateBoundingBox()
{
	const auto &t = m_transform.origin();
	m_bb->clear();
	m_bb->extend(v3s(m_radius + t.x(), m_height / scalar(2.0) + t.y(),
					 m_radius + t.z()));
	m_bb->extend(v3s(-m_radius + t.x(), -m_height / scalar(2.0) + t.y(),
					 -m_radius + t.z()));
}
