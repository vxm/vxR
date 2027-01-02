#ifndef VXRENDERPROCESS_H
#define VXRENDERPROCESS_H

#include <atomic>
#include <cstdint>
#include <iosfwd>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "DetailSamples.h"
#include "ImageProperties.h"
#include "LightPaths.h"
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
	friend class StillCheckpoint;
	friend struct PixelReplay;
	std::string m_checkpointPath;
	std::string m_liveViewPath;
	std::uint64_t m_checkpointKey = 0;
	unsigned m_restoredPixels = 0;
	std::int64_t m_restoredNs = 0;
	///
	/// \brief m_properties
	///
	std::shared_ptr<const ImageProperties> m_properties;
	///
	/// \brief m_scene
	///
	Scene *m_scene = nullptr;
	///
	/// \brief m_nThreads
	///
	unsigned int m_nThreads;

	///
	/// \brief m_giMultiplier
	///
	scalar m_giMultiplier = 1.0;
	std::atomic<unsigned> m_completedPixels{0};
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
	/// Temporary OIDN output used only for display and compatibility exports.
	/// The sampled ContactBuffer always retains the original binary64 values.
	std::vector<float> m_filteredRgb;
	bool m_separatePaths = false;
	LightPathFilm m_paths;
	bool m_denoise{true};
	std::atomic<bool> m_stochasticGuides{false};
	///
	unsigned int m_samples = 1u;
	DetailSamples m_detail;
	scalar m_adaptiveTolerance = 0;
	std::atomic<std::uint64_t> m_primarySamples{0};
	std::atomic<unsigned> m_highlightPixels{0};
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
	bool m_stableSamples = false;
	bool m_pathRng = false;
	std::uint64_t m_seed = 0u;
	/// Balance-heuristic MIS for the dome sun and sky. On by default.
	bool m_mis = true;
	unsigned m_meshLightSamples = 1;
	bool m_splitGlass = false;
	bool m_manifold = false;
	bool m_caustics = false;
	std::vector<const Sphere *> m_glassTargets;
	std::atomic<std::int64_t> m_renderNs{0};
	int m_pathTraceFrame = 0;

	/// One worker owns all samples at each of the span's pixel addresses.
	std::pair<std::uint64_t, unsigned> renderSpan(unsigned begin, unsigned length,
		const Camera &camera, Sampler &sampler, unsigned stride);

	///
	/// \brief applyDenoise
	/// \return
	/// Filter an export copy, leaving the original radiance untouched.
	bool applyDenoise();

public:
	// constructor with imageproperties propagation
	RenderProcess(ImagePropertiesHandle &prop, unsigned int samples);

	// constructor with imageproperties propagation
	virtual ~RenderProcess() {}

	virtual Status::code execute();
	void setLiveView(const std::string &file) { m_liveViewPath = file; }
	void setCheckpoint(const std::string &file, std::uint64_t key)
	{
		m_checkpointPath = file;
		m_checkpointKey = key;
	}
	unsigned restoredPixels() const { return m_restoredPixels; }
	double restoredSeconds() const { return double(m_restoredNs) * 1e-9; }

	// void createBucketList(unsigned int samples);
	const unsigned char *generateImage();
	/// Unfiltered, scene-linear RGB master (height, width, 3), binary64.
	bool writeLinearNpy(std::ostream &out) const;
	bool writeLinearNpy(const std::string &path) const;
	void setDetailSamples(const DetailSamples &detail) { m_detail = detail; }
	void setLightPaths(bool enabled) { m_separatePaths = enabled; }
	bool writeLightPaths(const std::string &stem, std::vector<std::string> &written);
	///
	/// \brief writeLinearExr
	/// \param path
	/// \return
	/// Linear float OpenEXR, filtered when denoising is enabled.
	bool writeLinearExr(const std::string &path);
	///
	/// \brief setDenoise
	/// \param denoise
	/// When set, the linear plate is filtered after sampling, before the
	/// display grade.
	void setDenoise(bool denoise);
	///
	/// \brief setMis
	/// \param mis
	/// When set, dome sun and sky are shared by a BRDF sample, a sun-disk
	/// shadow ray, and a sky shadow ray. GGX uses only its BRDF sample when off.
	void setMis(bool mis);
	void setMeshLightSamples(unsigned count) { m_meshLightSamples = std::max(1u, count); }
	void setManifold(bool enabled) { m_manifold = enabled; }
	void setCaustics(bool enabled) { m_caustics = enabled; }
	void setSplitGlass(bool enabled) { m_splitGlass = enabled; }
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
	void setStableSamples(bool enabled) { m_stableSamples = enabled; }
	void setPathRng(bool enabled) { m_pathRng = enabled; }
	void setPathTraceFrame(int frame) { m_pathTraceFrame = frame; }
	///
	/// \brief renderSeconds
	/// Wall time from dispatch through completion of the last render worker.
	double renderSeconds() const;
	///
	/// \brief activeThreads
	/// Render workers, limited by the number of pixels.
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
	void setAdaptiveTolerance(scalar value) { m_adaptiveTolerance = value; }
	unsigned highlightPixels() const { return m_highlightPixels.load(); }
	std::uint64_t primarySamples() const { return m_primarySamples.load(); }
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
	/// \param shadingNormal Optional first-hit normal for the denoiser.
	/// \param shadingAlbedo Optional first-hit linear base color for the denoiser.
	/// \return
	///
	Color computeEnergyAndColor(const Ray &ray, Collision &col,
								unsigned int bounces, v3s *shadingNormal = nullptr,
								Color *shadingAlbedo = nullptr, bool deferMiss = false,
								const Visible *medium = nullptr, CameraPaths *paths = nullptr,
								v3s *arrival = nullptr);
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
	Color shadeHit(const Ray &ray, const Collision &col, unsigned int bounces,
				   v3s *shadingNormal = nullptr, Color *shadingAlbedo = nullptr,
				   const Visible *medium = nullptr, CameraPaths *paths = nullptr);
	Color integrateGgx(const Ray &ray, const Collision &col, const Shader &shader,
					   unsigned int bounces, const GgxBrdf &brdf, const v3s *transmitted = nullptr,
					   CameraPaths *paths = nullptr);
	Color shadeGgx(const Ray &ray, const Collision &col, const Shader &shader,
				   unsigned int bounces, v3s *shadingNormal, Color *shadingAlbedo, CameraPaths *paths);
	/// A null wall means a thin gap in the current medium. A polished solid
	/// changes the medium only on transmission across its outer boundary.
	Color shadeDielectric(const Ray &ray, const Collision &col, const Shader &shader,
						  unsigned int bounces, const Visible *wall, const Visible *medium, CameraPaths *paths);
	/// One sun-disk sample and, when a BRDF sample is also drawn, one
	/// sky sample. Returns the estimator before albedo.
	Color domeNextEvent(const Ray &ray, const Collision &col,
						bool brdfPartner, const Color &skyTint) const;
	Color connectDome(const v3s &origin, const v3s &normal, bool sunStrategy,
					  bool brdfPartner, const Color &skyTint) const;
	/// Le * w_brdf for a cosine sample that hit the dome.
	Color weightDomeSample(const v3s &normal, const v3s &dir,
						   const v3s &arrival, const Color &le) const;
};

#endif // VXRENDERPROCESS_H
}
