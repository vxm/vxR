#ifndef VXDOME_H
#define VXDOME_H

#include "Image.h"
#include "Ray.h"
#include "Collision.h"
namespace vxCore {


class Dome
{
	// Visual image domm
	ImageHandle m_image;

	// Light image domm
	ImageHandle m_lightImage;

	scalar m_radius{5000.8};

	// Multiplier applied to the light image samples only (not to the
	// visible background).
	scalar m_intensity{1.0};

	// Per sample ceiling for the light image (largest channel). The sun
	// disk of an HDR sky is thousands of times brighter than the sky and
	// makes a few random samples burn. 0 disables the ceiling.
	scalar m_lightClamp{0.0};

	bool m_hasSun{false};
	v3s m_sunDir{0.0, 1.0, 0.0};
	Color m_sunIrradiance{0.0, 0.0, 0.0, 1.0};
	/// Steradians of the detected disk. 0 when there is no sun.
	scalar m_sunSolidAngle{0.0};
	/// When set, the direct sun term is the MIS shadow ray, not E*N·L.
	bool m_useMis{false};
	SkyDistribution m_sky;
	scalar m_sinYaw{0}, m_cosYaw{1};
	v3s m_sourceSun{0, 1, 0};
	v3s toWorld(const v3s &d) const;
	v3s toMap(const v3s &d) const;
	
public:
	///
	/// \brief vxDome
	///
	Dome() = default;
	///
	/// \brief vxDome
	/// \param env
	///
	Dome(ImageHandle env);
	///
	/// \brief gain
	/// \return 
	///
	scalar gain() const;
	///
	/// \brief setGain
	/// \param gain
	///
	void setGain(const scalar &gain);
	///
	/// \brief gamma
	/// \return 
	///
	scalar gamma() const;
	///
	/// \brief setGamma
	/// \param gamma
	///
	void setGamma(const scalar &gamma);
	///
	/// \brief radius
	/// \return 
	///
	scalar radius() const;
	///
	/// \brief setRadius
	/// \param radius
	///
	void setRadius(const scalar &radius);
	///
	/// \brief intensity
	/// \return multiplier of the light image samples.
	///
	scalar intensity() const;
	void setIntensity(const scalar &intensity);
	///
	/// \brief lightClamp
	/// \return max radiance for one light sample, 0 means no clamp.
	///
	scalar lightClamp() const;
	void setLightClamp(const scalar &lightClamp);
	///
	/// \brief lightImage
	/// \return 
	///
	ImageHandle lightImage() const;
	///
	/// \brief setLightImage
	/// \param lightImage
	///
	void setLightImage(const ImageHandle &lightImage);
	///
	/// \brief computeLight
	/// \param ray
	/// \param collide
	/// \return 
	///
	int computeLight(const Ray &ray, Collision &collide) const;
	///
	/// \brief prepareSun
	/// Finds the sun disk in the light image and stores its direction.
	void prepareSun();
	/// Called before worker threads start. Reuse the table across frames.
	void prepareSky();
	const SkyDistribution &sky() const { return m_sky; }
	/// Rotate both environment maps and their sampling distributions about +Y.
	void setYawDegrees(scalar degrees);
	v3s sampleSky(const v3s &normal) const;
	scalar skyPdf(const v3s &dir, const v3s &normal) const;
	///
	/// \brief hasSun
	/// \return
	///
	bool hasSun() const { return m_hasSun; }
	///
	/// \brief sunDirection
	/// \return
	/// Direction from the scene toward the sun.
	v3s sunDirection() const { return m_sunDir; }
	///
	/// \brief sunIrradiance
	/// \return
	/// Light on a surface facing the sun, after intensity and lightClamp.
	/// This is the integral of radiance over the disk, not a per-pixel value.
	Color sunIrradiance() const { return m_sunIrradiance; }
	///
	/// \brief sunSolidAngle
	/// \return
	/// Steradians of the detected disk, 0 when hasSun() is false.
	scalar sunSolidAngle() const { return m_sunSolidAngle; }
	///
	/// \brief sunDiskRadiance
	/// \return
	/// sunIrradiance() / Ω. Constant over the cone the sun strategy samples,
	/// so the cone's power is the detected integral.
	Color sunDiskRadiance() const;
	///
	/// \brief sunPdf
	/// \param dir
	/// \param normal
	/// \return
	/// 1/Ω when dir is inside the disk and the sun faces normal, otherwise 0.
	scalar sunPdf(const v3s &dir, const v3s &normal) const;
	// Geometric disk membership at infinity, independent of which
	// sampling strategies were active at the receiver.
	bool onSun(const v3s &direction) const;
	///
	/// \brief lightRadiance
	/// \param dir
	/// \return
	/// Light-image radiance. intensity and lightClamp match computeLight.
	Color lightRadiance(const v3s &dir) const;
	///
	/// \brief setUseMis
	/// When set, Lambert does not add the unweighted sun shadow ray.
	void setUseMis(bool enabled) { m_useMis = enabled; }
	///
	/// \brief useMis
	/// \return
	///
	bool useMis() const { return m_useMis; }

	///
	/// \brief throwRay
	/// \return
	/// Always true. The dome is a background, not a surface the ray can miss.
	bool throwRay(const Ray &) const;
	///
	/// \brief throwRay
	/// \param ray
	/// \param collide
	/// \return
	/// Writes the visible environment color. The sample is not clamped.
	int throwRay(const Ray &ray, Collision &collide) const;
	///
	/// \brief hasCollision
	/// \return
	/// Always true. This does not test scene geometry.
	bool hasCollision(const Ray &) const;
};

using vxDomeHandle = std::shared_ptr<Dome>;

}
#endif // VXDOM_H
