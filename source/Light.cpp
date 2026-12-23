#include "Light.h"
#include "Colorimetry.h"
#include "CompensatedSum.h"
#include "Ggx.h"
#include "LightShader.h"
#include "PathRng.h"
#include "PathTrace.h"
#include "PerfStats.h"
#include "Scene.h"
#include <algorithm>
#include <cmath>

using namespace vxCore;

// Integrate along the physical connection, independent of any offset used
// to avoid a self-intersection or whether the light casts opaque shadows.
static Color incident(const Scene *scene, const Color &energy, const Collision &hit,
					  const v3s &toLight, bool directional = false)
{
	if (!scene || !scene->hasVolumes())
		return energy;
	const Ray ray(hit.position(), toLight, VisionType::kOpaque);
	return directional ? scene->attenuate(energy, ray) :
						 scene->attenuate(energy, ray, toLight.length());
}

Light::Light()
{
	m_shader = std::make_shared<LightShader>();

	m_type = VisibleType::kLight;
}

Light::Light(const scalar intensity) : m_intensity(intensity)
{
	m_shader = std::make_shared<LightShader>();
}

Light::Light(const v3s &position) : m_position(position)
{
	m_shader = std::make_shared<LightShader>();
}

Light::Light(scalar x, scalar y, scalar z) : m_position(x, y, z)
{
	m_shader = std::make_shared<LightShader>();
}

bool Light::computeShadows() const { return m_castShadows; }

void Light::setComputeShadows(bool castShadows) { m_castShadows = castShadows; }

Matrix44 Light::getTransform() const { return m_transform; }

void Light::setTransform(const Matrix44 &transform) { m_transform = transform; }

bool Light::reachesLightSource(const Ray &ray) const
{
	Collision col;
	PERF_COUNT(kRayShadow);
	const bool visible = m_scene->throwRay(ray, col) != 1;
	if (vxCompute::PathTrace::enabled())
		vxCompute::PathTrace::visibility(vxCompute::PathTrace::kLight, !visible);
	return visible;
}

Color Light::directSample(const Collision &hit, const GgxBrdf &brdf,
						  const v3s &toLight, bool directional) const
{
	const auto &n = brdf.normal();
	if (!(n.dot(toLight) > 0 && brdf.surfaceNormal().dot(toLight) > 0))
		return Color::zero;
	const auto dir = toLight.unit();
	if (m_castShadows)
	{
		const Ray shadow(brdf.rayOrigin(hit.position()), dir, VisionType::kOpaque);
		Collision blocker;
		PERF_COUNT(kRayShadow);
		if (m_scene->throwRay(shadow, blocker) &&
			(directional || (blocker.position() - hit.position()).dot(dir) < toLight.length()))
			return Color::zero;
	}
	return incident(m_scene, emitted() * brdf.evaluate(dir).projected * m_intensity,
					hit, toLight, directional);
}

scalar Light::radius() const { return m_radius; }

void Light::setRadius(scalar radius) { m_radius = radius; }

unsigned int Light::samples() const { return m_samples; }

void Light::setSamples(int samples) { m_samples = std::max(1, samples); }

void Light::setScene(Scene *scene) { m_scene = scene; }

void Light::setPosition(scalar x, scalar y, scalar z)
{
	m_position.set(x, y, z);
}

void Light::set(scalar intensity, const v3s &color)
{
	m_intensity = intensity;
	m_color = color;
}

void Light::setIntensity(scalar intensity) { m_intensity = intensity; }

void Light::setTemperature(scalar kelvin)
{
	if (!(kelvin > 0) || !std::isfinite(kelvin))
		throw std::invalid_argument("temperature requires a finite positive kelvin value");
	m_kelvin = kelvin;
	m_temperature = Colorimetry::incandescent(kelvin);
}

bool Light::sampleConnection(const v3s &from, v3s &toLight, Color &Le, scalar &pdf) const
{
	toLight = (m_position + m_transform.origin()) - from;
	Le = radiance();
	pdf = 0;
	return toLight.length() > 0;
}

v3s Light::position() const { return m_position; }

v3s Light::getLightRay(const v3s &position) const
{
	return m_position - position;
}

scalar Light::lightRatio(const Ray &ray, const v3s &lightDirection) const
{
	return ray.incidence(lightDirection);
}

void Light::setPosition(const v3s &position)
{
	m_position.set(position);
	updateBoundingBox();
}

