#ifndef VXGEOGRID_H
#define VXGEOGRID_H

#include "BoundingBox.h"
#include <cstdint>
#include <set>
#include <utility>
#include <vector>

namespace vxCore
{

class TriRef;

using TriangleIds = std::vector<unsigned long>;
using TriangleIdsRef = std::shared_ptr<TriangleIds>;

/// name to be changed
struct SearchResult
{
	SearchResult(unsigned long in, const TriangleIdsRef &ref)
	    : index(in), listRef(ref)
	{
	}
	unsigned long index;
	TriangleIdsRef listRef;
};

///
/// Per-mesh accelerator selected by VXR_MESH.
/// ref keeps the original store and plane-offset walk.
/// csr is the compact cell list plus a DDA marcher.
/// bvh (the default) is the closest-hit triangle tree owned by TriangleMesh.
enum class MeshBackend
{
	kRef,
	kCsr,
	kBvh
};

///
/// \brief The vxGeoGrid class
///
class GeoGrid final
{
	///
	/// \brief m_bb
	///
	std::shared_ptr<BoundingBox> m_bb;
	// TODO: above 11 this becomes problematic, investigate why.
	unsigned int m_rx = {11u};
	unsigned int m_ry = {5u};
	unsigned int m_rz = {11u};

	scalar m_xSlice;
	scalar m_ySlice;
	scalar m_zSlice;

	scalar m_c_xBoxSize;
	scalar m_c_yBoxSize;
	scalar m_c_zBoxSize;

	std::vector<scalar> m_xvalues;
	std::vector<scalar> m_yvalues;
	std::vector<scalar> m_zvalues;

public:
	///
	/// \brief vxGeoGrid
	///
	GeoGrid();
	///
	/// \brief vxGeoGrid
	/// \param rx
	/// \param ry
	/// \param rz
	///
	GeoGrid(unsigned int rx, unsigned int ry, unsigned int rz)
	    : m_rx(rx), m_ry(ry), m_rz(rz)
	{
	}
	///
	/// \brief updateCache
	///
	void updateCache();
	///
	/// \brief setResolution
	/// \param x
	/// \param y
	/// \param z
	///
	void setResolution(unsigned int x, unsigned int y, unsigned int z);
	///
	/// \brief m_members
	///
	std::vector<std::unique_ptr<SearchResult>> m_members;
	///
	/// \brief bb
	/// \return
	///
	std::shared_ptr<BoundingBox> bb() const;
	///
	/// \brief setBb
	/// \param bb
	///
	void setBb(const std::shared_ptr<BoundingBox> &bb);
	///
	/// \brief size
	/// \return
	///
	unsigned long size() const;
	///
	/// \brief index
	/// \param a
	/// \param b
	/// \param c
	/// \return
	///
	unsigned long index(unsigned int a, unsigned int b, unsigned int c) const;
	///
	/// \brief numVoxels
	/// \return
	///
	unsigned long numVoxels() const;
	///
	/// \brief rx
	/// \return
	///
	unsigned int rx() const;
	///
	/// \brief setRx
	/// \param rx
	///
	void setRx(unsigned int rx);
	///
	/// \brief ry
	/// \return
	///
	unsigned int ry() const;
	///
	/// \brief setRy
	/// \param ry
	///
	void setRy(unsigned int ry);
	///
	/// \brief rz
	/// \return
	///
	unsigned int rz() const;
	///
	/// \brief setRz
	/// \param rz
	///
	void setRz(unsigned int rz);
	///
	/// \brief linearLookupVoxel
	/// \param v
	/// \param a
	/// \param b
	/// \param c
	/// \return
	///
	unsigned long linearLookupVoxel(const v3s &v, int &a, int &b, int &c) const;
	///
	/// \brief lookupVoxel
	/// \param v
	/// \param a
	/// \param b
	/// \param c
	/// \return
	///
	unsigned long lookupVoxel(const v3s &v, int &a, int &b, int &c) const;
	///
	/// \brief locateAndRegister
	/// \param tri
	/// \param triangleID
	///
	void locateAndRegister(const TriRef &tri, unsigned long triangleID);
	///
	/// \brief getList
	/// \param ray
	/// \param sp
	/// \return
	///
	const SearchResult *getList(const Ray &ray, v3s &sp) const;
	///
	/// \brief indexIsValid
	/// \param idx
	/// \return
	///
	bool indexIsValid(const long idx) const;
	///
	/// \brief hasTriangles
	/// \param idx
	/// \return
	///
	bool hasTriangles(const long idx) const;

	/// VXR_MESH=ref|csr|bvh. Unset or empty is bvh. setBackend overrides it.
	static void setBackend(MeshBackend mode);
	static MeshBackend backend();
	static const char *backendName();

	/// Flatten pending CSR inserts. No-op on the reference store.
	void finalize();
	/// Slides the slice coordinates. The shared bounding box is moved by the caller.
	void translate(const v3s &delta);

	/// CSR cell contents. count is 0 when the cell is empty.
	const std::uint32_t *cellIds(unsigned long idx, unsigned &count) const;

private:
	void locateAndRegisterRef(const TriRef &tri, unsigned long triangleID);
	void locateAndRegisterCsr(const TriRef &tri, unsigned long triangleID);

	std::vector<std::pair<std::uint32_t, std::uint32_t>> m_pending;
	std::vector<std::uint32_t> m_offsets;
	std::vector<std::uint32_t> m_ids;
};
}
#endif // VXGEOGRID_H
