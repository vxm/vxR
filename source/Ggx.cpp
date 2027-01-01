#include "Ggx.h"
#include "SandPacking.h"
#include "SpectralPath.h"
#include "LightPaths.h"
#include "Conductor.h"
#include "Mis.h"
#include "visible.h"

#include <algorithm>
#include <cmath>
#include <limits>

using namespace vxCore;

namespace
{
scalar saturate(scalar x)
{
	return std::clamp(x, scalar(0), scalar(1));
}

// Directional escape deficit for a perfectly reflecting Smith GGX surface.
// Integrate the same visible-normal proposal as sample(), with deterministic
// midpoint quadrature on the spherical cap. No render RNG or worker state.
struct EscapeTable
{
	static constexpr int N = 64;
	scalar loss[N + 1][N + 1]{}, mean[N + 1]{};

	EscapeTable()
	{
		constexpr int nz = 192, np = 64;
		scalar cosPhi[np];
		for (int i = 0; i < np; ++i)
			cosPhi[i] = std::cos(MU::PI * (i + .5) / np);
		for (int a = 1; a <= N; ++a)
		{
			const scalar alpha = scalar(a) / N, aa = alpha * alpha;
			for (int j = 1; j <= N; ++j)
			{
				const scalar v = scalar(j) / N, x = std::sqrt(1 - v * v);
				const scalar root = std::sqrt(aa + (1 - aa) * v * v);
				const scalar vx = alpha * x / root, vz = v / root;
				scalar sum = 0;
				for (int k = 0; k < nz; ++k)
				{
					const scalar z = (1 + vz) * (k + .5) / nz - vz;
					const scalar r = std::sqrt(1 - z * z), hz = z + vz;
					for (scalar c : cosPhi)
					{
						const scalar hx = alpha * (vx + r * c);
						const scalar norm2 = hx * hx + aa * r * r * (1 - c * c) + hz * hz;
						const scalar l = 2 * (x * hx + v * hz) * hz / norm2 - v;
						// Reflections below the horizon lose all energy. Otherwise
						// the escaping fraction is correlated G2 / G1(view).
						if (l <= 0)
							sum += 1;
						else
						{
							const scalar lightRoot = std::sqrt(aa + (1 - aa) * l * l);
							sum += v * (lightRoot - l) / (l * root + v * lightRoot);
						}
					}
				}
				loss[a][j] = sum / (nz * np);
				// Exact cosine-weighted integral of the piecewise linear row.
				mean[a] += ((3*j - 2) * loss[a][j-1] + (3*j - 1) * loss[a][j]) / (3*N*N);
			}
		}
	}

	scalar at(scalar alpha, scalar mu) const
	{
		auto row = [&](int i) { return interpolate(loss[i], mu); };
		const int i = std::min(int(alpha * N), N - 1);
		return row(i) + (row(i+1) - row(i)) * (alpha * N - i);
	}

