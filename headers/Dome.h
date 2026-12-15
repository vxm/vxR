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
	Color sunIrradiance() const { return m_sunIrradiance; }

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
