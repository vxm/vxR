#ifndef VXGGX_H
#define VXGGX_H

#include "Color.h"
#include <cstdint>
#include <optional>

namespace vxCore
{

class Visible;
class Conductor;
struct PatinaReflectance;
struct MineralOptics;
struct SandStain;
struct ProjectedLobes;

struct GgxMaterial
{
	static constexpr unsigned maxOctaves = 8;

	scalar roughness = 0.5;
	scalar metallic = 0.0;
	scalar ior = 1.5;
	scalar roughnessVariation = 0;
	scalar roughnessScale = 0.1;
	unsigned roughnessOctaves = 4;
	std::uint32_t roughnessSeed = 0;
	scalar bumpStrength = 0;
	scalar bumpScale = 0.025;
	unsigned bumpOctaves = 3;
	std::uint32_t bumpSeed = 0;
	scalar albedoVariation = 0;
	scalar albedoScale = 0.1;
	unsigned albedoOctaves = 4;
	std::uint32_t albedoSeed = 0;
	std::optional<Color> albedoColor;
	scalar curvatureStrength = 0;
	scalar curvatureScale = 0.02;
	scalar curvatureVariation = 0;
	scalar curvatureRoughness = 0.2;
	scalar curvatureMetallic = 0;
	std::optional<Color> edgeColor, cavityColor;
	/// Shared immutable profile for the metallic fraction only.
	const Conductor *conductor = nullptr;

	bool multipleScattering = false;
	scalar anisotropy = 0;
	scalar anisotropyRotation = 0; // degrees about the shading normal

	scalar subsurfaceMeanFreePath = 0; // world units, zero keeps the local base
	const MineralOptics *subsurfaceOptics = nullptr;
	bool hasSubsurface() const { return subsurfaceOptics || subsurfaceMeanFreePath > 0; }

	bool roughBoundary = false;
	bool subsurfaceGuides = false;
	bool subsurfaceSandReturn = false;
	scalar subsurfaceAnisotropy = 0;
	scalar subsurfaceDensityVariation = 0;
	scalar subsurfaceAbsorptionVariation = 0;
	scalar subsurfaceVeinStretch = 1; // aspect ratio along material Y
	scalar subsurfaceVeinWidth = 0; // normalized noise bandwidth, zero disables seams
	std::optional<Color> subsurfaceVeinColor; // single-scatter albedo in seam centres
	scalar subsurfaceScale = 0.05;
	std::uint32_t subsurfaceSeed = 0;
	scalar diffuseSigma = 0; // Oren-Nayar RMS slope angle in radians
	// Dry granular surface. All three lengths are in material coordinates.
	scalar sandGrainSize = 0;
	scalar sandGrainRadius = 0;
	scalar sandScatterDistance = 0;
	const MineralOptics *sandOptics = nullptr;
	const SandStain *sandStain = nullptr;
	bool sandSurfaceTransport = false;
	scalar sandQuartzFraction = 0.38;
	scalar sandRelief = 0.32;
	std::uint32_t sandSeed = 0;
	// Weathering amount on the remaining measured copper area, in [0,1].
	scalar copperPatina = 0;
	const PatinaReflectance *patinaSpectrum = nullptr;
	bool hasSand() const { return sandGrainSize > 0; }
	scalar interfaceIor() const;
	Color sandPigmentAt(const v3s &point, const Color &base) const;
	scalar mediumField(const v3s &point) const;

	bool hasCurvature() const { return curvatureStrength > 0 && curvatureScale > 0; }

