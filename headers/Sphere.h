#ifndef SPHERE_H
#define SPHERE_H

#include "ConvexGeometry.h"

namespace vxCore
{

///
/// Analytic sphere centered on the transform origin.
///
class Sphere final : public ConvexGeometry
{
	scalar m_radius = 0.50;

public:
	Sphere() = default;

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
	/// \brief updateBoundingBox
	/// Box of the radius around the transform origin.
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
	/// Near intersection. Returns 1 on a hit.
	virtual int throwRay(const Ray &ray, Collision &collide) const override;
	///
	/// \brief hasCollision
	/// \param ray
	/// \return
	///
	virtual bool hasCollision(const Ray &ray) const override;
};

using SphereHandle = std::shared_ptr<Sphere>;
}

#endif // SPHERE_H
