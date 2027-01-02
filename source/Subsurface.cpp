#include "Subsurface.h"
#include "Replay.h"
#include "AccelStructure.h"
#include "SandPacking.h"
#include "SandSampling.h"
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

// n points towards the destination. Either split the two branches with
// Fresnel weights, or sample one with that probability. Index-squared
// factors telescope over the whole air-to-air path.
template<class Split>
bool transmit(v3s &dir, const v3s &n, scalar relativeIor, Split split)
{
	if (relativeIor == 1) return true;
	const scalar ci = std::clamp(dir.dot(n), 0., 1.);
	scalar ct;
	const scalar f = GgxBrdf::dielectricFresnel(ci, relativeIor, ct);
	const auto reflected = (dir - n*(2*ci)).unit();
	const auto coin = MU::getRand();
	if (!(relativeIor < 1 && f > 0 && f < 1 && split(reflected,f)) && coin < f)
	{
		dir = reflected;
		return false;
	}
	dir = (dir*relativeIor + n*(ct - relativeIor*ci)).unit();
	return true;
}

GgxBrdf interfaceFrame(const Visible &object, const GgxMaterial &material, const Collision &hit,
					   const v3s &normal, const v3s &view, const Visible *materialFrame = nullptr)
{
	const auto shader = object.shader();
	std::optional<GgxMaterial> mapped;
	if (shader && shader->roughnessMap)
	{
		mapped.emplace(material);
		mapped->roughness = shader->roughnessMap->sample(hit.u(), hit.v()).r();
	}
	const auto pigment = shader && shader->albedoMap ?
		hit.color() * shader->albedoMap->sample(hit.u(), hit.v()) : hit.color();
	const auto mask = material.hasCurvature() ? object.curvatureMask(hit, material.curvatureScale) : 0;
	return GgxBrdf(mapped ? *mapped : material, pigment, hit.normal(), view, hit.position(),
				   materialFrame ? materialFrame : &object, mask, &normal, GgxBrdf::Lobes::InterfaceOnly);
}

GgxBrdf bedFrame(const SandContact &contact, const v3s &normal, const v3s &view, bool mineral,
				 const TriangleMesh &lattice)
{
	// Geometry and UVs belong to the actual exit facet. Grain and bump
	// coordinates must agree on both sides of a height-field junction.
	if (mineral)
		return interfaceFrame(*contact.bed, *contact.shader->ggx(), contact.projection, normal, view, &lattice);
	// A pore is a continuation through air. No coating, normal map or
	// diffuse response is present at the artificial cut through the packing.
	return GgxBrdf({.5, 0, 1}, contact.projection.color(), normal, view,
				   contact.projection.position(), nullptr, 0, &normal, GgxBrdf::Lobes::InterfaceOnly);
}

struct ChipExit
{
	const RoughInterface &layer;
	const GgxBrdf &boundary;
};

