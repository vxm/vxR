#ifndef VXCAMERAMC
#define VXCAMERAMC

#include <iostream>
#include <math.h>

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "ContactBuffer.h"
#include "ImageProperties.h"
#include "Matrix44.h"
#include "Ray.h"
#include "Sampler.h"
#include "TripletLens.h"
#include <optional>
#include "Vector.h"

namespace vxCore
{

class Camera
{

private:
	v3s m_position{0.0, 0.0, 0.0};
	v3s m_orientation{0.0, 0.0, 1.0};

	scalar m_focusDistance = {1.0};

	scalar m_focalLength = {1.0};
	bool m_thinLens = false;
	std::optional<TripletLens> m_triplet;
	bool m_boxFilter = false;
	bool m_spectral = false, m_ghosts = false;
	scalar m_lensSize = {0.02};
	scalar m_horizontalAperture = {1.42};
	scalar m_verticalAperture = {1.42};

	scalar m_hApTan = tan(-m_horizontalAperture / scalar(2.0));
	scalar m_vApTan = tan(-m_verticalAperture / scalar(2.0));
	scalar m_pixelRadius{1.0};
	/// Weight of the lens-scatter ray. 0 leaves the camera a plain thin lens.
	scalar m_glow{0.0};
	/// Angular radius, in radians, of that scatter.
	scalar m_glowSpread{0.0};

	scalar m_rx = 0;
	scalar m_ry = 0;

	std::shared_ptr<const ImageProperties> m_properties;

	/// Camera-to-world, Maya row-major, translation in the last row.
	Matrix44 m_transform;

public:
	///
	/// \brief vxCamera
	/// \param prop
	///
	Camera(const std::shared_ptr<const ImageProperties> &&prop);
	///
	/// \brief vxCamera
	/// \param position
	/// \param orientation
	/// \param focusD
	/// \param apertureH
	/// \param apertureV
	///
	Camera(const v3s &position, const v3s &orientation, scalar focusD,
		   scalar apertureH, scalar apertureV);
	///
	/// \brief set
	/// \param position
	/// \param orientation
	/// \param focusD
	/// \param apertureH
	/// \param apertureV
	///
	void set(const v3s &position, const v3s &orientation, scalar focusD = 1.0,
			 scalar apertureH = 0.0, scalar apertureV = 0.0);
	///
	/// \brief ray
	/// \param coord
	/// \param sampler
	/// \return
	///
	Ray ray(const v2s &coord, Sampler &sampler, scalar *importance = nullptr) const;
	void setBoxFilter(bool enable) { m_boxFilter = enable; }
	void setSpectralTransport(bool enabled) { m_spectral = enabled; }
	bool spectralTransport() const { return m_spectral; }
	bool boxFilter() const { return m_boxFilter; }
	void setTriplet(const TripletLens::Settings &settings);
	bool hasTriplet() const { return m_triplet.has_value(); }
	scalar projectionScale() const
	{
		return m_triplet ? 2*std::abs(m_vApTan)*m_triplet->fieldScale()/m_triplet->sensorWidth() : m_focalLength;
	}
	///
	/// \brief glowRay
	/// \param primary
	/// \return
	/// A ray from the same point on the lens, scattered by up to glowSpread
	/// radians. Traced in addition to the thin-lens ray so a bright source
	/// blooms into neighboring pixels. Not a blur of the finished image.
	Ray glowRay(const Ray &primary) const;
	///
	/// \brief givemeRandRay
	/// \param coord
	/// \return
	///
	Ray givemeRandRay(const v2s &coord);
	///
	/// \brief next
	/// \param skip
	///
	void next(unsigned int skip = 1u);
	///
	/// \brief givemeNextRay
	/// \param imagen
	/// \param ang
	/// \return
	///
	Ray givemeNextRay(const ContactBuffer &imagen, scalar ang);
	///
	/// \brief givemeRandomRay
	/// \param coord
	/// \return
	///
	Ray givemeRandomRay(const v2s &coord);
	///
	/// \brief prop
	/// \return
	///
	std::shared_ptr<const ImageProperties> prop() const;
	///
	/// \brief setProp
	/// \param prop
	///
	void setProp(const std::shared_ptr<const ImageProperties> &prop);
	///
	/// \brief horizontalAperture
	/// \return
	///
	scalar horizontalAperture() const;
	///
	/// \brief setHorizontalAperture
	/// \param horizontalAperture
	///
	void setHorizontalAperture(scalar horizontalAperture);
	///
	/// \brief verticalAperture
	/// \return
	///
	scalar verticalAperture() const;
	///
	/// \brief setVerticalAperture
	/// \param verticalAperture
	///
	void setVerticalAperture(scalar verticalAperture);
	///
	/// \brief properties
	/// \return
	///
	std::shared_ptr<const ImageProperties> properties() const;
	///
	/// \brief setProperties
	/// \param properties
	///
	void setProperties(const std::shared_ptr<const ImageProperties> &properties);
	///
	/// \brief transform
	/// \return
	/// Camera-to-world matrix from the scene node.
	///
	Matrix44 transform() const;
	///
	/// \brief setTransform
	/// \param transform
	/// Camera-to-world. Primary rays are built in camera space (thin lens,
	/// apertures, the historical +Z look with a 45° XZ yaw) and then this
	/// matrix maps origin as a point and direction as a vector into world.
	///
	void setTransform(const Matrix44 &transform);
	scalar focusDistance() const { return m_focusDistance; }
	void setFocusDistance(scalar distance)
	{
		if (m_triplet) m_triplet->refocus(distance);
		m_focusDistance = distance;
	}
	///
	/// \brief cameraSpaceLook
	/// \return
	/// Unit look axis in camera space after the historical 45° XZ yaw
	/// (rotateX(pi/4) on +Z). The center-pixel world direction is this
	/// vector run through transformVector of the camera-to-world matrix.
	///
	v3s cameraSpaceLook() const;
	///
	/// \brief lookRay
	/// \return
	/// Pinhole ray along cameraSpaceLook, no film jitter and no lens. Same
	/// transformPoint path as ray() so the world direction is the camera-to-world
	/// matrix applied to that look axis.
	///
	Ray lookRay() const;
	///
	/// \brief pixelRadius
	/// \return
	///
	scalar pixelRadius() const;
	///
	/// \brief setPixelRadius
	/// \param pixelRadius
	///
	void setPixelRadius(const scalar &pixelRadius);
	scalar lensSize() const;
	bool thinLens() const { return m_thinLens; }
	void setThinLens(bool enabled) { m_thinLens = enabled; }
	void setLensSize(const scalar &lensSize);
	scalar focalLength() const;
	void setFocalLength(const scalar &focalLength);
	///
	/// \brief glow
	/// \return
	/// How much of the scattered ray is added to the thin-lens sample.
	scalar glow() const;
	void setGlow(scalar glow);
	///
	/// \brief glowSpread
	/// \return
	/// Scatter radius in radians.
	scalar glowSpread() const;
	void setGlowSpread(scalar glowSpread);
};

} // namespace vxCore
#endif // VXPXCAMERA
