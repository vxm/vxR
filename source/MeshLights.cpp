#include "MeshLights.h"
#include "MathUtils.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace vxCore
{
static v3s areaVector(const TriRef &t)
{
	return (t.p2 - t.p1).cross(t.p3 - t.p1);
}

void MeshLights::add(const TriangleMesh &mesh, const Color &radiance, const v3s &opticalDepth,
					 const Color &interior, const v3s &facingStrength, std::optional<ThermalLayer> layer)
{
	for (const scalar s : {facingStrength.x(), facingStrength.y(), facingStrength.z()})
		if (!(s >= 0 && s <= 1))
			throw std::invalid_argument("emissionFacing requires three strengths in [0, 1]");
	if (int(facingStrength != v3s::zero) + int(opticalDepth != v3s::zero) + int(layer.has_value()) > 1)
		throw std::invalid_argument("Use emissionFacing, emissionLayer or emissionOpticalDepth separately");
	for (const scalar t : {opticalDepth.x(), opticalDepth.y(), opticalDepth.z()})
		if (!std::isfinite(t) || t < 0)
			throw std::invalid_argument("emissionOpticalDepth requires finite nonnegative RGB");
	for (const scalar c : {radiance.r(), radiance.g(), radiance.b(), interior.r(), interior.g(), interior.b()})
		if (!std::isfinite(c) || c < 0)
			throw std::invalid_argument("emission must be finite nonnegative linear RGB");
	if (!radiance.r() && !radiance.g() && !radiance.b() && !interior.r() && !interior.g() && !interior.b())
		return;
	Emitter emitter{&mesh, radiance, interior, opticalDepth, facingStrength, std::move(layer), {}};
	emitter.cumulative.reserve(mesh.triangleCount());
	auto area = m_area;
	for (const auto &t : mesh.triangles())
	{
		area.add(areaVector(t).length() * 0.5);
		emitter.cumulative.push_back(area.value());
	}
	if (!std::isfinite(area.value()) || !(area.value() > m_area.value()))
		throw std::invalid_argument("emission requires a mesh with finite positive area");
	m_area = area;
	m_emitters.emplace_back(std::move(emitter));
}

MeshLights::Sample MeshLights::sample(const v3s &origin, unsigned stratum, unsigned count) const
{
	if (empty()) return {};
	const scalar area = m_area.value();
	const scalar u = std::min(((stratum + MU::getRand()) / count) * area, std::nextafter(area, 0.0));
	const auto &light = *std::upper_bound(m_emitters.begin(), m_emitters.end(), u,
		[](scalar x, const Emitter &e) { return x < e.cumulative.back(); });
	const auto &cdf = light.cumulative;
	const auto id = std::size_t(std::upper_bound(cdf.begin(), cdf.end(), u) - cdf.begin());
	const auto &t = light.mesh->triangles()[id];
	const scalar s = std::sqrt(MU::getRand());
	const scalar v = s * MU::getRand();
	const v3s delta = t.p1 * (1 - s) + t.p2 * (s - v) + t.p3 * v - origin;
	// Reject back-facing points without resampling. They still count in area.
	if (!(areaVector(t).dot(delta) < 0)) return {};
	return {light.mesh, id, delta / delta.length()};
}

MeshLights::Endpoint MeshLights::evaluate(const Ray &ray, const Collision &hit) const
{
	for (const auto &light : m_emitters)
	{
		if (hit.m_geo != light.mesh || hit.m_primitiveId >= light.mesh->triangleCount())
			continue;
		const auto n = areaVector(light.mesh->triangles()[hit.m_primitiveId]);
		const v3s delta = hit.position() - ray.origin();
		const scalar d2 = delta.dot(delta);
		const scalar facing = -n.dot(delta);
		if (!(facing > 0)) return {};
		const scalar cosine = facing / (n.length() * std::sqrt(d2));
		const auto &depth = light.opticalDepth;
		const auto le = light.radiance + light.interior * light.mesh->interiorEmission(hit);
		Color radiance(le.r(), le.g(), le.b(), 0);
		const auto &s = light.facingStrength;
		if (light.layer || s != v3s::zero)
		{
			// Emission needs one fixed normal per point, including when the
			// reflective shader falls back to the face normal at the horizon.
			const auto smooth = light.mesh->interpolatedNormal(hit);
			const auto ns = smooth.dot(n) > 0 ? smooth.unit() : n.unit();
			const scalar mu = std::clamp(-ns.dot(ray.direction()), 0.0, 1.0);
			const scalar c = std::clamp(ns.dot(n) / n.length(), 0.0, 1.0);
			if (light.layer)
				return {light.layer->apply(radiance, mu, c), d2 / (cosine * m_area.value())};
			// The projected-area mean of max(ns.wo,0)^2 over the geometric
			// hemisphere is (1 + ns.ng)^2 / 8. Subtracting it keeps the
			// emitted power of every RGB channel fixed on smooth meshes too.
			const scalar factor = 2 * mu * mu - 0.25 * (1 + c) * (1 + c);
			radiance = Color(le.r() * (1 + s.x() * factor), le.g() * (1 + s.y() * factor),
							 le.b() * (1 + s.z() * factor), 0);
		}
		if (depth.x() || depth.y() || depth.z())
		{
			// Beer attenuation through a locally planar, index-matched skin.
			// 'emission' is the outgoing radiance at normal incidence. Use
			// the smooth normal for path length, the real face for the PDF.
			const scalar mu = std::clamp(-hit.normal().unit().dot(ray.direction()), 0.0, 1.0);
			auto transmission = [mu](scalar tau) {
				if (tau == 0) return 1.0;
				return mu > 0 ? std::exp(-tau * ((1 - mu) / mu)) : 0.0;
			};
			radiance = Color(le.r() * transmission(depth.x()), le.g() * transmission(depth.y()),
							 le.b() * transmission(depth.z()), 0);
		}
		return {radiance, d2 / (cosine * m_area.value())};
	}
	return {};
}
}
