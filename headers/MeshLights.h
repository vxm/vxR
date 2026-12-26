#ifndef VXR_MESH_LIGHTS_H
#define VXR_MESH_LIGHTS_H

#include "CompensatedSum.h"
#include "ThermalLayer.h"
#include "TriangleMesh.h"
#include <optional>

namespace vxCore
{
// One area distribution over all emitting triangles, built before tracing.
// Meshes own their transformed vertices, including any later seating translation.
class MeshLights
{
	struct Emitter
	{
		const TriangleMesh *mesh;
		Color radiance;
		Color interior;
		v3s opticalDepth;
		v3s facingStrength;
		std::optional<ThermalLayer> layer;
		std::vector<scalar> cumulative;
	};
	std::vector<Emitter> m_emitters;
	CompensatedSum m_area;

public:
	struct Sample
	{
		const TriangleMesh *mesh = nullptr;
		std::size_t triangle = 0;
		v3s direction;
	};

	struct Endpoint
	{
		Color radiance{0, 0, 0, 0};
		scalar pdf = 0; // solid angle at the preceding vertex
	};

	bool empty() const { return m_emitters.empty(); }
	void add(const TriangleMesh &mesh, const Color &radiance, const v3s &opticalDepth,
			 const Color &interior, const v3s &facingStrength, std::optional<ThermalLayer> layer);
	Sample sample(const v3s &origin, unsigned stratum, unsigned count) const;
	Endpoint evaluate(const Ray &ray, const Collision &hit) const;
};
}
#endif
