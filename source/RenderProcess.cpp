#include <cassert>
#include <climits>
#include <cmath>
#include <future>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "tinyexr.h"

#include "Camera.h"
#include "Denoise.h"
#include "Grid.h"
#include "ImageProperties.h"
#include "Mis.h"
#include "PerfStats.h"
#include "Pixel.h"
#include "RenderProcess.h"
#include "Sampler.h"
#include "ThreadPool.h"
#include "TimeUtils.h"

#define SINGLERAY 0
#if SINGLERAY
#define PIXEL_X 929
#define PIXEL_Y 520
#endif

#ifdef _DEBUG
#define USE_THREADS 0
#else
#define USE_THREADS 1
#endif

using timePoint = std::chrono::time_point<std::chrono::system_clock>;
using render = vxCompute::RenderProcess;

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
#if USE_THREADS
	return m_nThreads;
#else
	return 1u;
#endif
}

double RenderProcess::renderSeconds() const
{
	return double(m_renderEndNs.load()) * 1e-9;
}

unsigned int RenderProcess::visSamples() const { return m_samples; }

void RenderProcess::setVisSamples(unsigned int visSamples)
{
	m_samples = visSamples;
	m_c_invSamples = 1.0 / (scalar)m_samples;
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
	auto start = std::chrono::system_clock::now();
	ScopedPhase executePhase(Phase::kRenderExecute);
	if (m_mis && m_scene && m_scene->dome())
	{
		m_scene->dome()->prepareSky();
	}
	m_renderBegin = std::chrono::steady_clock::now();
	m_renderEndNs = 0;
	m_finished = false;
	m_contactBuffer.reserve(m_properties->numPixels());
	if (m_denoise)
	{
		m_albedo.assign(m_properties->numPixels(), Color::zero);
		m_normal.assign(m_properties->numPixels(), v3s(0, 0, 0));
	}

#if USE_THREADS
	const auto &minUpdateInterval = 1; // seconds
	unsigned int customUpdateInterval = minUpdateInterval;

	std::cout << "Using " << m_nThreads << " threads" << std::endl;
	std::vector<std::thread> threads;

	for (unsigned int i = 0; i < m_nThreads; i++)
	{
		auto &&th = std::thread([this, i] { (this->render(m_nThreads, i)); });
		ThreadPool::threadInfo(std::this_thread::get_id());
		threads.emplace_back(std::move(th));
	}

	scalar accelerationRatio{1.0};
	scalar prevProgress{-1};
	while (!m_finished)
	{
		scalar dProgress = progress();
		if ((dProgress - prevProgress) < accelerationRatio)
		{
			customUpdateInterval += 1;
		}

		std::this_thread::sleep_for(
			std::chrono::seconds((int)customUpdateInterval));
		auto remaining = (100.0 - dProgress) * customUpdateInterval;
		auto remainingMinutes = int(remaining / 60);
		auto remainingSeconds = int(remaining - (remainingMinutes * 60));

		std::cout << "\t\t(" << customUpdateInterval
				  << ") progress update: " << std::setprecision(2) << dProgress
				  << "%,   expected: " << remainingMinutes << " minutes "
				  << remainingSeconds << " seconds " << std::endl;

		prevProgress = dProgress;
	}

	for (auto &&th : threads)
	{
		if (th.joinable())
		{
			th.join();
		}
	}

#else
	render(1, 0);
#endif

	if (m_denoise && !applyDenoise())
	{
		return Status::code::kError;
	}

	std::cout << "Render Process done, took: "
			  << TimeUtils::decorateTime(start, 2);
	return Status::code::kSuccess;
}

scalar RenderProcess::progress() const
{
	return 100.0 * m_progress.load() / (m_properties->ry() * m_nThreads);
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
	mirrorRay += MU::getSolidSphereRand3(sh->getReflectionRadius());

	auto reflexRay = Ray(col.position() + n.small(), mirrorRay, VisionType::kAll);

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

	const auto p = col.position() + n.small();

	const Ray giRay(p, dir, VisionType::kOpaque);

	Collision nextRound = col;

	if (bounces)
	{
		bounces--;
	}

	PERF_COUNT(kRayGI);
	auto sh = getShader(col);
	const Color seen = computeEnergyAndColor(giRay, nextRound, bounces) *
					   sh->getGiColorMultiplier();
	// A miss is the dome. Weight it against the light samples. A geometry hit
	// is indirect light; the light pdf of that direction is not applied.
	if (weightDome && !nextRound.isValid())
	{
		return weightDomeSample(n, giRay.direction(), seen);
	}
	return seen;
}

