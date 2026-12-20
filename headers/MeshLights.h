#ifndef VXR_MESH_LIGHTS_H
#define VXR_MESH_LIGHTS_H

#include "CompensatedSum.h"
#include "TriangleMesh.h"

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
		v3s opticalDepth;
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
	void add(const TriangleMesh &mesh, const Color &radiance, const v3s &opticalDepth);
	Sample sample(const v3s &origin) const;
	Endpoint evaluate(const Ray &ray, const Collision &hit) const;
};
}
#endif
