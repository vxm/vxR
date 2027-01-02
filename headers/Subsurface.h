#pragma once

#include "visible.h"
#include "MeshInstance.h"
#include "CompensatedSum.h"
#include "Ggx.h"
#include "Mis.h"
#include "MathUtils.h"
#include "MineralOptics.h"
#include "SandStain.h"
#include "SpectralPath.h"
#include "PathRng.h"
#include "PathTrace.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>

namespace vxCore
{
class AccelStructure;

namespace Subsurface
{
// Optional counters for numerical probes. Kept local to one path.
struct SandStats
{
	unsigned direct = 0, pores = 0, neighbours = 0, scatterings = 0;
	unsigned returns = 0, multiGrainReturns = 0;
	unsigned chipTransfers = 0, surfaceEntries = 0, surfaceExits = 0, surfaceReflections = 0;
	unsigned sandToChip = 0, blocked = 0;
	scalar longestReturn = 0;
	CompensatedSum shellMetres;
};

// A transfer changes all three values together. Keep the same walk depth,
// throughput and RNG stream across chips, even when their shaders differ.
struct Interior
{
	const Visible *solid = nullptr;
	const GgxMaterial *material = nullptr;
	Color albedo;
};

struct RoughWalk
{
	using Estimate = std::function<void(const Visible &, const Collision &, const v3s &,
									   const Color &, const GgxBrdf &, const GgxBrdf::BoundarySample &)>;
	Interior body;
	const AccelStructure *placements;
	Estimate estimate;
	SandStats *stats = nullptr;
	// Carry optical thickness through all re-entries and chip transfers.
	CompensatedSum pigmentMetres;
	v3s sun = v3s::zero;
	scalar sunSolidAngle = 0;
	unsigned sandScatters = 0, exitVisits = 0;

	void follow(v3s p, v3s dir, Color &weight);
	void fromSurface(const MeshInstance &support, const SandContact &contact, v3s dir, Color &weight);
	void exterior(const Visible &solid, const Collision &hit, const v3s &dir, const Color &weight,
				  const GgxBrdf &frame, const GgxBrdf::BoundarySample &event);
};

// The same grain/pore classification and interface are used in both directions.
GgxBrdf sandBoundary(const SandContact &contact, const v3s &normal, const v3s &view,
					 const MeshInstance *support = nullptr);

// Rebuild the shading frame for each view at the same quartz facet.
struct RoughInterface
{
	const Visible &solid;
	const GgxMaterial &medium;
	const Collision &hit;
	v3s outward;
	SandStats *stats = nullptr;
	RoughWalk *walk = nullptr;

	GgxBrdf facing(const v3s &view) const;

	// Called only for a transmission into an unresolved air pore. A
	// successful return supplies a new interior direction and throughput.
	bool scatterFromSand(const SandContact &contact, const GgxBrdf::BoundarySample &exit,
						 v3s &dir, Color &weight) const;
	bool sampleBed(const MeshInstance &chip, const SandContact &contact, const GgxBrdf &boundary,
				   v3s &dir, Color &weight, v3s &resume) const;

	// The exterior estimator is valid at an exposed face even if this
	// particular facet reflected or masked the sampled continuation.
	template<class Exterior>
	bool interact(const MeshInstance *instance, v3s &dir, Color &weight, v3s &resume, Exterior exterior) const
	{
		auto boundary = facing(dir);
		if (!boundary.valid())
			return false;
		boundary.setExit();
		std::optional<SandContact> contact;
		if (instance && medium.subsurfaceSandReturn)
			contact.emplace();
		const bool exposed = !instance || instance->subsurfaceExposed(hit.position(), contact ? &*contact : nullptr);
		// Choose the outside index before testing for total internal reflection.
		if (contact && contact->bed)
			return sampleBed(*instance, *contact, boundary, dir, weight, resume);
		const auto event = boundary.sampleExit();
		if (exposed)
			exterior(boundary, event);

		// Internal reflections, including TIR, never visit the bed.
		if (!event.reflected || !(event.weight > 0))
			return false;
		dir = event.direction;
		weight *= event.weight;
		return true;
	}
};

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
		if (amplitude || medium.subsurfaceAbsorptionVariation || medium.subsurfaceVeinColor)
			field = medium.mediumField(solid.materialPosition(candidate));
		if (!amplitude || MU::getRand() * majorant < 1 + amplitude * field)
		{
			p = candidate;
			return true;
		}
	}
}

// The same mineral field controls extinction and the colour at a real
// scattering event. Never apply a vein pigment at a rejected collision.
inline Color veinAlbedo(const GgxMaterial &medium, const Color &base, scalar field)
{
	if (!medium.subsurfaceVeinColor)
		return base;
	const auto t = std::clamp(-field, 0.0, 1.0);
	return base * (1 - t) + *medium.subsurfaceVeinColor * t;
}