Color RenderProcess::computeRefraction(const Ray &ray, const Collision &col,
									   unsigned int bounces)
{
	// Glass against air. There is no per-shader index; 1.5 is the one this
	// path uses.
	const scalar ior = 1.5;
	auto n = col.normal().unit();
	const auto incoming = ray.direction().unit();
	auto cosi = n.dot(incoming);
	scalar eta;
	if (cosi < 0.0)
	{
		eta = scalar(1.0) / ior;
		cosi = -cosi;
	}
	else
	{
		n = n.inverted();
		eta = ior;
	}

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

	auto sh = getShader(col);
	dir += MU::getSolidSphereRand3(sh->getRefractionRadius());
	if (dir.length() < scalar(1e-8))
	{
		dir = incoming;
	}
	dir.setUnit();

	const Ray next(col.position() + dir.small(), dir, VisionType::kAll);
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

	const Ray inside(origin, dir.unit(), VisionType::kOpaque);
	Collision hit;

	if (bounces)
	{
		bounces--;
	}

	PERF_COUNT(kRaySss);
	return computeEnergyAndColor(inside, hit, bounces) *
		   sh->getSscColorMultiplier();
}

Color RenderProcess::computeEnergyAndColor(const Ray &ray, Collision &col,
										   unsigned int bounces)
{
	m_scene->throwRay(ray, col);

	// A ray that misses every surface takes its light from the dome (light
	// image, with the dome intensity and sample clamp applied). Shading
	// first would use whatever hit data the collision still holds. The
	// camera loop replaces primary misses with the visible environment
	// afterwards; secondary rays keep this light sample.
	if (!col.isValid())
	{
		if (m_scene->domeComputeLight(ray, col))
		{
			return col.color();
		}

		return Color::zero;
	}

	Collision ref = col;
	Collision ref2 = col;

	auto baseColor = col.color();

	auto sh = getShader(col);

	Color retColor = Color::zero;

	if (!m_mis)
	{
		if (MU::getBoolRand(sh->getDiffuseCoeficent()) || bounces == 0)
		{
			retColor += baseColor * sh->getLumminance(ray, ref);
		}

		if (bounces > 0)
		{
			if (MU::getBoolRand(sh->getReflectionCoefficent()))
			{
				retColor += baseColor * computeReflection(ray, ref, bounces);
			}

			if (MU::getBoolRand(sh->getRefractionCoefficent()))
			{
				retColor += baseColor * computeRefraction(ray, ref, bounces);
			}

			if (MU::getBoolRand(sh->getSscCoefficent()))
			{
				retColor += baseColor * computeSubsurface(ray, ref2, bounces);
			}

			if (MU::getBoolRand(sh->getGiCoeficent()))
			{
				retColor += baseColor * computeGI(ray, ref2, bounces, false);
			}
		}

		return retColor;
	}

	// Draw every lobe coin before tracing so the sun sample knows whether a
	// BRDF sample shares this vertex. --no-mis keeps the old order, where a
	// reflection can consume random numbers before the GI coin is drawn.
	const bool doDiffuse =
		MU::getBoolRand(sh->getDiffuseCoeficent()) || bounces == 0;
	bool doReflect = false;
	bool doRefract = false;
	bool doSss = false;
	bool doGI = false;
	if (bounces > 0)
	{
		doReflect = MU::getBoolRand(sh->getReflectionCoefficent());
		doRefract = MU::getBoolRand(sh->getRefractionCoefficent());
		doSss = MU::getBoolRand(sh->getSscCoefficent());
		doGI = MU::getBoolRand(sh->getGiCoeficent());
	}

	if (doDiffuse)
	{
		auto lum = sh->getLumminance(ray, ref);
		lum += domeNextEvent(ray, ref, doGI, sh->getGiColorMultiplier());
		retColor += baseColor * lum;
	}

	if (doReflect)
	{
		retColor += baseColor * computeReflection(ray, ref, bounces);
	}

	if (doRefract)
	{
		retColor += baseColor * computeRefraction(ray, ref, bounces);
	}

	if (doSss)
	{
		retColor += baseColor * computeSubsurface(ray, ref2, bounces);
	}

	if (doGI)
	{
		retColor += baseColor * computeGI(ray, ref2, bounces, doDiffuse);
	}

	return retColor;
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
	const auto origin = col.position() + n.small();

	Color sum = Color::zero;
	if (dome->hasSun() && n.dot(dome->sunDirection()) > scalar(0.0))
	{
		sum += connectDome(origin, n, true, brdfPartner, skyTint);
	}
	// The sky sample is only drawn together with the cosine sample. The last
	// bounce has no BRDF ray, matching the old path where sky light came only
	// from GI. The sun shadow ray still runs there.
	if (brdfPartner)
	{
		sum += connectDome(origin, n, false, true, skyTint);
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

	v3s dir;
	if (sunStrategy)
	{
		scalar drawn = 0.0;
		dir = Mis::sampleSunDisk(dome->sunDirection(), dome->sunSolidAngle(), drawn);
	}
	else
	{
		dir = dome->sky().sample(normal);
	}

	const scalar cosTheta = normal.dot(dir);
	if (!(cosTheta > scalar(0.0)))
	{
		return Color::zero;
	}

	const Ray shadow(origin, dir, VisionType::kOpaque);
	Collision blocked;
	PERF_COUNT(kRayShadow);
	if (m_scene->throwRay(shadow, blocked) == 1)
	{
		return Color::zero;
	}

	const scalar pdfSun = dome->sunPdf(dir, normal);
	const scalar pdfEnv = brdfPartner ? dome->sky().pdf(dir, normal) : scalar(0.0);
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
	const Color le = pdfSun > scalar(0.0) ? dome->sunDiskRadiance()
										  : dome->lightRadiance(dir) * skyTint;
	// Lambert f = kd/π. kd is the surface color, applied by the caller.
	// Le * f * cos / pdf * w = kd * Le * (cos/π) / pdf * w.
	const scalar scale = (cosTheta / MU::PI) * w / pdfUsed;
	return le * scale;
}

Color RenderProcess::weightDomeSample(const v3s &normal, const v3s &dir,
									  const Color &le) const
{
	const auto dome = m_scene->dome();
	if (!dome)
	{
		return le;
	}

	const scalar cosTheta = std::max(scalar(0.0), normal.dot(dir));
	const scalar pdfBrdf = Mis::cosineHemispherePdf(cosTheta);
	const scalar pdfSun = dome->sunPdf(dir, normal);
	const scalar pdfEnv = dome->sky().pdf(dir, normal);
	const scalar w = Mis::balance(pdfBrdf, pdfSun, pdfEnv);
	// Same Le as the light strategy. A sun hit at full pixel radiance would
	// add the disk again on top of the shadow ray.
	const Color radiance = pdfSun > scalar(0.0) ? dome->sunDiskRadiance() : le;
	return radiance * w;
}

Status::code RenderProcess::render(unsigned int by, unsigned int offset)
{
	assert(offset < this->imageProperties()->rx());
	thread_local const auto &rCamera = scene()->camera();
	thread_local Sampler sampler(m_samples);

#if SINGLERAY
	(void)by;
	(void)offset;
	// moving to start point.
	unsigned int itH = PIXEL_X;
	unsigned int itV = PIXEL_Y;

	// TODO: return this to smart pointer.
	Collision col;
	const v2s hitCoordinates(itV / (scalar)m_properties->ry(),
							 itH / (scalar)m_properties->rx());

	const auto ray = rCamera->ray(hitCoordinates, sampler);
	//	computeEnergyAndColor(ray, col, 0);

	// Ray ray({-10.0, 0.001, 0.001}, {1, 0.001, 0});
	computeEnergyAndColor(ray, col, 0);
	// m_scene->throwRay(ray, col);
	col.color();

	const auto id = itH + (itV * m_properties->rx());

	if (m_properties->numPixels() <= id)
	{
		std::cerr << "Error: trying to write a pixel which doesnt exist"
				  << std::endl;
	}
	else
	{
		m_contactBuffer.pixel(id) = Color::white;
	}

#else

	// moving to start point.
	unsigned int itH{offset};
	unsigned int itV{0u};

	// on eachpixel.
	while (!(itV >= (m_properties->ry())))
	{
		Color firstHitColor(Color::zero);
		Color albedoSum(Color::zero);
		v3s normalSum(0, 0, 0);
		const v2s hitCoordinates(itV / (scalar)m_properties->ry(),
								 itH / (scalar)m_properties->rx());
		const auto id = itH + (itV * m_properties->rx());

		if (m_seeded)
		{
			MU::seedRand(m_seed, id);
		}

		for (auto s = 0u; s < m_samples; s++)
		{
			const auto ray = rCamera->ray(hitCoordinates, sampler);
			// What this pixel sees: the traced color, or the visible dome
			// when the ray misses. The dome sample stays unclamped.
			auto seen = [&](const Ray &in, Collision *feature) {
				Collision seenCol;
				Color energy = computeEnergyAndColor(in, seenCol, m_rayDepth);
				if (!seenCol.isValid())
				{
					m_scene->domeThrowRay(in, seenCol);
					energy = seenCol.color();
				}
				else if (feature != nullptr)
				{
					*feature = seenCol;
				}
				return energy;
			};

			PERF_COUNT(kRayPrimary);
			Collision feature;
			Color localColor = seen(ray, m_denoise ? &feature : nullptr);
			if (m_denoise && feature.isValid())
			{
				const Color raw = feature.color();
				albedoSum += Color(std::max(raw.r(), scalar(0.0)),
								   std::max(raw.g(), scalar(0.0)),
								   std::max(raw.b(), scalar(0.0)), scalar(1.0));
				v3s n = feature.normal();
				if (n.length() > scalar(1e-8))
				{
					n = n.unit();
					if (n.dot(ray.direction()) > 0.0)
					{
						n = n.inverted();
					}
					normalSum = normalSum + n;
				}
			}
			// Lens scatter. A second ray leaves the same point on the lens
			// in a nearby direction. Its radiance is the real scene energy,
			// so a sun disk blooms and a dim wall does not.
			if (rCamera->glow() > scalar(0.0))
			{
				PERF_COUNT(kRayGlow);
				localColor += seen(rCamera->glowRay(ray), nullptr) * rCamera->glow();
			}

			firstHitColor += localColor;
			sampler.next();
		}

		sampler.resetIterator();
		firstHitColor *= m_c_invSamples;
		if (m_denoise)
		{
			auto alb = albedoSum * m_c_invSamples;
			m_albedo[id] = Color(std::min(alb.r(), scalar(1.0)),
								 std::min(alb.g(), scalar(1.0)),
								 std::min(alb.b(), scalar(1.0)), scalar(1.0));
			m_normal[id] = normalSum * m_c_invSamples;
		}

		m_contactBuffer.pixel(id) = firstHitColor;

		itH += by;

		if (itH >= m_properties->rx())
		{
			itV++;
			itH %= m_properties->rx();

			m_progress.store(m_progress.load() + 1);
		}
	}
#endif

	// The render ends when its last thread does, execute() sleeps in between.
	const auto endNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
						   std::chrono::steady_clock::now() - m_renderBegin)
						   .count();
	auto prevEnd = m_renderEndNs.load();
	while (prevEnd < endNs && !m_renderEndNs.compare_exchange_weak(prevEnd, endNs))
	{
	}

	auto thInfo = ThreadPool::threadInfo(std::this_thread::get_id());

	std::cout << "Finished task on thread ::" << thInfo.id << "::" << std::endl;

	// Each thread merges its counters once, before it goes away.
	if (PerfStats::enabled())
	{
		PerfStats::flushThread();
	}

	m_finished = true;

	return Status::code::kSuccess;
}

