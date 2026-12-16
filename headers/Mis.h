#ifndef VXMIS_H
#define VXMIS_H

#include "MathUtils.h"
#include "Vector.h"

namespace vxCore
{

///
/// Balance-heuristic weights and the two dome distributions mixed with the
/// BRDF. One sample per strategy:
///   w_i = pdf_i / (pdf_brdf + pdf_sun + pdf_env)
/// A strategy that was not drawn contributes a 0 pdf, which is the two-strategy
/// form w = pdf_this / (pdf_this + pdf_other).
///
class Mis
{
public:
	/// pdf_this / sum(pdfs). 0 when every pdf is 0. 1 when the others are 0.
	static scalar balance(scalar pdfThis, scalar pdfOther);
	static scalar balance(scalar pdfThis, scalar pdfA, scalar pdfB);

	/// cosθ/π on the upper hemisphere, otherwise 0.
	static scalar cosineHemispherePdf(scalar cosTheta);
	/// 1/(2π) on the upper hemisphere, otherwise 0.
	static scalar uniformHemispherePdf(scalar cosTheta);

	/// Ω = 2π (1 - cos α). Result is clamped to [-1, 1].
	static scalar sunCosRadius(scalar solidAngle);
	/// 1/Ω inside the cone around sunDir, otherwise 0.
	static scalar sunDiskPdf(const v3s &dir, const v3s &sunDir, scalar solidAngle);

	/// Uniform in solid angle above cosMin around a unit axis.
	static v3s sampleSphericalCap(const v3s &axis, scalar cosMin);
	/// Uniform in solid angle on the sun's spherical cap. pdf is 1/Ω.
	static v3s sampleSunDisk(const v3s &sunDir, scalar solidAngle, scalar &pdf);
	/// Uniform on the hemisphere around normal. pdf is 1/(2π).
	static v3s sampleUniformHemisphere(const v3s &normal, scalar &pdf);
	/// Cosine-weighted hemisphere around normal. pdf is cosθ/π.
	static v3s sampleCosineHemisphere(const v3s &normal, scalar &cosTheta,
									  scalar &pdf);
};

} // namespace vxCore
#endif