// True only when the next event belongs to a chip interior. A support
// instance also provides the bed geometry for paths starting in open sand.
bool traverseSand(const MeshInstance &chip, const SandContact &contact, v3s p,
				  std::optional<ChipExit> source, RoughWalk *walk, SandStats *stats,
				  v3s &dir, Color &weight, v3s &resume)
{
	const auto &bed = chip.sandLattice(*contact.bed);
	const auto &sand = *contact.shader->ggx();
	const auto spacing = sand.sandGrainSize;
	const auto *band = SpectralPath::current();
	const auto *host = band && sand.sandOptics ? &MineralOptics::spectralSand(band->nm) : sand.sandOptics;
	const auto bedIor = sand.interfaceIor();
	const SandPacking::Packing packing{sand.sandGrainRadius/spacing, sand.sandSeed};
	const auto start = p;
	const bool connected = walk && sand.sandSurfaceTransport;
	const auto *placements = connected ? walk->placements : nullptr;
	bool guideSun = walk && walk->sunSolidAngle > 0;
#ifdef VXR_REPLAY
	if (Replay::control == Replay::Control::Isotropic) guideSun = false;
#endif
	auto gridPoint = [&] { return SandPacking::rotate(bed.materialPosition(p)/spacing); };
	SandPacking::Grain grain;
	if (packing.radius > 0)
		grain = packing.at(gridPoint());
	if (source)
	{
		const auto exit = source->boundary.sampleExit(grain ? bedIor : 1);
		if (!(exit.weight > 0)) return false;
		if (!exit.reflected && !(packing.radius > 0))
			return source->layer.scatterFromSand(contact, exit, dir, weight);
		dir = exit.direction;
		weight *= exit.weight;
		if (exit.reflected) return true;
		if (stats)
		{
			if (grain) ++stats->direct;
			else ++stats->pores;
		}
	}
	else if (!connected || !(packing.radius > 0))
		return false;
	SandPacking::Grain previous;
	bool crossed = false;
	bool stained = false;
	bool solarFlight = false;
	CompensatedSum localPigment;
	auto &pigmentMetres = walk ? walk->pigmentMetres : localPigment;
	// If a reflected ray aimed near the sun can leave the bed through
	// air, integrate it explicitly and continue the transmitted branch.
	// A blocked, long or ambiguous connection falls back to ordinary
	// Fresnel sampling. No contribution is dropped at the search limit.
	auto splitPore = [&](const v3s &reflected, scalar fresnel) {
#ifdef VXR_REPLAY
		if (Replay::reference()) return false;
#endif
		if (!placements || !guideSun ||
			reflected.dot(walk->sun) < Mis::sunCosRadius(25*walk->sunSolidAngle)) return false;
		const auto v = SandPacking::rotate(bed.materialVector(reflected)/spacing);
		const scalar speed = v.length();
		if (!(speed > 0) || !std::isfinite(speed)) return false;
		auto startPoint = p;
		for (unsigned i = 0; i < 4; ++i)
		{
			const auto origin = SandPacking::rotate(bed.materialPosition(startPoint)/spacing);
			const auto step = packing.next(origin,v/speed,{});
			const auto length = step.distance/speed;
			const Ray ray(startPoint,reflected,VisionType::kOpaque);
			Collision hit;
			if (placements->throwRayBounded(ray,hit,length) &&
				startPoint.distance(hit.position()) <= length) return false;
			const auto end = startPoint + reflected*length;
			Collision surface;
			v3s normal;
			const TriangleMesh *exitBed;
			const auto stop = chip.traceSandSegment(contact,startPoint,end,surface,normal,&exitBed);
			if (stop == SandEnd::Surface)
			{
				auto frame = bedFrame({exitBed,contact.shader,surface},normal,reflected,false,bed);
				if (!frame.valid()) return false;
				frame.setExit();
				VXR_RECORD("split",weight,fresnel,1-fresnel,&bed);
				walk->exterior(*exitBed,surface,reflected,weight*fresnel,frame,frame.sampleExit());
				weight *= 1-fresnel;
				return true;
			}
			if (stop == SandEnd::Blocked || step.beyond) return false;
			startPoint = end;
		}
		return false;
	};
	Color pigment;
	for (unsigned leg = 0; ; ++leg)
	{
		// Keep all draws in the enclosing walk step. Roulette also bounds
		// work in lossless grains trapped by total internal reflection.
		if (leg >= 16)
		{
			auto q = SandSampling::survival(leg,weight,solarFlight);
#ifdef VXR_REPLAY
			if (Replay::reference()) q = Replay::survival(leg);
#endif
			VXR_RECORD("roulette",weight,leg,q,&bed);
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
		if (grain && (host || sand.sandScatterDistance > 0))
		{
			// Convert the profile's world metres to lattice units. The
			// legacy scattering length is already in material coordinates.
			const scalar flight = host ? host->flight(weight)*speed :
				-(sand.sandScatterDistance/spacing)*std::log1p(-MU::getRand());
			if (flight < length)
			{
				length = flight;
				collision = true;
			}
		}
		// A bounded BVH query may still report a farther triangle. Compare
		// world distances before clipping again against the true bed surface.
		if (!(length > 0)) return false;
		const Ray flight(p, dir, VisionType::kOpaque);
		Collision reentry;
		const bool found = placements ? placements->throwRayBounded(flight, reentry, length/speed) :
			chip.throwRay(flight, reentry);
		const bool returning = found && p.distance(reentry.position())*speed <= length;
		auto end = returning ? reentry.position() : p + dir*(length/speed);
		Collision surface;
		v3s normal;
		const TriangleMesh *exitBed;
		const auto stop = chip.traceSandSegment(contact, p, end, surface, normal, &exitBed);
		if (stop == SandEnd::Blocked || (stop == SandEnd::Surface && !connected))
			return false;
		if (stop == SandEnd::Surface)
			end = surface.position();
		if (grain)
		{
			if (!previous || *grain != *previous)
			{
				if (previous)
				{
					crossed = true;
					if (stats) ++stats->neighbours;
				}
				if (!host) pigment = grainPigment(chip, contact, *grain);
				if (sand.sandStain)
				{
					auto stain = *sand.sandStain;
					if (const auto &map = contact.shader->sandStainMap)
					{
						const auto centre = bed.transform().transformPoint(SandPacking::unrotate(*grain)*spacing);
						stain.fraction = map->fractionAt(centre, stain.fraction);
					}
					stained = stain.coated(*grain, sand.sandSeed);
				}
				previous = grain;
			}
			const bool clipped = returning || stop == SandEnd::Surface;
			const auto distance = clipped ? p.distance(end) : length/speed;
			if (stained)
			{
				const auto shell = sand.sandStain->shellLength(
					origin-*grain, velocity/speed, distance*speed, packing.radius)/speed;
				// A single wavelength can absorb immediately, including
				// before the next roulette decision. RGB defers to exit.
				const auto d = shell*sand.sandStain->loading;
				if (band) weight *= std::exp(-band->limoniteRate*d);
				else pigmentMetres.add(d);
				if (stats) stats->shellMetres.add(shell);
			}
			if (host)
				host->apply(distance, collision && !clipped, dir, weight);
			else
				weight *= grainTransmission(pigment, (clipped ? p.distance(end)*speed : length)/(2*packing.radius));
			if (!(weight.r() + weight.g() + weight.b() > 0)) return false;
		}
		p = end;
		if (stop == SandEnd::Surface)
		{
			auto frame = bedFrame({exitBed, contact.shader, surface}, normal, dir, bool(grain), bed);
			if (!frame.valid()) return false;
			frame.setExit();
			const auto event = frame.sampleExit();
			VXR_RECORD("surface",weight,leg,frame.matchedExit(),exitBed);
			walk->exterior(*exitBed, surface, dir, weight, frame, event);
			if (!(event.weight > 0)) return false;
			if (!event.reflected)
			{
				if (stats) ++stats->surfaceExits;
				return false;
			}
			if (stats) ++stats->surfaceReflections;
			dir = event.direction;
			weight *= event.weight;
			continue;
		}
		if (returning)
		{
			const auto *dest = placements ? dynamic_cast<const MeshInstance *>(reentry.m_geo) : &chip;
			const bool same = source && dest == &chip;
			const auto *medium = same ? &source->layer.medium : nullptr;
			if (!same)
			{
				// An opaque pebble or a chip belonging to a different bed
				// occludes this path. Never skip it in search of a receiver.
				const auto shader = dest ? dest->shader() : nullptr;
				SandContact other;
				if (!shader || !shader->ggx() || !shader->ggx()->subsurfaceSandReturn ||
					!shader->ggx()->roughBoundary || dest->subsurfaceExposed(p, &other) ||
					!other.bed || &dest->sandLattice(*other.bed) != &bed)
				{
					if (stats) ++stats->blocked;
					return false;
				}
				medium = &*shader->ggx();
			}
			const auto face = dest->geometricNormal(reentry);
			const auto n = (face ? *face : reentry.normal()).unit();
			if (!(n.dot(dir) < 0)) return false;
			const auto frame = interfaceFrame(*dest, *medium, reentry, n, dir.inverted());
			if (!frame.valid()) return false;
			const auto event = frame.enter(GgxBrdf::EntryMode::SampleFresnel, grain ? bedIor : 1);
			if (!(event.weight > 0)) return false;
			weight *= event.weight;
			dir = event.direction;
			if (event.reflected) continue;
			if (!walk && localPigment.value() > 0) // isolated closed-bed probes
				weight *= SandStain::transmission(localPigment.value());
			resume = inside(p, n);
			if (walk) walk->body = {dest, medium, frame.albedo()};
			if (stats)
			{
				if (!source) ++stats->sandToChip;
				else if (!same) ++stats->chipTransfers;
				else ++stats->returns;
				if (crossed) ++stats->multiGrainReturns;
				stats->longestReturn = std::max(stats->longestReturn, p.distance(start));
			}
			return true;
		}
		if (collision)
		{
			solarFlight = false;
			if (stats) ++stats->scatterings;
			if (!host) dir = scatter(dir, 0);
			VXR_RECORD("scatter",weight,leg,0,&bed);
			// host->apply already sampled the isotropic component. Only
			// replace that draw on the cap branch. Weight BOTH outcomes by
			// phase/PDF, including rays later reflected or blocked.
			if (guideSun && (!host || (!host->phase && !host->monochrome)))
			{
				const auto index = walk->sandScatters++;
				const auto local = (origin+velocity*(length/speed)-*grain)/packing.radius;
				const auto world = bed.worldNormal(SandPacking::unrotate(local));
				const auto offset = world.dot(world) > 0 ? world.unit()*local.length() : v3s::zero;
				auto cone = SandSampling::guide(offset,walk->sun,walk->sunSolidAngle,bedIor,index);
#ifdef VXR_REPLAY
				// Change both proposal mass and support. Use the modified
				// distribution in the draw and in its mixture density.
				if (Replay::control == Replay::Control::Narrow && cone.probability > 0)
				{
					const auto narrower = Mis::sunCosRadius(1.5625*walk->sunSolidAngle);
					if (narrower < 1)
					{
						cone.cosRadius = narrower;
						cone.probability *= 2;
					}
				}
#endif
				if (cone.probability > 0)
				{
					PathRng::Scope branch(PathRng::kSandGuide);
					PathRng::setWalk(index);
					if (MU::getRand() < cone.probability)
						dir = Mis::sampleSphericalCap(cone.axis,cone.cosRadius);
					const auto density = cone.relativePdf(dir);
					solarFlight = density > 1;
					weight = weight / density;
					VXR_RECORD("guide",weight,density,cone.probability,&bed);
				}
			}
		}
		else if (grain && next.beyond)
			grain = next.beyond; // touching minerals share the sand IOR
		else if (grain || next.beyond)
		{
			const auto n = bed.worldNormal(SandPacking::unrotate(next.normal)).unit();
			const bool crossedInterface = transmit(dir, n, grain ? bedIor : 1/bedIor,splitPore);
			VXR_RECORD(grain ? "toAir" : "toGrain",weight,leg,crossedInterface,&bed);
			if (crossedInterface)
				grain = next.beyond;
		}
	}
}
}