	static scalar interpolate(const scalar *values, scalar x)
	{
		const int i = std::min(int(x * N), N - 1);
		return values[i] + (values[i+1] - values[i]) * (x * N - i);
	}
};

const EscapeTable &escapeTable()
{
	static const EscapeTable table;
	return table;
}

// Kulla–Conty approximation, summed independently for each RGB channel.
Color multipleWeight(const Color &average, scalar deficit)
{
	auto channel = [deficit](scalar f) {
		return f * f * (1 - deficit) / (1 - f * deficit);
	};
	return {channel(average.r()), channel(average.g()), channel(average.b()), 1};
}

Color mixPigment(const Color &base, const Color &pigment, scalar amount)
{
	const auto mix = [amount](scalar a, scalar b) {
		// Weighted endpoints retain a very dark pigment at full coverage.
		return a == b ? a : saturate(MU::lerp(a, saturate(b), amount));
	};
	return {mix(base.r(), pigment.r()), mix(base.g(), pigment.g()),
			mix(base.b(), pigment.b()), 1};
}

scalar schlickWeight(scalar cosine)
{
	const scalar x = 1 - saturate(cosine);
	return x * x * x * x * x;
}

scalar luminance(const Color &c)
{
	return 0.2126 * c.r() + 0.7152 * c.g() + 0.0722 * c.b();
}

bool inNoiseRange(const v3s &p)
{
	// noise3 interpolates integer lattice corners, including floor(x)+1.
	// Very distant plane hits or tiny scales can exceed that range.
	constexpr scalar limit = std::numeric_limits<int>::max();
	return std::abs(p.x()) < limit && std::abs(p.y()) < limit && std::abs(p.z()) < limit;
}

// Rotate the lattice between octaves so their grid lines do not coincide.
v3s rotateOctave(const v3s &p, scalar frequency)
{
	return SandPacking::rotate(p, frequency);
}

// The transpose brings the gradient back into the previous octave's frame.
v3s unrotateGradient(const v3s &g)
{
	return SandPacking::unrotate(g);
}

v3s bumpedNormal(const v3s &n, const v3s &view, const v3s &gradient,
				 const Visible *object)
{
	// Only the tangential derivative tilts the surface. Do this in material
	// space, then use the normal transform even for nonuniform mesh scales.
	const v3s local = object ? object->materialNormal(n) : n;
	if (!(local.length() > 0))
		return n;
	const v3s axis = local.unit();
	const v3s tilted = axis - (gradient - axis * gradient.dot(axis));
	const v3s world = object ? object->worldNormal(tilted) : tilted;
	const scalar up = world.dot(n);
	if (!(up > 0))
		return n;

	// Keep the slope below half the view cosine so even the mirror direction
	// stays above the original surface as the view approaches the silhouette.
	const v3s slope = world / up - n;
	const scalar limit = 0.45 * n.dot(view);
	const scalar length = slope.length();
	return (n + (length > limit ? slope * (limit / length) : slope)).unit();
}
// A jittered cellular field fixes each grain to the object, independently
// of camera, lighting, sample count, and the renderer's random streams.
void drySand(const GgxMaterial &material, const v3s &point, Color &pigment,
			 scalar &roughness, v3s &slope)
{
	auto p = rotateOctave(point / material.sandGrainSize, 1);
	if (!inNoiseRange(p)) return;
	// Slowly varying packing breaks up regular rows of neighbouring cells.
	// Evaluate all three offsets at the original coordinate.
	const auto packing = [&](std::uint32_t lane) {
		return MU::noise3(p.x()*.22, p.y()*.22, p.z()*.22, material.sandSeed ^ lane) - .5;
	};
	p = p + v3s(packing(3943), packing(113), packing(2861)) * 1.48;
	if (!inNoiseRange(p)) return;
	const int ix = int(std::floor(p.x())), iy = int(std::floor(p.y())), iz = int(std::floor(p.z()));
	scalar nearest = 4, second = 4;
	std::uint32_t grain = 0;
	v3s offset;
	// Centres lie in [0.3,0.7]^3. The home site is at most sqrt(3)*0.7
	// away. An unvisited site is at least 1.3 away, so cannot influence
	// either the winner or the narrow 0.08-wide transition at an edge.
	for (int dz = -1; dz <= 1; ++dz)
		for (int dy = -1; dy <= 1; ++dy)
			for (int dx = -1; dx <= 1; ++dx)
			{
				const int x = ix + dx, y = iy + dy, z = iz + dz;
				const auto id = SandPacking::site(x, y, z, material.sandSeed);
				auto centre = [&](unsigned shift) { return SandPacking::jitter(id, shift); };
				const v3s delta(p.x()-x-centre(0), p.y()-y-centre(10), p.z()-z-centre(20));
				const scalar distance2 = delta.dot(delta);
				if (distance2 < nearest)
				{
					second = nearest;
					nearest = distance2;
					offset = delta;
					grain = id;
				}
				else if (distance2 < second)
					second = distance2;
			}
	const auto unit = [&](std::uint32_t tag) {
		return SandPacking::grainHash(grain ^ tag) / 4294967296.0;
	};
	const bool quartz = unit(11) < material.sandQuartzFraction;
	const scalar tone = unit(23);
	const scalar joint = 1 - saturate((std::sqrt(second)-std::sqrt(nearest)) / .08);
	// Pale cleaved crystals, warm abraded grains and sparse dark inclusions.
	// Change reflectance and the GGX width before constructing the proposal.
	if (quartz)
		pigment = mixPigment(pigment, Color(.9, .88, .82, 1), .24 + .58*tone);
	else
		pigment *= tone < .065 ? .26 : .52 + .48*tone;
	pigment *= 1 - .20*joint*material.sandRelief;
	pigment.setA(1);
	roughness = saturate(roughness * (quartz ? .30 + .30*unit(37) : .86 + .45*unit(37)) + .08*joint);
	// A quartz cell has a coherent facet. Rounded grains roll off at
	// their edges. Transform slopes back from the rotated material frame.
	const v3s facet(2*unit(47)-1, 2*unit(53)-1, 2*unit(61)-1);
	slope = unrotateGradient(facet * (quartz ? .85 : .32) - offset * (quartz ? .2 : 1.35))
			* material.sandRelief;
}

// A signed, normalized field. Keep the strength inside the division so
// existing roughness patterns retain their original rounding.
scalar variation(v3s p, unsigned octaves, std::uint32_t seed, scalar strength)
{
	const unsigned layers = std::clamp(octaves, 1u, GgxMaterial::maxOctaves);
	scalar sum = 0, weight = 1, total = 0;
	for (unsigned i = 0; i < layers; ++i)
	{
		if (!inNoiseRange(p))
			break;

		const auto layerSeed = seed ^ (0x9e3779b9u * (i + 1));
		sum += weight * (2 * MU::noise3(p.x(), p.y(), p.z(), layerSeed) - 1);
		total += weight;
		weight *= 0.65;
		p = rotateOctave(p, 2);
	}
	return total > 0 ? strength * sum / total : 0;
}

// Both finishes share the same weathering field and effective GGX width.
// The measured finish reserves the converted area for a separate response.
void ageCopper(const GgxMaterial &material, const v3s &point, scalar curvature,
			   Color &pigment, scalar &metal, scalar &roughness, Color &deposit)
{
	const v3s p = point / material.albedoScale;
	const auto seed = material.albedoSeed;
	const auto layers = material.albedoOctaves;
	// Use material Y for runoff. No view-dependent terms or random draws.
	const scalar broad = variation(p * .38, layers, seed ^ 0xda23fb45u, 1);
	const scalar streaks = variation({p.x(), .18*p.y(), p.z()}, layers, seed ^ 0x62cd9431u, 1);
	const scalar speckle = variation(p * 5.5, 3, seed ^ 0x10ebeae9u, 1);
	const scalar wear = saturate(material.curvatureStrength) * std::clamp(curvature, -1., 1.);
	const scalar exposure = material.copperPatina *
		std::max(0., 1 + 1.18*broad + .64*streaks + .39*speckle - .84*wear);
	auto transition = [](scalar x) {
		const scalar t = saturate(x);
		return t*t*(3-2*t);
	};
	const scalar coverage = transition((exposure-.14)/.59);
	if (!(coverage > 0)) return;
	const scalar green = transition((exposure-.72)/.36);
	const scalar converted = metal * coverage;
	metal -= converted;
	const scalar width = .56 + .16*green + .075*speckle;
	roughness += converted * std::max(0., width - roughness);
	if (const auto *s = material.patinaSpectrum)
	{
		// Retain the measurement's absolute scale, including at full coverage.
		deposit = mixPigment(s->cuprite, s->malachite, green) * converted;
		return;
	}
	const Color oxide = mixPigment(Color(.089, .032, .013, 1),
									Color(.058, .234, .184, 1), green);
	// Preserve the authored dielectric fraction when the surface was
	// already a mixture, including the deposits from the curvature mask.
	const scalar dielectric = 1 - metal;
	if (dielectric > 0)
		pigment = mixPigment(pigment, oxide * (1 + .38*speckle), saturate(converted / dielectric));
}
} // namespace

