#include "Dome.h"
#include "MathUtils.h"
#include "Mis.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <iostream>

using namespace vxCore;

void Dome::setYawDegrees(scalar degrees)
{
	if (!std::isfinite(degrees))
		throw std::invalid_argument("dome yaw must be finite");
	const scalar angle = std::remainder(degrees, 360.0) * (MU::PI / 180.0);
	m_cosYaw = std::cos(angle);
	m_sinYaw = std::sin(angle);
	m_sunDir = toWorld(m_sourceSun);
}

v3s Dome::toWorld(const v3s &d) const
{
	if (m_sinYaw == 0 && m_cosYaw == 1) return d;
	return {m_cosYaw * d.x() + m_sinYaw * d.z(), d.y(), m_cosYaw * d.z() - m_sinYaw * d.x()};
}

v3s Dome::toMap(const v3s &d) const
{
	if (m_sinYaw == 0 && m_cosYaw == 1) return d;
	return {m_cosYaw * d.x() - m_sinYaw * d.z(), d.y(), m_cosYaw * d.z() + m_sinYaw * d.x()};
}

v3s Dome::sampleSky(const v3s &normal) const
{
	return toWorld(m_sky.sample(toMap(normal)));
}

scalar Dome::skyPdf(const v3s &dir, const v3s &normal) const
{
	return m_sky.pdf(toMap(dir), toMap(normal));
}

ImageHandle Dome::lightImage() const { return m_lightImage; }

void Dome::setLightImage(const ImageHandle &lightImage)
{
	m_lightImage = lightImage;
	m_sky = {};
}

Dome::Dome(ImageHandle env) : m_image(std::move(env)) {}

scalar Dome::intensity() const { return m_intensity; }

void Dome::setIntensity(const scalar &intensity)
{
	m_intensity = intensity;
	m_sky = {};
}

scalar Dome::lightClamp() const { return m_lightClamp; }

void Dome::setLightClamp(const scalar &lightClamp)
{
	m_lightClamp = lightClamp;
	m_sky = {};
}

scalar Dome::radius() const { return m_radius; }

void Dome::setRadius(const scalar &radius) { m_radius = radius; }

scalar Dome::gain() const { return m_image->gain(); }

void Dome::setGain(const scalar &gain) { m_image->setGain(gain); }

scalar Dome::gamma() const { return m_image->gamma(); }

void Dome::setGamma(const scalar &gamma) { m_image->setGamma(gamma); }

bool Dome::throwRay(const Ray &) const { return true; }

int Dome::throwRay(const Ray &ray, Collision &collide) const
{
	collide.setUV(MU::normalToCartesian(toMap(ray.direction())));

	auto environmentColor = m_image->compute(collide);

	collide.setPosition(ray.origin() + ray.direction() * m_radius);

	collide.setColor(environmentColor);

	return 1;
}

Color Dome::lightRadiance(const v3s &dir) const
{
	if (!m_lightImage)
	{
		return Color::zero;
	}

	Collision collide;
	collide.setUV(MU::normalToCartesian(toMap(dir)));
	auto environmentColor = m_lightImage->compute(collide) * m_intensity;

	if (m_lightClamp > 0.0)
	{
		const auto peak =
			std::max(environmentColor.r(),
					 std::max(environmentColor.g(), environmentColor.b()));
		if (peak > m_lightClamp)
		{
			// scale so the hue of the sky stays the same.
			const auto k = m_lightClamp / peak;
			environmentColor = Color(environmentColor.r() * k, environmentColor.g() * k,
									 environmentColor.b() * k, environmentColor.alpha());
		}
	}

	return environmentColor;
}

Color Dome::sunDiskRadiance() const
{
	if (!m_hasSun || !(m_sunSolidAngle > scalar(0.0)))
	{
		return Color::zero;
	}
	return m_sunIrradiance / m_sunSolidAngle;
}

bool Dome::onSun(const v3s &direction) const
{
	return m_hasSun && m_sunSolidAngle > 0 &&
		Mis::sunDiskPdf(direction,m_sunDir,m_sunSolidAngle) > 0;
}

scalar Dome::sunPdf(const v3s &dir, const v3s &normal) const
{
	if (!m_hasSun || !(m_sunSolidAngle > scalar(0.0)))
	{
		return scalar(0.0);
	}
	// The sun strategy is only drawn when the disk faces the surface.
	// A direction inside the cone still has pdf 0 if that draw did not happen.
	if (!(normal.dot(m_sunDir) > scalar(0.0)))
	{
		return scalar(0.0);
	}
	return Mis::sunDiskPdf(dir, m_sunDir, m_sunSolidAngle);
}

int Dome::computeLight(const Ray &ray, Collision &collide) const
{
	collide.setUV(MU::normalToCartesian(toMap(ray.direction())));

	auto environmentColor = lightRadiance(ray.direction());

	collide.setPosition(ray.origin() + ray.direction() * m_radius);

	collide.setColor(environmentColor);

	collide.setValid(false);

	return 1;
}

void Dome::prepareSky()
{
	if (m_lightImage && m_sky.empty())
	{
		m_sky = m_lightImage->skyDistribution(m_intensity, m_lightClamp);
	}
}

void Dome::prepareSun()
{
	m_hasSun = false;
	m_sunSolidAngle = 0;
	if (!m_lightImage)
	{
		return;
	}

	v3s direction;
	Color irradiance;
	scalar solid = 0.0;
	if (!m_lightImage->sunIrradiance(direction, irradiance, solid) ||
		!(solid > scalar(0.0)))
	{
		std::cout << " -- dome: no sun disk --" << std::endl;
		return;
	}

	irradiance = irradiance * m_intensity;
	if (m_lightClamp > 0.0)
	{
		const auto peak = std::max(irradiance.r(),
								   std::max(irradiance.g(), irradiance.b()));
		if (peak > m_lightClamp)
		{
			const auto k = m_lightClamp / peak;
			irradiance = Color(irradiance.r() * k, irradiance.g() * k,
							   irradiance.b() * k, irradiance.alpha());
		}
	}

	m_sourceSun = direction;
	m_sunDir = toWorld(direction);
	m_sunIrradiance = irradiance;
	m_sunSolidAngle = solid;
	m_hasSun = true;
	std::cout << " -- dome sun " << m_sunDir << " irradiance " << irradiance
			  << " solid " << solid << " --" << std::endl;
}

bool Dome::hasCollision(const Ray &) const { return true; }
