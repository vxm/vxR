#include "TriangleMesh.h"
#include "CellMarcher.h"
#include "PerfStats.h"

#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>

#define DRAWBBOX 0

using namespace vxCore;

const v2s TriangleMesh::defaultUV = {0.5, 0.5};

TriangleMesh::TriangleMesh() : Geometry() {}

std::vector<TriRef> &TriangleMesh::triangles() { return m_triangles; }

std::vector<v2s> &TriangleMesh::uvs() { return m_uvs; }

std::vector<v2s> TriangleMesh::uvs() const { return m_uvs; }

void TriangleMesh::setUvs(const std::vector<v2s> &uvs) { m_uvs = uvs; }

std::vector<v3s> &TriangleMesh::vertexNormals() { return m_vertexNormals; }

std::vector<v3s> TriangleMesh::vertexNormals() const { return m_vertexNormals; }

void TriangleMesh::setVertexNormals(const std::vector<v3s> &vertexNormals)
{
	m_vertexNormals = vertexNormals;
}

std::vector<v3s> TriangleMesh::vertices() const { return m_vertices; }

std::vector<v3s> &TriangleMesh::vertices() { return m_vertices; }

void TriangleMesh::setVertices(const std::vector<v3s> &vertices)
{
	m_vertices = vertices;
}

void TriangleMesh::clear()
{
	m_bb->clear();
	m_vertices.clear();
	m_vertexNormals.clear();
	m_faceNormals.clear();
	m_uvs.clear();
	m_triangles.clear();
}

void TriangleMesh::open() { m_openForEdition = true; }

namespace
{

std::string bvhCachePath(const std::string &ply, const scalar transform[16])
{
	std::uint64_t hash = 14695981039346656037ull;
	const auto *bytes = reinterpret_cast<const unsigned char *>(transform);
	for (std::size_t i = 0; i < sizeof(scalar) * 16; ++i)
	{
		hash ^= bytes[i];
		hash *= 1099511628211ull;
	}

	std::ostringstream name;
	name << ply << '.' << std::hex << std::setfill('0') << std::setw(16) << hash
		 << ".mbvh";
	return name.str();
}

bool bvhCacheStamp(const std::string &ply, const Matrix44 &transform,
				   MeshBvh::CacheStamp &stamp)
{
	if (ply.empty())
	{
		return false;
	}

	std::error_code error;
	const auto bytes = std::filesystem::file_size(ply, error);
	if (error)
	{
		return false;
	}
	const auto mtime = std::filesystem::last_write_time(ply, error);
	if (error)
	{
		return false;
	}

	stamp.sourceBytes = static_cast<std::uint64_t>(bytes);
	stamp.sourceMtime =
		static_cast<std::int64_t>(mtime.time_since_epoch().count());
	transform.get(stamp.transform);
	return true;
}

} // namespace

void TriangleMesh::close()
{
	auto triangleID = 0ul;

	updateAccelerationStuctures();

	if (GeoGrid::backend() == MeshBackend::kBvh)
	{
		MeshBvh::CacheStamp stamp;
		const auto stamped = bvhCacheStamp(m_constructionPath, m_transform, stamp);
		const auto cachePath =
			stamped ? bvhCachePath(m_constructionPath, stamp.transform) : std::string{};

		if (stamped && m_bvh.readCache(cachePath, m_triangles.size(), stamp))
		{
			std::cout << " -- mesh: bvh cache " << m_bvh.buildInfo().triangles
					  << " tris, " << m_bvh.buildInfo().nodes << " nodes --"
					  << std::endl;
		}
		else
		{
			m_bvh.build(m_triangles);
			if (stamped && m_bvh.writeCache(cachePath, stamp))
			{
				std::cout << " -- mesh: bvh cache written " << cachePath << " --"
						  << std::endl;
			}
		}
		m_openForEdition = false;
		return;
	}

	for (auto &tref : m_triangles)
	{
		m_grid.locateAndRegister(tref, triangleID);
		triangleID++;
	}

	m_grid.finalize();
	m_openForEdition = false;
}

void TriangleMesh::updateAccelerationStuctures()
{
	m_bb->close();
	if (GeoGrid::backend() != MeshBackend::kBvh)
	{
		m_grid.setBb(m_bb);
	}
}

std::string TriangleMesh::constructionPath() const
{
	return m_constructionPath;
}

void TriangleMesh::setConstructionPath(const std::string &constructionPath)
{
	m_constructionPath = constructionPath;
}

void TriangleMesh::addVertexTransformed(const v3s &v3)
{
	if (!m_openForEdition)
	{
		std::cerr << "You tried to edit a geometry when is closed for edition"
				  << std::endl;
		return;
	}

	const auto &&orig = m_transform.origin();
	const auto &&scale = m_transform.getScale();
	const auto &newPoint = (v3 * scale) + orig;
	m_bb->extend(newPoint);
	m_vertices.emplace_back(newPoint);
}