scalar GgxMaterial::mediumField(const v3s &point) const
{
	// Bounded material-space noise keeps the extinction majorant valid.
	const auto local = subsurfaceVeinWidth > 0 && subsurfaceVeinStretch != 1
		? v3s(point.x(), point.y() / subsurfaceVeinStretch, point.z()) : point;
	const auto p = rotateOctave(local / subsurfaceScale, 1) + v3s(0.31, 0.71, 0.53);
	const scalar field = std::clamp(variation(p, 3, subsurfaceSeed, 1.8), -1.0, 1.0);
	if (subsurfaceVeinWidth <= 0)
		return field;
	// Continuous seams along the zero set. The surrounding stone retains
	// its base coefficients and the existing tracking bound stays valid.
	const scalar t = std::min(1.0, std::abs(field) / subsurfaceVeinWidth);
	return t * t * (3 - 2 * t) - 1;
}

scalar GgxMaterial::roughnessAt(const v3s &point) const
{
	const scalar base = saturate(roughness);
	if (!(roughnessVariation > 0 && roughnessScale > 0))
		return base;
	return saturate(base + variation(point / roughnessScale, roughnessOctaves,
									roughnessSeed, saturate(roughnessVariation)));
}

Color GgxMaterial::albedoAt(const v3s &point, const Color &base, scalar *noise) const
{
	const Color rgb(saturate(base.r()), saturate(base.g()), saturate(base.b()), 1);
	if (noise)
		*noise = 0;
	if (!(albedoScale > 0) || (!noise && !hasAlbedoVariation()))
		return rgb;

	// Rotate the first octave too, so the axes of the pigment pattern do
	// not line up with the object axes or the roughness lattice.
	const v3s p = rotateOctave(point / albedoScale, 1) + v3s(0.23, 0.47, 0.61);
	const scalar field = variation(p, albedoOctaves, albedoSeed, 1);
	if (noise)
		*noise = field;
	if (!hasAlbedoVariation())
		return rgb;
	const scalar strength = saturate(albedoVariation);
	if (albedoColor)
	{
		// Keep the original pigment in the valleys. Smoothly introduce the
		// second pigment on the peaks, with a single mask for all channels.
		if (field <= 0)
			return rgb;
		const scalar t = saturate(2 * field);
		const scalar amount = strength * saturate(t * t * (3 - 2 * t));
		return mixPigment(rgb, *albedoColor, amount);
	}

	// One gain preserves hue, even when the brightest channel reaches 1.
	const scalar peak = std::max({rgb.r(), rgb.g(), rgb.b()});
	scalar gain = 1 + strength * field;
	if (peak * gain > 1)
		gain = 1 / peak;
	return {saturate(rgb.r() * gain), saturate(rgb.g() * gain), saturate(rgb.b() * gain), 1};
}

