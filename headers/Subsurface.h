#pragma once

#include "visible.h"
#include "Ggx.h"
#include "Mis.h"
#include "MathUtils.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace vxCore
{
namespace Subsurface
{
// Inverse CDF of Henyey-Greenstein, factored to avoid division by g near
// isotropy. Reflect the cosine for backward scattering. g = <wi dot wo>
// with both vectors pointing along the direction of travel.
inline v3s scatter(const v3s &incoming, scalar g)
{
	const scalar u = MU::getRand();
	const scalar phi = 2 * MU::PI * MU::getRand();
	if (g == 0)
	{
		const scalar z = 2 * u - 1;
		const scalar r = std::sqrt(std::max(0.0, 1 - z * z));
		return {r * std::cos(phi), r * std::sin(phi), z};
	}
	const scalar a = std::abs(g);
	const scalar ratio = (1 - a) / (1 - a + 2 * a * u);
	const scalar delta = std::min(2.0, 2 * (1 - u) * (1 + a * u) * ratio * ratio);
	const scalar mu = g > 0 ? 1 - delta : delta - 1;
	const scalar r = std::sqrt(delta * (2 - delta));
	const auto t = incoming.cross(std::abs(incoming.z()) < 0.9 ? v3s::constZ : v3s::constY).unit();
	return (incoming * mu + t * (r * std::cos(phi)) +
			incoming.cross(t) * (r * std::sin(phi))).unit();
}

// Delta tracking along one interior segment. Rejected candidates never
// change direction, consume scattering depth or require new intersections.
inline bool collision(const Visible &solid, const GgxMaterial &medium, v3s &p,
					  const v3s &dir, scalar distance, scalar &field)
{
	const scalar amplitude = medium.subsurfaceDensityVariation;
	const scalar majorant = 1 + amplitude;
	const scalar path = medium.subsurfaceMeanFreePath / majorant;
	scalar flight = 0;
	field = 0;
	for (;;)
	{
		flight -= path * std::log1p(-MU::getRand());
		if (flight >= distance)
			return false;
		const auto candidate = p + dir * flight;
		if (amplitude || medium.subsurfaceAbsorptionVariation)
			field = medium.mediumField(solid.materialPosition(candidate));
		if (!amplitude || MU::getRand() * majorant < 1 + amplitude * field)
		{
			p = candidate;
			return true;
		}
	}
}

// A diffuse interface with homogeneous or spatially varying extinction.
// Sample extinction, then account for absorption by survival weighting.
// The same solid must return the nearest intersection from inside.
inline bool walk(const Visible &solid, v3s p, v3s outward, const GgxMaterial &medium,
                 const Color &albedo, scalar escape, Collision &exit, Color &weight)
{
	weight = Color(1);
	scalar cosine, pdf;
	auto inward = [&]() {
		const scalar scale = std::max({std::abs(p.x()), std::abs(p.y()), std::abs(p.z())});
		p = p - outward * std::max(1e-9, 128 * std::numeric_limits<scalar>::epsilon() * scale);
		return Mis::sampleCosineHemisphere(outward.inverted(), cosine, pdf);
	};
	auto dir = inward();
	for (unsigned step = 0; ; ++step)
	{
		// Keep even highly reflective, optically thick walks finite in expectation.
		if (step >= 32)
		{
			// A quadratic survival tail avoids exponential weight growth
			// on long paths through nearly lossless material.
			const scalar q = step / (step + 1.0);
			const scalar survival = std::min(q * q, std::max({weight.r(), weight.g(), weight.b()}));
			if (MU::getRand() >= survival)
				return false;
			weight = weight / survival;
		}
		Collision hit;
		hit.setPosition(p); // Reference mesh traversal starts in the origin cell.
		if (!solid.throwRay(Ray(p, dir, VisionType::kInterior), hit) || !hit.isValid())
			return false;
		scalar field;
		if (collision(solid, medium, p, dir, p.distance(hit.position()), field))
		{
			if (medium.subsurfaceAbsorptionVariation)
			{
				const scalar factor = 1 + medium.subsurfaceAbsorptionVariation * field;
				auto survive = [factor](scalar a) { return std::max(0.0, 1 - (1 - a) * factor); };
				weight *= Color(survive(albedo.r()), survive(albedo.g()), survive(albedo.b()), 1);
			}
			else
				weight *= albedo;
			if (weight.r() + weight.g() + weight.b() == 0)
				return false;
			dir = scatter(dir, medium.subsurfaceAnisotropy);
			continue;
		}
		const auto *face = solid.geometricNormal(hit);
		outward = (face ? *face : hit.normal()).unit();
		if (outward.dot(dir) < 0)
			outward.invert();
		if (MU::getRand() < escape)
		{
			exit = hit;
			exit.setNormal(outward);
			return true;
		}
		p = hit.position();
		dir = inward();
	}
}
}
}
