#include "Subsurface.h"
#include "Shader.h"

namespace vxCore::Subsurface
{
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