v3s GgxMaterial::bumpGradient(const v3s &point) const
{
	if (!hasBump())
		return v3s::zero;

	// Offset the first lattice so even points at the object origin have
	// relief. Scale height with cell size to keep the slope control independent.
	v3s p = rotateOctave(point / bumpScale, 1) + v3s(0.37, 0.73, 0.19);
	v3s slopes[maxOctaves];
	const unsigned layers = std::clamp(bumpOctaves, 1u, maxOctaves);
	unsigned count = 0;
	while (count < layers && inNoiseRange(p))
	{
		const auto seed = bumpSeed ^ (0x85ebca6bu * (count + 1));
		MU::noise3(p.x(), p.y(), p.z(), seed, &slopes[count]);
		++count;
		p = rotateOctave(p, 2);
	}

	// Each octave doubles frequency and multiplies height by 0.35, so
	// its derivative has 0.70 of the previous octave's weight.
	v3s sum = v3s::zero;
	scalar weight = 0;
	while (count > 0)
	{
		sum = unrotateGradient(slopes[--count] + sum * 0.7);
		weight = 1 + 0.7 * weight;
	}
	return weight > 0 ? sum * (2 * saturate(bumpStrength) / weight) : v3s::zero;
}

Color GgxMaterial::sandPigmentAt(const v3s &point, const Color &base) const
{
	auto pigment = albedoAt(point, base);
	scalar width = roughness;
	v3s slope;
	if (hasSand()) drySand(*this, point, pigment, width, slope);
	return pigment;
}

scalar GgxBrdf::smithRoot(const v3s &w, scalar cosine) const
{
	const scalar x = m_ax * m_tangent.dot(w), y = m_ay * m_bitangent.dot(w);
	return std::sqrt(cosine * cosine + x * x + y * y);
}

scalar GgxMaterial::interfaceIor() const
{
	if (subsurfaceOptics || sandOptics)
		if (const auto *band = SpectralPath::current()) return band->quartzIor;
	return ior;
}

