#include "MeshInstance.h"
#include "Shader.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace vxCore
{
MeshInstance::MeshInstance(std::shared_ptr<const TriangleMesh> source, const Matrix44 &placement)
	: m_source(std::move(source))
{
	if (!m_source || !m_source->triangleCount())
		throw std::invalid_argument("An instance needs a nonempty source mesh");
	m_transform = placement;
	m_color = m_source->color();
	m_shader = m_source->shader();
	if (const auto &absorption = m_source->glassAbsorption())
		setGlassAbsorption(*absorption);
	m_type = m_source->type();
	updateBoundingBox();
}

void MeshInstance::updateBoundingBox()
{
	for (int i = 0; i < 4; ++i)
		for (int j = 0; j < 4; ++j)
			if (!std::isfinite(m_transform(i,j)) || (j == 3 && m_transform(i,j) != (i == 3 ? 1 : 0)))
				throw std::invalid_argument("vxInstance needs a finite affine transform");

	// Reciprocal basis for an affine placement, including shear and reflection.
	const auto a = m_transform.transformVector(v3s::constX);
	const auto b = m_transform.transformVector(v3s::constY);
	const auto c = m_transform.transformVector(v3s::constZ);
	const auto det = a.dot(b.cross(c));
	const auto scale = a.length() * b.length() * c.length();
	if (!std::isfinite(det) || !(std::abs(det) > 32 * std::numeric_limits<scalar>::epsilon() * scale))
		throw std::invalid_argument("Singular vxInstance transform");
	m_du = b.cross(c) / det;
	m_dv = c.cross(a) / det;
	m_dw = a.cross(b) / det;
	m_lengthScale = std::cbrt(std::abs(det));

	const auto &box = m_source->bounds();
	m_bb->clear();
	for (int i = 0; i < 8; ++i)
	{
		const auto p = m_transform.transformPoint({i & 1 ? box.maxX() : box.minX(),
												   i & 2 ? box.maxY() : box.minY(),
												   i & 4 ? box.maxZ() : box.minZ()});
		if (!std::isfinite(p.x()) || !std::isfinite(p.y()) || !std::isfinite(p.z()))
			throw std::invalid_argument("Nonfinite vxInstance bounds");
		m_bb->extend(p);
	}
	m_bb->close();
}

void MeshInstance::addSubsurfaceBed(std::shared_ptr<const TriangleMesh> bed)
{
	if (!bed || bed->glassAbsorption() || !bed->triangleCount())
		throw std::invalid_argument("Expected a nonempty opaque subsurface bed");
	m_subsurfaceBeds.push_back(std::move(bed));
}

bool MeshInstance::subsurfaceExposed(const v3s &point, SandContact *sand) const
{
	if (sand)
	{
		sand->bed = nullptr;
		sand->shader = nullptr;
	}
	// Match placement against the actual triangulated upper envelope. A
	// probe from below would miss the back of an open, one-sided sand bed.
	for (const auto &bed : m_subsurfaceBeds)
	{
		const auto &box = bed->bounds();
		if (point.y() > box.maxY() || point.x() < box.minX() || point.x() > box.maxX() ||
			point.z() < box.minZ() || point.z() > box.maxZ())
			continue;
		const scalar start = box.maxY() + std::max(1e-8, std::abs(box.maxY()) *
			128 * std::numeric_limits<scalar>::epsilon());
		const Ray down({point.x(), start, point.z()}, v3s::constMinusY, VisionType::kInterior);
		Collision contact;
		// The reference grid starts traversal at the first cell of the mesh.
		contact.setPosition({point.x(), box.maxY(), point.z()});
		if (!bed->throwRay(down, contact) || contact.position().y() < point.y())
			continue;
		if (!sand)
			return false;
		const auto shader = bed->shader();
		if (!shader || !shader->ggx() || !shader->ggx()->hasSand() ||
			shader->ggx()->subsurfaceMeanFreePath > 0)
		{
			// No return through the copper below a layer of loose grains.
			sand->bed = nullptr;
			sand->shader = nullptr;
			return false;
		}
		// Among overlapping sand layers, take the one immediately above p.
		if (!sand->bed || contact.position().y() < sand->projection.position().y())
		{
			sand->bed = bed.get();
			sand->shader = shader.get();
			sand->projection = contact;
		}
	}
	return !sand || !sand->bed;
}

bool MeshInstance::sandSegment(const SandContact &contact, const v3s &a, const v3s &b) const
{
	Collision surface;
	v3s outward;
	return traceSandSegment(contact, a, b, surface, outward) == SandEnd::Inside;
}

SandEnd MeshInstance::traceSandSegment(const SandContact &contact, const v3s &a, const v3s &b,
									   Collision &surface, v3s &outward) const
{
	surface.setValid(false);
	const auto delta = b - a;
	const scalar length = delta.length();
	if (!contact.bed || !std::isfinite(length))
		return SandEnd::Blocked;

	// Skip roundoff at the launch point after reflection or entry. Keep
	// the far endpoint inclusive so a flight ending on a facet can exit.
	const scalar scale = std::max({1., std::abs(a.x()), std::abs(a.y()), std::abs(a.z()),
								 std::abs(b.x()), std::abs(b.y()), std::abs(b.z())});
	const scalar eps = 64 * std::numeric_limits<scalar>::epsilon() * scale;
	if (length <= 2 * eps)
	{
		SandContact end;
		return !subsurfaceExposed(b, &end) && end.bed == contact.bed ? SandEnd::Inside : SandEnd::Blocked;
	}
	const Ray ray(a + delta * (eps / length), delta, VisionType::kInterior);
	const RayInv inv(ray);
	Collision crossing;
	scalar stop = length;
	scalar blocker = std::numeric_limits<scalar>::infinity();
	for (const auto &bed : m_subsurfaceBeds)
	{
		// The flight can hit copper or escape through a hollow even if its
		// endpoints are buried. Treat crossings of overlapping sand meshes
		// conservatively too, without assuming their optical media match.
		scalar near, far;
		if (!bed->bounds().intersect(inv, near, far) || near > stop + eps)
			continue;
		Collision hit;
		// Reference traversal starts in the first cell inside the mesh box.
		hit.setPosition(bed->bounds().closestPointInside(ray.origin() + ray.direction() * near, 0));
		if (!bed->throwRay(ray, hit))
			continue;
		const auto distance = a.distance(hit.position());
		if (distance > stop + eps)
			continue;
		if (bed.get() != contact.bed)
			blocker = std::min(blocker, distance);
		else
		{
			crossing = hit;
			stop = std::min(stop, distance);
		}
	}
	if (blocker <= stop + eps)
		return SandEnd::Blocked;

	const auto &triangles = contact.bed->triangles();
	std::size_t lastId;
	v3s normal;
	if (crossing.isValid())
	{
		lastId = crossing.m_primitiveId;
		if (lastId >= triangles.size())
			return SandEnd::Blocked;
		const auto &t = triangles[lastId];
		normal = (t.p2 - t.p1).cross(t.p3 - t.p1);
		if (normal.y() < 0) normal.invert();
		// Only the upper envelope borders air. A second sand layer or
		// copper above this facet blocks escape, even without a ray hit.
		if (!(normal.y() > 0 && normal.dot(delta) > 0) ||
			!subsurfaceExposed(crossing.position() + v3s::constY * eps))
			return SandEnd::Blocked;
	}
	else
	{
		SandContact end;
		if (subsurfaceExposed(b, &end) || end.bed != contact.bed)
			return SandEnd::Blocked;
		lastId = end.projection.m_primitiveId;
	}

	// An open deposit can have holes with no vertical side triangles.
	// Certify the entire XZ footprint by clipping against the projected
	// triangle at each probe. Only the uncovered intervals need new probes.
	auto covered = [&](auto &&self, scalar lo, scalar hi, std::size_t id, unsigned depth) -> bool {
		if (depth > std::numeric_limits<scalar>::digits || id >= triangles.size())
			return false;
		const auto &t = triangles[id];
		const auto normal = (t.p2 - t.p1).cross(t.p3 - t.p1);
		const scalar sign = normal.y() > 0 ? 1 : -1;
		scalar first = lo, last = hi;
		auto clip = [&](scalar x, scalar y) {
			// Intersect with the half-space x*(1-t) + y*t >= 0.
			if (x < 0 && y < 0)
				return false;
			if (x < 0) first = std::max(first, x / (x - y));
			if (y < 0) last = std::min(last, x / (x - y));
			return first <= last;
		};
		auto edge = [&](const v3s &p, const v3s &q) {
			const auto e = q - p;
			const scalar slack = eps * (std::abs(e.x()) + std::abs(e.z()));
			return clip(sign * e.cross(a - p).y() + slack, sign * e.cross(b - p).y() + slack);
		};
		const scalar slack = eps * (std::abs(normal.x()) + std::abs(normal.y()) + std::abs(normal.z()));
		if (!edge(t.p1, t.p2) || !edge(t.p2, t.p3) || !edge(t.p3, t.p1) ||
			!clip(sign * normal.dot(t.p1 - a) + slack, sign * normal.dot(t.p1 - b) + slack))
			return false;
		auto gap = [&](scalar from, scalar to) {
			if ((to - from) * length <= eps)
				return true;
			SandContact mid;
			return !subsurfaceExposed(a + delta * ((from + to) * .5), &mid) &&
				   mid.bed == contact.bed && self(self, from, to, mid.projection.m_primitiveId, depth + 1);
		};
		return gap(lo, first) && gap(last, hi);
	};
	if (!covered(covered, 0, stop / length, lastId, 0))
		return SandEnd::Blocked;
	if (!crossing.isValid())
		return SandEnd::Inside;
	surface = crossing;
	outward = normal.unit();
	return SandEnd::Surface;
}

v3s MeshInstance::localVector(const v3s &v) const
{
	return {m_du.dot(v), m_dv.dot(v), m_dw.dot(v)};
}

v3s MeshInstance::materialPosition(const v3s &p) const
{
	return localVector(p - m_transform.origin());
}

v3s MeshInstance::materialNormal(const v3s &n) const
{
	return m_transform.transpose().transformVector(n);
}

v3s MeshInstance::worldNormal(const v3s &n) const
{
	return m_du * n.x() + m_dv * n.y() + m_dw * n.z();
}

std::optional<v3s> MeshInstance::geometricNormal(const Collision &hit) const
{
	const auto face = m_source->geometricNormal(hit);
	if (!face) return std::nullopt;
	return worldNormal(*face).unit();
}

scalar MeshInstance::curvatureMask(const Collision &hit, scalar scale) const
{
	Collision local = hit;
	local.setPosition(materialPosition(hit.position()));
	// Exact for uniform sizes. For unequal axes use the volume-equivalent
	// length to keep a single shared curvature field per source.
	return m_source->curvatureMask(local, scale / m_lengthScale);
}

bool MeshInstance::throwRay(const Ray &ray) const
{
	Collision hit;
	return throwRay(ray, hit) != 0;
}

int MeshInstance::throwRay(const Ray &ray, Collision &hit) const
{
	hit.setValid(false);
	const Ray local(materialPosition(ray.origin()), localVector(ray.direction()), ray.m_vision);
	Collision result;
	if (GeoGrid::backend() == MeshBackend::kRef)
	{
		if (ray.m_vision == VisionType::kInterior)
			result.setPosition(local.origin());
		else if (!m_source->testBoundingBox(local, result))
			return 0;
	}
	if (!m_source->throwRay(local, result)) return 0;
	hit = result;
	hit.setPosition(m_transform.transformPoint(result.position()));
	hit.setNormal(worldNormal(result.normal()).unit());
	hit.setColor(m_color);
	// The scene accelerator assigns the winning placement to hit.m_geo.
	return 1;
}

bool MeshInstance::hasCollision(const Ray &ray) const
{
	const auto direction = localVector(ray.direction());
	Ray local(materialPosition(ray.origin()), direction, ray.m_vision);
	// Ray normalizes its direction, so finite shadow lengths change units.
	local.setLength(ray.length() * direction.length());
	return m_source->hasCollision(local);
}
}
