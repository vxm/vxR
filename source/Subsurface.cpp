#include "Subsurface.h"
#include "SandPacking.h"
#include "Shader.h"

namespace vxCore::Subsurface
{
namespace
{
// The packing is in bed coordinates. While crossing a grain,
// interpret its dry pigment as RGB transmission over one diameter. This
// is a proxy for missing measured absorption spectra, separate from the
// scattering mean free path. Never charge the surface BRDF as well.
Color grainTransmission(const Color &pigment, scalar diameters)
{
	return {std::pow(pigment.r(), diameters), std::pow(pigment.g(), diameters),
			std::pow(pigment.b(), diameters), 1};
}

Color grainPigment(const MeshInstance &chip, const SandContact &contact, const v3s &site)
{
	const auto &sand = *contact.shader->ggx();
	const auto centre = SandPacking::unrotate(site)*sand.sandGrainSize;
	auto base = contact.projection.color();
	if (const auto &map = contact.shader->albedoMap)
	{
		// Bind the pigment to the grain, independent of the ray or entry UV.
		SandContact uv;
		chip.subsurfaceExposed(contact.bed->transform().transformPoint(centre), &uv);
		if (uv.bed == contact.bed)
			base *= map->sample(uv.projection.u(), uv.projection.v());
	}
	return sand.sandPigmentAt(centre, base);
}

// n points towards the destination. Fresnel is sampled, not applied a
// second time. All index-squared factors telescope on a quartz-to-quartz walk.
bool transmit(v3s &dir, const v3s &n, scalar relativeIor)
{
	if (relativeIor == 1) return true;
	const scalar ci = std::clamp(dir.dot(n), 0., 1.);
	scalar ct;
	const scalar f = GgxBrdf::dielectricFresnel(ci, relativeIor, ct);
	if (MU::getRand() < f)
	{
		dir = (dir - n*(2*ci)).unit();
		return false;
	}
	dir = (dir*relativeIor + n*(ct - relativeIor*ci)).unit();
	return true;
}
}

bool RoughInterface::sampleBed(const MeshInstance &chip, const SandContact &contact,
							   const GgxBrdf &boundary, v3s &dir, Color &weight, v3s &resume) const
{
	const auto &bed = *contact.bed;
	const auto &sand = *contact.shader->ggx();
	const auto spacing = sand.sandGrainSize;
	const SandPacking::Packing packing{sand.sandGrainRadius/spacing, sand.sandSeed};
	auto p = hit.position();
	auto gridPoint = [&] { return SandPacking::rotate(bed.materialPosition(p)/spacing); };
	SandPacking::Grain grain;
	if (packing.radius > 0)
		grain = packing.at(gridPoint());
	const auto exit = boundary.sampleExit(grain ? sand.ior : 1);
	if (!(exit.weight > 0)) return false;
	if (exit.reflected)
	{
		dir = exit.direction;
		weight *= exit.weight;
		return true;
	}
	if (!(packing.radius > 0))
		return scatterFromSand(contact, exit, dir, weight);

	if (stats)
	{
		if (grain) ++stats->direct;
		else ++stats->pores;
	}
	dir = exit.direction;
	weight *= exit.weight;
	SandPacking::Grain previous;
	bool crossed = false;
	Color pigment;
	for (unsigned leg = 0; ; ++leg)
	{
		// Keep all draws in the enclosing walk step. Roulette also bounds
		// work in lossless grains trapped by total internal reflection.
		if (leg >= 16)
		{
			const scalar q = std::min(.95, std::max({weight.r(), weight.g(), weight.b()}));
			if (MU::getRand() >= q) return false;
			weight = weight / q;
		}
		const auto origin = gridPoint();
		const auto velocity = SandPacking::rotate(bed.materialVector(dir)/spacing);
		const scalar speed = velocity.length();
		if (!(speed > 0) || !std::isfinite(speed) || !SandPacking::Packing::inRange(origin))
			return false;
		const auto next = packing.next(origin, velocity/speed, grain);
		scalar length = next.distance;
		bool collision = false;
		if (grain && sand.sandScatterDistance > 0)
		{
			const scalar flight = -(sand.sandScatterDistance/spacing)*std::log1p(-MU::getRand());
			if (flight < length)
			{
				length = flight;
				collision = true;
			}
		}
		// The closest of a bulk collision, a grain interface and a quartz
		// facet wins. MeshInstance normalizes directions in prototype space.
		Collision reentry;
		const bool returning = chip.throwRay(Ray(p, dir, VisionType::kOpaque), reentry) &&
			p.distance(reentry.position())*speed <= length;
		const auto end = returning ? reentry.position() : p + dir*(length/speed);
		if (!(length > 0) || !chip.sandSegment(contact, p, end)) return false;
		if (grain)
		{
			if (!previous || *grain != *previous)
			{
				if (previous)
				{
					crossed = true;
					if (stats) ++stats->neighbours;
				}
				pigment = grainPigment(chip, contact, *grain);
				previous = grain;
			}
			const scalar distance = returning ? p.distance(end)*speed : length;
			weight *= grainTransmission(pigment, distance/(2*packing.radius));
			if (!(weight.r() + weight.g() + weight.b() > 0)) return false;
		}
		p = end;
		if (returning)
		{
			const auto face = chip.geometricNormal(reentry);
			const auto n = (face ? *face : reentry.normal()).unit();
			if (!(n.dot(dir) < 0)) return false;
			const auto mask = medium.hasCurvature() ? chip.curvatureMask(reentry, medium.curvatureScale) : 0;
			const RoughInterface dest{chip, medium, reentry, n, mask};
			const auto frame = dest.facing(dir.inverted());
			if (!frame.valid()) return false;
			const auto event = frame.enter(GgxBrdf::EntryMode::SampleFresnel, grain ? sand.ior : 1);
			if (!(event.weight > 0)) return false;
			weight *= event.weight;
			dir = event.direction;
			if (event.reflected) continue;
			resume = inside(p, n);
			if (stats)
			{
				++stats->returns;
				if (crossed) ++stats->multiGrainReturns;
				stats->longestReturn = std::max(stats->longestReturn, p.distance(hit.position()));
			}
			return true;
		}
		if (collision)
		{
			if (stats) ++stats->scatterings;
			dir = scatter(dir, 0);
		}
		else if (grain && next.beyond)
			grain = next.beyond; // touching minerals share the sand IOR
		else if (grain || next.beyond)
		{
			const auto n = bed.worldNormal(SandPacking::unrotate(next.normal)).unit();
			if (transmit(dir, n, grain ? sand.ior : 1/sand.ior))
				grain = next.beyond;
		}
	}
}

bool RoughInterface::scatterFromSand(const SandContact &contact, const GgxBrdf::BoundarySample &exit,
									v3s &dir, Color &weight) const
{
	if (!medium.subsurfaceSandReturn || !contact.bed || !contact.shader || exit.reflected || !(exit.weight > 0) ||
		!(exit.direction.dot(outward) > 0))
		return false;

	const auto &bed = *contact.bed;
	const auto *shader = contact.shader;
	const auto &projection = contact.projection;
	const auto &base = *shader->ggx();
	std::optional<GgxMaterial> mapped;
	if (shader->roughnessMap)
	{
		mapped.emplace(base);
		mapped->roughness = shader->roughnessMap->sample(projection.u(), projection.v()).r();
	}
	const auto &sand = mapped ? *mapped : base;
	const auto pigment = shader->albedoMap ?
		projection.color() * shader->albedoMap->sample(projection.u(), projection.v()) : projection.color();
	const auto mask = sand.hasCurvature() ? bed.curvatureMask(projection, sand.curvatureScale) : 0;

	// Locally parallel surfaces separated by a vanishingly thin dry air
	// pore. Use the support's material coordinates at the actual contact.
	// The exit already sampled transmission with probability 1-F.
	const auto normal = outward.inverted();
	auto across = exit.direction;
	weight *= exit.weight;
	for (unsigned visit = 0; ; ++visit)
	{
		// This loop lives within one walk step. Keep drawing fresh dimensions
		// and bound the expected work even in a highly reflective pore.
		if (visit >= 4)
		{
			const scalar survival = std::min(.95, std::max({weight.r(), weight.g(), weight.b()}));
			if (MU::getRand() >= survival)
				return false;
			weight = weight / survival;
		}
		const GgxBrdf backing(sand, pigment, normal, across.inverted(), hit.position(), &bed, mask, &normal);
		const auto sample = backing.sample();
		if (!(normal.dot(sample.direction) > 0))
			return false;
		const auto response = backing.evaluate(sample.direction);
		if (!(response.pdf > 0))
			return false;
		weight *= response.projected / response.pdf;
		if (!(weight.r() + weight.g() + weight.b() > 0))
			return false;

		// Light reflected by the outside of the quartz encounters the
		// backing again. Only transmission resumes the interior walk.
		const auto entry = facing(sample.direction.inverted());
		if (!entry.valid())
			return false;
		const auto event = entry.enter(GgxBrdf::EntryMode::SampleFresnel);
		if (!(event.weight > 0))
			return false;
		weight *= event.weight;
		if (!event.reflected)
		{
			dir = event.direction;
			return true;
		}
		across = event.direction;
	}
}
}