GgxBrdf::GgxBrdf(const GgxMaterial &material, const Color &base,
				 const v3s &normal, const v3s &view, const v3s &position,
				 const Visible *object, scalar curvatureMask, const v3s *geometricNormal, Lobes lobes)
{
	if (!(normal.length() > 0 && view.length() > 0))
		return;
	m_n = normal.unit();
	m_surfaceN = geometricNormal ? geometricNormal->unit() : m_n;
	m_v = view.unit();
	if (m_surfaceN.dot(m_v) < 0)
	{
		m_surfaceN.invert();
		m_n.invert();
	}
	if (geometricNormal && (m_n.dot(m_surfaceN) <= 0 || m_n.dot(m_v) <= 0))
		m_n = m_surfaceN;
	const bool bump = material.hasBump();
	const bool curved = material.hasCurvature() && curvatureMask != 0;
	const bool uneven = curved && material.curvatureVariation > 0 && material.albedoScale > 0;
	const bool textured = bump || material.hasSand() || material.copperPatina > 0 || material.roughnessVariation > 0 ||
						  material.hasAlbedoVariation() || uneven;
	const v3s materialPoint = object && textured
		? object->materialPosition(position) : position;
	scalar roughness = material.roughnessAt(materialPoint);
	scalar field = 0;
	m_albedo = material.albedoAt(materialPoint, base, uneven ? &field : nullptr);
	if (bump || material.hasSand())
	{
		v3s gradient = v3s::zero;
		if (material.hasSand())
			drySand(material, materialPoint, m_albedo, roughness, gradient);
		if (bump) gradient = gradient + material.bumpGradient(materialPoint);
		const auto bumped = bumpedNormal(m_n, m_v, gradient, object);
		if (bumped.dot(m_surfaceN) > 0)
			m_n = bumped;
	}
	m_nv = saturate(m_n.dot(m_v));

	scalar metal = saturate(material.metallic);
	if (curved)
	{
		// Change the surface inputs once, before building either lobe or its PDF.
		scalar mask = saturate(material.curvatureStrength) *
					  std::clamp(curvatureMask, scalar(-1), scalar(1));
		if (uneven)
		{
			// Pigment peaks favor deposits. Valleys favor exposed metal.
			const scalar t = saturate(0.5 + (mask > 0 ? 2 : -2) * field);
			mask *= 1 - saturate(material.curvatureVariation) * t * t * (3 - 2 * t);
		}
		const auto &pigment = mask > 0 ? material.edgeColor : material.cavityColor;
		if (pigment)
			m_albedo = mixPigment(m_albedo, *pigment, std::abs(mask));
		roughness = saturate(roughness - mask * std::clamp(material.curvatureRoughness, -1.0, 1.0));
		metal = saturate(metal + mask * std::clamp(material.curvatureMetallic, -1.0, 1.0));
	}
	const scalar originalMetal = metal;
	if (material.copperPatina > 0 && metal > 0)
		ageCopper(material, materialPoint, curved ? curvatureMask : 0, m_albedo, metal, roughness, m_deposit);
	const scalar baseArea = 1 - (material.patinaSpectrum ? originalMetal : metal);
	m_alpha = std::max(scalar(0.001), roughness * roughness);
	const scalar a2 = m_alpha * m_alpha;
	if (material.anisotropy != 0)
	{
		// Project the material Y coordinate gradient onto the bumped surface.
		// At a pole use X, where the projected Y direction is undefined.
		auto project = [&](const v3s &axis) {
			const auto w = object ? object->worldNormal(axis).unit() : axis;
			return w - m_n * m_n.dot(w);
		};
		auto t = project(v3s::constY);
		if (t.dot(t) < 1e-12)
			t = project(v3s::constX);
		t.setUnit();
		const scalar angle = std::remainder(material.anisotropyRotation, 360.0) * (MU::PI / 180);
		m_tangent = t * std::cos(angle) + m_n.cross(t) * std::sin(angle);
		m_bitangent = m_n.cross(m_tangent);
		// Preserve the product of the slope widths except at the smooth limit.
		const scalar aspect = std::sqrt(1 - 0.9 * saturate(std::abs(material.anisotropy)));
		m_ax = m_alpha / aspect;
		m_ay = std::max(0.001, m_alpha * aspect);
		if (material.anisotropy < 0)
			std::swap(m_ax, m_ay);
		m_viewRoot = smithRoot(m_v, m_nv);
	}
	else
		m_viewRoot = std::sqrt(a2 + (1 - a2) * m_nv * m_nv);

	const scalar ior = std::max(scalar(1), material.interfaceIor());
	const scalar r = (ior - 1) / (ior + 1);
	const scalar dielectric = r * r;
	m_matched = ior == 1;
	if (material.roughBoundary || material.hasSand() || lobes == Lobes::InterfaceOnly)
		m_ior = ior;
	const bool hasConductor = material.conductor && originalMetal > 0;
	if (hasConductor)
	{
		if (metal > 0) m_conductor = material.conductor;
		m_metal = metal;
		// Only the dielectric fraction uses Schlick and the local pigment.
		m_f0 = Color(dielectric * baseArea);
		m_f90 = m_matched ? 0 : baseArea;
	}
	else
	{
		m_f0 = Color(dielectric * (1 - metal)) + m_albedo * metal;
		m_f90 = m_matched ? metal : 1;
	}

	// Light crosses the dielectric interface on the way in and out. Factor
	// out the view term here and apply the light term in evaluate().
	const scalar grazing = schlickWeight(m_nv);
	const scalar trans = 1 - dielectric;
	m_diffuse = m_albedo * (baseArea * trans * trans * (m_matched ? 1 : 1 - grazing));
	if (material.hasSubsurface() || lobes == Lobes::InterfaceOnly)
		m_diffuse = Color::zero;
	else if (material.diffuseSigma > 0 && metal < 1)
	{
		const scalar variance = material.diffuseSigma * material.diffuseSigma;
		m_diffuseA = 1 - .5 * variance / (variance + .33);
		m_diffuseB = .45 * variance / (variance + .09);
	}
	if (lobes == Lobes::Surface && material.multipleScattering && valid())
	{
		const auto &table = escapeTable();
		const scalar deficit = table.interpolate(table.mean, m_alpha);
		if (deficit > 0)
		{
			// Average Schlick with cosine weighting. Keep the two material
			// fractions separate through the nonlinear geometric series.
			const auto dielectricF = Color(m_matched ? 0 : dielectric + trans / 21);
			const auto metalF = m_conductor ? m_conductor->averageReflectance()
										   : m_albedo * (20.0 / 21) + Color(1.0 / 21);
			m_multiple = (multipleWeight(dielectricF, deficit) * baseArea +
						  multipleWeight(metalF, deficit) * metal) *
						 (table.at(m_alpha, m_nv) / (MU::PI * deficit));
			m_compensate = true;
		}
	}
	if (hasConductor)
	{
		m_albedo = m_albedo * baseArea + material.conductor->normalReflectance() * metal + m_deposit;
		if (metal == 1)
		{
			m_specularProbability = 1;
			return;
		}
	}

	// This only determines which proposal to draw. Both lobes enter every
	// evaluation. Keep support for the grazing tail even on a dark surface.
	const scalar spec = m_conductor ? luminance(fresnel(m_nv))
									: luminance(m_f0) * (1 - grazing) + m_f90 * grazing;
	const scalar diff = luminance(m_diffuse) + luminance(m_deposit);
	if (m_f90 > 0 || m_conductor)
		m_specularProbability = diff == 0 ? 1 : std::clamp(spec / (spec + diff), 0.1, 0.9);
}

