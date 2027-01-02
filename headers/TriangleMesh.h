#ifndef VXTRIANGLEMESH_H
#define VXTRIANGLEMESH_H

#include <algorithm>
#include <array>
#include <deque>
#include <vector>

#include "Geometry.h"
#include "MeshBvh.h"

namespace vxCore {

using TriIndices = std::vector<std::array<unsigned long,3u>>;

class TriangleMesh final : public Geometry
{
	///
	/// \brief m_constructionPath
	///
	std::string m_constructionPath;
	///
	std::atomic_bool m_openForEdition{false};
	///
	/// \brief m_grid
	///
	GeoGrid m_grid;
	///
	/// \brief m_bvh
	/// Per-mesh triangle BVH, built when VXR_MESH is bvh (the default).
	///
	MeshBvh m_bvh;
	///
	/// \brief m_vertices
	///
	std::vector<v3s> m_vertices;
	// Cell counts for an upright VXH grid, zero for a general triangle soup.
	std::array<size_t,2> m_heightCells{};
	/// Signed mean curvature in inverse world units, only for shaders that use it.
	std::vector<scalar> m_curvature;
	std::vector<scalar> m_interiorEmission;
	scalar m_smoothAngle = 0;
	bool m_windingVisibility = false;
	std::vector<v3s> m_cornerNormals;
	std::vector<std::size_t> positionGroups() const;
	void validateSolid(const std::vector<std::size_t> &group) const;
	void prepareNormals();
	/// Undo the transform baked into the imported positions for solid textures.
	Matrix44 m_worldToMaterial;
	///
	/// \brief m_vertexNormals
	///
	std::vector<v3s> m_vertexNormals;
	///
	/// Face normals for meshes that have no vertex normals. TriRef stores
	/// normals by reference, so these have to outlive the triangles. A deque
	/// keeps existing elements put when a new face is added.
	///
	std::deque<v3s> m_faceNormals;
	///
	/// \brief m_uvs
	///
	std::vector<v2s> m_uvs;
	///
	/// \brief m_triangles
	///
	std::vector<TriRef> m_triangles;

public:
	///
	/// \brief defaultUV
	///
	static const v2s defaultUV;
	
