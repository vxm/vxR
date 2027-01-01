#include "Camera.h"
#include "SpectralPath.h"
#include <algorithm>
#include <cmath>
#include <utility>
using namespace vxCore;

scalar Camera::horizontalAperture() const { return m_horizontalAperture; }

void Camera::setHorizontalAperture(scalar horizontalAperture)
{
	m_horizontalAperture = horizontalAperture;
}

scalar Camera::verticalAperture() const { return m_verticalAperture; }

void Camera::setVerticalAperture(scalar verticalAperture)
{
	m_verticalAperture = verticalAperture;
}
std::shared_ptr<const ImageProperties> Camera::properties() const
{
	return m_properties;
}

void Camera::setProperties(

	const std::shared_ptr<const ImageProperties> &properties)
{
	m_properties = properties;
	m_rx = (scalar)m_properties->rx();
	m_ry = (scalar)m_properties->ry();
}

Matrix44 Camera::transform() const { return m_transform; }

void Camera::setTransform(const Matrix44 &transform)
{
	m_transform = transform;
}

v3s Camera::cameraSpaceLook() const
{
	v3s look{0.0, 0.0, 1.0};
	look.rotateX(scalar(2.0) * (MU::PI / 8.0));
	look.setUnit();
	return look;
}

Ray Camera::lookRay() const
{
	const v3s camDir = cameraSpaceLook();
	const v3s camOrigin{0.0, 0.0, 0.0};
	const v3s focusPoint = camOrigin + (camDir * m_focusDistance);
	const v3s worldOrigin = m_transform.transformPoint(camOrigin);
	const v3s worldFocus = m_transform.transformPoint(focusPoint);
	return Ray{worldOrigin, worldFocus - worldOrigin, VisionType::kAll};
}

scalar Camera::pixelRadius() const { return m_pixelRadius; }

void Camera::setPixelRadius(const scalar &pixelRadius)
{
	m_pixelRadius = pixelRadius;
}

scalar Camera::lensSize() const { return m_lensSize; }

void Camera::setLensSize(const scalar &lensSize) { m_lensSize = lensSize; }

scalar Camera::focalLength() const { return m_focalLength; }

void Camera::setFocalLength(const scalar &focalLength)
{
	m_focalLength = focalLength;
}

Camera::Camera(const std::shared_ptr<const ImageProperties> &&prop)
	: m_properties{prop}
{
	m_rx = (scalar)m_properties->rx();
	m_ry = (scalar)m_properties->ry();
}

Camera::Camera(const v3s &position, const v3s &orientation, scalar focusD,
			   scalar apertureH, scalar apertureV)
{
	m_orientation = orientation;
	m_position = position;
	m_focusDistance = focusD;
	m_horizontalAperture = apertureH;
	m_verticalAperture = apertureV;

	m_hApTan = tan(-m_horizontalAperture / scalar(2.0));
	m_vApTan = tan(-m_verticalAperture / scalar(2.0));
}

void Camera::set(const v3s &position, const v3s &orientation, scalar focusD,
				 scalar apertureH, scalar apertureV)
{
	m_orientation = orientation;
	m_position = position;
	m_focusDistance = focusD;

	if (std::max(apertureH + apertureV, (scalar)0.0) == (scalar)0.0)
	{
		m_horizontalAperture = 1.0;
		m_verticalAperture = m_properties->aspectRatio();
	}
	else
	{
		m_horizontalAperture = apertureH;
		m_verticalAperture = apertureV;
	}

	m_hApTan = tan(-m_horizontalAperture / scalar(2.0));
	m_vApTan = tan(-m_verticalAperture / scalar(2.0));
}

void Camera::setTriplet(const TripletLens::Settings &settings)
{
	if (!std::isfinite(m_vApTan) || !(std::abs(m_vApTan) > 0))
		throw std::invalid_argument("Triplet needs a finite sensor gate");
	m_triplet.emplace(settings, m_focusDistance);
	m_ghosts = settings.ghosts;
}