Color GgxBrdf::fresnel(scalar cosine) const
{
	if (m_ior > 0)
	{
		scalar ct;
		return Color(dielectricFresnel(saturate(cosine), 1 / m_ior, ct));
	}
	if (m_metal == 1)
		return m_conductor->reflectance(cosine);
	const scalar grazing = schlickWeight(cosine);
	const Color schlick = m_f0 * (1 - grazing) + Color(m_f90 * grazing);
	return m_conductor ? schlick + m_conductor->reflectance(cosine) * m_metal : schlick;
}

GgxBrdf GgxBrdf::diffuseExit(const v3s &normal, scalar ior)
{
	// Conditional distribution of exterior directions at a diffuse boundary.
	// The cosine average of (1 - (1 - cos)^5) is 20/21. The constant
	// transmission factor cancels when normalizing the distribution.
	GgxBrdf exit({0.5, 0, 1}, Color(1), normal, normal);
	if (ior > 1)
	{
		exit.m_diffuse = Color(21.0 / 20);
		exit.m_matched = false;
	}
	return exit;
}

v3s GgxBrdf::rayOrigin(const v3s &p) const
{
	// Keep secondary rays on the geometric side of the face. A fixed 0.01
	// offset can step completely over a small bevel or a fine voxel.
	const scalar scale = std::max({std::abs(p.x()), std::abs(p.y()), std::abs(p.z())});
	return p + m_surfaceN * std::max(1e-9, 128 * std::numeric_limits<scalar>::epsilon() * scale);
}