	///
	/// \brief vxTriangleMesh
	///
	TriangleMesh();
	void setHeightLayout(size_t nx, size_t nz);
	auto heightCells() const { return m_heightCells; }
	const v3s &gridStart() const { return m_vertices.front(); }
	const v3s &gridEnd() const { return m_vertices.back(); }
	/// Set before importing the mesh. Zero preserves authored normals.
	void setSmoothAngle(scalar degrees) { m_smoothAngle = std::clamp(degrees, 0.0, 180.0); }
	/// Use the same geometric front side for emission and visibility.
	void setWindingVisibility() { m_windingVisibility = true; }
	bool windingVisibility() const { return m_windingVisibility; }
	std::optional<v3s> geometricNormal(const Collision &hit) const override;
	/// Unnormalised interpolation before a ray-dependent silhouette fallback.
	v3s interpolatedNormal(const Collision &hit) const;
	void prepareCurvature();
	void validateSolid() const;
	/// Diffuse exitance of a unit source function inside a closed emitting mesh.
	void prepareInteriorEmission(scalar meanFreePath, unsigned workers, scalar curvatureScale);
	scalar interiorEmission(const Collision &hit) const;
	scalar curvatureMask(const Collision &hit, scalar scale) const override;
	v3s materialPosition(const v3s &world) const override
	{
		return m_worldToMaterial.transformPoint(world);
	}
	v3s materialVector(const v3s &world) const { return m_worldToMaterial.transformVector(world); }
	v3s materialNormal(const v3s &world) const override
	{
		return m_transform.transpose().transformVector(world);
	}
	v3s worldNormal(const v3s &local) const override
	{
		return m_worldToMaterial.transpose().transformVector(local);
	}
	///
	/// \brief updateAccelerationStuctures
	///
	void updateAccelerationStuctures();
	///
	/// \brief clear
	///
	void clear();
	///
	/// \brief open
	///
	void open();
	///
	/// \brief close
	///
	enum class Use { Surface, Voxelization };
	void close(Use use = Use::Surface);
	///
	/// \brief addVertexTransformed
	/// \param v3s
	///
	void addVertexTransformed(const v3s &v3s);
	///
	/// \brief addVertexNormalTransformed
	/// \param normal
	///
	void addVertexNormalTransformed(const v3s &normal);
	///
	/// \brief addUV
	/// \param uv
	///
	void addUV(const v2s &uv);
	///
	/// \brief addTriangle
	/// \param a
	/// \param b
	/// \param c
	/// \return 
	///
	TriRef& addTriangle(unsigned long a,
					 unsigned long b,
					 unsigned long c);
	///
	/// \brief triangles
	/// \return 
	/// Gets a reference to the triangle references of this object
	std::vector<TriRef>& triangles();
	const std::vector<TriRef>& triangles() const { return m_triangles; }
	///
	/// \brief vertices
	/// \return 
	/// Returns a reference to the vertices of this trimesh
	std::vector<v3s>& vertices();
	///
	/// \brief vertices
	/// \return 
	/// returns a copy of these vertices
	std::vector<v3s> vertices() const;
	///
	/// \brief setVertices
	/// \param vertices
	/// 
	void setVertices(const std::vector<v3s> &vertices);
	///
	/// \brief vertexNormals
	/// \return 
	///
	std::vector<v3s>& vertexNormals();
	///
	/// \brief vertexNormals
	/// \return 
	///
	std::vector<v3s> vertexNormals() const;
	///
	/// \brief setVertexNormals
	/// \param vertexNormals
	///
	void setVertexNormals(const std::vector<v3s> &vertexNormals);
	///
	/// \brief uvs
	/// \return 
	///
	std::vector<v2s>& uvs();
	///
	/// \brief uvs
	/// \return 
	///
	std::vector<v2s> uvs() const;
	///
	/// \brief setUvs
	/// \param uvs
	///
	void setUvs(const std::vector<v2s> &uvs);
	///
	/// \brief vertexCount
	/// \return 
	///
	unsigned long vertexCount() const;
	///
	/// \brief triangleCount
	/// \return 
	///
	unsigned long triangleCount() const;
	///
	/// \brief vertexNormalsCount
	/// \return 
	///
	unsigned long vertexNormalsCount() const;
	///
	/// \brief uvsCount
	/// \return 
	///
	unsigned long uvsCount() const;
	///
	/// \brief constructionPath
	/// \return 
	///
	std::string constructionPath() const;
	///
	/// \brief setConstructionPath
	/// \param constructionPath
	///
	void setConstructionPath(const std::string &constructionPath);
	
	///
	/// \brief updateBoundingBox
	/// World box of the transformed vertices.
	virtual void updateBoundingBox() override;
	///
	/// \brief translate
	/// \param delta
	/// Moves baked vertices, the box, and the already built accelerators.
	/// Does not rewrite the on-disk BVH cache.
	void translate(const v3s &delta);

	///
	/// \brief throwRay
	/// \param ray
	/// \return
	/// Dispatches to the active VXR_MESH backend.
	virtual bool throwRay(const Ray &ray) const override;
	///
	/// \brief throwRay
	/// \param ray
	/// \param collide
	/// \return
	/// Closest or first hit, depending on the backend. bvh is closest-hit;
	/// the grids return the first occupied cell that hits.
	virtual int throwRay(const Ray &ray, Collision &collide) const override;
	///
	/// \brief hasCollision
	/// \param ray
	/// \return
	///
	virtual bool hasCollision(const Ray &ray) const override;

	/// Reference GeoGrid walk (VXR_MESH=ref). Kept so A/B can match old images.
	const GeoGrid &grid() const { return m_grid; }
	///
	/// \brief meshBvh
	/// \return
	/// The triangle tree. Empty unless the mesh backend is bvh and the mesh was closed.
	const MeshBvh &meshBvh() const { return m_bvh; }

private:
	int throwRayRef(const Ray &ray, Collision &col) const;
	int throwRayCsr(const Ray &ray, Collision &col) const;
	int throwRayBvh(const Ray &ray, Collision &col) const;
	bool hasCollisionRef(const Ray &ray) const;
	bool hasCollisionCsr(const Ray &ray) const;
	bool hasCollisionBvh(const Ray &ray) const;
};

using vxTriangleMeshHandle = std::shared_ptr<TriangleMesh>;

}
#endif // VXTRIANGLEMESH_H
