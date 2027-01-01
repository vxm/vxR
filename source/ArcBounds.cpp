#include "ArcBounds.h"
#include "Bvh.h"
#include "Plane.h"
#include "TriangleMesh.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace vxCore
{
ArcBounds::ArcBounds(const v3s &start, const v3s &end, scalar sag)
	: a(start), b(end), radius(sag)
{
	radius += 32*std::numeric_limits<scalar>::epsilon()*
		std::max({1.,std::abs(a.x()),std::abs(a.y()),std::abs(a.z()),
					  std::abs(b.x()),std::abs(b.y()),std::abs(b.z())});
	for (unsigned i = 0; i < 3; ++i)
	{
		lo[i] = std::min(a[i],b[i])-radius;
		hi[i] = std::max(a[i],b[i])+radius;
	}
}

bool ArcBounds::mayIntersect(const Plane &plane) const
{
	switch (plane.m_type)
	{
	case Plane::type::kX: return lo.x() <= plane.x() && hi.x() >= plane.x();
	case Plane::type::kY: return lo.y() <= plane.y() && hi.y() >= plane.y();
	case Plane::type::kZ: return lo.z() <= plane.z() && hi.z() >= plane.z();
	case Plane::type::kX0: return lo.x() <= 0 && hi.x() >= 0;
	case Plane::type::kY0: return lo.y() <= 0 && hi.y() >= 0;
	case Plane::type::kZ0: return lo.z() <= 0 && hi.z() >= 0;
	default: return true;
	}
}

namespace
{
// Scene and triangle hierarchies use the same adjacent-child layout.
template<std::size_t N, class Nodes, class Visit>
bool overlaps(const ArcBounds &arc, const Nodes &nodes, Visit visit)
{
	if (nodes.empty()) return false;
	std::uint32_t stack[N] = {0};
	std::size_t size = 1;
	while (size)
	{
		const auto &n = nodes[stack[--size]];
		if (arc.lo.x() > n.bmax[0] || arc.hi.x() < n.bmin[0] ||
			arc.lo.y() > n.bmax[1] || arc.hi.y() < n.bmin[1] ||
			arc.lo.z() > n.bmax[2] || arc.hi.z() < n.bmin[2]) continue;
		if (!n.count)
		{
			stack[size++] = n.offset+1;
			stack[size++] = n.offset;
		}
		for (unsigned i = 0; i < n.count; ++i)
			if (visit(n.offset+i)) return true;
	}
	return false;
}

bool possible(const ArcBounds &arc, Visible &object)
{
	if (!object.hitsInsideBounds()) return true;
	const auto box = object.boundingBox();
	if (!box) return true;
	if (arc.lo.x() > box->maxX() || arc.hi.x() < box->minX() ||
		arc.lo.y() > box->maxY() || arc.hi.y() < box->minY() ||
		arc.lo.z() > box->maxZ() || arc.hi.z() < box->minZ()) return false;
	if (const auto *mesh = dynamic_cast<const TriangleMesh *>(&object))
		return mesh->meshBvh().mayIntersect(mesh->triangles(),arc);
	return true;
}
}

bool AccelStructure::mayIntersect(const ArcBounds &arc) const
{
	for (const auto &object : visibles())
		if (possible(arc,*object)) return true;
	return false;
}

bool Bvh::mayIntersect(const ArcBounds &arc) const
{
	if (!m_unbounded.empty() || !m_emitters.empty()) return true;
	return overlaps<kStackSize>(arc,m_nodes,[&](unsigned i) {
		return possible(arc,*m_prims[i].vis);
	});
}

bool MeshBvh::mayIntersect(const std::vector<TriRef> &tris, const ArcBounds &arc) const
{
	if (empty()) return true; // Another triangle backend owns the mesh.
	return overlaps<kStackSize>(arc,m_nodes,[&](unsigned i) {
		// A tilted triangle box can contain many millimetres of empty
		// air. Reject when the whole tube is on one side of its plane.
		const auto &t = tris[m_prims[i]];
		const auto n = (t.p2-t.p1).cross(t.p3-t.p1);
		const auto da = n.dot(arc.a-t.p1), db = n.dot(arc.b-t.p1);
		const auto margin = arc.radius*n.length();
		return !(std::min(da,db) > margin || std::max(da,db) < -margin);
	});
}
}