scalar GgxBrdf::distribution(const v3s &h) const
{
	const scalar nh = saturate(m_n.dot(h));
	const scalar a2 = m_alpha * m_alpha;
	scalar distribution;
	if (m_ax > 0)
	{
		const scalar x = h.dot(m_tangent) / m_ax, y = h.dot(m_bitangent) / m_ay;
		const scalar d = x * x + y * y + nh * nh;
		distribution = 1 / (MU::PI * m_ax * m_ay * d * d);
	}
	else
	{
		const scalar d = (1 - nh) * (1 + nh) + a2 * nh * nh;
		distribution = a2 / (MU::PI * d * d);
	}

	return distribution;
}

scalar GgxBrdf::dielectricFresnel(scalar ci, scalar eta, scalar &ct)
{
	ci = saturate(ci);
	if (eta == 1)
	{
		ct = ci;
		return 0;
	}
	const scalar sin2 = eta * eta * (1 - ci) * (1 + ci);
	ct = std::sqrt(std::max(0.0, 1 - sin2));
	if (ct == 0)
		return 1;
	const scalar rs = (eta * ci - ct) / (eta * ci + ct);
	const scalar rp = (ci - eta * ct) / (ci + eta * ct);
	return (rs * rs + rp * rp) * 0.5;
}

// Height-correlated Smith G2/G1 after cancellation of the VNDF proposal.
scalar GgxBrdf::maskingRatio(const v3s &w, scalar cosine) const
{
	const scalar a2 = m_alpha * m_alpha;
	const scalar root = m_ax > 0 ? smithRoot(w, cosine) :
		std::sqrt(a2 + (1 - a2) * cosine * cosine);
	return cosine * (m_nv + m_viewRoot) / (cosine * m_viewRoot + m_nv * root);
}

GgxBrdf::BoundarySample GgxBrdf::enter(EntryMode mode, scalar outsideIor) const
{
	if (outsideIor == 1 ? m_matched : outsideIor == m_ior)
		return {m_v.inverted(), 1, false};
	const auto h = sampleFacet();
	const scalar ci = m_v.dot(h);
	if (!(ci > 0))
		return {};
	const scalar eta = outsideIor / m_ior;
	scalar ct;
	const scalar F = dielectricFresnel(ci, eta, ct);
	const bool sampleReflection = mode == EntryMode::SampleFresnel;
	if (sampleReflection && MU::getRand() < F)
	{
		const auto dir = (h * (2 * ci) - m_v).unit();
		const scalar cosine = m_n.dot(dir);
		if (!(cosine > 0 && m_surfaceN.dot(dir) > 0))
			return {};
		return {dir, maskingRatio(dir, cosine), true};
	}
	const auto dir = (h * (eta * ci - ct) - m_v * eta).unit();
	const scalar cosine = -m_n.dot(dir);
	if (!(cosine > 0 && m_surfaceN.dot(dir) < 0))
		return {};
	// Each exit/entry pair cancels the radiance eta^2 factors. With
	// roulette, the transmission probability already accounts for 1-F.
	return {dir, (sampleReflection ? 1 : 1 - F) * maskingRatio(dir, cosine), false};
}

GgxBrdf::BoundarySample GgxBrdf::sampleExit(scalar outsideIor) const
{
	if (outsideIor == 1 ? m_matched : outsideIor == m_ior)
		return {m_v, 1, false};
	const auto h = sampleFacet();
	const scalar ci = m_v.dot(h);
	if (!(ci > 0))
		return {};
	// The relative index can be below one at a mineral contact.
	const scalar eta = m_ior / outsideIor;
	scalar ct;
	const scalar F = dielectricFresnel(ci, eta, ct);
	const bool reflect = MU::getRand() < F;
	const auto dir = (reflect ? m_v - h * (2 * ci) :
		m_v * eta + h * (ct - eta * ci)).unit();
	const scalar sign = reflect ? -1 : 1;
	const scalar cosine = sign * m_n.dot(dir);
	if (!(cosine > 0 && sign * m_surfaceN.dot(dir) > 0))
		return {};
	return {dir, maskingRatio(dir, cosine), reflect};
}

