#pragma once

#include "TriangleMesh.h"
#include <vector>

namespace vxCore
{
// The projection supplies the local bed colour and UVs. Its normal is
// unrelated to the interface at the buried face of the crystal.
struct SandContact
{
	const TriangleMesh *bed = nullptr;
	const Shader *shader = nullptr; // Owned by the bed for the lifetime of the scene.
	Collision projection;
};

enum class SandEnd { Inside, Surface, Blocked };

// An instance is a distinct scene primitive. Its immutable object-space
// triangles, shading data and acceleration structure belong to the source.
class MeshInstance final : public Geometry
{
	std::shared_ptr<const TriangleMesh> m_source;
	std::vector<std::shared_ptr<const TriangleMesh>> m_subsurfaceBeds;
	// Owned by m_subsurfaceBeds. Non-null only for one compatible set
	// of overlapping height fields describing a continuous sand medium.
	const TriangleMesh *m_sandLattice = nullptr;
	v3s m_du, m_dv, m_dw;  // gradients of the local coordinates in world space
	scalar m_lengthScale = 1;

	v3s localVector(const v3s &v) const;

public:
	MeshInstance(std::shared_ptr<const TriangleMesh> source, const Matrix44 &placement);
	const TriangleMesh &source() const { return *m_source; }
	/// Opaque supports are interpreted as upper surfaces in world Y.
	void addSubsurfaceBed(std::shared_ptr<const TriangleMesh> bed);
	const auto &subsurfaceBeds() const { return m_subsurfaceBeds; }
	const TriangleMesh &sandLattice(const TriangleMesh &bed) const
	{
		return m_sandLattice ? *m_sandLattice : bed;
	}
	/// A buried exit can optionally resolve the adjacent dry sand. Any
	/// enclosing non-sand support blocks the return, regardless of order.
	bool subsurfaceExposed(const v3s &point, SandContact *sand = nullptr) const;
	/// Trace from inside a known bed. Only Surface writes a usable hit
	/// and the outward geometric normal of an actual sand-air crossing.
	SandEnd traceSandSegment(const SandContact &contact, const v3s &a, const v3s &b,
							 Collision &surface, v3s &outward, const TriangleMesh **exitBed = nullptr) const;
	/// From a known sand contact, stay within the same bed for the whole
	/// world-space segment. Crossing into another layer ends this flight.
	bool sandSegment(const SandContact &contact, const v3s &a, const v3s &b) const;
	void updateBoundingBox() override;
	bool throwRay(const Ray &ray) const override;
	int throwRay(const Ray &ray, Collision &hit) const override;
	bool hasCollision(const Ray &ray) const override;

	v3s materialPosition(const v3s &p) const override;
	v3s materialNormal(const v3s &n) const override;
	v3s worldNormal(const v3s &n) const override;
	std::optional<v3s> geometricNormal(const Collision &hit) const override;
	scalar curvatureMask(const Collision &hit, scalar scale) const override;
};
}