DirectLight::DirectLight() : Light(), m_biDirectional(false) {}

DirectLight::DirectLight(const v3s &orientation, bool bidirectional)
	: m_orientation(orientation), m_biDirectional(bidirectional)
{
}

void DirectLight::set(const v3s &orientation, bool bidirectional)
{
	m_orientation.set(orientation.unit());
	m_biDirectional = bidirectional;
}

void DirectLight::setOrientation(const v3s &orientation)
{
	m_orientation.set(orientation);
}

void DirectLight::setBidirectional(bool bidirectional)
{
	m_biDirectional = bidirectional;
}

SpotLight::SpotLight() : Light() {}

SpotLight::SpotLight(const v3s &position, const v3s &orientation,
					 scalar maxAngle, scalar minAngle)
	: Light(position), m_orientation(orientation), m_maxAngle(maxAngle),
	  m_minAngle(minAngle)
{
}

void SpotLight::set(const v3s &position, const v3s &orientation,
					scalar maxAngle, scalar minAngle)
{
	m_position.set(position);
	m_orientation.set(orientation);
	m_maxAngle = maxAngle;
	m_minAngle = minAngle;
}

void SpotLight::setOrientation(const v3s &orientation)
{
	m_orientation.set(orientation);
}

////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////// Point Light ////////////////////////
////////////////////////////////////////////////////////////////////////////

PointLight::PointLight() : Light(), m_biDirectional(false) {}

PointLight::PointLight(const v3s &orientation, bool biPointional)
	: m_orientation(orientation), m_biDirectional(biPointional)
{
}

void PointLight::set(const v3s &orientation, bool biPointional)
{
	m_orientation.set(orientation.unit());
	m_biDirectional = biPointional;
}

bool PointLight::throwRay(const Ray &ray) const
{
	Collision col;
	return throwRay(ray, col) == 1;
}

int PointLight::throwRay(const Ray &, Collision &col) const
{
	col.setValid(false);
	return 0;
}

bool PointLight::hasCollision(const Ray &ray) const
{
	Collision col;
	return throwRay(ray, col) == 1;
}

Color PointLight::acummulationLight(const Ray &, const Collision &collision,
									 const GgxBrdf *brdf) const
{
	const auto &&pp = collision.position();
	const auto &&p = pp - (m_position + m_transform.origin());
	if (brdf)
		return directSample(collision, *brdf, p.inverted());

	auto f = collision.nextRay();

	Color ret{Color::zero};
	if (collision.normal().follows(p))
	{
		auto ratio = lightRatio(f, p.inverted());
		auto lumm = m_intensity * ratio;

		Ray ff(pp + collision.normal().small(), p.inverted(), VisionType::kOpaque);
		ff.setLength(p.length());

		// Shadows off means the light always arrives, matching DirectLight
		// and SunLight. The old test required shadows to be on, so a point
		// light with castShadows false contributed nothing.
		if (!m_castShadows || reachesLightSource(ff))
		{
			ret = incident(m_scene, emitted().gained(lumm), collision, p.inverted());
		}
	}

	return ret;
}

////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////// Sphere Light ////////////////////////
////////////////////////////////////////////////////////////////////////////

SphereLight::SphereLight() : Light() {}

SphereLight::SphereLight(const v3s &orientation, bool biPointional)
	: m_orientation(orientation), m_biDirectional(biPointional)
{
}

void SphereLight::set(const v3s &orientation, bool biPointional)
{
	m_orientation.set(orientation.unit());
	m_biDirectional = biPointional;
}

bool SphereLight::throwRay(const Ray &ray) const
{
	Collision col;
	return throwRay(ray, col) == 1;
}

int SphereLight::throwRay(const Ray &ray, Collision &col) const
{
	auto p = m_position + m_transform.origin();
	auto v2 = p - ray.origin();
	auto incidence = ray.direction().angle(v2);
	if (incidence < atan(m_radius) / v2.length())
	{
		col.setPosition(p);
		col.setColor(emitted());
	}
	else
	{
		col.setValid(false);
		return 0;
	}

	return 1;
}

bool SphereLight::hasCollision(const Ray &ray) const
{
	Collision col;
	return throwRay(ray, col) == 1;
}