// Reduced single-scattering albedo gives OIDN a noise-free proxy for
// diffuse body reflectance. Keep it separate from radiance and path RNG.
inline Color guide(const GgxMaterial &medium, const Color &albedo, const v3s &local)
{
	if (medium.subsurfaceOptics) return medium.subsurfaceOptics->guide();
	const auto field = medium.subsurfaceAbsorptionVariation || medium.subsurfaceVeinColor ?
		medium.mediumField(local) : 0;
	const auto pigment = veinAlbedo(medium, albedo, field);
	const scalar absorption = 1 + medium.subsurfaceAbsorptionVariation * field;
	auto reflectance = [&](scalar a) {
		const scalar loss = std::clamp((1 - a) * absorption, 0.0, 1.0);
		const scalar scatter = (1 - loss) * (1 - medium.subsurfaceAnisotropy);
		const scalar r = std::sqrt(loss / (loss + scatter));
		return (1 - r) / (1 + r);
	};
	return {reflectance(pigment.r()), reflectance(pigment.g()), reflectance(pigment.b()), 1};
}

inline v3s inside(const v3s &p, const v3s &outward)
{
	const scalar scale = std::max({std::abs(p.x()), std::abs(p.y()), std::abs(p.z())});
	return p - outward * std::max(1e-9, 128 * std::numeric_limits<scalar>::epsilon() * scale);
}

// The callback can accumulate direct light at every boundary encounter.
// An internal reflection resumes just inside this facet. A path through
// neighbouring grains can replace the resume point with a different facet.
template<class Boundary>
inline void transport(const Interior &body, v3s p, v3s dir, Color &weight, Boundary boundary)
{
	for (unsigned step = 0; ; ++step)
	{
		// Entry already used walk index zero for the initial facet or
		// diffuse direction. Do not replay those draws for the first flight.
		PathRng::setWalk(step + 1);
		if (vxCompute::PathTrace::enabled())
			vxCompute::PathTrace::sss(step, false);
		// Keep even highly reflective, optically thick walks finite in expectation.
		if (step >= 32)
		{
			// A quadratic survival tail avoids exponential weight growth
			// on long paths through nearly lossless material.
			const scalar q = step / (step + 1.0);
			const scalar survival = std::min(q * q, std::max({weight.r(), weight.g(), weight.b()}));
			if (MU::getRand() >= survival)
				return;
			weight = weight / survival;
		}
		const auto &solid = *body.solid;
		const auto &medium = *body.material;
		Collision hit;
		hit.setPosition(p); // Reference mesh traversal starts in the origin cell.
		if (!solid.throwRay(Ray(p, dir, VisionType::kInterior), hit) || !hit.isValid())
			return;
		const auto limit = p.distance(hit.position());
		scalar field;
		if (const auto *optics = medium.subsurfaceOptics)
		{
			if (const auto *band = SpectralPath::current())
				optics = &MineralOptics::spectralQuartz(band->nm);
			// Sample scattering separately from continuous absorption. The
			// final, unscattered segment to a facet also loses energy.
			const auto incoming = dir;
			scalar distance;
			const bool event = optics->advance(limit, distance, dir, weight);
			if (!(weight.r() + weight.g() + weight.b() > 0)) return;
			if (event)
			{
				if (vxCompute::PathTrace::enabled())
					vxCompute::PathTrace::sss(step, true);
				p = p + incoming*distance;
				continue;
			}
		}
		else if (collision(solid, medium, p, dir, limit, field))
		{
			if (vxCompute::PathTrace::enabled())
				vxCompute::PathTrace::sss(step, true);
			const auto pigment = veinAlbedo(medium, body.albedo, field);
			if (medium.subsurfaceAbsorptionVariation)
			{
				const scalar factor = 1 + medium.subsurfaceAbsorptionVariation * field;
				auto survive = [factor](scalar a) { return std::max(0.0, 1 - (1 - a) * factor); };
				weight *= Color(survive(pigment.r()), survive(pigment.g()), survive(pigment.b()), 1);
			}
			else
				weight *= pigment;
			if (weight.r() + weight.g() + weight.b() == 0)
				return;
			dir = scatter(dir, medium.subsurfaceAnisotropy);
			continue;
		}
		const auto face = solid.geometricNormal(hit);
		v3s outward = (face ? *face : hit.normal()).unit();
		if (outward.dot(dir) < 0)
			outward.invert();
		p = inside(hit.position(), outward);
		if (!boundary(hit, outward, dir, weight, p))
			return;
	}
}

template<class Boundary>
inline void transport(const Visible &solid, v3s p, v3s dir, const GgxMaterial &medium,
					  const Color &albedo, Color &weight, Boundary boundary)
{
	transport(Interior{&solid, &medium, albedo}, p, dir, weight, boundary);
}

inline bool walk(const Visible &solid, v3s p, v3s outward, const GgxMaterial &medium,
				 const Color &albedo, scalar escape, Collision &exit, Color &weight)
{
	weight = Color(1);
	scalar cosine, pdf;
	const auto initial = Mis::sampleCosineHemisphere(outward.inverted(), cosine, pdf);
	bool escaped = false;
	transport(solid, inside(p, outward), initial, medium, albedo, weight,
		[&](const Collision &hit, const v3s &normal, v3s &direction, Color &, v3s &) {
			if (MU::getRand() < escape)
			{
				exit = hit;
				exit.setNormal(normal);
				escaped = true;
				return false;
			}
			direction = Mis::sampleCosineHemisphere(normal.inverted(), cosine, pdf);
			return true;
		});
	return escaped;
}
}
}
