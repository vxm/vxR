#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <unistd.h>
#include <limits>
#include <fstream>
#include <future>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "tinyexr.h"

#include "AdaptiveSampling.h"
#include "Camera.h"
#include "Plane.h"
#include "Cylinder.h"
#include "TriangleMesh.h"
#include "MeshInstance.h"
#include "CausticCone.h"
#include "FractureCloud.h"
#include "SphereManifold.h"
#include "CompensatedSum.h"
#include "Denoise.h"
#include "Grid.h"
#include "ImageProperties.h"
#include "LiveView.h"
#include "Mis.h"
#include "PathRng.h"
#include "PathTrace.h"
#include "Subsurface.h"
#include "SpectralPath.h"
#include "PerfStats.h"
#include "Pixel.h"
#include "RenderProcess.h"
#include "Replay.h"
#include "Sampler.h"
#include "StillCheckpoint.h"
#include "TimeUtils.h"

namespace vxCompute
{

RenderProcess::RenderProcess(ImagePropertiesHandle &prop, unsigned int samples)
	: m_properties(prop), m_imageData(prop),
	  m_contactBuffer(prop->numPixels()), m_samples{samples}
{
	setNMaxThreads(6);
}

unsigned int RenderProcess::samples() const { return m_samples; }

void RenderProcess::setSamples(unsigned int samples) { m_samples = samples; }

std::shared_ptr<const ImageProperties> RenderProcess::properties() const
{
	return m_properties;
}

void RenderProcess::setProperties(
	const std::shared_ptr<const ImageProperties> &properties)
{
	m_properties = properties;
}

scalar RenderProcess::giMultiplier() const { return m_giMultiplier; }

void RenderProcess::setGIMultiplier(const scalar &giMultiplier)
{
	m_giMultiplier = giMultiplier;
}

unsigned int RenderProcess::nMaxThreads() const { return m_nThreads; }

void RenderProcess::setNMaxThreads(unsigned int nMaxThreads)
{
	m_nThreads = std::max(1u, std::min(std::thread::hardware_concurrency(),
									   nMaxThreads));
}

void RenderProcess::setSeed(std::uint64_t seed)
{
	m_seeded = true;
	m_seed = seed;
}

unsigned RenderProcess::activeThreads() const
{
	return std::min(m_nThreads, m_properties->numPixels());
}

double RenderProcess::renderSeconds() const
{
	return double(m_renderNs.load()) * 1e-9;
}

unsigned int RenderProcess::visSamples() const { return m_samples; }

void RenderProcess::setVisSamples(unsigned int visSamples)
{
	setSamples(visSamples);
}

unsigned int RenderProcess::rayDepth() const { return m_rayDepth; }

void RenderProcess::setRayDepth(unsigned int rayDepth)
{
	m_rayDepth = rayDepth;
}

Status RenderProcess::setDatabase(std::shared_ptr<SceneParser>)
{
	Status st;

	if (m_scene != nullptr)
	{
		/*st = m_scene->build(scn)*/;
	}

	return st;
}

Status::code RenderProcess::execute()
{
	m_completedPixels = 0;
	m_primarySamples = 0;
	m_highlightPixels = 0;
	m_renderNs = 0;
	m_restoredPixels = 0;
	m_restoredNs = 0;
	const auto camera = m_scene ? m_scene->camera() : nullptr;
	const unsigned count = m_properties ? m_properties->numPixels() : 0;
	if (!camera || !count || !m_samples)
	{
		std::cerr << "A render needs a camera, a nonempty image and at least one sample per pixel\n";
		return Status::code::kError;
	}
	if (!m_detail.valid(m_properties->rx(), m_properties->ry(), m_samples))
	{
		std::cerr << "Detail window must be inside the frame and use more samples than the base budget\n";
		return Status::code::kError;
	}
	m_glassTargets.clear();
	if (m_scene->heatedAir() && !m_mis)
	{
		std::cerr << "vxHeatedAir requires dome MIS for curved light paths\n";
		return Status::code::kError;
	}
	if (m_caustics && m_mis)
		for (const auto &geo : m_scene->geometries())
			if (const auto *sphere = dynamic_cast<const Sphere *>(geo.get()))
				if (const auto sh = sphere->shader(); sh && !sh->ggx() &&
					(sphere->glassAbsorption() || sh->getRefractionCoefficent() > 0))
					m_glassTargets.push_back(sphere);

	const auto start = std::chrono::system_clock::now();
	ScopedPhase executePhase(Phase::kRenderExecute);
	if (m_mis && m_scene->dome())
		m_scene->dome()->prepareSky();

	PathRng::setEnabled(m_pathRng);
	if (PathTrace::enabled())
		PathTrace::beginFrame(m_properties->rx(), m_properties->ry(), std::max(m_samples, m_detail.samples),
							  m_seed, m_pathRng);

	m_filteredRgb.clear();
	m_paths.reset(m_separatePaths ? count : 0, m_denoise);
	m_stochasticGuides.store(false, std::memory_order_relaxed);
	m_contactBuffer.reserve(count);
	if (m_denoise)
	{
		m_albedo.assign(count, Color::zero);
		m_normal.assign(count, v3s(0, 0, 0));
	}

	std::unique_ptr<LiveView> live;
	if (!m_liveViewPath.empty())
	{
		try
		{
			if (!m_seeded || PathTrace::enabled())
				throw std::runtime_error("Live view requires seeded pixels without path tracing diagnostics");
			live = std::make_unique<LiveView>(m_liveViewPath, m_properties->rx(), m_properties->ry());
		}
		catch (const std::exception &error)
		{
			std::cerr << "Live view failed: " << error.what() << '\n';
			return Status::code::kError;
		}
	}

	std::unique_ptr<StillCheckpoint> checkpoint;
	if (!m_checkpointPath.empty())
	{
		try
		{
			if (!m_seeded || PathTrace::enabled())
				throw std::runtime_error("Checkpoints require seeded pixels without path tracing diagnostics");
			checkpoint = std::make_unique<StillCheckpoint>(*this, count, live.get());
			std::cout << "Restored " << m_restoredPixels << " pixels from checkpoint" << std::endl;
		}
		catch (const std::exception &error)
		{
			std::cerr << "Checkpoint failed: " << error.what() << '\n';
			return Status::code::kError;
		}
	}

	// The work index is a contiguous pixel address or an interleaved span
	// ordinal. Both checkpoint layouts are independent of the worker count.
	const unsigned workers = activeThreads();
	const unsigned span = checkpoint ? StillCheckpoint::span : std::clamp(count / workers / 8, 1u, 64u);
	const auto limit = live ? live->size() : count;
	const auto increment = live ? 1u : span;
	// A live-view client may bind this process to its own lifetime. Finish
	// outstanding spans if that client dies, then release the inherited lease.
	// This is strictly a parent check. Never signal a stored process ID.
	const char *owner = live && checkpoint ? std::getenv("VXR_LIVE_PARENT") : nullptr;
	const auto orphaned = [&] { return owner && std::to_string(::getppid()) != owner; };
	std::atomic<bool> abandoned{orphaned()};
	auto report = [&] {
		if (orphaned()) abandoned.store(true, std::memory_order_relaxed);
		std::cout << "\t\tRender progress " << progress() << "%\n" << std::flush;
		if (live) live->publish(m_contactBuffer);
	};
	std::atomic<std::size_t> next{0};
	auto work = [&](unsigned worker) {
		Sampler sampler(m_samples);
		if (checkpoint && worker == 0 && PerfStats::enabled())
			PerfStats::local() = checkpoint->stats();
		auto lastReport = std::chrono::steady_clock::now();
		for (;;)
		{
			const auto index = next.fetch_add(increment, std::memory_order_relaxed);
			if (index >= limit || (checkpoint && (checkpoint->failed() || abandoned.load(std::memory_order_relaxed))))
				break;
			const auto [begin, length] = live ? live->span(index) :
				LiveView::Span{unsigned(index), std::min(span, count - unsigned(index))};
			if (checkpoint && checkpoint->restored(index)) continue;
			StatArray before;
			if (checkpoint && PerfStats::enabled()) before = PerfStats::local();
			const auto [samples, guarded] = renderSpan(begin, length, *camera, sampler, live ? LiveView::stride : 1);
			if (checkpoint) checkpoint->save(index, samples, guarded, before);
			if (live) live->complete(index);
			m_completedPixels.fetch_add(length, std::memory_order_relaxed);
			// A one-worker render runs inline, without the future wait loop.
			if (workers == 1)
			{
				const auto now = std::chrono::steady_clock::now();
				if (now-lastReport >= std::chrono::seconds(1))
				{
					report();
					lastReport = now;
				}
			}
		}
		if (PerfStats::enabled())
			PerfStats::flushThread(worker);
	};

	std::cout << "Using " << workers << (workers == 1 ? " thread" : " threads") << std::endl;
	const auto begin = std::chrono::steady_clock::now();
	try
	{
		if (live && m_restoredPixels) report();
		if (workers == 1)
			work(0);
		else
		{
			// The counters assign work and report progress only. Joining every
			// future publishes the pixel and guide buffers before export.
			std::vector<std::future<void>> tasks;
			tasks.reserve(workers);
			for (unsigned i = 0; i < workers; ++i)
				tasks.emplace_back(std::async(std::launch::async, work, i));

			for (auto &task : tasks)
			{
				while (task.wait_for(std::chrono::seconds(1)) == std::future_status::timeout)
					report();
				task.get();
			}
		}
		if (live) live->publish(m_contactBuffer);
	}
	catch (const std::exception &error)
	{
		std::cerr << "Render failed: " << error.what() << '\n';
		return Status::code::kError;
	}
	if (abandoned.load() || orphaned())
	{
		std::cerr << "Live render owner exited. Keeping completed spans for recovery.\n";
		return Status::code::kError;
	}
	m_renderNs = m_restoredNs + std::chrono::duration_cast<std::chrono::nanoseconds>(
					 std::chrono::steady_clock::now() - begin).count();
	if (PathTrace::enabled() && !PathTrace::writeFrame())
		return Status::code::kError;
	std::cout << "Render Process done, took: " << TimeUtils::decorateTime(start, 2);
	return Status::code::kSuccess;
}

scalar RenderProcess::progress() const
{
	const unsigned count = m_properties ? m_properties->numPixels() : 0;
	return count ? 100.0 * m_completedPixels.load(std::memory_order_relaxed) / count : 0.0;
}

Shader *RenderProcess::getShader(const Collision &col)
{
	Shader *sh;

	if (col.m_shader != nullptr)
	{
		sh = col.m_shader;
	}
	else if (col.m_geo != nullptr && col.m_geo->shader() != nullptr)
	{
		sh = col.m_geo->shader().get();
	}
	else
	{
		sh = m_scene->defaultShader().get();
	}

	return sh;
}

// The legacy centimetre bias can jump over the entire hot surface layer.
// Use the same small offset as GGX for both partners of a dome estimate.
static scalar surfaceBias(const Scene &scene, const v3s &p)
{
	if (!scene.heatedAir()) return smallScalar;
	const auto scale = std::max({std::abs(p.x()), std::abs(p.y()), std::abs(p.z())});
	return std::max(1e-9, 128 * std::numeric_limits<scalar>::epsilon() * scale);
}

Color RenderProcess::computeReflection(const Ray &ray, const Collision &col,
									   unsigned int bounces)
{
	// Same side rule as GI: a back-facing vertex normal still reflects
	// back into the half-space the ray arrived from.
	auto n = col.normal().unit();
	const auto incoming = ray.direction().unit();
	if (n.dot(incoming) > 0.0)
	{
		n = n.inverted();
	}

	auto mirrorRay = MU::reflect(incoming, n);

	auto sh = getShader(col);
	PathRng::Scope branch(PathRng::kReflect);
	mirrorRay += MU::getSolidSphereRand3(sh->getReflectionRadius());

	scalar bias = surfaceBias(*m_scene,col.position());
	if (const auto *cloud = dynamic_cast<const FractureCloud *>(col.m_geo))
		bias = std::max(scalar(1e-4), cloud->radius() * scalar(0.2));
	auto reflexRay = Ray(col.position() + n * bias, mirrorRay, VisionType::kAll);
	reflexRay.setIor(ray.ior());

	Collision refxCollision;

	Color reflection = Color::zero;

	if (bounces)
	{
		bounces--;
	}

	PERF_COUNT(kRayReflection);
	reflection = computeEnergyAndColor(reflexRay, refxCollision, bounces);

	return reflection * sh->getReflectionColorMultiplier();
}

Color RenderProcess::computeGI(const Ray &ray, const Collision &col,
							   unsigned int bounces, bool weightDome)
{
	// Use the normal on the side the incoming ray arrives from, so a mesh
	// with inconsistent winding still gathers light from outside.
	auto n = col.normal().unit();
	if (n.dot(ray.direction()) > 0.0)
	{
		n = n.inverted();
	}

	PathRng::Scope branch(PathRng::kGi);
	v3s dir;
	if (weightDome)
	{
		// Analytic cosine hemisphere so the pdf really is cosθ/π. The MIS
		// weight divides by that pdf.
		scalar cosTheta = 0.0;
		scalar pdf = 0.0;
		dir = Mis::sampleCosineHemisphere(n, cosTheta, pdf);
	}
	else
	{
		// Cosine weighted direction in the hemisphere around n: a point on the
		// unit sphere tangent to the surface, offset by the normal. The cosine
		// term and the 1/pi of a diffuse surface cancel with the pdf, so the
		// sampled radiance is the irradiance estimate as is.
		dir = n + MU::getHollowSphereRand(1.0);
		if (dir.length() < scalar(1e-4))
		{
			dir = n;
		}
		dir.setUnit();
	}

	const auto p = col.position() + n * surfaceBias(*m_scene,col.position());

	const Ray giRay(p, dir, VisionType::kOpaque);

	Collision nextRound = col;

	if (bounces)
	{
		bounces--;
	}

	PERF_COUNT(kRayGI);
	auto sh = getShader(col);
	v3s arrival;
	const Color seen = computeEnergyAndColor(giRay, nextRound, bounces, nullptr, nullptr, true,
											 nullptr, nullptr, &arrival) *
					   sh->getGiColorMultiplier();
	// A miss is the dome. Weight it against the light samples. A geometry hit
	// is indirect light; the light pdf of that direction is not applied.
	if (!nextRound.isValid())
	{
		// Only the endpoint radiance competes with dome light sampling.
		const auto endpoint = weightDome ? weightDomeSample(n, giRay.direction(), arrival, seen) : seen;
		return m_scene->propagate(endpoint, giRay);
	}
	return seen;
}

Color RenderProcess::computeRefraction(const Ray &ray, const Collision &col,
									   unsigned int bounces)
{
	// Nested dielectrics: the ray carries the current medium, and the
	// shader names the index on each side of a closed interface.
	auto sh = getShader(col);
	auto n = col.normal().unit();
	const auto incoming = ray.direction().unit();
	auto cosi = n.dot(incoming);
	const scalar nFrom = ray.ior() > 0 ? ray.ior() : scalar(1);
	scalar nTo = sh->ior() > 0 ? sh->ior() : scalar(1.5);
	if (cosi < 0.0)
	{
		cosi = -cosi;
	}
	else
	{
		n = n.inverted();
		nTo = sh->exteriorIor() > 0 ? sh->exteriorIor() : scalar(1);
	}
	const scalar eta = nFrom / nTo;

	const auto k = scalar(1.0) - eta * eta * (scalar(1.0) - cosi * cosi);
	v3s dir;
	if (k < 0.0)
	{
		dir = (n * incoming.dot(n) * scalar(-2.0)) + incoming;
	}
	else
	{
		dir = incoming * eta + n * (eta * cosi - sqrt(k));
	}

	PathRng::Scope branch(PathRng::kRefract);
	dir += MU::getSolidSphereRand3(sh->getRefractionRadius());
	if (dir.length() < scalar(1e-8))
	{
		dir = incoming;
	}
	dir.setUnit();

	scalar bias = surfaceBias(*m_scene,col.position());
	if (const auto *cloud = dynamic_cast<const FractureCloud *>(col.m_geo))
		bias = std::max(scalar(1e-4), cloud->radius() * scalar(0.2));
	Ray next(col.position() + dir * bias, dir, VisionType::kAll);
	next.setIor(k < 0.0 ? nFrom : nTo);
	Collision hit;

	if (bounces)
	{
		bounces--;
	}

	PERF_COUNT(kRayRefraction);
	return computeEnergyAndColor(next, hit, bounces) *
		   sh->getRefractionColorMultiplier();
}

Color RenderProcess::computeSubsurface(const Ray &ray, const Collision &col,
									   unsigned int bounces)
{
	auto sh = getShader(col);
	PathRng::Scope branch(PathRng::kSss);
	auto n = col.normal().unit();
	if (n.dot(ray.direction()) > 0.0)
	{
		n = n.inverted();
	}

	auto radius = sh->getSscRadius();
	if (radius < scalar(1e-4))
	{
		radius = scalar(1e-3);
	}

	// Start inside the surface and fire in a random direction, so the next
	// hit is some other point on this object rather than the entry point.
	const auto origin = col.position() - n * radius;
	auto dir = MU::getHollowSphereRand(1.0);
	if (dir.length() < scalar(1e-4))
	{
		dir = n.inverted();
	}

	const Ray inside(origin, dir.unit(), m_scene->heatedAir() ? VisionType::kInterior : VisionType::kOpaque);
	Collision hit;

	if (bounces)
	{
		bounces--;
	}

	PERF_COUNT(kRaySss);
	return computeEnergyAndColor(inside, hit, bounces) *
		   sh->getSscColorMultiplier();
}

Color RenderProcess::computeEnergyAndColor(const Ray &launch, Collision &col,
										   unsigned int bounces, v3s *shadingNormal,
										   Color *shadingAlbedo, bool deferMiss,
										   const Visible *medium, CameraPaths *paths, v3s *arrival)
{
	if (m_rayDepth >= bounces)
	{
		PathRng::setBounce(m_rayDepth - bounces);
	}
	std::optional<Ray> curved;
	if (m_scene->heatedAir() && !medium)
	{
		curved.emplace(launch);
		m_scene->traceIncoming(*curved, col);
	}
	else m_scene->throwStraight(launch, col);
	const Ray &ray = curved ? *curved : launch;
	if (arrival) *arrival = ray.direction();

	// A ray that misses every surface takes its light from the dome (light
	// image, with the dome intensity and sample clamp applied). Shading
	// first would use whatever hit data the collision still holds. The
	// camera loop replaces primary misses with the visible environment
	// afterwards; secondary rays keep this light sample.
	if (!col.isValid())
	{
		if (PathTrace::enabled())
			PathTrace::miss();
		if (m_scene->domeComputeLight(ray, col))
		{
			if (deferMiss) return col.color();
			const auto sky = m_scene->propagate(col.color(), ray);
			if (paths) paths->add(LightPath::Transmission, sky);
			return sky;
		}

		return Color::zero;
	}

	if (PathTrace::enabled())
		PathTrace::hit(*m_scene, col);

	// The camera path observer follows the first solid only, until the
	// first gap reflection or the first exit. Subsequent shading belongs
	// entirely to that event. Never trace a second path for a layer.
	const auto segment = (medium || (paths && m_scene->hasVolumes())) ?
		(col.position() - ray.origin()).length() : 0;
	Color absorption;
	if (medium)
	{
		const auto &s = *medium->glassAbsorption();
		absorption = Color(std::exp(-s.x() * segment), std::exp(-s.y() * segment),
						   std::exp(-s.z() * segment), 1);
	}
	Color incoming;
	if (paths)
	{
		incoming = paths->throughput;
		if (medium) paths->throughput *= absorption;
		if (m_scene->hasVolumes())
			paths->throughput *= m_scene->attenuate(Color(1), ray, segment);
	}
	Color energy;
	if (const auto *area = dynamic_cast<const AreaLight *>(col.m_geo))
	{
		energy = area->radiance();
		if (paths) paths->add(medium ? LightPath::Transmission : LightPath::Emission, energy);
	}
	else if (paths && medium && medium != col.m_geo &&
			 !(dynamic_cast<const FractureCloud *>(col.m_geo) && getShader(col)->microfracture()))
	{
		energy = shadeHit(ray, col, bounces, shadingNormal, shadingAlbedo, medium);
		paths->add(LightPath::Transmission, energy);
	}
	else
		energy = shadeHit(ray, col, bounces, shadingNormal, shadingAlbedo, medium, paths);
	const auto &lights = m_scene->meshLights();
	if (!lights.empty())
	{
		const auto emission = lights.evaluate(ray, col).radiance;
		energy += emission;
		if (paths) paths->add(medium ? LightPath::Transmission : LightPath::Emission, emission);
	}
	// Follow the actual broken path, including every leg between laser sites.
	// Exterior reflection never traverses bulk glass.
	if (medium) energy = energy * absorption;
	if (paths && m_scene->hasVolumes())
	{
		Color air;
		const auto result = m_scene->propagate(energy, ray, segment, &air);
		paths->sample[indexOf(medium ? LightPath::Transmission : LightPath::Volume)].add(incoming * air);
		return result;
	}
	return m_scene->propagateHit(energy, ray, col);
}

namespace
{

scalar dielectricFresnel(scalar cosTheta, scalar nFrom, scalar nTo)
{
	cosTheta = std::min(scalar(1), std::max(scalar(0), std::fabs(cosTheta)));
	if (nFrom > nTo)
	{
		const scalar sinCrit = nTo / nFrom;
		const scalar sinTheta = std::sqrt(std::max(scalar(0), scalar(1) - cosTheta * cosTheta));
		if (sinTheta >= sinCrit)
			return 1;
	}
	const scalar eta = nFrom / nTo;
	const scalar sin2T = eta * eta * (scalar(1) - cosTheta * cosTheta);
	if (sin2T >= 1)
		return 1;
	const scalar cosT = std::sqrt(scalar(1) - sin2T);
	const scalar rPar = (nTo * cosTheta - nFrom * cosT) / (nTo * cosTheta + nFrom * cosT);
	const scalar rPerp = (nFrom * cosTheta - nTo * cosT) / (nFrom * cosTheta + nTo * cosT);
	return scalar(0.5) * (rPar * rPar + rPerp * rPerp);
}

} // namespace

Color RenderProcess::shadeDielectric(const Ray &ray, const Collision &col, const Shader &shader,
									 unsigned int bounces, const Visible *wall, const Visible *medium,
									 CameraPaths *paths)
{
	if (!bounces)
		return Color::zero;

	const auto d = ray.direction().unit();
	const bool exiting = d.dot(col.normal()) > 0;
	const auto n = exiting ? col.normal().inverted() : col.normal();
	const scalar cosI = std::clamp(-d.dot(n), scalar(0), scalar(1));
	const scalar from = ray.ior();
	const scalar to = wall && exiting ? shader.exteriorIor() : shader.ior();
	const scalar r = wall ? dielectricFresnel(cosI, from, to)
						  : FractureCloud::gapReflectance(cosI, from, to);
	// The microscopic gap returns to the same glass with parallel transmission.
	// At the outer surface apply Snell and the radiance transport Jacobian.
	auto trace = [&](bool reflect, scalar branchWeight = 1) {
		PathRng::Scope branch(reflect ? PathRng::kReflect : PathRng::kRefract);
		if (reflect)
		{
			PERF_COUNT(kRayReflection);
		}
		else
		{
			PERF_COUNT(kRayRefraction);
		}
		v3s out = d;
		const Visible *nextMedium = medium;
		scalar index = from, weight = 1;
		if (reflect)
			out = d + n * (2 * cosI);
		else if (wall)
		{
			const scalar eta = from / to;
			const scalar cosT = std::sqrt(std::max(scalar(0), 1 - eta * eta * (1 - cosI * cosI)));
			out = (d * eta + n * (eta * cosI - cosT)).unit();
			nextMedium = exiting ? nullptr : wall;
			index = to;
			weight = eta * eta;
		}
		// The legacy normal bias is larger than an entire engraving site.
		const auto *sphere = dynamic_cast<const Sphere *>(wall);
		const scalar bias = 64 * std::numeric_limits<scalar>::epsilon() *
			std::max({scalar(1), col.position().length(), sphere ? sphere->radius() : scalar(0)});
		// A ray inside a faceted stone must see its back-facing exit facets.
		const auto vision = nextMedium && !dynamic_cast<const Sphere *>(nextMedium)
			? VisionType::kInterior : VisionType::kAll;
		Ray next(col.position() + n * (reflect ? bias : -bias), out, vision);
		next.setIor(index);
		Collision hit;
		if (paths)
		{
			// The branch weight is one for roulette and Fresnel for an
			// explicit split. Include the same radiance Jacobian as beauty.
			CameraPaths child{paths->sample, paths->throughput * (weight * branchWeight)};
			const bool gapReflection = !wall && reflect;
			const bool follow = nextMedium && !gapReflection;
			const auto li = computeEnergyAndColor(next, hit, bounces - 1, nullptr, nullptr,
												 false, nextMedium, follow ? &child : nullptr);
			if (!follow)
				child.add(gapReflection ? LightPath::Engraving :
						  reflect ? LightPath::Specular : LightPath::Transmission, li);
			return li * weight;
		}
		return computeEnergyAndColor(next, hit, bounces - 1, nullptr, nullptr, false, nextMedium) * weight;
	};
	if (r <= 0 || r >= 1)
		return trace(r >= 1);
	if (!m_splitGlass || m_rayDepth - bounces >= 3)
		return trace(MU::getBoolRand(r));
	const Color reflected = trace(true, r);
	return reflected * r + trace(false, 1 - r) * (1 - r);
}

Color RenderProcess::shadeHit(const Ray &ray, const Collision &col,
							  unsigned int bounces, v3s *shadingNormal, Color *shadingAlbedo,
							  const Visible *medium, CameraPaths *paths)
{
	auto sh = getShader(col);
	VXR_RECORD("hit",col.color(),col.m_primitiveId,bounces,col.m_geo);
	if (shadingNormal)
		*shadingNormal = col.normal();
	const auto *wall = col.m_geo && col.m_geo->glassAbsorption() ? col.m_geo : nullptr;
	if (wall ||
		(sh->microfracture() && dynamic_cast<const FractureCloud *>(col.m_geo)))
	{
		if (shadingAlbedo)
			*shadingAlbedo = Color::white;
		return shadeDielectric(ray, col, *sh, bounces, wall, medium, paths);
	}
	if (sh->ggx())
	{
		if (PathTrace::enabled())
			PathTrace::lobes(PathTrace::kGgxShader);
		return shadeGgx(ray, col, *sh, bounces, shadingNormal, shadingAlbedo, paths);
	}

	Collision ref = col;
	Collision ref2 = col;
	auto baseColor = col.color();
	if (shadingAlbedo)
		*shadingAlbedo = baseColor;
	RadianceSum retColor;
	auto record = [&](LightPath kind, const Color &value) {
		retColor.add(value);
		if (paths) paths->add(kind, value);
	};
	// A depth-limited specular path cannot turn into diffuse illumination.
	if (!bounces && col.m_geo && col.m_geo->type() == VisibleType::kSemitransparent &&
		sh->getDiffuseCoeficent() == 0 && sh->getRefractionCoefficent() > 0)
		return Color::zero;

	if (!m_mis)
	{
		PathRng::Scope lobes(PathRng::kLobes);
		std::uint16_t flags = 0;
		if (MU::getBoolRand(sh->getDiffuseCoeficent()) || bounces == 0)
		{
			flags |= PathTrace::kDiffuse;
			PathRng::Scope direct(PathRng::kDirect);
			record(LightPath::Diffuse, baseColor * sh->getLumminance(ray, ref));
		}

		if (bounces > 0)
		{
			if (MU::getBoolRand(sh->getReflectionCoefficent()))
			{
				flags |= PathTrace::kReflect;
				record(LightPath::Specular, baseColor * computeReflection(ray, ref, bounces));
			}

			if (MU::getBoolRand(sh->getRefractionCoefficent()))
			{
				flags |= PathTrace::kRefract;
				record(LightPath::Transmission, baseColor * computeRefraction(ray, ref, bounces));
			}

			if (MU::getBoolRand(sh->getSscCoefficent()))
			{
				flags |= PathTrace::kSubsurface;
				record(LightPath::Subsurface, baseColor * computeSubsurface(ray, ref2, bounces));
			}

			if (MU::getBoolRand(sh->getGiCoeficent()))
			{
				flags |= PathTrace::kGi;
				record(LightPath::Diffuse, baseColor * computeGI(ray, ref2, bounces, false));
			}
		}

		if (PathTrace::enabled())
			PathTrace::lobes(flags);

		return retColor.value();
	}

	// Draw every lobe coin before tracing so the sun sample knows whether a
	// BRDF sample shares this vertex. --no-mis keeps the old order, where a
	// reflection can consume random numbers before the GI coin is drawn.
	PathRng::Scope lobes(PathRng::kLobes);
	const bool doDiffuse =
		MU::getBoolRand(sh->getDiffuseCoeficent()) || bounces == 0;
	// Include entry and exit after one indirect bounce. Bounding the depth
	// caps the split at eight descendants even between facing interfaces.
	const bool split = m_splitGlass && bounces > 0 && m_rayDepth - bounces < 3 &&
					   sh->getReflectionCoefficent() > 0 && sh->getRefractionCoefficent() > 0;
	bool doReflect = false;
	bool doRefract = false;
	bool doSss = false;
	bool doGI = false;
	if (bounces > 0)
	{
		doReflect = split || MU::getBoolRand(sh->getReflectionCoefficent());
		doRefract = split || MU::getBoolRand(sh->getRefractionCoefficent());
		doSss = MU::getBoolRand(sh->getSscCoefficent());
		doGI = MU::getBoolRand(sh->getGiCoeficent());
	}
	scalar fresnel = 0;
	const bool hostRoulette = m_splitGlass && !split && bounces > 0 &&
		col.m_geo && col.m_geo->type() == VisibleType::kSemitransparent &&
		sh->getReflectionCoefficent() > 0 && sh->getRefractionCoefficent() > 0;
	if (split || hostRoulette)
	{
		auto n = col.normal().unit();
		const auto incoming = ray.direction().unit();
		scalar cosi = n.dot(incoming);
		const scalar nFrom = ray.ior() > 0 ? ray.ior() : scalar(1);
		scalar nTo = sh->ior() > 0 ? sh->ior() : scalar(1.5);
		if (cosi < 0)
			cosi = -cosi;
		else
			nTo = sh->exteriorIor() > 0 ? sh->exteriorIor() : scalar(1);
		fresnel = dielectricFresnel(cosi, nFrom, nTo);
		if (hostRoulette)
		{
			doReflect = MU::getBoolRand(fresnel);
			doRefract = !doReflect;
		}
	}
	if (PathTrace::enabled())
	{
		std::uint16_t flags = 0;
		if (doDiffuse) flags |= PathTrace::kDiffuse;
		if (doReflect) flags |= PathTrace::kReflect;
		if (doRefract) flags |= PathTrace::kRefract;
		if (doSss) flags |= PathTrace::kSubsurface;
		if (doGI) flags |= PathTrace::kGi;
		if (split) flags |= PathTrace::kSplit;
		PathTrace::lobes(flags);
	}

	if (doDiffuse)
	{
		PathRng::Scope direct(PathRng::kDirect);
		auto lum = sh->getLumminance(ray, ref);
		lum += domeNextEvent(ray, ref, doGI, sh->getGiColorMultiplier());
		record(LightPath::Diffuse, baseColor * lum);
	}

	if (doReflect)
	{
		// Beyond the split limit the host uses Fresnel as the branch
		// probability, so its sampled path carries unit weight.
		const scalar weight = split ? fresnel : 1;
		record(LightPath::Specular, baseColor * computeReflection(ray, ref, bounces) * weight);
	}

	if (doRefract)
	{
		const scalar weight = split ? (scalar(1) - fresnel) : 1;
		record(LightPath::Transmission, baseColor * computeRefraction(ray, ref, bounces) * weight);
	}

	if (doSss)
	{
		record(LightPath::Subsurface, baseColor * computeSubsurface(ray, ref2, bounces));
	}

	if (doGI)
	{
		record(LightPath::Diffuse, baseColor * computeGI(ray, ref2, bounces, doDiffuse));
	}

	return retColor.value();
}

static v3s sampleDome(const Dome &dome, const v3s &normal, bool sun)
{
	if (!sun)
		return dome.sampleSky(normal);
	scalar pdf;
	return Mis::sampleSunDisk(dome.sunDirection(), dome.sunSolidAngle(), pdf);
}

// Project one pixel of the camera gate onto the hit tangent plane, keeping
// the aperture sample fixed. Differentiate UVs locally, before wrapping.
static UvFootprint textureFootprint(const Camera &camera, unsigned width, unsigned height,
									const Ray &ray, const Collision &hit)
{
	const auto n = hit.normal();
	v3s normal = n, gu, gv;
	const auto *instance = dynamic_cast<const MeshInstance *>(hit.m_geo);
	const auto *mesh = instance ? &instance->source() : dynamic_cast<const TriangleMesh *>(hit.m_geo);
	if (mesh)
	{
		if (hit.m_primitiveId >= mesh->triangles().size()) return {};
		const auto &t = mesh->triangles()[hit.m_primitiveId];
		auto a=t.p2-t.p1, b=t.p3-t.p1;
		if (instance)
		{
			const auto placement = instance->transform();
			a = placement.transformVector(a);
			b = placement.transformVector(b);
		}
		normal = a.cross(b);
		const scalar area2 = normal.dot(normal);
		if (!(area2 > 0)) return {};
		const auto da=b.cross(normal)/area2, db=normal.cross(a)/area2;
		gu = da*(t.uv2.x()-t.uv1.x()) + db*(t.uv3.x()-t.uv1.x());
		gv = da*(t.uv2.y()-t.uv1.y()) + db*(t.uv3.y()-t.uv1.y());
	}
	else if (auto *sphere = dynamic_cast<Sphere *>(hit.m_geo))
	{
		const scalar r = sphere->radius();
		const scalar h = std::max(1e-12, std::hypot(n.x(),n.z()));
		gu = v3s(-n.z(),0,n.x())/(2*MU::PI*r*h*h);
		gv = v3s::constY/(MU::PI*r*h);
	}
	else if (auto *cylinder = dynamic_cast<Cylinder *>(hit.m_geo))
	{
		const scalar r = cylinder->radius();
		gu = n.y()==0 ? v3s(-n.z(),0,n.x())/(2*MU::PI*r) : v3s::constX/(2*r);
		gv = n.y()==0 ? v3s::constY/cylinder->height() : v3s::constZ/(2*r);
	}
	else if (auto *grid = dynamic_cast<Grid *>(hit.m_geo))
	{
		const scalar x=std::abs(n.x()), y=std::abs(n.y()), z=std::abs(n.z());
		gu = (x>=y && x>=z ? v3s::constZ : v3s::constX)/grid->voxelWidth();
		gv = (y>x && y>=z ? v3s::constZ : v3s::constY)/grid->voxelWidth();
	}
	else if (hit.m_plane)
	{
		hit.m_plane->uvAxes(n, gu, gv);
	}
	else return {};

	const auto d = ray.direction();
	const scalar cosine = normal.dot(d);
	if (cosine == 0) return {};
	const auto transform = camera.transform();
	const scalar k = std::sqrt(.5);
	const auto forward = transform.transformVector({k,0,k}).unit();
	const scalar scale = (hit.position()-ray.origin()).dot(forward)/camera.projectionScale();
	auto step = [&](const v3s &axis, scalar aperture, unsigned resolution) {
		const auto delta = transform.transformVector(axis)*(scale*2*std::tan(aperture*.5)/resolution);
		const auto p = delta-d*(normal.dot(delta)/cosine);
		return v2s(gu.dot(p),gv.dot(p));
	};
	return {step({k,0,-k},camera.verticalAperture(),width),
			step(v3s::constY,camera.horizontalAperture(),height)};
}

Color RenderProcess::shadeGgx(const Ray &ray, const Collision &col,
							  const Shader &shader, unsigned int bounces,
							  v3s *shadingNormal, Color *shadingAlbedo, CameraPaths *paths)
{
	const auto &base = *shader.ggx();
	UvFootprint footprint;
	if (shader.textureTaps && bounces == m_rayDepth)
		footprint = textureFootprint(*m_scene->camera(), m_properties->rx(), m_properties->ry(), ray, col);
	std::optional<GgxMaterial> mapped;
	if (shader.roughnessMap)
	{
		mapped.emplace(base);
		mapped->roughness = shader.roughnessMap->sample(col.u(), col.v(), footprint).r();
	}
	const auto &material = mapped ? *mapped : base;
	const Color pigment = shader.albedoMap ?
		col.color() * shader.albedoMap->sample(col.u(), col.v(), footprint) : col.color();
	// All light proposals and first-hit guides share the same material sample.
	const scalar curvature = material.hasCurvature() && col.m_geo
		? col.m_geo->curvatureMask(col, material.curvatureScale) : 0;
	const auto face = col.m_geo ? col.m_geo->geometricNormal(col) : std::nullopt;
	const auto *bed = material.sandSurfaceTransport ? dynamic_cast<const TriangleMesh *>(col.m_geo) : nullptr;
	const auto *support = bed ? m_scene->sandSupport(bed) : nullptr;
	auto normal = face ? *face : col.normal();
	// Match traceSandSegment's upper surface even on reversed mesh windings.
	if (support && normal.y() < 0)
		normal.invert();
	// Use the resolved grain boundary only where the upper envelope meets
	// air. It replaces the opaque diffuse response of the sand.
	if (support && (normal.y() <= 0 || normal.dot(ray.direction()) >= 0 ||
		!support->subsurfaceExposed(Subsurface::inside(col.position(), v3s::constMinusY))))
		support = nullptr;
	const auto brdf = support ?
		Subsurface::sandBoundary({bed, &shader, col}, normal, ray.direction().inverted(), support) :
		GgxBrdf(material, pigment, col.normal(), ray.direction().inverted(),
				col.position(), col.m_geo, curvature, face ? &*face : nullptr);
	if (shadingAlbedo)
		*shadingAlbedo = support && material.sandOptics ? material.sandOptics->guide() : brdf.albedo();
	if (!brdf.valid())
		return Color::zero;
	if (shadingNormal && (material.hasBump() || material.hasSand() || face))
		*shadingNormal = brdf.normal();

	const auto surface = support && brdf.indexMatched() ? Color::zero :
		integrateGgx(ray, col, shader, bounces, brdf, nullptr, paths);
	if (!support && (!material.hasSubsurface() || !col.m_geo))
		return surface;

	const bool guide = !support && material.subsurfaceGuides && shadingAlbedo;
	if (guide)
		*shadingAlbedo = Subsurface::guide(material, brdf.albedo(), col.m_geo->materialPosition(col.position()));

	PathRng::Scope walk(PathRng::kWalk);
	if (material.roughBoundary || support)
	{
		// A noisy exit estimate complements the smooth local proxy. The
		// normal remains the first visible normal to preserve silhouettes.
		if (guide)
		{
			if (!m_stochasticGuides.load(std::memory_order_relaxed))
				m_stochasticGuides.store(true, std::memory_order_relaxed);
			*shadingAlbedo *= 0.75;
		}
		const auto entry = brdf.enter();
		if (!(entry.weight > 0))
			return surface;
		Color throughput(entry.weight);
		RadianceSum sum;
		sum.add(surface);
		auto estimate = [&](const Visible &object, const Collision &hit, const v3s &dir,
							const Color &weight, const GgxBrdf &boundary, const GgxBrdf::BoundarySample &event) {
			const bool escapes = !event.reflected && event.weight > 0;
			const auto transmitted = escapes ? event.direction : v3s::zero;
			const Ray incident(hit.position(), dir.inverted(), VisionType::kOpaque);
			// The exit estimator already includes the transmitted event's
			// masking ratio. Only the pre-event throughput belongs here.
			const auto *exitShader = &object == col.m_geo ? &shader : object.shader().get();
			const auto bodyLight = weight * integrateGgx(incident, hit, *exitShader, bounces,
														 boundary, &transmitted);
			VXR_RECORD("body",bodyLight,event.weight,boundary.matchedExit(),&object);
			sum.add(bodyLight);
			if (paths) paths->add(LightPath::Subsurface, bodyLight);
			if (guide && escapes)
			{
				const auto body = weight * event.weight;
				*shadingAlbedo += Color(std::min(1.0, body.r()), std::min(1.0, body.g()),
									   std::min(1.0, body.b()), 0) * 0.25;
			}
		};
		Subsurface::RoughWalk path{{col.m_geo, &material, brdf.albedo()}, m_scene->sandAccel(), std::ref(estimate)};
		if (const auto dome = m_scene->dome(); dome && dome->hasSun() && m_mis)
		{
			path.sun = dome->sunDirection();
			path.sunSolidAngle = dome->sunSolidAngle();
		}
		if (support)
			path.fromSurface(*support, {bed, &shader, col}, entry.direction, throughput);
		else
			path.follow(Subsurface::inside(col.position(), brdf.surfaceNormal()), entry.direction, throughput);
		return sum.value();
	}

	// Diffuse internal reflection. Etendue conservation relates the internal
	// escape probability to cosine-averaged external transmission / eta^2.
	const scalar eta = material.ior;
	const scalar f = (eta - 1) / (eta + 1);
	const scalar escape = eta == 1 ? 1 : (1 - f * f) * (20.0 / 21) / (eta * eta);
	Collision exit;
	Color weight;
	if (!Subsurface::walk(*col.m_geo, col.position(), brdf.surfaceNormal(),
						  material, brdf.albedo(), escape, exit, weight))
		return surface;
	const auto diffuse = GgxBrdf::diffuseExit(exit.normal(), eta);
	const Ray incident(exit.position(), exit.normal().inverted(), VisionType::kOpaque);
	const auto bodyLight = weight * brdf.transmission() * integrateGgx(incident, exit, shader, bounces, diffuse);
	if (paths) paths->add(LightPath::Subsurface, bodyLight);
	return surface + bodyLight;
}

Color RenderProcess::integrateGgx(const Ray &ray, const Collision &col, const Shader &shader,
								 unsigned int bounces, const GgxBrdf &brdf, const v3s *transmitted,
								 CameraPaths *paths)
{
	const auto &lights = m_scene->meshLights();
	if (brdf.matchedExit() && transmitted)
	{
		if (!(transmitted->length() > 0)) return Color::zero;
		// A pore exit bypasses the general GGX proposal loop, but still
		// launches a transport ray into the scene.
		PERF_COUNT(kRayRefraction);
		Ray next(brdf.rayOrigin(col.position()), *transmitted, VisionType::kOpaque);
		Collision hit;
		if (m_scene->traceIncoming(next, hit))
		{
			if (m_rayDepth >= bounces)
				PathRng::setBounce(m_rayDepth - bounces + 1);
			if (PathTrace::enabled())
				PathTrace::hit(*m_scene, hit);
			// Delta transmission has no competing area-light proposal.
			Color energy;
			if (const auto *area = dynamic_cast<const AreaLight *>(hit.m_geo))
				energy = area->radiance();
			else
				energy = bounces ? shadeHit(next, hit, bounces - 1) : Color::zero;
			if (m_rayDepth >= bounces)
				PathRng::setBounce(m_rayDepth - bounces);
			if (!lights.empty())
				energy += lights.evaluate(next, hit).radiance;
			return m_scene->propagateHit(energy, next, hit);
		}
		const auto sky = m_scene->dome();
		if (!sky)
			return Color::zero;
		const auto endpoint = m_scene->heatedAir() ? next.direction() : *transmitted;
		const bool sun = m_scene->heatedAir() ? sky->onSun(endpoint) : sky->sunPdf(*transmitted, brdf.normal()) > 0;
		const auto le = sun ? sky->sunDiskRadiance() : sky->lightRadiance(endpoint);
		VXR_RECORD(sun ? "poreSun" : "poreSky",le,endpoint.dot(sky->sunDirection()));
#ifdef VXR_REPLAY
		if (Replay::separatePoreSun && sky->hasSun() &&
			endpoint.dot(sky->sunDirection()) >= Mis::sunCosRadius(25*sky->sunSolidAngle()))
			return Color::zero;
#endif
		return m_scene->propagate(le, next);
	}
	RadianceSum result;
	result.add(shader.getLightLoop(ray, col, &brdf, paths));
	const auto dome = m_scene->dome();
	if (!dome && lights.empty() && !bounces)
		return result.value();

	const auto &n = brdf.normal();
	const auto origin = brdf.rayOrigin(col.position());
	// Reserve three continuations for receiver -> entry -> exit -> environment.
	CausticCone cone;
	const Sphere *target = nullptr;
	if (!transmitted && bounces >= 3)
		for (const auto *sphere : m_glassTargets)
			if (cone.consider(sphere->transform().origin() - origin, sphere->radius(), n))
				target = sphere;

	SphereManifold manifold;
	const bool solveSun = m_manifold && target && dome && dome->hasSun() &&
		target->shader()->getRefractionRadius() == 0 &&
		manifold.prepare(cone.axis, (target->transform().origin() - origin).length() / target->radius(),
						 dome->sunDirection(), dome->sunSolidAngle());

	// At the depth limit still sample direct environment light.
	enum class Path { shadow, sun, diffuse, specular, caustic };
	auto trace = [&](const v3s &dir, Path path = Path::shadow) -> Color {
		ProjectedLobes lobes;
		const auto e = brdf.evaluate(dir, paths ? &lobes : nullptr);
		auto project = [&](const Color &li, scalar density) {
			VXR_RECORD("incoming",li,density,e.pdf,col.m_geo);
			VXR_RECORD("factor",e.projected/density,int(path),bool(transmitted),col.m_geo);
			if (paths) paths->surface(lobes, li / density);
			return li * e.projected / density;
		};
		if (!(e.pdf > 0))
			return Color::zero;

		const bool continuation = bounces > 0 && path != Path::shadow && path != Path::sun;
		if (!continuation)
			PERF_COUNT(kRayShadow);
		else if (path == Path::specular)
			PERF_COUNT(kRayReflection);
		else
			PERF_COUNT(kRayGI);

		// Explicit lights have their own samples in getLightLoop.
		Ray next(origin, dir, VisionType::kOpaque);
		Collision hit;
		if (m_scene->traceIncoming(next, hit))
		{
			if (path == Path::shadow || path == Path::sun)
			{
				if (PathTrace::enabled())
					PathTrace::visibility(path == Path::sun ? PathTrace::kSun : PathTrace::kSky, true);
				return Color::zero;
			}
			if (const auto *area = dynamic_cast<const AreaLight *>(hit.m_geo))
			{
				const scalar pdfL = area->pdfSa(origin, hit.position());
				const scalar weight = m_mis && pdfL > 0 ? e.pdf / (e.pdf + pdfL) : 0;
				return project(m_scene->propagateHit(area->radiance() * weight, next, hit), e.pdf);
			}
			if (PathTrace::enabled())
			{
				if (m_rayDepth >= bounces)
					PathRng::setBounce(m_rayDepth - bounces + 1);
				PathTrace::hit(*m_scene, hit);
				if (m_rayDepth >= bounces)
					PathRng::setBounce(m_rayDepth - bounces);
			}
			// The cone estimator integrates only paths whose first hit is the
			// chosen glass. Blockers retain their full BRDF weight.
			const bool onGlass = target && hit.m_geo == target;
			if (path == Path::caustic && !onGlass)
				return Color::zero;
			const scalar density = e.pdf + (onGlass ? cone.pdf(dir) + manifold.pdf(dir) : 0);
			Color energy = Color::zero;
			if (continuation)
			{
				if (m_rayDepth >= bounces)
					PathRng::setBounce(m_rayDepth - bounces + 1);
				energy = shadeHit(next, hit, bounces - 1);
				if (m_rayDepth >= bounces)
					PathRng::setBounce(m_rayDepth - bounces);
			}
			if (!lights.empty())
			{
				// Only emitted light competes with an area sample. Reflected
				// radiance and in-scattering keep the full continuation weight.
				const auto le = lights.evaluate(next, hit);
				energy += le.radiance * (m_mis ? density / (density + m_meshLightSamples * le.pdf) : 1);
			}
			return project(m_scene->propagateHit(energy, next, hit), density);
		}
		if ((path == Path::shadow || path == Path::sun) && PathTrace::enabled())
			PathTrace::visibility(path == Path::sun ? PathTrace::kSun : PathTrace::kSky, false);
		if (continuation && PathTrace::enabled())
			PathTrace::miss();
		if (!dome || path == Path::caustic)
			return Color::zero;

		// All proposals see the same radiance and the same mixture density.
		// Balance weight / proposal pdf simplifies to 1 / sum(active pdfs).
		PERF_COUNT(kDomeLookup);
		const scalar sunPdf = dome->sunPdf(dir, n);
		const scalar lightPdf = m_mis ? sunPdf + dome->skyPdf(dir, n) : 0;
		// Integrate reduced radiance in local solid angle. All proposals
		// sample the launch direction. Only Le follows the bend to infinity.
		const auto endpoint = m_scene->heatedAir() ? next.direction() : dir;
		const bool sun = m_scene->heatedAir() ? dome->onSun(endpoint) : sunPdf > 0;
		const Color le = sun ? dome->sunDiskRadiance() : dome->lightRadiance(endpoint);
		VXR_RECORD(sun ? "sun" : "sky",le,sunPdf,lightPdf,col.m_geo);
		return project(m_scene->propagate(le, next), e.pdf + lightPdf);
	};

	// One point per equal-area stratum. The mixture has N times the
	// uniform area PDF, including when the BSDF hits the emitter first.
	const unsigned count = m_mis && !lights.empty() ? m_meshLightSamples : 0;
	for (unsigned i = 0; i < count; ++i)
	{
		PathRng::Scope meshBranch(PathRng::kMeshLight);
		PathRng::setWalk(i);
		const auto point = lights.sample(origin, i, count);
		if (point.mesh)
		{
			const Ray shadow(origin, point.direction, VisionType::kOpaque);
			ProjectedLobes lobes;
			const auto e = brdf.evaluate(shadow.direction(), paths ? &lobes : nullptr);
			if (e.pdf > 0)
			{
				PERF_COUNT(kRayShadow);
				Collision hit;
				// A nearer triangle of the same mesh can hide the sample.
				const bool lit = m_scene->throwRay(shadow, hit) && hit.m_geo == point.mesh &&
					hit.m_primitiveId == point.triangle;
				if (PathTrace::enabled())
					PathTrace::visibility(PathTrace::kMesh, !lit);
				if (lit)
				{
					const auto le = lights.evaluate(shadow, hit);
					const auto distance = (hit.position() - origin).length();
					const auto li = m_scene->attenuate(le.radiance, shadow, distance);
					const scalar density = count * le.pdf + e.pdf;
					if (paths) paths->surface(lobes, li / density);
					result.add(li * e.projected / density);
				}
			}
		}
	}
	if (m_mis && dome)
	{
		if (dome->hasSun() && n.dot(dome->sunDirection()) > 0)
		{
			PathRng::Scope sunBranch(PathRng::kSun);
			result.add(trace(sampleDome(*dome, n, true), Path::sun));
		}
		{
			PathRng::Scope skyBranch(PathRng::kSky);
			result.add(trace(sampleDome(*dome, n, false)));
		}
	}
	if (target)
	{
		PathRng::Scope causticBranch(PathRng::kCaustic);
		const scalar u = MU::getRand();
		result.add(trace(cone.sample(u, MU::getRand()), Path::caustic));
	}
	if (solveSun)
	{
		PathRng::Scope manifoldBranch(PathRng::kManifold);
		const auto light = sampleDome(*dome, n, true);
		v3s dir;
		if (manifold.solve(light, MU::getRand(), dir))
			result.add(trace(dir, Path::caustic));
	}
	PathRng::Scope ggxBranch(PathRng::kGgx);
	const auto sample = transmitted ? GgxBrdf::Sample{*transmitted, true} : brdf.sample();
	if (PathTrace::enabled())
		PathTrace::ggx(sample.specular);
	result.add(trace(sample.direction, sample.specular ? Path::specular : Path::diffuse));
	return result.value();
}

Color RenderProcess::domeNextEvent(const Ray &ray, const Collision &col,
								   bool brdfPartner, const Color &skyTint) const
{
	const auto dome = m_scene->dome();
	if (!dome)
	{
		return Color::zero;
	}

	auto n = col.normal().unit();
	if (n.dot(ray.direction()) > 0.0)
	{
		n = n.inverted();
	}
	const auto origin = col.position() + n * surfaceBias(*m_scene,col.position());

	Color sum = Color::zero;
	if (dome->hasSun() && n.dot(dome->sunDirection()) > scalar(0.0))
	{
		sum += connectDome(origin, n, true, brdfPartner, skyTint);
	}
	// Without GI the legacy Lambert estimator integrates only the sun.
	// A uniform proposal covers the displaced disk outside the local cone.
	if (brdfPartner || (m_scene->heatedAir() && dome->hasSun()))
	{
		sum += connectDome(origin, n, false, brdfPartner, skyTint);
	}
	return sum;
}

Color RenderProcess::connectDome(const v3s &origin, const v3s &normal,
								 bool sunStrategy, bool brdfPartner,
								 const Color &skyTint) const
{
	const auto dome = m_scene->dome();
	if (!dome)
	{
		return Color::zero;
	}

	PathRng::Scope branch(sunStrategy ? PathRng::kSun : PathRng::kSky);
	const bool uniform = m_scene->heatedAir() && !brdfPartner;
	scalar unused;
	const v3s dir = uniform && !sunStrategy ? Mis::sampleUniformHemisphere(normal, unused)
										   : sampleDome(*dome, normal, sunStrategy);
	const scalar cosTheta = normal.dot(dir);
	if (!(cosTheta > scalar(0.0)))
	{
		return Color::zero;
	}

	Ray shadow(origin, dir, VisionType::kOpaque);
	Collision blocked;
	PERF_COUNT(kRayShadow);
	const bool occluded = m_scene->traceIncoming(shadow, blocked) == 1;
	if (PathTrace::enabled())
		PathTrace::visibility(sunStrategy ? PathTrace::kSun : PathTrace::kSky, occluded);
	if (occluded)
	{
		return Color::zero;
	}

	const scalar pdfSun = dome->sunPdf(dir, normal);
	const scalar pdfEnv = brdfPartner ? dome->skyPdf(dir, normal) :
		uniform ? Mis::uniformHemispherePdf(cosTheta) : scalar(0.0);
	const scalar pdfBrdf =
		brdfPartner ? Mis::cosineHemispherePdf(cosTheta) : scalar(0.0);
	const scalar pdfUsed = sunStrategy ? pdfSun : pdfEnv;
	if (!(pdfUsed > scalar(0.0)))
	{
		return Color::zero;
	}

	// w = pdf_this / (pdf_brdf + pdf_sun + pdf_env). A strategy that was not
	// drawn passes a 0 pdf.
	const scalar w =
		sunStrategy ? Mis::balance(pdfSun, pdfEnv, pdfBrdf)
					: Mis::balance(pdfEnv, pdfSun, pdfBrdf);
	// Inside the cone both strategies use the disk radiance (irradiance / Ω),
	// not the per-pixel lightClamp value. Those two Le's are not the same
	// integral: the clamp caps each pixel, while sunIrradiance caps the sum.
	// A sky hit takes the same GI tint whichever strategy found it. The
	// direct sun keeps its own color, also on a cosine hit in weightDomeSample.
	const auto endpoint = m_scene->heatedAir() ? shadow.direction() : dir;
	const bool sun = m_scene->heatedAir() ? dome->onSun(endpoint) : pdfSun > 0;
	if (!sun && uniform) return Color::zero;
	const Color le = sun ? dome->sunDiskRadiance() : dome->lightRadiance(endpoint) * skyTint;
	// Lambert f = kd/π. kd is the surface color, applied by the caller.
	// Le * f * cos / pdf * w = kd * Le * (cos/π) / pdf * w.
	const scalar scale = (cosTheta / MU::PI) * w / pdfUsed;
	return m_scene->attenuate(le * scale, shadow);
}

Color RenderProcess::weightDomeSample(const v3s &normal, const v3s &dir,
									  const v3s &arrival, const Color &le) const
{
	const auto dome = m_scene->dome();
	if (!dome)
	{
		return le;
	}

	const scalar cosTheta = std::max(scalar(0.0), normal.dot(dir));
	const scalar pdfBrdf = Mis::cosineHemispherePdf(cosTheta);
	const scalar pdfSun = dome->sunPdf(dir, normal);
	const scalar pdfEnv = dome->skyPdf(dir, normal);
	const scalar w = Mis::balance(pdfBrdf, pdfSun, pdfEnv);
	// Same Le as the light strategy. A sun hit at full pixel radiance would
	// add the disk again on top of the shadow ray.
	const bool sun = m_scene->heatedAir() ? dome->onSun(arrival) : pdfSun > 0;
	const Color radiance = sun ? dome->sunDiskRadiance() : le;
	return radiance * w;
}

std::pair<std::uint64_t, unsigned> RenderProcess::renderSpan(unsigned begin, unsigned length, const Camera &camera,
							   Sampler &sampler, unsigned stride)
{
	const unsigned width = m_properties->rx();
	const unsigned height = m_properties->ry();
	const unsigned basePilot = m_adaptiveTolerance > 0 &&
		m_samples > AdaptivePilot::trials + AdaptivePilot::minimum ? AdaptivePilot::trials : 0;
	std::uint64_t spanSamples = 0;
	unsigned guarded = 0;
	for (unsigned i = 0; i < length; ++i)
	{
		const unsigned id = begin + i * stride;
		RadianceSum radiance;
		std::optional<PathPixel> parts;
		if (m_separatePaths) parts.emplace();
		CompensatedSum alpha;
		Color albedoSum(Color::zero);
		v3s normalSum(0, 0, 0);
		const v2s hitCoordinates((id / width) / scalar(height), (id % width) / scalar(width));

		if (m_seeded && !m_stableSamples && !m_pathRng)
		{
			MU::seedRand(m_seed, id);
		}

		const bool detail = m_detail.samples && m_detail.contains(id % width, id / width);
		const unsigned kept = detail ? m_detail.samples : m_samples;
		const unsigned pilotCount = detail ? 0 : basePilot;
		if (detail) sampler.setSamples(kept);
		AdaptivePilot pilot;
		unsigned budget = kept;
		unsigned stratumShift = 0;
		scalar weight = 1;
		for (auto s = 0u; s < budget; s++)
		{
#ifdef VXR_REPLAY
			Replay::sample = s;
#endif
			// Keep variable path lengths from shifting subsequent lens,
			// sky and BSDF draws. Reuse the same streams across poses.
			if (m_pathRng || PathTrace::enabled())
			{
				PathRng::beginSample(m_seed, id, s);
				PathTrace::beginSample(id, s);
			}
			if (m_stableSamples && !m_pathRng)
				MU::seedRand(m_seed, (std::uint64_t(s) << 32) | id);
			// Wavelength belongs to the entire camera tree, including all
			// recursive branches and the lens. Stratify the pilot and the
			// conditional fresh budget independently. Randomly rotating the
			// strata avoids locking wavelength to film or pupil coordinates.
			std::optional<SpectralPath::Scope> spectrum;
			if (camera.spectralTransport())
			{
				PathRng::Scope branch(PathRng::kWavelength);
				const auto j = s < pilotCount ? s : s-pilotCount;
				const auto count = s < pilotCount ? pilotCount : budget-pilotCount;
				if (j == 0) stratumShift = unsigned(MU::getRand(count));
				const auto stratum = (std::uint64_t(j) + stratumShift) % count;
				const scalar u = (stratum + MU::getRand()) / count;
				spectrum.emplace(SpectralPath::draw(std::min(u, std::nextafter(1., 0.))));
			}
			scalar lensWeight = 1;
			const auto ray = [&] {
				PathRng::Scope cameraBranch(PathRng::kCamera);
				return camera.ray(hitCoordinates, sampler, &lensWeight);
			}();
			// What this pixel sees: the traced color, or the visible dome
			// when the ray misses. The dome sample stays unclamped.
			std::optional<PathSums> sample;
			if (parts) sample.emplace();
			auto seen = [&](const Ray &in, bool guides, scalar factor = 1) {
				std::optional<CameraPaths> active;
				if (sample) active.emplace(CameraPaths{*sample, Color(factor*lensWeight)});
				auto *paths = active ? &*active : nullptr;
				Collision seenCol;
				v3s n, arrival;
				Color raw;
				const Color energy = computeEnergyAndColor(in, seenCol, m_rayDepth,
														   guides ? &n : nullptr,
														   guides ? &raw : nullptr, true, nullptr, paths, &arrival);
				if (!seenCol.isValid())
				{
					const bool sky = m_scene->heatedAir() ?
						m_scene->domeThrowRay(Ray(in.origin(),arrival,in.m_vision),seenCol) :
						m_scene->domeThrowRay(in, seenCol);
					const Color background = sky ? seenCol.color() : Color::zero;
					if (!paths) return m_scene->propagate(background, in);
					paths->add(LightPath::Emission, m_scene->attenuate(background, in));
					Color air;
					const auto result = m_scene->propagate(background, in,
						std::numeric_limits<scalar>::infinity(), &air);
					paths->add(LightPath::Volume, air);
					return result;
				}
				// A direct view of glass or a narrow glossy lobe can look
				// quiet until a rare path connects to the sun. Guard even
				// a partial camera footprint at a silhouette.
				if (s < pilotCount)
				{
					const auto *shader = getShader(seenCol);
					const auto &ggx = shader->ggx();
					if (ggx ? (shader->roughnessMap || ggx->hasSand() || ggx->roughness <= 0.25) :
						(shader->getRefractionCoefficent() > 0 ||
						 (shader->getReflectionCoefficent() > 0 && shader->getReflectionRadius() <= 0.05)))
						pilot.markSpecularRisk();
				}
				if (guides)
				{
					albedoSum += Color(std::max(raw.r(), scalar(0.0)),
									   std::max(raw.g(), scalar(0.0)),
									   std::max(raw.b(), scalar(0.0)), scalar(1.0)) * weight;
					if (n.length() > scalar(1e-8))
					{
						n = n.unit();
						if (n.dot(arrival) > 0.0)
							n = n.inverted();
						normalSum = normalSum + n * weight;
					}
				}
				return energy;
			};

			PERF_COUNT(kRayPrimary);
			Color localColor = Color::zero;
			if (lensWeight > 0)
				localColor = seen(ray, m_denoise);
			else
				PERF_COUNT(kLensBlocked);
			// Lens scatter. A second ray leaves the same point on the lens
			// in a nearby direction. Its radiance is the real scene energy,
			// so a sun disk blooms and a dim wall does not.
			if (lensWeight > 0 && camera.glow() > scalar(0.0))
			{
				PERF_COUNT(kRayGlow);
				PathRng::Scope glowBranch(PathRng::kGlow);
				localColor += seen(camera.glowRay(ray), false, camera.glow()) * camera.glow();
			}

			if (m_pathRng || PathTrace::enabled())
			{
				PathTrace::endSample();
				PathRng::endSample();
			}

			if (lensWeight != 1)
				localColor.set(localColor.r()*lensWeight, localColor.g()*lensWeight,
							   localColor.b()*lensWeight, localColor.alpha());
			if (const auto *band = SpectralPath::current()) localColor = band->project(localColor);
			VXR_RECORD("sample",localColor,lensWeight);
			radiance.add(localColor * weight);
			if (parts) parts->add(*sample, weight);
			alpha.add(localColor.alpha() * weight);
			if (s < pilotCount)
			{
				pilot.add(localColor);
				if (s + 1 == pilotCount)
				{
					budget = pilot.budget(m_samples, m_adaptiveTolerance);
					guarded += pilot.highlightRisk();
					weight = AdaptivePilot::freshWeight(m_samples, budget);
				}
			}
			sampler.next();
		}

		if (detail) sampler.setSamples(m_samples);
		else sampler.resetIterator();
		spanSamples += budget;
		// Pilot and fresh weights always sum to the original cap.
		if (parts) m_paths.store(id, *parts, kept, budget);
		Color firstHitColor = radiance.mean(kept);
		firstHitColor.setA(alpha.value() / kept);
		if (m_denoise)
		{
			auto alb = albedoSum / scalar(kept);
			m_albedo[id] = Color(std::min(alb.r(), scalar(1.0)),
								 std::min(alb.g(), scalar(1.0)),
								 std::min(alb.b(), scalar(1.0)), scalar(1.0));
			m_normal[id] = normalSum / scalar(kept);
		}

		m_contactBuffer.pixel(id) = firstHitColor;
	}
	m_primarySamples.fetch_add(spanSamples, std::memory_order_relaxed);
	if (guarded)
		m_highlightPixels.fetch_add(guarded, std::memory_order_relaxed);
	return {spanSamples, guarded};
}

void RenderProcess::setDenoise(bool denoise) { m_denoise = denoise; }

bool RenderProcess::applyDenoise()
{
	if ((!m_denoise && !m_separatePaths) || !m_filteredRgb.empty())
		return true;
	if (!m_properties)
	{
		return false;
	}
	const int width = static_cast<int>(m_properties->rx());
	const int height = static_cast<int>(m_properties->ry());
	const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
	if (!m_denoise) return m_paths.reconstruct(width, height, nullptr, nullptr, false, activeThreads());
	if (count == 0 || m_contactBuffer.m_pxs.size() < count || m_albedo.size() < count ||
		m_normal.size() < count)
	{
		std::cerr << "Denoise: the feature buffers do not match the frame"
				  << std::endl;
		return false;
	}

	std::vector<float> color(count * 3);
	std::vector<float> albedo(count * 3);
	std::vector<float> normal(count * 3);
	for (size_t i = 0; i < count; ++i)
	{
		const Color &c = m_contactBuffer.m_pxs[i].m_color;
		color[i * 3 + 0] = static_cast<float>(std::max(c.r(), scalar(0.0)));
		color[i * 3 + 1] = static_cast<float>(std::max(c.g(), scalar(0.0)));
		color[i * 3 + 2] = static_cast<float>(std::max(c.b(), scalar(0.0)));

		const Color &a = m_albedo[i];
		albedo[i * 3 + 0] = static_cast<float>(a.r());
		albedo[i * 3 + 1] = static_cast<float>(a.g());
		albedo[i * 3 + 2] = static_cast<float>(a.b());

		const v3s &n = m_normal[i];
		normal[i * 3 + 0] = static_cast<float>(n.x());
		normal[i * 3 + 1] = static_cast<float>(n.y());
		normal[i * 3 + 2] = static_cast<float>(n.z());
	}

	bool cleanAux = true;
	if (m_scene != nullptr && m_scene->camera() != nullptr)
	{
		const auto &cam = *m_scene->camera();
		cleanAux = !cam.hasTriplet() && !cam.boxFilter() &&
				   cam.lensSize() <= scalar(1e-8) && cam.pixelRadius() <= scalar(1e-8);
	}

	std::string error;
	cleanAux = cleanAux && !m_stochasticGuides.load(std::memory_order_relaxed);
	if (m_separatePaths)
	{
		if (!m_paths.reconstruct(width, height, albedo.data(), normal.data(), cleanAux, activeThreads())) return false;
		for (size_t i = 0; i < count; ++i)
		{
			const auto &c = m_paths.output()[i];
			color[3*i] = static_cast<float>(c.r());
			color[3*i+1] = static_cast<float>(c.g());
			color[3*i+2] = static_cast<float>(c.b());
		}
	}
	else if (!denoiseFrame(color.data(), albedo.data(), normal.data(), width, height,
					  cleanAux, error, false, activeThreads()))
	{
		std::cerr << "Denoise: " << error << std::endl;
		return false;
	}

	m_filteredRgb = std::move(color);
	return true;
}

const unsigned char *RenderProcess::generateImage()
{
	if (!applyDenoise())
		return nullptr;

	auto buff = m_imageData.initialise();

	auto pixel = m_imageData.m_pc.get();
	unsigned int salt = 1u;

	auto byteOf = [](scalar displayed, unsigned int noiseSalt) {
		unsigned int h = noiseSalt * 747796405u + 2891336453u;
		h = (h ^ (h >> 16)) * 0x7feb352du;
		h ^= h >> 15;
		const scalar noise = (h & 65535u) / scalar(65535.0) - scalar(0.5);
		const int q =
			static_cast<int>(std::floor(displayed * scalar(255.0) + noise + scalar(0.5)));
		if (q <= 0)
		{
			return static_cast<unsigned char>(0);
		}
		if (q >= 255)
		{
			return static_cast<unsigned char>(255);
		}
		return static_cast<unsigned char>(q);
	};

	for (size_t i = 0; i < m_contactBuffer.m_pxs.size(); ++i)
	{
		Color color = m_contactBuffer.m_pxs[i].m_color;
		if (m_denoise && m_separatePaths)
		{
			const auto &c = m_paths.output()[i];
			color.set(c.r(), c.g(), c.b(), color.alpha());
		}
		else if (m_denoise)
			color.set(m_filteredRgb[3 * i], m_filteredRgb[3 * i + 1],
					  m_filteredRgb[3 * i + 2], color.alpha());
		const Color shown = MU::displayColor(color);
		*pixel++ = byteOf(shown.r(), salt++);
		*pixel++ = byteOf(shown.g(), salt++);
		*pixel++ = byteOf(shown.b(), salt++);
		*pixel++ = byteOf(MU::remap(color.alpha(), scalar(255.0)) / scalar(255.0),
						  salt++);
	}

	return buff;
}

bool RenderProcess::writeLinearNpy(std::ostream &out) const
{
	return m_properties && m_contactBuffer.writeNpy(out, m_properties->rx(), m_properties->ry());
}

bool RenderProcess::writeLinearNpy(const std::string &path) const
{
	if (!m_properties)
		return false;
	std::ofstream out(path, std::ios::binary);
	if (!out || !writeLinearNpy(out))
		return false;
	out.close();
	return out.good();
}

bool RenderProcess::writeLightPaths(const std::string &stem, std::vector<std::string> &written)
{
	if (!m_separatePaths || !m_properties || !applyDenoise()) return false;
	for (unsigned i = 0; i <= pathCount; ++i)
	{
		const auto name = stem + "." + (i == pathCount ? "reconstructed" : pathNames[i]) + ".npy";
		if (!m_paths.writePlane(name, i, m_properties->rx(), m_properties->ry()))
		{
			std::cerr << "Cannot write light path " << name << std::endl;
			return false;
		}
		written.push_back(name);
	}
	return true;
}

bool RenderProcess::writeLinearExr(const std::string &path)
{
	if (!m_properties || !applyDenoise())
	{
		return false;
	}

	const int width = static_cast<int>(m_properties->rx());
	const int height = static_cast<int>(m_properties->ry());
	const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
	if (count == 0 || m_contactBuffer.m_pxs.size() < count)
	{
		return false;
	}

	// TinyEXR takes packed float RGB. Narrow only at this export boundary.
	std::vector<float> rgb;
	if (!m_denoise)
	{
		rgb.resize(count * 3);
		for (size_t i = 0; i < count; ++i)
		{
			const auto &c = m_contactBuffer.m_pxs[i].m_color;
			rgb[3 * i] = static_cast<float>(c.r());
			rgb[3 * i + 1] = static_cast<float>(c.g());
			rgb[3 * i + 2] = static_cast<float>(c.b());
		}
	}

	const char *error = nullptr;
	const auto &output = m_denoise ? m_filteredRgb : rgb;
	const int status = SaveEXR(output.data(), width, height, 3, 0, path.c_str(), &error);
	if (status != 0)
	{
		std::cerr << "Could not write " << path;
		if (error != nullptr)
		{
			std::cerr << " (" << error << ")";
			FreeEXRErrorMessage(error);
		}
		std::cerr << std::endl;
		return false;
	}
	return true;
}

std::shared_ptr<const ImageProperties> RenderProcess::imageProperties() const
{
	return m_properties;
}

void RenderProcess::setImageProperties(
	std::shared_ptr<const ImageProperties> imageProperties)
{
	m_properties = imageProperties;
}

Scene *RenderProcess::scene() const { return m_scene; }

void RenderProcess::setMis(bool mis)
{
	m_mis = mis;
	applyMisFlag();
	if (m_scene != nullptr)
		m_scene->setLightMis(m_mis);
}

void RenderProcess::applyMisFlag()
{
	if (m_scene != nullptr && m_scene->dome())
	{
		m_scene->dome()->setUseMis(m_mis);
	}
}

void RenderProcess::setScene(Scene *scene)
{
	m_scene = scene;
	applyMisFlag();
	if (m_scene != nullptr)
		m_scene->setLightMis(m_mis);
}
} // namespace vxCompute