void TriangleMesh::addVertexNormalTransformed(const v3s &normal)
{
	if (!m_openForEdition)
	{
		std::cerr << "You tried to edit a geometry when is closed for edition"
				  << std::endl;
		return;
	}

	// TODO: get rotation matrix and transform normal.

	// TODO:emplace_back ?
	m_vertexNormals.emplace_back(normal);
}

void TriangleMesh::addUV(const v2s &uv)
{
	if (!m_openForEdition)
	{
		std::cerr << "You tried to edit a geometry when is closed for edition"
				  << std::endl;
		return;
	}

	m_uvs.push_back(uv);
}

TriRef &TriangleMesh::addTriangle(unsigned long a, unsigned long b,
								  unsigned long c)
	{
		if (!m_openForEdition)
		{
			std::cerr << "You are editing a geometry when is closed for edition"
					  << std::endl;
		}

		auto &&uvRefA = m_uvs.empty() ? defaultUV : m_uvs[a];
		auto &&uvRefB = m_uvs.empty() ? defaultUV : m_uvs[b];
		auto &&uvRefC = m_uvs.empty() ? defaultUV : m_uvs[c];

		const auto &va = m_vertices[a];
		const auto &vb = m_vertices[b];
		const auto &vc = m_vertices[c];
		// TriRef keeps the normals by reference. The referent has to be a member
		// that outlives the triangle, not a local copy.
		if (a < m_vertexNormals.size() && b < m_vertexNormals.size() &&
			c < m_vertexNormals.size())
		{
			auto &tref = m_triangles.emplace_back(va, vb, vc, m_vertexNormals[a],
							 m_vertexNormals[b], m_vertexNormals[c], uvRefA,
							 uvRefB, uvRefC);
			if (tref.area() < 1e-6)
			{
				m_triangles.pop_back();
				std::cerr << "Warning: degenerate triangle skipped" << std::endl;
			}
			return tref;
		}
		else
		{
			m_faceNormals.push_back((vb - va).cross(vc - va).unit());
			const auto &n = m_faceNormals.back();
			auto &tref = m_triangles.emplace_back(va, vb, vc, n, n, n, uvRefA,
							uvRefB, uvRefC);
			if (tref.area() < 1e-6)
			{
				m_triangles.pop_back();
				std::cerr << "Warning: degenerate triangle skipped" << std::endl;
			}
			return tref;
		}
	}

	auto &&uvRefA = m_uvs.empty() ? defaultUV : m_uvs[a];
	auto &&uvRefB = m_uvs.empty() ? defaultUV : m_uvs[b];
	auto &&uvRefC = m_uvs.empty() ? defaultUV : m_uvs[c];

	const auto &va = m_vertices[a];
	const auto &vb = m_vertices[b];
	const auto &vc = m_vertices[c];
	// TriRef keeps the normals by reference. The referent has to be a member
	// that outlives the triangle, not a local copy.
	if (a < m_vertexNormals.size() && b < m_vertexNormals.size() &&
		c < m_vertexNormals.size())
	{
		m_triangles.emplace_back(va, vb, vc, m_vertexNormals[a],
								 m_vertexNormals[b], m_vertexNormals[c], uvRefA,
								 uvRefB, uvRefC);
	}
	else
	{
		m_faceNormals.push_back((vb - va).cross(vc - va).unit());
		const auto &n = m_faceNormals.back();
		m_triangles.emplace_back(va, vb, vc, n, n, n, uvRefA, uvRefB, uvRefC);
	}

	return m_triangles.back();
}

unsigned long TriangleMesh::vertexCount() const { return m_vertices.size(); }

unsigned long TriangleMesh::triangleCount() const { return m_triangles.size(); }

unsigned long TriangleMesh::vertexNormalsCount() const
{
	return m_vertexNormals.size();
}

unsigned long TriangleMesh::uvsCount() const { return m_uvs.size(); }

bool TriangleMesh::throwRay(const Ray &ray) const
{
	return Geometry::throwRay(ray);
}

int TriangleMesh::throwRay(const Ray &ray, Collision &col) const
{
#if DRAWBBOX
	col.setColor(m_baseColor);
	col.setValid(true);

	return 1;
#else
	PERF_COUNT(kMeshCast);
	if (GeoGrid::backend() == MeshBackend::kRef)
	{
		return throwRayRef(ray, col);
	}
	if (GeoGrid::backend() == MeshBackend::kBvh)
	{
		return throwRayBvh(ray, col);
	}
	return throwRayCsr(ray, col);
#endif
}

