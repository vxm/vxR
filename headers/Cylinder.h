#ifndef CYLINDER_H
#define CYLINDER_H

#include "ConvexGeometry.h"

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
	
public:
	Cylinder() = default;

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
	/// Side hit, rejected when it falls outside the finite height.
	virtual int throwRay(const Ray &ray, Collision &collide) const override;
	///
	/// \brief hasCollision
	/// \param ray
	/// \return
	///
	virtual bool hasCollision(const Ray &ray) const override;
};

using CylinderHandle = std::shared_ptr<Cylinder>;

}
#endif // CYLINDER_H
