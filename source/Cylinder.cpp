#include "Cylinder.h"
#include "PerfStats.h"

#include <cmath>
#include <limits>

using namespace vxCore;

scalar Cylinder::height() const { return m_height; }

void Cylinder::setHeight(const scalar &height) { m_height = height; }

scalar Cylinder::radius() const { return m_radius; }

void Cylinder::setRadius(const scalar &radius) { m_radius = radius; }

bool Cylinder::throwRay(const Ray &ray) const
{
	return Geometry::throwRay(ray);
}

int Cylinder::throwRay(const Ray &ray, Collision &col) const
{
	PERF_COUNT(kCylinderTest);
	col.setValid(false);

	//// CAPS

	auto &&pos = col.position();
	auto &&levelCenter = v3s{m_bb->midXValue(), pos.y(), m_bb->midZValue()};
	// Comparing floats is unsafe.
	if (fabs(pos.y() - m_bb->maxY()) < 0.0001)
	{
		if (pos.distance(levelCenter) < m_radius)
		{
			col.setColor(Color::white);
			col.setPosition(col.position());
			col.setNormal(v3s::constY);
			col.setValid(true);
			return 1;
		}
	}

	if (fabs(pos.y() - m_bb->minY()) < 0.0001)
	{
		if (pos.distance(levelCenter) < m_radius)
		{
			col.setPosition(col.position());
			col.setNormal(v3s::constMinusY);
			col.setValid(true);
			return 1;
		}
	}

	//// BODY
	auto rey = ray;

	rey.setDirection({ray.direction().x(), sZero, ray.direction().z()});

	rey.setOrigin({ray.origin().x(), sZero, ray.origin().z()});

	auto circleCenter = v3s{m_bb->midXValue(), sZero, m_bb->midZValue()};

	auto d = rey.direction();
	auto f = rey.origin() - circleCenter;

	auto a = d.dot(d);
	auto b = scalar(2.0) * f.dot(d);
	auto c = f.dot(f) - (m_radius * m_radius);

	scalar disc = (b * b) - (scalar(4.0) * (a * c));
	if (disc >= 0.0)
	{
		disc = sqrt(disc);

		scalar t1 = (-b - disc) / (scalar(2.0) * a);
		if (t1 >= 0.0)
		{
			v3s twoPos = {rey.origin() + (rey.direction() * t1)};
			col.setNormal((twoPos - circleCenter).unit());

			auto finalPos =
				MU::rectAndZPlane(ray.direction(), twoPos.z() - ray.origin().z());
			finalPos += ray.origin();

			if (finalPos.y() < m_bb->minY() || finalPos.y() > m_bb->maxY())
			{
				col.setValid(false);
				return 0;
			}

			col.setColor(color());
			col.setPosition(finalPos);
			col.setValid(true);
			return 1;
		}
		/*
		scalar t2 = (-b + disc)/(scalar(2.0)*a);
		if(t2>=0.0)
		{
			v3s twoPos = {rey.origin()+(rey.direction()*t2)};

			auto finalPos = MU::rectAndXPlane(ray.direction(), twoPos.x() -
		ray.origin().x());

			col.setPosition(finalPos);

			col.setNormal((twoPos-circleCenter).unit());
			col.setValid(true);
			return 1;
		}
		*/
	}

	col.setValid(false);
	return 0;
}

bool Cylinder::hasCollision(const Ray &ray) const
{
	return Geometry::hasCollision(ray);
}

int Cylinder::intersectStanding(const Ray &ray, const v3s &baseCenter,
								scalar radius, scalar height, Collision &col)
{
	if (radius <= scalar(0.0) || height <= scalar(0.0))
	{
		return 0;
	}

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
		const scalar t = (y1 - o.y()) / d.y();
		const scalar x = o.x() + t * d.x();
		const scalar z = o.z() + t * d.z();
		const scalar dxs = x - baseCenter.x();
		const scalar dzs = z - baseCenter.z();
		if (dxs * dxs + dzs * dzs <= r2)
		{
			consider(t, v3s::constY);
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

void Cylinder::updateBoundingBox()
{
	const auto &t = m_transform.origin();
	m_bb->clear();
	m_bb->extend(v3s(m_radius + t.x(), m_height / scalar(2.0) + t.y(),
					 m_radius + t.z()));
	m_bb->extend(v3s(-m_radius + t.x(), -m_height / scalar(2.0) + t.y(),
					 -m_radius + t.z()));
}