Color SphereLight::acummulationLight(const Ray &, const Collision &collision,
									 const GgxBrdf *brdf) const
{
	auto sphr = MU::getHollowSphereRand(m_radius);

	v3s pointLightPosition = sphr + (m_position + m_transform.origin());
	Color c = emitted();
	scalar i = m_intensity;

	const auto &cp = collision.position();
	const auto &p = pointLightPosition - cp;
	if (brdf)
		return directSample(collision, *brdf, p);

	auto f = collision.nextRay();

	// compute all sort of shadows.
	Color ret{Color::zero};
	if (collision.normal().follows(p.inverted())) // m_castShadows here?
	{
		auto ratio = lightRatio(f, p);
		auto lumm = i * ratio;

		Ray ff(cp + collision.normal().small(), p, VisionType::kOpaque);
		ff.setLength(p.length());

		if (!m_castShadows || reachesLightSource(ff))
		{
			ret = incident(m_scene, c.gained(lumm), collision, p);
		}
	}

	return ret;
}

////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////// Sun Light ////////////////////////
////////////////////////////////////////////////////////////////////////////

v3s SunLight::orientation() const { return m_orientation; }

scalar SunLight::radiusMultiplier() const { return m_radiusMultiplier; }

void SunLight::setRadiusMultiplier(const scalar &radiusMultiplier)
{
	m_radiusMultiplier = radiusMultiplier;
}

SunLight::SunLight() : Light() {}

void SunLight::set(const v3s &orientation)
{
	m_orientation.set(orientation.unit());
}

void SunLight::setOrientation(const v3s &orientation)
{
	m_orientation.set(orientation);
	setPosition(m_orientation.unit() * m_distance);
}

int SunLight::throwRay(const Ray &, Collision &) const
{
	// TODO:this is empty. Should create a sphere and return it's visibility.
	return 0;
}

Color SunLight::acummulationLight(const Ray &, const Collision &col,
									 const GgxBrdf *brdf) const
{
	auto sphr = MU::getSolidSphereRand(m_sunRadius * m_radiusMultiplier);

	v3s pointLightPosition = sphr + (m_position + m_transform.origin());
	Color c = emitted();
	scalar i = m_intensity;

	const auto &cp = col.position();
	const auto &p = pointLightPosition - cp;
	if (brdf)
		return directSample(col, *brdf, p);

	auto f = col.nextRay();

	// compute all sort of shadows.
	Color ret{Color::zero};
	if (col.normal().follows(p.inverted())) // m_castShadows here?
	{
		auto ratio = lightRatio(f, p);
		auto lumm = i * ratio;

		Ray ff(cp + col.normal().small(), p, VisionType::kOpaque);
		ff.setLength(p.length());

		// Same rule as DirectLight: a light that does not cast shadows
		// always arrives, and a shadow ray only blocks it when something
		// sits between the surface and the sun.
		if (!m_castShadows || reachesLightSource(ff))
		{
			ret = incident(m_scene, c.gained(lumm), col, p);
		}
	}

	return ret;
}

////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////// IBL Light ////////////////////////
////////////////////////////////////////////////////////////////////////////

scalar IBLight::gain() const { return m_gain; }

void IBLight::setGain(scalar gain) { m_gain = gain; }

scalar IBLight::gamma() const { return m_gamma; }

void IBLight::setGamma(scalar gamma) { m_gamma = gamma; }

scalar IBLight::lowThreshold() const { return m_lowThreshold; }

void IBLight::setLowThreshold(scalar lowThreshold)
{
	m_lowThreshold = lowThreshold;
}
IBLight::IBLight() : m_map("") {}

IBLight::IBLight(scalar instensity, const std::string &path)
	: Light(instensity), m_map(path)
{
}

v3s IBLight::getLightRay(const v3s &position) const
{
	return (m_position - position);
}

////////////////////////////////////////////////////////////////////////////
//////////////////////////// Accumulation functions ////////////////////////
////////////////////////////////////////////////////////////////////////////

/* This is virtual now
Color Light::acummulationLight(const Ray &, const Collision &collision) const
{
  Color acumColor;
  const auto&& cPnt = collision.position();
  const auto& n = samples();
  const auto& scn = m_scene.lock();
  const auto colorRatio = 1.0/(scalar)n;
  // compute all sort of shadows.
  for(auto i=0u; i<n; i++)
  {
  auto r = MU::getHollowSphereRand(radius());

  const Ray f(cPnt, position() + r);
  auto lumm = m_intensity * lightRatio(f, position() + r);

  if (lumm>0.001 && !scn->hasCollision(f))
  {
  acumColor.mixSumm(color().gained(lumm), colorRatio);
  }
  }

  return acumColor;
}
*/

