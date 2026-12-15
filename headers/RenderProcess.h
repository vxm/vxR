#ifndef VXRENDERPROCESS_H
#define VXRENDERPROCESS_H

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "ImageProperties.h"
#include "Process.h"
#include "Scene.h"
#include "SceneParser.h"
#include "Status.h"
#include "imageData.h"
namespace vxCompute
{

using namespace vxCore;

/* This class performs the render.
 * it takes a scene, with at least one light, one camera
 * a geometry and performs the render, storing the results
 * in a vxContactBuffer
 */

class RenderProcess : public Process
{
private:
	///
	/// \brief m_properties
	///
	std::shared_ptr<const ImageProperties> m_properties;
	///
	/// \brief m_scene
	///
	Scene *m_scene = nullptr;
	///
	/// \brief m_finished
	///
	std::atomic_bool m_finished;
	///
	/// \brief m_nThreads
	///
	unsigned int m_nThreads;

	///
	/// \brief m_giMultiplier
	///
	scalar m_giMultiplier = 1.0;
	///
	/// \brief m_progress
	///
	std::atomic<scalar> m_progress{0.0};
	///
	/// \brief m_imageData
	///
	ImageData m_imageData;
	///
	/// \brief m_contactBuffer
	///
	ContactBuffer m_contactBuffer;
	/// First-hit surface color and world normal, averaged like the beauty.
	/// Empty unless denoising is on.
	std::vector<Color> m_albedo;
	std::vector<v3s> m_normal;
	bool m_denoise{true};
	///
	unsigned int m_samples = 1u;
	///
	/// \brief m_c_invSamples
	///
	scalar m_c_invSamples = scalar(1.0) / scalar(m_samples);
	///
	/// \brief m_rayDepth
	///
	unsigned int m_rayDepth = 0u;
	///
	/// \brief m_seeded
	/// When set every pixel draws its random numbers from a generator seeded
	/// with (m_seed, pixel id), so the render is reproducible and does not
	/// depend on the number of threads.
	bool m_seeded = false;
	std::uint64_t m_seed = 0u;
	/// Balance-heuristic MIS for the dome sun and sky. On by default.
	bool m_mis = true;
	///
	/// \brief m_renderBegin
	/// Wall clock of the render and the moment (ns since m_renderBegin)
	/// the last thread finished.
	std::chrono::steady_clock::time_point m_renderBegin;
	std::atomic<std::int64_t> m_renderEndNs{0};

	///
	/// \brief applyDenoise
	/// \return
	/// Replaces the linear plate with the denoised one.
	bool applyDenoise();

public:
	// constructor with imageproperties propagation
	RenderProcess(ImagePropertiesHandle &prop, unsigned int samples);

	// constructor with imageproperties propagation
	virtual ~RenderProcess() {}

	virtual Status::code execute();

	///
	/// \brief render
	/// \param by
	/// \param offset
	/// \return
	///
	Status::code render(unsigned int by = 1u, unsigned int offset = 0u);

