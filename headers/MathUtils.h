#ifndef MATHUTILS_H
#define MATHUTILS_H

#include "Plane.h"
#include <cmath>
#include <cstdint>

namespace vxCore
{

class MathUtils
{
public:
	MathUtils() = default;

	///
	/// \brief equalWithEpsilon
	/// \return
	/// 1 when a and b differ by less than epsilon, otherwise 0.
	static scalar equalWithEpsilon(const scalar a, const scalar b);

	// Rationals

	constexpr static scalar ratio(scalar a, scalar b);
	constexpr static scalar ratio(scalar a, int b);
	constexpr static scalar ratio(int a, scalar b);
	constexpr static scalar ratio(int a, int b);

	// Speed of light

	static constexpr scalar epsilon = 0.0001;
	static constexpr scalar C = 299'792'458.0;
	static constexpr scalar PI =
		3.141'592'653'589'793'238'462'643'383'279'502'884'197'169'399'375'105'820'974'944'592'307'816;
	static constexpr scalar HALF_PI = MathUtils::PI / scalar(2.0);

	// Polar coordinates.
	static v2s normalToCartesian(const v3s &normal);
	static v3s cartesianToNormal(const v2s &coords);
	///
	/// \brief directionFromDomeUv
	/// \param uv
	/// \return
	/// Inverse of normalToCartesian. uv is the (u, v) stored on a dome hit.
	static v3s directionFromDomeUv(const v2s &uv);

	///
	/// \brief rectAndPlane
	/// \return
	/// Travel along ray to meet plane. The result is a vector, not a point.
	static v3s rectAndPlane(const v3s &ray, const Plane &plane);
	///
	/// \brief rectAndXPlane
	/// \param x
	/// \return
	/// Travel along ray until its X equals x.
	static v3s rectAndXPlane(const v3s &ray, scalar x);
	///
	/// \brief rectAndYPlane
	/// \param y
	/// \return
	/// Travel along ray until its Y equals y.
	static v3s rectAndYPlane(const v3s &ray, scalar y);
	///
	/// \brief rectAndZPlane
	/// \param z
	/// \return
	/// Travel along ray until its Z equals z.
	static v3s rectAndZPlane(const v3s &ray, scalar z);
	static scalar x_forRectAndYPlane(const v3s &ray, scalar y);
	static scalar z_forRectAndYPlane(const v3s &ray, scalar y);

	static v3s rayAndXPlane(const Ray &ray, scalar x);
	static v3s rayAndYPlane(const Ray &ray, scalar y);
	static v3s rayAndZPlane(const Ray &ray, scalar z);
	static v3s rectAndPlane(const Ray &ray, const v3s &a, const v3s &b,
							const v3s &c);

	static v3s rectAndPlane(const Ray &ray, TriRef &t);

	// Geometry
	static scalar area(const v3s &p1, const v3s &p2, const v3s &p3);
	///
	/// \brief normal
	/// \param p1
	/// \param p2
	/// \param p3
	/// \return
	/// computes the normal perpendicular
	/// to the plane containing these points.
	static v3s normal(const v3s &p1, const v3s &p2, const v3s &p3);
	///
	/// \brief reflect
	/// \param incoming
	/// \param normal
	/// \return
	/// Mirror of incoming about normal. Both are treated as directions.
	/// The caller flips a back-facing normal first.
	static v3s reflect(const v3s &incoming, const v3s &normal);

	// Distances
	static v3s closestPointInLine(const v3s &p1, const v3s &p2, const v3s &p);
	static scalar distanceToLine(const v3s &p1, const v3s &p2, const v3s &p);

	// Random
	///
	/// \brief seedRand
	/// Makes the random numbers of the calling thread a function of (seed,
	/// stream) only. The renderer seeds each pixel with its own stream, so
	/// the image does not depend on how pixels are split between threads.
	static void seedRand(std::uint64_t seed, std::uint64_t stream);
	static scalar getRand(const scalar range = 1.0);
	static v2s getRand2d(const scalar range);
	static v3s getRand3d(const scalar range);
	///
	/// \brief getBoolRand
	/// \param ratio
	/// \return
	/// True with probability ratio. A coefficient of 0 never fires.
	static bool getBoolRand(const scalar ratio = 1.0);
	///
	/// \brief getSolidSphereRand
	/// \param radius
	/// \return
	/// A point inside a sphere. Used to offset the lens.
	static v3s getSolidSphereRand(scalar radius = 1.0);
	static v3s getSolidSphereRand2(scalar radius = 1.0);
	///
	/// \brief getSolidSphereRand3
	/// \param radius
	/// \return
	/// A small random vector added to a reflected or refracted direction.
	static v3s getSolidSphereRand3(scalar radius = 1.0);
	///
	/// \brief getHollowSphereRand
	/// \param radius
	/// \return
	/// A point on a sphere. Global illumination and subsurface use it as a direction.
	static v3s getHollowSphereRand(scalar radius = 1.0);
	static v3s getSphereRand(scalar radius = 1.0);
	static v3s getHollowHemisphereRand(scalar radius, const v3s &n);

	// Ranges
	static bool inRange(scalar r, scalar min, scalar max);
	static scalar clamp(scalar val, scalar min, scalar max);
	static Color clamp(const Color &c1, const Color &min, const Color &max);
	static Color clamp(const Color &c1, scalar min, scalar max);
	static unsigned int clamp(unsigned int v, unsigned int min, unsigned int max);

	///
	/// \brief noise3
	/// \param x
	/// \param y
	/// \param z
	/// \param seed Selects the field independently of the path sampler.
	/// \param gradient Optional analytic derivative with respect to (x,y,z).
	/// \return
	/// Smooth value noise in 0..1. The same point always returns the same value.
	static scalar noise3(scalar x, scalar y, scalar z, std::uint32_t seed = 0,
						 v3s *gradient = nullptr);

	static scalar lerp(scalar a, scalar b, scalar r);
	static v3s lerp(const v3s &v1, const v3s &v2s, scalar r);
	static scalar remap(scalar v, scalar max);
	static scalar remap(scalar v, scalar min, scalar max);
	static Color remap(const Color &col, scalar min, scalar max);
	///
	/// \brief filmic
	/// \param x
	/// \return
	/// Highlight shoulder. Values above about 1 roll toward 1 and keep a slope.
	static scalar filmic(scalar x);
	///
	/// \brief srgbEncode
	/// \param linear
	/// \return
	/// IEC sRGB transfer, for a channel already in 0..1.
	static scalar srgbEncode(scalar linear);
	///
	/// \brief displayColor
	/// \param linear
	/// \return
	/// Scene light turned into a display color. Luminance takes the filmic
	/// shoulder, so a warm sun stays warm, then each channel is sRGB encoded.
	static Color displayColor(const Color &linear);
	static Color lerp(const Color &c1, const Color &c2, scalar r);

	static scalar scaleFrom01(const scalar v, const scalar min, const scalar max);
	static scalar scaleTo01(const scalar min, const scalar max,
							const scalar value);
};

/*
 * 	v3 x(1,5,1);
  auto d = 4.45;
  auto r = MathUtils::rectAndXPlane(x, d);

  std::cout << "Rect " << x << std::endl;
  std::cout << "intersects with planeX when x = " << d << std::endl;
  std::cout << "on x = " << r << std::endl;
*/

using MU = MathUtils;
} // namespace vxCore
#endif // MATHUTILS_H
