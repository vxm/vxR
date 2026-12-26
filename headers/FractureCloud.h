#ifndef VXFRACTURECLOUD_H
#define VXFRACTURECLOUD_H

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "Geometry.h"
#include "Vector.h"

namespace vxCore
{

///
/// Interior laser microfractures: one bounding sphere per imported point.
/// The BVH encloses each cluster. Microfracture shading intersects finite
/// facets, while ordinary shaders retain solid sphere intersections.
///
class FractureCloud final : public Geometry
{
	std::vector<v3s> m_centers;
	std::vector<v3s> m_normals;
	scalar m_radius = 0.018;
	scalar m_minDistance = 0.0;
	v3s m_hostCenter{0, 0, 0};
	scalar m_hostRadius = 0.0;
	scalar m_hostFill = 0.78;

	struct Facet
	{
		v3s offset, normal;
		scalar radius;
	};
	std::vector<std::array<Facet, 12>> m_facets;

	struct Node
	{
		scalar min[3]{};
		scalar max[3]{};
		std::uint32_t left = 0;
		std::uint32_t right = 0;
		std::uint32_t start = 0;
		std::uint32_t count = 0;
	};
	std::vector<Node> m_nodes;
	std::vector<std::uint32_t> m_order;

	void fitToHost();
	void subsample();
	void buildTree();
	std::uint32_t buildNode(std::uint32_t start, std::uint32_t count);
	bool hitSphere(const Ray &ray, const v3s &center, scalar &tHit) const;
	int closestHit(const Ray &ray, Collision &col, bool any) const;

public:
	FractureCloud();
	static scalar gapReflectance(scalar cosine, scalar host, scalar gap);

	scalar radius() const { return m_radius; }
	void setRadius(scalar radius) { m_radius = radius; }
	scalar minDistance() const { return m_minDistance; }
	void setMinDistance(scalar distance) { m_minDistance = distance; }
	void setHost(const v3s &center, scalar radius, scalar fill = 0.78);
	std::size_t pointCount() const { return m_centers.size(); }
	const std::vector<v3s> &centers() const { return m_centers; }
	v3s shadingNormal(std::size_t index) const;

	/// Transform, fit, thin and accelerate the imported vertices.
	void setPoints(std::vector<v3s> points, std::vector<v3s> normals = {});

	void updateBoundingBox() override;
	bool throwRay(const Ray &ray) const override;
	int throwRay(const Ray &ray, Collision &collide) const override;
	bool hasCollision(const Ray &ray) const override;
};

using FractureCloudHandle = std::shared_ptr<FractureCloud>;

} // namespace vxCore

#endif