	/// Perceptual roughness at a point in the object's material coordinates.
	scalar roughnessAt(const v3s &point) const;
	bool hasBump() const { return bumpStrength > 0 && bumpScale > 0; }
	/// Gradient of the procedural height field in material coordinates.
	v3s bumpGradient(const v3s &point) const;
	bool hasAlbedoVariation() const { return albedoVariation > 0 && albedoScale > 0; }
	/// Linear base reflectance in material coordinates. An optional second
	/// pigment gives colored patches instead of varying brightness alone.
	/// Optionally reuse the signed noise field for uneven edge wear.
	Color albedoAt(const v3s &point, const Color &base, scalar *noise = nullptr) const;
};

/// Opaque GGX with optional anisotropy at one surface hit. View and light point away
/// from the surface. The normal is oriented toward the viewer.
class GgxBrdf
{
public:
	struct Evaluation
	{
		Color projected{}; // Full BRDF times N.L, including the diffuse base.
		scalar pdf = 0;    // Density of the mixture in solid angle.
	};

	struct Sample
	{
		v3s direction = v3s::zero;
		bool specular = false;
	};

	enum class Lobes { Surface, InterfaceOnly };
	/// Position and directions are world space. With no object, as for a
	/// plane, world coordinates are also used for procedural textures.
	GgxBrdf(const GgxMaterial &material, const Color &base, const v3s &normal,
			const v3s &view, const v3s &position = v3s::zero,
			const Visible *object = nullptr, scalar curvatureMask = 0,
			const v3s *geometricNormal = nullptr, Lobes lobes = Lobes::Surface);
	// Boundary directions use an exterior-facing frame. At exit the view
	// is the direction of travel from the medium towards the exterior.
	static scalar dielectricFresnel(scalar cosine, scalar etaIOverT, scalar &transmittedCosine);
	struct BoundarySample
	{
		v3s direction = v3s::zero;
		scalar weight = 0;
		bool reflected = false;
	};
	/// Ordinary entry integrates reflection separately. In an enclosed air
	/// gap sample both branches, with Fresnel as the branch probability.
	enum class EntryMode { Split, SampleFresnel };
	// Buried paths can sample a mineral on the outside. The exterior
	// light estimator in evaluate() still assumes air.
	BoundarySample enter(EntryMode mode = EntryMode::Split, scalar outsideIor = 1) const;
	BoundarySample sampleExit(scalar outsideIor = 1) const;
	void setExit() { m_exit = true; }
	bool indexMatched() const { return m_matched; }
	bool matchedExit() const { return m_exit && m_matched; }
	static GgxBrdf diffuseExit(const v3s &normal, scalar ior);
	scalar transmission() const { return 1 - fresnel(m_nv).r(); }
	v3s rayOrigin(const v3s &position) const;
	/// Bumps affect shading only. Offset rays along the original hit normal.
	const v3s &normal() const { return m_n; }
	const v3s &surfaceNormal() const { return m_surfaceN; }
	const Color &albedo() const { return m_albedo; }
	bool valid() const { return m_nv > 0; }

	/// The same evaluation is used for light and BRDF samples.
	Evaluation evaluate(const v3s &unitLight, ProjectedLobes *lobes = nullptr) const;
	/// A direction below the surface is a zero contribution. Never resample it.
	Sample sample() const;

private:
	v3s sampleFacet() const;
	scalar distribution(const v3s &h) const;
	scalar maskingRatio(const v3s &w, scalar cosine) const;
	scalar m_ior = 0;
	bool m_exit = false;
	Color fresnel(scalar cosine) const;
	const Conductor *m_conductor = nullptr;
	scalar m_metal = 0;
	v3s m_surfaceN, m_n, m_v;
	Color m_albedo, m_f0, m_diffuse;
	Color m_deposit{0, 0, 0, 0}; // Area-weighted reflectance outside the dielectric interface.
	scalar m_nv = 0, m_alpha = 0, m_viewRoot = 0;
	scalar m_diffuseA = 1, m_diffuseB = 0;
	scalar m_specularProbability = 0;
	scalar m_f90 = 1;
	v3s m_tangent, m_bitangent;
	scalar m_ax = 0, m_ay = 0;
	scalar smithRoot(const v3s &w, scalar cosine) const;
	Color m_multiple;
	bool m_compensate = false;
	bool m_matched = false;
};

} // namespace vxCore
#endif
