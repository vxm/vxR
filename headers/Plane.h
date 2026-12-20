#ifndef VXPLANE_H
#define VXPLANE_H

#include "Collision.h"
#include "Ray.h"
#include "TriRef.h"

namespace vxCore {

class Shader;

///
/// Infinite plane. kX, kY, and kZ are axis-aligned; kFree uses pointA/B/C.
/// Planes are tested by Scene before the acceleration structure, and the
/// closest one bounds that search. They are not visibles, so a shader is
/// carried on the collision instead of on a Visible.
///
class Plane
{
	scalar m_x {0.0};
	scalar m_y {0.0};
	scalar m_z {0.0};
	scalar m_d {0.0};
	
	v3s m_pointA;
	v3s m_pointB;
	v3s m_pointC;
	
	Color m_color{Color::white};
	Shader *m_shader{nullptr};

	bool intersect(const Ray &ray, Collision *hit) const;
	
	public:

		enum class type
		{
			kX,					// x is constant
			kY,					// y is constant
			kZ,					// z is constant
			kX0,				// x is 0
			kY0,				// y is 0
			kZ0,				// z is 0
			kFree				// any set of values
		};
	
	type m_type{type::kFree};
	
	Plane();
	
	Plane(type pType)
		:m_type(pType)
	{
		
	}
	
	Plane(scalar x,
			scalar y = 0.0,
			scalar z = 0.0,
			scalar d = 0.0)
		: m_x(x)
		, m_y(y)
		, m_z(z)
		, m_d(d)
	{
		
	}
	
	///
	/// \brief x
	/// \return
	/// Constant X for a kX plane.
	scalar x() const;
	void setX(scalar x);

	///
	/// \brief y
	/// \return
	/// Constant Y for a kY plane.
	scalar y() const;
	void setY(scalar y);

	///
	/// \brief z
	/// \return
	/// Constant Z for a kZ plane.
	scalar z() const;
	void setZ(scalar z);

	scalar d() const;
	void setD(scalar d);

	///
	/// \brief throwRay
	/// \param ray
	/// \return
	///
	bool throwRay(const Ray &ray) const;
	///
	/// \brief throwRay
	/// \param ray
	/// \param collide
	/// \return
	/// Hit on the positive side of the ray. Returns 1 on a hit.
	int throwRay(const Ray &ray, Collision &collide) const;
	///
	/// \brief hasCollision
	/// \param ray
	/// \return
	///
	bool hasCollision(const Ray &ray) const;

	/// Share the UV directions between hit coordinates and texture filtering.
	void uvAxes(const v3s &normal, v3s &u, v3s &v) const;

	///
	/// \brief color
	/// \return
	/// Already in 0..1 when the scene loaded it.
	Color color() const;
	void setColor(const Color &color);
	///
	/// \brief setShader
	/// \param shader
	/// The plane is not a Visible, so the hit writes this pointer onto the collision.
	void setShader(Shader *shader);
	v3s pointA() const;
	void setPointA(const v3s &pointA);
	v3s pointB() const;
	void setPointB(const v3s &pointB);
	v3s pointC() const;
	void setPointC(const v3s &pointC);
};

}
#endif // VXPLANE_H
