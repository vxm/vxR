#ifndef SPHERE_H
#define SPHERE_H

#include "ConvexGeometry.h"
#include <optional>

namespace vxCore
{

///
/// Analytic sphere centered on the transform origin.
///
class Sphere final : public ConvexGeometry
{
	scalar m_radius = 0.50;
	// Presence selects a polished dielectric, including optically clear (0,0,0).
	std::optional<v3s> m_glassAbsorption;

public:
	Sphere() = default;
	void setGlassAbsorption(const v3s &sigma) { m_glassAbsorption = sigma; }
	const std::optional<v3s> &glassAbsorption() const { return m_glassAbsorption; }
	scalar curvatureMask(const Collision &, scalar scale) const override;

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
	/// Nearest forward intersection, including the exit from inside.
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