void RenderProcess::setDenoise(bool denoise) { m_denoise = denoise; }

bool RenderProcess::applyDenoise()
{
	if (!m_properties)
	{
		return false;
	}
	const int width = static_cast<int>(m_properties->rx());
	const int height = static_cast<int>(m_properties->ry());
	const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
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
		cleanAux = cam.lensSize() <= scalar(1e-8) && cam.pixelRadius() <= scalar(1e-8);
	}

	std::string error;
	if (!denoiseFrame(color.data(), albedo.data(), normal.data(), width, height,
					  cleanAux, error))
	{
		std::cerr << "Denoise: " << error << std::endl;
		return false;
	}

	for (size_t i = 0; i < count; ++i)
	{
		auto &px = m_contactBuffer.m_pxs[i].m_color;
		const scalar alpha = px.alpha();
		px = Color(color[i * 3 + 0], color[i * 3 + 1], color[i * 3 + 2], alpha);
	}
	return true;
}

const unsigned char *RenderProcess::generateImage()
{
	static_assert(sizeof(float) == 4, "scalar is no 32bits");
	static_assert(sizeof(double) == 8, "scalar is no 64bits");
	static_assert(sizeof(unsigned char) == 1, "unsigned char is no 8bits");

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

	for (const auto &px : m_contactBuffer.m_pxs)
	{
		const Color shown = MU::displayColor(px.m_color);
		*pixel++ = byteOf(shown.r(), salt++);
		*pixel++ = byteOf(shown.g(), salt++);
		*pixel++ = byteOf(shown.b(), salt++);
		*pixel++ = byteOf(MU::remap(px.m_color.alpha(), scalar(255.0)) / scalar(255.0),
						  salt++);
	}

	return buff;
}

bool RenderProcess::writeLinearExr(const std::string &path) const
{
	if (!m_properties)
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

	std::vector<float> rgb(count * 3);
	for (size_t i = 0; i < count; ++i)
	{
		const Color &c = m_contactBuffer.m_pxs[i].m_color;
		rgb[i * 3 + 0] = static_cast<float>(c.r());
		rgb[i * 3 + 1] = static_cast<float>(c.g());
		rgb[i * 3 + 2] = static_cast<float>(c.b());
	}

	const char *error = nullptr;
	const int status = SaveEXR(rgb.data(), width, height, 3, 0, path.c_str(), &error);
	if (status != 0)
	{
		std::cerr << "Could not write " << path;
		if (error != nullptr)
		{
			std::cerr << " (" << error << ")";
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
}
} // namespace vxCompute