GgxBrdf::Evaluation GgxBrdf::evaluate(const v3s &light, ProjectedLobes *lobes) const
{
	const scalar nl = saturate(m_n.dot(light));
	if (!valid() || !(nl > 0) || !(m_surfaceN.dot(light) > 0))
		return {};

	if (m_exit)
	{
		if (m_matched)
			return {}; // delta transmission, handled as a straight ray
		const auto q = m_v * m_ior - light;
		const auto h = q.unit();
		const scalar ci = m_v.dot(h), co = light.dot(h);
		if (!(ci > 0 && co > 0 && m_n.dot(h) > 0))
			return {};
		scalar ct;
		const scalar F = dielectricFresnel(ci, m_ior, ct);
		// VNDF times transmission probability and the refractive
		// half-vector Jacobian |wo.h| / |eta wi - wo|^2.
		const scalar pdf = (1 - F) * distribution(h) * (2 * ci / (m_nv + m_viewRoot)) *
						   (co / q.dot(q));
		return {Color(pdf * maskingRatio(light, nl)), pdf};
	}
	const scalar a2 = m_alpha * m_alpha;
	const v3s h = (light + m_v).unit();
	const scalar distribution = this->distribution(h);

	// Height-correlated Smith G2 / (4 N.V N.L), rearranged to avoid
	// taking reciprocals of either cosine at grazing angles.
	const scalar lightRoot = m_ax > 0 ? smithRoot(light, nl) : std::sqrt(a2 + (1 - a2) * nl * nl);
	const scalar visibility = 0.5 / (nl * m_viewRoot + m_nv * lightRoot);
	Color specular = fresnel(m_v.dot(h)) * (distribution * visibility);
	if (m_compensate)
		specular += m_multiple * escapeTable().at(m_alpha, nl);
	Color diffuse = m_diffuse * ((m_matched ? 1 : 1 - schlickWeight(nl)) / MU::PI);
	if (m_diffuseB > 0)
	{
		// Qualitative Oren-Nayar. The tangent dot product supplies both
		// sines, avoiding undefined azimuth at normal incidence.
		const scalar azimuth = std::max(scalar(0), m_v.dot(light) - m_nv*nl);
		diffuse *= m_diffuseA + m_diffuseB * azimuth / std::max(m_nv, nl);
	}

	// Powder reflectance is a proxy for the deposit's total return. The
	// spectrum supplies no angular data, so use a reciprocal Lambertian
	// response with no extra Fresnel or multiple scattering on that area.
	if (m_deposit.alpha() > 0) diffuse += m_deposit * (1 / MU::PI);

	// Visible-normal density divided by the reflection Jacobian 4 V.H.
	const scalar pdfSpec = distribution / (2 * (m_nv + m_viewRoot));
	const scalar pdf = m_specularProbability * pdfSpec +
					   (1 - m_specularProbability) * Mis::cosineHemispherePdf(nl);
	if (lobes) *lobes = {diffuse * nl, specular * nl};
	return {(diffuse + specular) * nl, pdf};
}

GgxBrdf::Sample GgxBrdf::sample() const
{
	if (!valid())
		return {};
	if (m_exit)
	{
		const auto event = sampleExit();
		return event.reflected || !(event.weight > 0) ? Sample{} : Sample{event.direction, true};
	}
	if (!MU::getBoolRand(m_specularProbability))
	{
		scalar cosine, pdf;
		return {Mis::sampleCosineHemisphere(m_n, cosine, pdf), false};
	}

	const auto h = sampleFacet();
	if (!(m_v.dot(h) > 0))
		return {};
	return {(h * (2 * m_v.dot(h)) - m_v).unit(), true};
}

v3s GgxBrdf::sampleFacet() const
{
	// Dupuy & Benyoub, Sampling Visible GGX Normals with Spherical Caps
	// (HPG 2023). Stretch only the components tangent to the surface.
	const auto stretch = [&](const v3s &w) {
		if (m_ax > 0)
			return m_tangent * (m_ax * w.dot(m_tangent)) +
				   m_bitangent * (m_ay * w.dot(m_bitangent)) + m_n * m_n.dot(w);
		return w * m_alpha + m_n * ((1 - m_alpha) * m_n.dot(w));
	};
	const v3s stretchedView = stretch(m_v).unit();
	// The cap spans cos(theta) in (-N.V', 1]. Its half-vector with V'
	// is a visible normal on the unit hemisphere.
	const v3s cap = Mis::sampleSphericalCap(m_n, -saturate(m_n.dot(stretchedView)));
	const v3s micro = stretch(stretchedView + cap);
	if (!(micro.length() > 0))
		return {};
	return micro.unit();
}
