#ifndef VISIBLE_H
#define VISIBLE_H

#include "BoundingBox.h"
#include "Collision.h"
#include "Color.h"
#include "GeoGrid.h"
#include "Matrix44.h"
#include "Ray.h"
#include "TriRef.h"
#include "Vector.h"
#include <atomic>
#include <functional>
#include <optional>
#include <set>
#include <typeinfo>
#include <vector>
#include <visible.h>

namespace vxCore
{

class Shader;

enum class VisibleType
{
	kOpaque,          // it is opaque
	kOtherOpaque,     // it is opaque but it can't see itself.
	kSemitransparent, // it is semi transparent
	kLight,           // it is a light kind
	kAll              // generic
};

class Visible
{
protected:
	std::shared_ptr<BoundingBox> m_bb;

	Matrix44 m_transform;

	Color m_color = Color::white;

	std::shared_ptr<Shader> m_shader;

	VisibleType m_type = VisibleType::kOpaque;

	// Presence selects a polished dielectric, including optically clear (0,0,0).
	std::optional<v3s> m_glassAbsorption;

public:
	void setGlassAbsorption(const v3s &sigma) { m_glassAbsorption = sigma; }
	const std::optional<v3s> &glassAbsorption() const { return m_glassAbsorption; }

	///
	/// \brief Visible
	///
	Visible();

	virtual ~Visible() = default;
	///
	/// \brief transform
	/// \return
	///
	Matrix44 transform() const;
	///
	/// \brief transform
	/// \return
	///
	Matrix44 &transform();
	///
	/// \brief setTransform
	/// \param transform
	///
	void setTransform(const Matrix44 &transform);

	/// Procedural textures follow the same transforms as intersections.
	/// Analytic primitives use only the translation.
	virtual v3s materialPosition(const v3s &world) const
	{
		return world - m_transform.origin();
	}
	/// Transform normal directions between the same spaces, before normalization.
	virtual v3s materialNormal(const v3s &world) const { return world; }
	virtual v3s worldNormal(const v3s &local) const { return local; }
	/// A separate face normal when the hit carries an interpolated normal.
	virtual std::optional<v3s> geometricNormal(const Collision &) const { return std::nullopt; }
	/// Signed coverage in [-1, 1], positive for exposed edges and negative
	/// for recesses. Called only at shaded hits, before perturbing normals.
	virtual scalar curvatureMask(const Collision &, scalar) const { return 0; }
	///
	/// \brief boundingBox
	/// \return
	///
	std::shared_ptr<BoundingBox> boundingBox();
	const BoundingBox &bounds() const { return *m_bb; }
	///
	/// \brief baseColor
	/// \return
	///
	Color color() const;
	///
	/// \brief setBaseColor
	/// \param baseColor
	///
	void setColor(const Color &color);

	virtual void updateBoundingBox() = 0;

	///
	/// \brief testBoundingBox
	/// \param ray
	/// \param collide
	/// \return
	/// Will test the bounding box of this Visible for collision.
	int testBoundingBox(const Ray &ray, Collision &collide) const;

	///
	/// \brief throwRay
	/// \param ray
	/// \return
	/// True when the ray hits this visible.
	virtual bool throwRay(const Ray &ray) const = 0;
	///
	/// \brief throwRay
	/// \param ray
	/// \param collide
	/// \return
	/// Writes the closest hit on this visible. Returns 1 when collide is valid.
	virtual int throwRay(const Ray &ray, Collision &collide) const = 0;
	///
	/// \brief hasCollision
	/// \param ray
	/// \return
	/// True when the ray meets this visible. The hit itself is discarded.
	virtual bool hasCollision(const Ray &ray) const = 0;

	///
	/// \brief isHittable
	/// \return
	/// False when throwRay(ray, collision) can never return a hit, so an
	/// acceleration structure may leave it out. Lights say so, apart from
	/// SphereLight.
	virtual bool isHittable() const { return true; }
	///
	/// \brief hitsInsideBounds
	/// \return
	/// True when every hit throwRay reports lies inside boundingBox() (up to
	/// rounding). An acceleration structure may then skip this visible once it
	/// has a closer hit than the distance at which the ray enters the box.
	/// A visible that can report a hit outside its box must return false, or
	/// the scene BVH will leave it out of the tree and test it every ray.
	virtual bool hitsInsideBounds() const { return true; }

	///
	/// \brief shader
	/// \return
	/// Shader used when this visible is shaded. Null falls back to the scene default.
	std::shared_ptr<Shader> shader() const;
	///
	/// \brief setShader
	/// \param shader
	///
	void setShader(const std::shared_ptr<Shader> &shader);
	///
	/// \brief type
	/// \return
	///
	VisibleType type() const;
	///
	/// \brief setType
	/// \param type
	///
	void setType(const VisibleType &type);
};

using VisibleHandle = std::shared_ptr<Visible>;

} // namespace vxCore
#endif // VISIBLE_H