	// void createBucketList(unsigned int samples);
	const unsigned char *generateImage();
	///
	/// \brief writeLinearExr
	/// \param path
	/// \return
	/// Writes the sample buffer as linear float OpenEXR, before the display grade.
	bool writeLinearExr(const std::string &path) const;
	///
	/// \brief setDenoise
	/// \param denoise
	/// When set, the linear plate is filtered after sampling, before the
	/// display grade.
	void setDenoise(bool denoise);
	///
	/// \brief setMis
	/// \param mis
	/// When set, dome sun and sky are shared by a cosine BRDF sample, a sun-disk
	/// shadow ray, and a sky shadow ray. Off keeps the unweighted
	/// GI ray and the E*N·L sun.
	void setMis(bool mis);
	///
	/// \brief mis
	/// \return
	///
	bool mis() const { return m_mis; }
	///
	/// \brief denoise
	/// \return
	///
	bool denoise() const { return m_denoise; }
	///
	/// \brief setDatabase
	/// \return
	///
	Status setDatabase(std::shared_ptr<SceneParser>);
	///
	/// \brief setImageProperties
	/// \param imageProperties
	///
	void
	setImageProperties(std::shared_ptr<const ImageProperties> imageProperties);
	///
	/// \brief imageProperties
	/// \return
	///
	std::shared_ptr<const ImageProperties> imageProperties() const;
	///
	/// \brief setScene
	/// \param scene
	///
	void setScene(Scene *scene);
	///
	/// \brief scene
	/// \return
	///
	Scene *scene() const;
	///
	/// \brief setNMaxThreads
	/// \param nMaxThreads
	///
	void setNMaxThreads(unsigned int nMaxThreads);
	///
	/// \brief setSeed
	/// Makes the render reproducible.
	void setSeed(std::uint64_t seed);
	///
	/// \brief renderSeconds
	/// Seconds from the start of execute() to the end of the last render
	/// thread. Unlike execute() it does not include the progress polling sleep.
	double renderSeconds() const;
	///
	/// \brief activeThreads
	/// Threads execute() really starts: nMaxThreads(), or 1 in the Debug
	/// build where the render runs on the calling thread.
	unsigned activeThreads() const;
	///
	/// \brief nMaxThreads
	/// \return
	///
	unsigned int nMaxThreads() const;
	///
	/// \brief progress
	/// \return
	///
	scalar progress() const;
	///
	/// \brief visSamples
	/// \return
	///
	unsigned int visSamples() const;
	///
	/// \brief setVisSamples
	/// \param visSamples
	///
	void setVisSamples(unsigned int visSamples);
	///
	/// \brief rayDepth
	/// \return
	///
	unsigned int rayDepth() const;
	///
	/// \brief setRayDepth
	/// \param rayDepth
	///
	void setRayDepth(unsigned int rayDepth);
	///
	/// \brief giMultiplier
	/// \return
	///
	scalar giMultiplier() const;
	///
	/// \brief setGIMultiplier
	/// \param giMultiplier
	///
	void setGIMultiplier(const scalar &giMultiplier);
	///
	/// \brief samples
	/// \return
	///
	unsigned int samples() const;
	///
	/// \brief setSamples
	/// \param samples
	///
	void setSamples(unsigned int samples);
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
	/// \brief computeEnergyAndColor
	/// \param ray
	/// \param col
	/// \return
	///
	Color computeEnergyAndColor(const Ray &ray, Collision &col,
								unsigned int bounces);
	///
	/// \brief computeReflection
	/// \param iter
	/// \param ray
	/// \param col
	/// \return
	///
	Color computeReflection(const Ray &ray, const Collision &col,
							unsigned int bounces);
	///
	/// \brief computeGI
	/// \param iter
	/// \param ray
	/// \param col
	/// \return
	///
	/// weightDome mixes this sample with the light strategies when the ray
	/// hits the dome. Off keeps the unweighted cosine sample.
	Color computeGI(const Ray &ray, const Collision &col, unsigned int bounces,
					bool weightDome);
	///
	/// \brief computeRefraction
	/// One refracted ray. Index of refraction is 1.5. A total internal
	/// reflection falls back to a mirror ray.
	///
	Color computeRefraction(const Ray &ray, const Collision &col,
							unsigned int bounces);
	///
	/// \brief computeSubsurface
	/// One ray started inside the surface, at sscRadius along the inward
	/// normal, so it leaves through some other point of the same object.
	///
	Color computeSubsurface(const Ray &ray, const Collision &col,
							unsigned int bounces);
	///
	/// \brief getShader
	/// \param col
	/// \return
	/// Gets the proper shader, either stored in geometry
	/// or scene default.
	Shader *getShader(const Collision &col);

private:
	void applyMisFlag();
	/// One sun-disk sample and, when a BRDF sample is also drawn, one
	/// sky sample. Returns the estimator before albedo.
	Color domeNextEvent(const Ray &ray, const Collision &col,
						bool brdfPartner, const Color &skyTint) const;
	Color connectDome(const v3s &origin, const v3s &normal, bool sunStrategy,
					  bool brdfPartner, const Color &skyTint) const;
	/// Le * w_brdf for a cosine sample that hit the dome.
	Color weightDomeSample(const v3s &normal, const v3s &dir,
						   const Color &le) const;
};

#endif // VXRENDERPROCESS_H
}
