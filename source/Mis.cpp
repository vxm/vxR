#include "Mis.h"

#include <algorithm>
#include <cmath>
#include <limits>

using namespace vxCore;

namespace
{

void shadingFrame(const v3s &normal, v3s &tangent, v3s &bitangent)
{
	const v3s n = normal.unit();
	const v3s helper =
		std::abs(n.y()) < scalar(0.9) ? v3s(0, 1, 0) : v3s(1, 0, 0);
	tangent = helper.cross(n).unit();
	bitangent = n.cross(tangent);
}

} // namespace

scalar Mis::balance(scalar pdfThis, scalar pdfOther)
{
	const scalar sum = pdfThis + pdfOther;
	if (!(sum > scalar(0.0)))
	{
		return scalar(0.0);
	}
	return pdfThis / sum;
}

scalar Mis::balance(scalar pdfThis, scalar pdfA, scalar pdfB)
{
	const scalar sum = pdfThis + pdfA + pdfB;
	if (!(sum > scalar(0.0)))
	{
		return scalar(0.0);
	}
	return pdfThis / sum;
}

scalar Mis::cosineHemispherePdf(scalar cosTheta)
{
	if (!(cosTheta > scalar(0.0)))
	{
		return scalar(0.0);
	}
	return cosTheta / MU::PI;
}

scalar Mis::uniformHemispherePdf(scalar cosTheta)
{
	if (!(cosTheta > scalar(0.0)))
	{
		return scalar(0.0);
	}
	return scalar(1.0) / (scalar(2.0) * MU::PI);
}

scalar Mis::sunCosRadius(scalar solidAngle)
{
	if (!(solidAngle > scalar(0.0)))
	{
		return scalar(1.0);
	}
	// Solid angle of a spherical cap is 2π (1 - cos α).
	const scalar cosAlpha = scalar(1.0) - solidAngle / (scalar(2.0) * MU::PI);
	return std::min(scalar(1.0), std::max(scalar(-1.0), cosAlpha));
}

scalar Mis::sunDiskPdf(const v3s &dir, const v3s &sunDir, scalar solidAngle)
{
	if (!(solidAngle > scalar(0.0)) || dir.length() <= scalar(0.0) ||
		sunDir.length() <= scalar(0.0))
	{
		return scalar(0.0);
	}
	const scalar cosMin = sunCosRadius(solidAngle);
	// Allow only roundoff from normalization and the dot product. A wider
	// margin assigns density to an annulus that sampleSunDisk never draws.
	constexpr scalar roundoff = 8 * std::numeric_limits<scalar>::epsilon();
	if (dir.unit().dot(sunDir.unit()) < cosMin - roundoff)
	{
		return scalar(0.0);
	}
	return scalar(1.0) / solidAngle;
}

v3s Mis::sampleSunDisk(const v3s &sunDir, scalar solidAngle, scalar &pdf)
{
	pdf = scalar(0.0);
	if (!(solidAngle > scalar(0.0)) || sunDir.length() <= scalar(0.0))
	{
		return v3s::zero;
	}

	pdf = scalar(1.0) / solidAngle;
	return sampleSphericalCap(sunDir.unit(), sunCosRadius(solidAngle));
}

v3s Mis::sampleSphericalCap(const v3s &axis, scalar cosAlpha)
{
	const scalar u = MU::getRand();
	const scalar v = MU::getRand();
	// cosθ uniform on [cos α, 1] is uniform in solid angle on the cap.
	scalar cosTheta = scalar(1.0) - u * (scalar(1.0) - cosAlpha);
	if (cosTheta < cosAlpha)
	{
		cosTheta = cosAlpha;
	}
	const scalar sinTheta =
		std::sqrt(std::max(scalar(0.0), scalar(1.0) - cosTheta * cosTheta));
	const scalar phi = scalar(2.0) * MU::PI * v;

	v3s tangent;
	v3s bitangent;
	shadingFrame(axis, tangent, bitangent);
	v3s dir = tangent * (sinTheta * std::cos(phi)) +
			  bitangent * (sinTheta * std::sin(phi)) + axis * cosTheta;
	if (dir.length() <= scalar(1e-12))
	{
		dir = axis;
	}
	else
	{
		dir.setUnit();
	}

	return dir;
}

v3s Mis::sampleUniformHemisphere(const v3s &normal, scalar &pdf)
{
	pdf = scalar(0.0);
	if (normal.length() <= scalar(0.0))
	{
		return v3s::zero;
	}

	const v3s n = normal.unit();
	const scalar u = MU::getRand();
	const scalar v = MU::getRand();
	const scalar cosTheta = u;
	const scalar sinTheta =
		std::sqrt(std::max(scalar(0.0), scalar(1.0) - cosTheta * cosTheta));
	const scalar phi = scalar(2.0) * MU::PI * v;

	v3s tangent;
	v3s bitangent;
	shadingFrame(n, tangent, bitangent);
	v3s dir = tangent * (sinTheta * std::cos(phi)) +
			  bitangent * (sinTheta * std::sin(phi)) + n * cosTheta;
	if (dir.length() <= scalar(1e-12))
	{
		dir = n;
	}
	else
	{
		dir.setUnit();
	}

	pdf = uniformHemispherePdf(n.dot(dir));
	return dir;
}

v3s Mis::sampleCosineHemisphere(const v3s &normal, scalar &cosTheta, scalar &pdf)
{
	cosTheta = scalar(0.0);
	pdf = scalar(0.0);
	if (normal.length() <= scalar(0.0))
	{
		return v3s::zero;
	}

	// Shirley cosine hemisphere: radial distance sqrt(v), z = sqrt(1-v).
	// pdf = cosθ/π. This is the distribution computeGI's comment describes.
	const v3s n = normal.unit();
	const scalar u = MU::getRand();
	const scalar v = MU::getRand();
	const scalar phi = scalar(2.0) * MU::PI * u;
	const scalar sinTheta = std::sqrt(std::max(scalar(0.0), v));
	const scalar z = std::sqrt(std::max(scalar(0.0), scalar(1.0) - v));

	v3s tangent;
	v3s bitangent;
	shadingFrame(n, tangent, bitangent);
	v3s dir = tangent * (sinTheta * std::cos(phi)) +
			  bitangent * (sinTheta * std::sin(phi)) + n * z;
	if (dir.length() <= scalar(1e-12))
	{
		dir = n;
	}
	else
	{
		dir.setUnit();
	}

	cosTheta = std::max(scalar(0.0), n.dot(dir));
	pdf = cosineHemispherePdf(cosTheta);
	return dir;
}