Color DirectLight::acummulationLight(const Ray &, const Collision &collision,
									 const GgxBrdf *brdf) const
{
	if (brdf)
		return directSample(collision, *brdf, m_orientation.inverted(), true);
	const auto cPnt = collision.position();

	Ray f(cPnt, collision.normal());
	// compute all sort of shadows.
	Color ret{Color::zero};

	if (collision.normal().follows(m_orientation))
	{
		auto ratio = lightRatio(f, m_orientation.inverted());
		auto lumm = m_intensity * ratio;

		v3s littleNormal = collision.normal() / scalar(10000.0);
		const Ray ff(cPnt + littleNormal, m_orientation.inverted());

		Collision col;
		if (!m_castShadows ||
			(PERF_COUNT(kRayShadow), !(m_scene->throwRay(ff, col) == 1)))
		{
			ret = incident(m_scene, emitted().gained(lumm), collision, m_orientation.inverted(), true);
		}
	}

	if (!PerfStats::quiet())
	{
		std::cout << "direct light acummul: " << ret << std::endl;
	}

	return ret;
}

Color IBLight::acummulationLight(const Ray &, const Collision &collision,
									 const GgxBrdf *brdf) const
{
	RadianceSum sum;
	// compute all sort of shadows.
	Collision environment;
	const auto n = samples();
	for (auto i = 0u; i < n; i++)
	{
		if (brdf)
		{
			const auto dir = brdf->sample().direction;
			const auto e = brdf->evaluate(dir);
			if (!(e.pdf > 0))
				continue;
			environment.setUV(MU::normalToCartesian(dir));
			const auto le = m_map.compute(environment);
			const scalar luma = le.lumma();
			if (luma > m_lowThreshold)
			{
				const Ray shadow(brdf->rayOrigin(collision.position()),
								 dir, VisionType::kOpaque);
				Collision blocker;
				PERF_COUNT(kRayEnvLight);
				if (!m_scene->throwRay(shadow, blocker))
				{
					const auto energy = le * e.projected *
						(m_intensity * (m_gain + std::pow(luma, m_gamma)) / e.pdf);
					sum.add(incident(m_scene, energy, collision, dir, true));
				}
			}
			continue;
		}
		const auto &&cPnt = collision.position();
		const auto &&r = MU::getHollowSphereRand(radius());
		const Ray f(cPnt, r);
		auto lumm = m_intensity * lightRatio(f, collision.normal());

		environment.setUV(MU::normalToCartesian(f.direction()));
		auto environmentColor = m_map.compute(environment);
		const auto &luma = environmentColor.lumma();

		if (luma > m_lowThreshold && lumm > 0.0001)
		{
			Collision col;
			PERF_COUNT(kRayEnvLight);
			m_scene->throwRay(f, col);
			if (col.isValid())
			{
				sum.add(m_scene->attenuate(col.color().gained(.01), f, f.distance(col.position())));
			}
			else
			{
				environmentColor =
					environmentColor * (scalar)(m_gain + pow(luma, m_gamma));
				sum.add(m_scene->attenuate(environmentColor.gained(lumm), f));
			}
		}
	}

	return sum.mean(n);
}

////////////////////////////////////////////////////////////////////////////
///////////////////////////////////// Ambient Light ////////////////////////
////////////////////////////////////////////////////////////////////////////
v3s AmbientLight::getLightRay(const v3s &position) const
{
	return position.inverted();
}

Color AmbientLight::acummulationLight(const Ray &, const Collision &hit,
									 const GgxBrdf *brdf) const
{
	if (brdf)
	{
		// Ambient is constant incident radiance, with no visibility test.
		const auto dir = brdf->sample().direction;
		const auto e = brdf->evaluate(dir);
		if (!(e.pdf > 0))
			return Color::zero;
		return incident(m_scene, emitted() * e.projected * (m_intensity / e.pdf), hit, dir, true);
	}
	return emitted() * m_intensity;
}

scalar AreaLight::minY() const { return m_minY; }

void AreaLight::setMinY(const scalar &minY) { m_minY = minY; }

scalar AreaLight::maxX() const { return m_maxX; }

void AreaLight::setMaxX(const scalar &maxX) { m_maxX = maxX; }

scalar AreaLight::maxY() const { return m_maxY; }

void AreaLight::setMaxY(const scalar &maxY) { m_maxY = maxY; }

