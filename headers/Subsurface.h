#pragma once

#include "visible.h"
#include "Mis.h"
#include "MathUtils.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace vxCore
{
namespace Subsurface
{
// Homogeneous medium with isotropic scattering and a diffuse interface.
// Sample extinction, then account for absorption by survival weighting.
// The same solid must return the nearest intersection from inside.
inline bool walk(const Visible &solid, v3s p, v3s outward, scalar meanFreePath,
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
		const scalar flight = -meanFreePath * std::log1p(-MU::getRand());
		if (flight < p.distance(hit.position()))
		{
			p = p + dir * flight;
			weight *= albedo;
			if (weight.r() + weight.g() + weight.b() == 0)
				return false;
			const scalar z = 2 * MU::getRand() - 1;
			const scalar r = std::sqrt(std::max(0.0, 1 - z * z));
			const scalar phi = 2 * MU::PI * MU::getRand();
			dir = v3s(r * std::cos(phi), r * std::sin(phi), z);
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
