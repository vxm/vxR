#include "Plane.h"
#include "MathUtils.h"
#include "PerfStats.h"

#include <cmath>

using namespace vxCore;

Plane::Plane() {}

Color Plane::color() const { return m_color; }

void Plane::setColor(const Color &color) { m_color = color; }

void Plane::setShader(Shader *shader) { m_shader = shader; }

v3s Plane::pointA() const { return m_pointA; }

void Plane::setPointA(const v3s &point1) { m_pointA = point1; }

v3s Plane::pointB() const { return m_pointB; }

void Plane::setPointB(const v3s &point2) { m_pointB = point2; }

v3s Plane::pointC() const { return m_pointC; }

void Plane::setPointC(const v3s &point3) { m_pointC = point3; }

scalar Plane::y() const { return m_y; }

void Plane::setY(scalar y) { m_y = y; }

scalar Plane::z() const { return m_z; }

void Plane::setZ(scalar z) { m_z = z; }

scalar Plane::d() const { return m_d; }

void Plane::setD(scalar d) { m_d = d; }

bool Plane::throwRay(const Ray &ray) const { return hasCollision(ray); }

int Plane::throwRay(const Ray &ray, Collision &collide) const
{
	PERF_COUNT(kPlaneTest);
	return intersect(ray, &collide);
}

bool Plane::hasCollision(const Ray &ray) const { return intersect(ray, nullptr); }

void Plane::uvAxes(const v3s &normal, v3s &u, v3s &v) const
{
	if (m_type == type::kFree)
	{
		u = (m_pointB - m_pointA).unit();
		v = normal.cross(u);
		return;
	}
	// Match grid faces. Horizontal planes retain their world X/Z coordinates.
	u = (m_type == type::kX || m_type == type::kX0) ? v3s::constZ : v3s::constX;
	v = (m_type == type::kY || m_type == type::kY0) ? v3s::constZ : v3s::constY;
}

bool Plane::intersect(const Ray &ray, Collision *hit) const
{
	const auto origin = ray.origin();
	const auto direction = ray.direction();
	v3s normal;
	scalar distance;
	switch (m_type)
	{
	case type::kX:
	case type::kX0:
		normal = v3s::constX;
		distance = (m_type == type::kX ? m_x : 0) - origin.x();
		break;
	case type::kY:
	case type::kY0:
		normal = v3s::constY;
		distance = (m_type == type::kY ? m_y : 0) - origin.y();
		break;
	case type::kZ:
	case type::kZ0:
		normal = v3s::constZ;
		distance = (m_type == type::kZ ? m_z : 0) - origin.z();
		break;
	case type::kFree:
	{
		const auto cross = (m_pointB - m_pointA).cross(m_pointC - m_pointA);
		const scalar length = cross.length();
		if (!(length > 0)) return false;
		normal = cross / length;
		distance = normal.dot(m_pointA - origin);
		break;
	}
	default:
		return false;
	}
	const scalar cosine = normal.dot(direction);
	if (std::abs(cosine) < 1e-12) return false;
	const scalar t = distance / cosine;
	if (!(t > 0) || !std::isfinite(t)) return false;
	if (!hit) return true;

	// Keep the historical horizontal-plane arithmetic for existing shots.
	const auto delta = (m_type == type::kY || m_type == type::kY0)
		? MU::rectAndYPlane(direction, distance) : direction * t;
	const auto position = origin + delta;
	const auto local = m_type == type::kFree ? position - m_pointA : position;
	v3s u, v;
	uvAxes(normal, u, v);
	hit->setNormal(normal);
	hit->setPosition(position);
	hit->setUV({local.dot(u), local.dot(v)});
	hit->setColor(m_color);
	hit->m_geo = nullptr;
	hit->m_primitiveId = Collision::noPrimitive;
	hit->m_plane = this;
	hit->m_shader = m_shader;
	hit->setValid(true);
	return true;
}

scalar Plane::x() const { return m_x; }

void Plane::setX(scalar x) { m_x = x; }