v3s AreaLight::normal() const { return m_normal; }

void AreaLight::setNormal(const v3s &normal) { m_normal = normal; }

AreaLight::AreaLight() : m_sampler(8) {}

scalar AreaLight::worldArea() const
{
	const v3s u = m_transform.transformVector(v3s(m_maxX - m_minX, 0, 0));
	const v3s v = m_transform.transformVector(v3s(0, 0, m_maxY - m_minY));
	return u.cross(v).length();
}

v3s AreaLight::worldNormal() const
{
	return m_transform.transformNormal(m_normal);
}

v3s AreaLight::samplePoint() const
{
	const auto u = MU::getRand(m_maxX - m_minX) + m_minX;
	const auto v = MU::getRand(m_maxY - m_minY) + m_minY;
	return m_transform.transformPoint(v3s(u, 0.0, v));
}

scalar AreaLight::pdfSa(const v3s &from, const v3s &onLight) const
{
	const v3s toLight = onLight - from;
	const scalar r2 = toLight.dot(toLight);
	const scalar area = worldArea();
	const scalar cosine = std::abs(worldNormal().dot(toLight.unit()));
	if (!(r2 > 0) || !(area > 0) || !(cosine > 0))
		return 0;
	return r2 / (cosine * area);
}

bool AreaLight::sampleConnection(const v3s &from, v3s &toLight, Color &Le, scalar &pdf) const
{
	const v3s sample = samplePoint();
	toLight = sample - from;
	Le = radiance();
	pdf = pdfSa(from, sample);
	return pdf > 0 && toLight.length() > 0;
}

void AreaLight::updateBoundingBox()
{
	m_bb->clear();
	for (scalar x : {m_minX, m_maxX})
		for (scalar z : {m_minY, m_maxY})
			m_bb->extend(m_transform.transformPoint(v3s(x, 0, z)));
}

bool AreaLight::throwRay(const Ray &ray) const
{
	Collision col;
	return throwRay(ray, col) == 1;
}

int AreaLight::throwRay(const Ray &ray, Collision &col) const
{
	const Matrix44 inverse = m_transform.inverse();
	const v3s origin = inverse.transformPoint(ray.origin());
	const v3s direction = inverse.transformVector(ray.direction());
	if (std::abs(direction.y()) < scalar(1e-12))
	{
		col.setValid(false);
		return 0;
	}
	const scalar t = -origin.y() / direction.y();
	if (!(t > 0) || !std::isfinite(t))
	{
		col.setValid(false);
		return 0;
	}
	const v3s local = origin + direction * t;
	if (local.x() < m_minX || local.x() > m_maxX || local.z() < m_minY || local.z() > m_maxY)
	{
		col.setValid(false);
		return 0;
	}
	const v3s world = m_transform.transformPoint(local);
	col.setPosition(world);
	col.setNormal(worldNormal());
	col.setColor(radiance());
	col.setValid(true);
	return 1;
}

bool AreaLight::hasCollision(const Ray &ray) const
{
	Collision col;
	return throwRay(ray, col) == 1;
}