Ray Camera::ray(const v2s &coord, Sampler &sampler, scalar *importance) const
{
	const auto xFactor = coord.x() * scalar(2.0) - 1.0;
	const auto yFactor = coord.y() * scalar(2.0) - 1.0;

	// coord is the top-left corner in (row, column) order. A box filter
	// integrates the full sensor pixel for any aspect ratio and gate.
	// Preserve the original sampling and draw count for legacy shots.
	const auto s = m_boxFilter ? MU::getRand2d(1) : sampler.xy(m_pixelRadius);
	const auto compX = m_boxFilter ? m_hApTan * (xFactor + 2*s.x()/m_ry)
								   : m_hApTan * xFactor - s.x() / (scalar(2.0) * m_rx);
	const auto compY = m_boxFilter ? m_vApTan * (yFactor + 2*s.y()/m_rx)
								   : m_vApTan * yFactor - s.y() / (scalar(2.0) * m_ry);

	if (importance) *importance = 1;
	if (m_triplet)
	{
		const scalar scale = m_triplet->sensorWidth() / (2*std::abs(m_vApTan));
		const scalar u = MU::getRand();
		const auto v = MU::getRand();
		const auto *band = SpectralPath::current();
		const auto lens = m_triplet->trace(-compY*scale, -compX*scale, u, v,
										 band ? band->nm : 0, m_ghosts ? MU::getRand() : .5);
		if (importance) *importance = lens.weight;
		const scalar k = std::sqrt(.5);
		auto orient = [k](const v3s &p) {
			return v3s((p.z()+p.x())*k, p.y(), (p.z()-p.x())*k);
		};
		return Ray(m_transform.transformPoint(orient(lens.origin)/m_triplet->mmPerUnit()),
				   m_transform.transformVector(orient(lens.direction)), VisionType::kAll);
	}
	if (m_thinLens)
	{
		// Uniform entrance pupil in the plane perpendicular to the historical look axis.
		const scalar k = std::sqrt(0.5);
		const v3s forward(k, 0, k), across(k, 0, -k);
		const scalar radius = m_lensSize * std::sqrt(MU::getRand());
		const scalar angle = MU::getRand(2 * MU::PI);
		const v3s pupil = across * (radius * std::cos(angle)) +
						  v3s::constY * (radius * std::sin(angle));
		const v3s target = forward * m_focusDistance +
			(across * compY + v3s::constY * compX) * (m_focusDistance / m_focalLength);
		const auto eye = m_transform.transformPoint(pupil);
		return Ray{eye, m_transform.transformPoint(target) - eye, VisionType::kAll};
	}

	// Camera space: film X -> +Y, film Y -> +X, look along +Z. rotateX(pi/4) is
	// the historical XZ yaw so identity-rotation cameras on the -X/-Z diagonal
	// still aim at the origin. Thin lens lives here; the 4x4 is camera-to-world.
	v3s camDir{(scalar)compY, (scalar)compX, (scalar)m_focalLength};
	camDir.rotateX(scalar(2.0) * (MU::PI / 8.0));
	camDir.setUnit();

	const v3s camOrigin{0.0, 0.0, 0.0};
	const v3s focusPoint = camOrigin + (camDir * m_focusDistance);
	const v3s lensPoint = camOrigin + MU::getSolidSphereRand(m_lensSize);

	const v3s worldOrigin = m_transform.transformPoint(lensPoint);
	const v3s worldFocus = m_transform.transformPoint(focusPoint);
	return Ray{worldOrigin, worldFocus - worldOrigin, VisionType::kAll};
}

Ray Camera::glowRay(const Ray &primary) const
{
	const auto dir = primary.direction().unit();
	const v3s helper =
		std::fabs(dir.y()) < scalar(0.9) ? v3s::constY : v3s::constX;
	const auto tangent = dir.cross(helper).unit();
	const auto bitangent = dir.cross(tangent).unit();
	const scalar ang = scalar(2.0) * MU::PI * MU::getRand();
	const scalar radius = m_glowSpread * std::sqrt(std::max(MU::getRand(), scalar(1e-8)));
	const auto scattered = (dir + tangent * (std::cos(ang) * radius) +
							bitangent * (std::sin(ang) * radius))
							   .unit();
	return Ray(primary.origin(), scattered, VisionType::kAll);
}

scalar Camera::glow() const { return m_glow; }

void Camera::setGlow(scalar glow) { m_glow = glow; }

scalar Camera::glowSpread() const { return m_glowSpread; }

void Camera::setGlowSpread(scalar glowSpread) { m_glowSpread = glowSpread; }

Ray Camera::givemeRandRay(const v2s &coord)
{
	scalar compX = m_hApTan * ((coord.x() * scalar(2.0)) - 1.0) -
				   1.0 / (scalar)(scalar(2.0) * m_properties->rx()) +
				   MU::getRand() / (scalar)(m_properties->rx());

	scalar compY = m_vApTan * ((coord.y() * scalar(2.0)) - 1.0) -
				   1.0 / (scalar)(scalar(2.0) * m_properties->ry()) +
				   MU::getRand() / (scalar)(m_properties->ry());

	auto ret = Ray(compY, compX, m_focusDistance);
	ret.direction().rotateY(0.333);
	return ret;
}

Ray Camera::givemeNextRay(const ContactBuffer &imagen, scalar ang)
{
	Ray ret;
	auto &&direction = ret.direction();
	direction.set(
		tan(m_verticalAperture / scalar(2.0)) * ((imagen.getScanYd() * 2) - 1),
		tan(m_horizontalAperture / scalar(2.0)) * ((imagen.getScanXd() * 2) - 1),
		m_focusDistance);
	direction.setUnit();
	direction = direction.rotateY(ang);
	return ret;
}

Ray Camera::givemeRandomRay(const v2s &coord)
{
	scalar yrv, xrv;
	xrv = MU::getRand() / m_properties->rx();
	yrv = MU::getRand() / m_properties->ry();
	return v3s{m_hApTan * (((coord.y() + yrv) * scalar(2.0)) - (scalar)1.0),
			   m_vApTan * (((coord.x() + xrv) * scalar(2.0)) - (scalar)1.0),
			   m_focusDistance};
}

std::shared_ptr<const ImageProperties> Camera::prop() const
{
	return m_properties;
}

void Camera::setProp(const std::shared_ptr<const ImageProperties> &prop)
{
	m_properties = prop;
}