int TriangleMesh::throwRayRef(const Ray &ray, Collision &col) const
{
	auto &&p = ray.origin();

	std::vector<Collision> cols;
	auto &&sp = col.position();

	auto prev = m_grid.size();

	do
	{
		const auto triangles = m_grid.getList(ray, sp);

		if (!triangles || prev == triangles->index)
		{
			break;
		}

		prev = triangles->index;

		for (const auto &id : *(triangles->listRef))
		{
			if (m_triangles[id].throwRay(ray, col))
			{
				if (!ray.direction().follows((col.position() - ray.origin()).unit()))
				{
					cols.emplace_back(col);
				}
			}
		}
	} while (cols.empty());

	if (!cols.empty())
	{
		auto mind = (cols[0].position() - p).length();
		col = cols[0];
		int i{0};
		for (auto &&c : cols)
		{
			i++;
			auto ds = (c.position() - p).length();
			if (ds < mind)
			{
				col = c;
			}
		}

		col.setColor(m_color);
		col.setValid(true);
		return 1;
	}

	col.setValid(false);
	return 0;
}

int TriangleMesh::throwRayCsr(const Ray &ray, Collision &col) const
{
	auto &&p = ray.origin();
	const RayInv ri(ray);
	CellMarcher march;
	if (!m_bb || !march.init(*m_bb, m_grid.rx(), m_grid.ry(), m_grid.rz(), ri, ray))
	{
		col.setValid(false);
		return 0;
	}

	do
	{
		PERF_COUNT(kMeshBucketLookup);
		unsigned count = 0;
		const auto idx = march.linearIndex(m_grid.rx(), m_grid.ry());
		const auto *ids = m_grid.cellIds(idx, count);
		if (!count)
		{
			continue;
		}

		std::vector<Collision> cols;
		for (unsigned i = 0; i < count; i++)
		{
			if (m_triangles[ids[i]].throwRay(ray, col))
			{
				if (!ray.direction().follows((col.position() - ray.origin()).unit()))
				{
					cols.emplace_back(col);
				}
			}
		}

		if (!cols.empty())
		{
			auto mind = (cols[0].position() - p).length();
			col = cols[0];
			for (auto &&c : cols)
			{
				auto ds = (c.position() - p).length();
				if (ds < mind)
				{
					col = c;
				}
			}

			col.setColor(m_color);
			col.setValid(true);
			return 1;
		}
	} while (march.advance());

	col.setValid(false);
	return 0;
}

int TriangleMesh::throwRayBvh(const Ray &ray, Collision &col) const
{
	if (m_bvh.throwRay(m_triangles, ray, col))
	{
		col.setColor(m_color);
		col.setValid(true);
		return 1;
	}
	col.setValid(false);
	return 0;
}

bool TriangleMesh::hasCollision(const Ray &ray) const
{
	if (GeoGrid::backend() == MeshBackend::kRef)
	{
		return hasCollisionRef(ray);
	}
	if (GeoGrid::backend() == MeshBackend::kBvh)
	{
		return hasCollisionBvh(ray);
	}
	return hasCollisionCsr(ray);
}

bool TriangleMesh::hasCollisionRef(const Ray &ray) const
{
	Collision col;

	m_bb->throwRay(ray, col);

	if (col.position().distance(ray.origin()) > ray.length())
	{
		return false;
	}

	// const auto &p = ray.origin();

	auto sp = col.position();

	auto prev = m_grid.size();

	do
	{
		const auto triangles = m_grid.getList(ray, sp);

		if (!triangles || prev == triangles->index)
		{
			break;
		}

		prev = triangles->index;

		for (const auto &id : *(triangles->listRef))
		{
			if (m_triangles[id].throwRay(ray, col))
			{
				return !(ray.length() > 0.0 &&
						 col.position().distance(ray.origin()) > ray.length());
			}
		}
	} while (m_bb->contains(sp));

	return false;
}

bool TriangleMesh::hasCollisionCsr(const Ray &ray) const
{
	Collision col;

	m_bb->throwRay(ray, col);

	if (col.position().distance(ray.origin()) > ray.length())
	{
		return false;
	}

	const RayInv ri(ray);
	CellMarcher march;
	if (!m_bb || !march.init(*m_bb, m_grid.rx(), m_grid.ry(), m_grid.rz(), ri, ray))
	{
		return false;
	}

	do
	{
		PERF_COUNT(kMeshBucketLookup);
		unsigned count = 0;
		const auto idx = march.linearIndex(m_grid.rx(), m_grid.ry());
		const auto *ids = m_grid.cellIds(idx, count);
		for (unsigned i = 0; i < count; i++)
		{
			if (m_triangles[ids[i]].throwRay(ray, col))
			{
				return !(ray.length() > 0.0 &&
						 col.position().distance(ray.origin()) > ray.length());
			}
		}
	} while (march.advance());

	return false;
}

bool TriangleMesh::hasCollisionBvh(const Ray &ray) const
{
	return m_bvh.hasCollision(m_triangles, ray);
}

void TriangleMesh::updateBoundingBox()
{
	m_bb->clear();

	for (const auto &v : m_vertices)
	{
		m_bb->extend(v);
	}
}