Color AreaLight::acummulationLight(const Ray &, const Collision &collision,
									 const GgxBrdf *brdf) const
{
	RadianceSum sum;
	Ray f(collision.position(), collision.normal());
	const auto &&cPnt = collision.position();

	const auto littleNormal = collision.normal().small();
	const scalar spanX = m_maxX - m_minX;
	const scalar spanY = m_maxY - m_minY;
	const scalar area = worldArea();
	const v3s nLight = worldNormal();

	for (auto x = 0u; x < m_samples; x++)
	{
		const auto u = MU::getRand(spanX) + m_minX;
		const auto v = MU::getRand(spanY) + m_minY;
		// Local rectangle is the XZ plane; minY/maxY are the Z extents.
		const v3s sample = m_transform.transformPoint(v3s(u, 0.0, v));
		const v3s orientation = sample - cPnt;
		if (brdf)
		{
			const scalar r2 = orientation.dot(orientation);
			const auto dir = orientation.unit();
			const scalar cosine = std::abs(nLight.dot(dir));
			if (!(r2 > 0) || !(cosine > 0))
				continue;
			if (!(area > 0))
			{
				sum.add(directSample(collision, *brdf, orientation));
				continue;
			}
			const auto e = brdf->evaluate(dir);
			if (!(e.pdf > 0) || !(brdf->normal().dot(orientation) > 0))
				continue;
			if (m_castShadows)
			{
				const Ray shadow(brdf->rayOrigin(cPnt), dir, VisionType::kOpaque);
				Collision blocker;
				PERF_COUNT(kRayShadow);
				if (m_scene->throwRay(shadow, blocker) &&
					(blocker.position() - cPnt).dot(dir) < orientation.length())
					continue;
			}
			const scalar pdf = r2 / (cosine * area);
			const scalar weight = (m_scene && m_scene->lightMis())
				? pdf / (pdf + e.pdf) : 1;
			sum.add(incident(m_scene,
							 radiance() * e.projected * (cosine * area / r2) * weight,
							 collision, orientation));
			continue;
		}
		if (collision.normal().follows(orientation.inverted()))
		{
			Ray ff(cPnt + littleNormal, orientation);
			ff.setLength(orientation.length());
			Collision col;
			const auto dir = orientation.unit();
			const bool blocked =
				m_castShadows &&
				(PERF_COUNT(kRayShadow), m_scene->throwRay(ff, col) == 1) &&
				(col.position() - cPnt).dot(dir) < orientation.length();
			if (!blocked)
			{
				auto ratio = lightRatio(f, orientation);
				const auto energy = emitted().gained(m_intensity * (ratio * ratio * ratio));
				sum.add(incident(m_scene, energy, collision, orientation));
			}
		}
	}

	return sum.mean(m_samples);
}

scalar AreaLight::minX() const { return m_minX; }

void AreaLight::setMinX(const scalar &minX) { m_minX = minX; }

void SpotLight::setCone(scalar innerRadians, scalar outerRadians)
{
	if (!(innerRadians >= 0 && outerRadians >= innerRadians) ||
		!std::isfinite(innerRadians) || !std::isfinite(outerRadians))
		throw std::invalid_argument("spot cone requires 0 <= minAngle <= maxAngle");
	m_minAngle = innerRadians;
	m_maxAngle = outerRadians;
}

scalar SpotLight::coneWeight(const v3s &fromLight) const
{
	const scalar c = m_orientation.unit().dot(fromLight.unit());
	const scalar outer = std::cos(m_maxAngle);
	const scalar inner = std::cos(m_minAngle);
	if (!(c > outer))
		return 0;
	if (c >= inner || !(inner > outer))
		return 1;
	const scalar t = (c - outer) / (inner - outer);
	return t * t * (3 - 2 * t);
}

v3s vxCore::SpotLight::getLightRay(const v3s &position) const
{
	return (m_position + m_transform.origin()) - position;
}

scalar vxCore::SpotLight::lightRatio(const Ray &ray, const v3s &lightDirection) const
{
	return Light::lightRatio(ray, lightDirection);
}

bool SpotLight::sampleConnection(const v3s &from, v3s &toLight, Color &Le, scalar &pdf) const
{
	if (!Light::sampleConnection(from, toLight, Le, pdf))
		return false;
	const scalar cone = coneWeight(toLight.inverted());
	if (!(cone > 0))
		return false;
	Le = Le.gained(cone);
	return true;
}

bool DirectLight::sampleConnection(const v3s &, v3s &toLight, Color &Le, scalar &pdf) const
{
	toLight = m_orientation.inverted();
	Le = radiance();
	pdf = 0;
	return toLight.length() > 0;
}

bool SunLight::sampleConnection(const v3s &from, v3s &toLight, Color &Le, scalar &pdf) const
{
	return Light::sampleConnection(from, toLight, Le, pdf);
}

Color vxCore::SpotLight::acummulationLight(const Ray &, const Collision &collision,
									 const GgxBrdf *brdf) const
{
	const v3s lightPos = m_position + m_transform.origin();
	const v3s toLight = lightPos - collision.position();
	const scalar cone = coneWeight(toLight.inverted());
	if (!(cone > 0))
		return Color::zero;
	if (brdf)
		return directSample(collision, *brdf, toLight).gained(cone);

	if (!collision.normal().follows(toLight.inverted()))
		return Color::zero;

	Ray ff(collision.position() + collision.normal().small(), toLight, VisionType::kOpaque);
	ff.setLength(toLight.length());
	if (m_castShadows && !reachesLightSource(ff))
		return Color::zero;

	const Ray f(collision.position(), collision.normal());
	const scalar lumm = m_intensity * lightRatio(f, toLight) * cone;
	return incident(m_scene, emitted().gained(lumm), collision, toLight);
}
