#pragma once

#include "TriangleMesh.h"

namespace vxCore
{
// An instance is a distinct scene primitive. Its immutable object-space
// triangles, shading data and acceleration structure belong to the source.
class MeshInstance final : public Geometry
{
	std::shared_ptr<const TriangleMesh> m_source;
	v3s m_du, m_dv, m_dw;  // gradients of the local coordinates in world space
	scalar m_lengthScale = 1;

	v3s localVector(const v3s &v) const;

public:
	MeshInstance(std::shared_ptr<const TriangleMesh> source, const Matrix44 &placement);
	const TriangleMesh &source() const { return *m_source; }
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