GgxBrdf sandBoundary(const SandContact &contact, const v3s &normal, const v3s &view,
					 const MeshInstance *support)
{
	const auto &sand = *contact.shader->ggx();
	const SandPacking::Packing packing{sand.sandGrainRadius/sand.sandGrainSize, sand.sandSeed};
	const auto &lattice = support ? support->sandLattice(*contact.bed) : *contact.bed;
	const auto p = lattice.materialPosition(contact.projection.position());
	return bedFrame(contact, normal, view, bool(packing.at(SandPacking::rotate(p/sand.sandGrainSize))), lattice);
}

GgxBrdf RoughInterface::facing(const v3s &view) const
{
	// Re-evaluate mapped roughness at this facet, including after a transfer.
	return interfaceFrame(solid, medium, hit, outward, view);
}

bool RoughInterface::sampleBed(const MeshInstance &chip, const SandContact &contact,
							   const GgxBrdf &boundary, v3s &dir, Color &weight, v3s &resume) const
{
	return traverseSand(chip, contact, hit.position(), ChipExit{*this, boundary}, walk, stats,
						dir, weight, resume);
}

void RoughWalk::exterior(const Visible &solid, const Collision &hit, const v3s &dir, const Color &weight,
						 const GgxBrdf &frame, const GgxBrdf::BoundarySample &event)
{
	// A reflected path can continue in this very same sand leg. Child
	// lighting estimates must not reset its dimension or walk index.
	const auto bounce = PathRng::bounce();
	PathRng::ExitStream stream(exitVisits++);
	PathRng::Scope scope(PathRng::kDirect);
	VXR_RECORD("exit",weight,pigmentMetres.value(),frame.matchedExit(),&solid);
	// Sum optical depth before reducing the spectrum to RGB. Preserve
	// the original weight for paths reflected back into this same walk.
	if (pigmentMetres.value() > 0)
		estimate(solid, hit, dir, weight * SandStain::transmission(pigmentMetres.value()), frame, event);
	else
		estimate(solid, hit, dir, weight, frame, event);
	if (PathRng::bounce() != bounce)
		PathRng::setBounce(bounce);
}

void RoughWalk::follow(v3s p, v3s dir, Color &weight)
{
	transport(body, p, dir, weight,
		[&](const Collision &hit, const v3s &outward, v3s &travel, Color &w, v3s &resume) {
			const auto &solid = *body.solid;
			const auto &material = *body.material;
			const RoughInterface face{solid, material, hit, outward, stats, this};
			return face.interact(dynamic_cast<const MeshInstance *>(&solid), travel, w, resume,
				[&](const auto &frame, const auto &event) { exterior(solid, hit, travel, w, frame, event); });
		});
}

void RoughWalk::fromSurface(const MeshInstance &support, const SandContact &contact, v3s dir, Color &weight)
{
	if (stats) ++stats->surfaceEntries;
	v3s resume;
	if (traverseSand(support, contact, contact.projection.position(), std::nullopt, this, stats, dir, weight, resume))
		follow(resume, dir, weight);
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
