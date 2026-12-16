#ifndef CYLINDER_H
#define CYLINDER_H

#include "ConvexGeometry.h"
#include <algorithm>

namespace vxCore {

///
/// Finite cylinder along Y, centered on the transform origin.
/// The body hit is clipped to the height, so every hit lies inside the box
/// and the scene BVH can keep the cylinder in the tree.
///
class Cylinder final : public ConvexGeometry
{
	scalar m_radius = 0.50;
	scalar m_height = 0.50;
	scalar m_bevelRadius = 0;
	
public:
	Cylinder() = default;
	void setBevelRadius(scalar radius) { m_bevelRadius = std::max(0.0, radius); }
	scalar curvatureMask(const Collision &hit, scalar scale) const override;

	///
	/// \brief radius
	/// \return
	///
	scalar radius() const;
	///
	/// \brief setRadius
	/// \param radius
	///
	void setRadius(const scalar &radius);

	///
	/// \brief height
	/// \return
	/// Extent along Y.
	scalar height() const;
	///
	/// \brief setHeight
	/// \param height
	///
	void setHeight(const scalar &height);

	///
	/// \brief updateBoundingBox
	/// Box of radius and height/2 around the transform origin.
	virtual void updateBoundingBox() override;

	///
	/// \brief throwRay
	/// \param ray
	/// \return
	///
	virtual bool throwRay(const Ray &ray) const override;
	///
	/// \brief throwRay
	/// \param ray
	/// \param collide
	/// \return
	/// Nearest hit on the finite side or either end cap.
	virtual int throwRay(const Ray &ray, Collision &collide) const override;
	///
	/// \brief hasCollision
	/// \param ray
	/// \return
	///
	virtual bool hasCollision(const Ray &ray) const override;

	///
	/// \brief intersectStanding
	/// \param ray
	/// \param baseCenter
	/// Center of the bottom cap. The axis is +Y.
	/// \param radius
	/// \param height
	/// \param col
	/// \return
	/// Nearest hit on the side or the top cap. The bottom cap is open so it
	/// does not fight the face the cylinder stands on. 1 on a hit.
	static int intersectStanding(const Ray &ray, const v3s &baseCenter,
								 scalar radius, scalar height, Collision &col, scalar bevelRadius = 0);
};

using CylinderHandle = std::shared_ptr<Cylinder>;

}
#endif // CYLINDER_H
