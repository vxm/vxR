#ifndef VXGRIDMC
#define VXGRIDMC
#include <memory>

#include <algorithm>
#include <array>
#include <bitset>
#include <climits>
#include <cmath>

#include "CirclesMap.h"
#include "Geometry.h"
#include "Global.h"
#include "Object.h"

#include <iostream>
#include <time.h>
#include <vector>

#include "MathUtils.h"
#include "Ray.h"
#include "TriangleMesh.h"

namespace vxCore
{

class Grid;
class Box;

struct VoxelData
{
	unsigned char c{0b0000'0000};
	///
	/// \brief activate
	/// \param active
	///
	void activate(bool active);
	///
	///
	/// \brief active
	/// \return
	/// Returns true if any bit is active
	bool active() const;
	///
	/// \brief activeBit
	/// \param bit
	/// \return
	/// Returns true if the bit occupying the parameter
	/// position is 1 otherwise false.
	bool activeBit(unsigned int bit) const;
	///
	/// \brief activateBit
	/// \param bit
	///
	void activateBit(unsigned int bit);
	///
	/// \brief deactivateBit
	/// \param bit
	///
	void deactivateBit(unsigned int bit);
	///
	/// \brief activate
	///
	void activate();
	///
	/// \brief deactivate
	///
	void deactivate();
	///
	/// \brief byte
	/// \return
	///
	unsigned char byte() const;
	///
	/// \brief setByte
	/// \param ci
	///
	void setByte(const unsigned char ci);
};

static_assert(sizeof(VoxelData) == 1,
			  "VoxelData size is wrong, should be 8 bits");

///
/// \brief The Voxel class
/// This is a temporary interchange struct data
/// it is not meant to be stored in the grid data.
class VoxelInfo
{
public:
	long long index{0ull};

	long x{0ul};
	long y{0ul};
	long z{0ul};

	VoxelData data;
	v3s position;
	scalar size;
};

///
/// \brief The vxGrid class
/// Represents a geometry defined by grid of active voxels
class Grid final : public Geometry
{
protected:
	std::vector<VoxelData> m_data;

	v3s m_position;
	scalar m_size = {5.0};
	scalar m_bevelRadius = 0;
	scalar m_blockVariation = 0;
	scalar m_circleStrength = 0;
	CirclesMap::Pattern m_circlePattern = CirclesMap::Pattern::Rim;
	bool m_studs = true;
	long m_resolution = {5u};

	scalar m_c_invRes = {1 / (scalar)5.0};

	/// cache objects
	scalar m_c_voxelSize = {1.0};
	scalar m_c_halfVoxelSize = {.5};
	long m_c_resXres = {25};
	long m_c_resXresXres = {125};
	scalar m_xmin = {0.0};
	scalar m_xmax = {0.0};
	scalar m_ymin = {0.0};
	scalar m_ymax = {0.0};
	scalar m_zmin = {0.0};
	scalar m_zmax = {0.0};

	Geometry *m_visibleVoxelGeo = nullptr;

	/// Occupancy hierarchy, see rebuildOccupancy.
	std::vector<unsigned char> m_occ1;
	std::vector<unsigned char> m_occ2;
	long m_occCells1 = 0;
	long m_occCells2 = 0;
	bool m_occValid = false;

	enum class Flood { GroundedSolids, ExteriorAir };
	std::vector<bool> boundaryConnected(Flood mode) const;

	bool intersectVoxel(const Ray &ray, Collision &col, long x, long y, long z) const;
	Color blockColor(const VoxelData &data, long x, long y, long z) const;
	Color faceColor(const Collision &hit, const Color &brick) const;

public:
	///
	/// \brief vxGrid
	///
	Grid();
	void setBevelRadius(scalar radius) { m_bevelRadius = std::max(0.0, radius); }
	void setStuds(bool enabled) { m_studs = enabled; m_occValid = false; }
	/// Albedo only. Both strengths are in [0, 1] and default to zero.
	void setBlockVariation(scalar amount);
	void setCircleStrength(scalar amount);
	void setCirclePattern(CirclesMap::Pattern pattern) { m_circlePattern = pattern; }
	///
	/// \brief vxGrid
	/// \param position
	/// \param size
	///
	Grid(const v3s &position, scalar size);
	///
	/// \brief vxGrid
	/// \param x
	/// \param y
	/// \param z
	/// \param size
	///
	Grid(scalar x, scalar y, scalar z, scalar size);

	~Grid() = default;

	// GETTER AND SETTERS
	///
	/// \brief createGridData
	/// \param resolution
	///
	void createGridData(const long resolution);
	///
	/// \brief setResolution
	/// \param resolution
	///
	scalar voxelWidth() const { return m_c_voxelSize; }
	void setResolution(long resolution);
	///
	/// \brief setSize
	/// \param size
	///
	void setSize(const scalar size);
	///
	/// \brief size
	/// \return
	///
	long size() const;
	///
	/// \brief setPosition
	/// \param position
	///
	void setPosition(const v3s &position);
	///
	/// \brief position
	/// \return
	///
	v3s position() const;
	v3s materialPosition(const v3s &world) const override { return world - m_position; }
	scalar curvatureMask(const Collision &hit, scalar scale) const override;
	///
	/// \brief resolution
	/// \return
	///
	long resolution() const;
	///
	/// \brief setBoxSize
	///
	void setBoxSize();

	///
	/// \brief updateCaches
	/// Called once the voxels are final (and after every change to them). It
	/// rebuilds the occupancy hierarchy used to skip empty space.
	void updateCaches();
	///
	/// \brief rebuildOccupancy
	/// One pass over the voxels. Builds the level 1 grid (one byte per 8x8x8
	/// voxels) and, from 128 voxels per side, the level 2 grid (8x8x8 level 1
	/// cells). A cell is also set when a voxel of the layer below it, along Y, is
	/// active, because an empty voxel on top of an active one is still hit
	/// (a cylinder stud on its +Y face), see throwRayReference. Until it is called, and after
	/// any change to the voxels, the ray traversal uses throwRayReference.
	void rebuildOccupancy();
	/// True when the occupancy grids match the voxels.
	bool occupancyValid() const { return m_occValid; }
	/// Cells per side of the level 1 and level 2 grids (0 when there is none).
	long occupancyCells1() const { return m_occCells1; }
	long occupancyCells2() const { return m_occCells2; }
	///
	/// \brief throwRayReference
	/// Walk every voxel along the ray without using occupancy caches.
	int throwRayReference(const Ray &ray, Collision &col) const;
	/// Which traversal throwRay uses. kAuto takes the occupancy grids when they
	/// are valid. The environment variable VXR_GRID=ref selects kReference at
	/// start up, setTraversal overrides it afterwards.
	enum class Traversal
	{
		kAuto,
		kReference
	};
	static void setTraversal(Traversal mode);
	static Traversal traversal();

	///
	/// \brief updateBB
	///
	void updateBB();
	///
	/// \brief createDiagonals
	/// \param colorIndex
	///
	void createDiagonals(unsigned char colorIndex = 11);
	///
	/// \brief createCorners
	/// \param colorIndex
	///
	void createCorners(unsigned char colorIndex);
	///
	/// \brief createRoof
	/// \param offset
	/// \param colorIndex
	///
	void createRoof(long offset = 0, unsigned char colorIndex = 11);
	///
	/// \brief createGround
	/// \param offset
	/// \param colorIndex
	///
	void createGround(scalar y_threshold = 0, unsigned char colorIndex = 11);
	///
	/// \brief createEdges
	/// \param colorIndex
	///
	void createEdges(unsigned char colorIndex = 12);
	///
	/// \brief fill
	/// \param colorIndex
	///
	void fill(unsigned char colorIndex = 5);
	///
	/// \brief createSphere
	/// \param center
	/// \param radio
	/// \param colorIndex
	///
	void createSphere(const v3s &center, const scalar radio,
					  unsigned char colorIndex = 11);
	///
	/// \brief createSphere
	/// \param x
	/// \param y
	/// \param z
	/// \param radio
	/// \param colorIndex
	///
	void createSphere(scalar x, scalar y, scalar z, const scalar radio,
					  unsigned char colorIndex = 11);
	///
	/// \brief getRandomBoolean
	/// \param ratio
	/// \return
	///
	bool getRandomBoolean(scalar ratio = 1.0);
	///
	/// \brief createRandom
	/// \param ratio
	/// \param y_threshold
	///
	void createRandom(scalar ratio = 1.0, scalar y_threshold = -10000.0);
	///
	/// \brief addGeometry
	/// \param geo
	///
	void addGeometry(const vxTriangleMeshHandle &geo, unsigned char palette = 15);

	// A finite Mandelbrot extrusion oriented in the XY plane.
	struct Fractal
	{
		v3s center{0, 0, 0};
		scalar width = 3.2;
		scalar depth = 0.1;
		int iterations = 128;
		int bands = 0;
		scalar orbitRelief = 0;
		scalar trapRadius = 0;
		int terraces = 0;
		int axis = 2;
		scalar roll = 0;
		std::vector<int> layerPalette;
		int palette = 21;
		int rimPalette = 4;
		scalar noiseRelief = 0;
		bool positive = false;
		bool subtract = false;
	};
	void addFractal(const Fractal &shape);
	///
	/// \brief dumpFileInMemory
	/// \param fileName
	///
	void dumpFileInMemory(const std::string &fileName);
	///
	/// \brief dumpNumericTypeInMemory
	///
	void dumpNumericTypeInMemory();

	//////////////////////////////////////////////////The game of life//////////
	///
	void markCellAsDead(VoxelData &cell);
	///
	/// \brief markCellForGenesis
	/// \param cell
	///
	void markCellForGenesis(VoxelData &cell);
	///
	/// \brief neighboursAlive
	/// \param idx
	/// \return
	///
	unsigned int neighboursAlive(long long idx);

	///
	/// \brief playGameOfLife
	///	Any live cell with fewer than two live neighbours dies, as if caused by
	/// under-population. 	Any live cell with two or three live neighbours
	/// lives on to the next generation. 	Any live cell with more than three live
	/// neighbours dies, as if by over-population. 	Any dead cell with
	/// exactly three live neighbours becomes a live cell, as if by reproduction.
	long long playGameOfLife();
	///
	/// \brief killTheDead
	/// \return
	///
	long long killTheDead();

	//////////////////////////////////////////////////The game of life//////////
	////////////////////////////////////////////////// END /////////////////////

	// OPERATION WITH GRID
	///
	/// \brief index
	/// \param x
	/// \param y
	/// \param z
	/// \return
	///
	long long index(const long x, const long y, const long z) const;
	///
	/// \brief neighbourVoxel
	/// \param ray
	/// \param sp
	/// \return
	///
	VoxelInfo neighbourVoxel(const VoxelInfo &orig,
							 const std::array<int, 3> &moves) const;
	///
	/// \brief initialize
	/// \param value
	/// sets every single vxl to 0.
	void initialize(bool value = false);
	///
	/// \brief numActiveVoxels
	/// \return
	/// returns number of active voxels
	long numActiveVoxels();
	///
	/// \brief getNumberOfVoxels
	/// \return
	/// returns true if voxel at x y z is active
	long getNumberOfVoxels() const;
	///
	/// \brief active
	/// \param pos
	/// \return
	/// returns true if voxel at index is active
	///
	bool active(const v3s &pos) const;
	///
	/// \brief active
	/// \param idx
	/// \return
	///
	bool active(long long idx) const;
	///
	////// \brief active
	////// \param x
	////// \param y
	////// \param z
	////// \return
	// returns true if voxel at index is active
	bool active(const long x, const long y, const long z) const;
	///
	/// \brief activate
	/// \param x
	/// \param y
	/// \param z
	/// sets active voxel at coordinates x y z
	void activate(const long x, const long y, const long z);
	///
	/// \brief activate
	/// \param pos
	/// \return
	/// sets active voxel at world space position
	/// returns true if could find a voxel.
	bool activate(const v3s &pos);
	///
	/// \brief activeInRange
	/// \param pos
	/// \return
	///
	bool activeInRange(const v3s &pos) const;
	///
	/// \brief deactivate
	/// \param x
	/// \param y
	/// \param z
	/// sets unactive vxl at coordinates x y z
	void deactivate(const long x, const long y, const long z);
	///
	/// \brief getElement
	/// \param x
	/// \param y
	/// \param z
	/// \return
	/// returns true if element at local coords
	/// is true
	bool getElement(const long x, const long y, const long z) const;
	///
	/// \brief setElementColorIndex
	/// \param x
	/// \param y
	/// \param z
	/// \param c
	///
	void setElementColorIndex(const long x, const long y, const long z,
							  const unsigned char c);
	///
	/// \brief setElement
	/// \param x
	/// \param y
	/// \param z
	/// \param value
	/// changes the value of the element at local
	/// coords x y z to be same as parameter value
	void setElement(const long x, const long y, const long z, bool value);
	///
	/// \brief setElement
	/// \param idx
	/// \param value
	///
	void setElement(long long idx, bool value);
	///
	/// \brief getVoxelPosition
	/// \param iX
	/// \param iY
	/// \param iZ
	/// \return
	///
	v3s getVoxelPosition(const long iX, const long iY, const long iZ) const;
	///
	/// \brief getVoxelPosition
	/// \param idx
	/// \return
	///
	v3s getVoxelPosition(long long idx) const;
	///
	/// World-space position clamped to the nearest voxel on each axis.
	long long indexAtPosition(const v3s &pos) const;
	///
	/// \brief vxAt
	/// \param idx
	/// \return
	///
	VoxelData &vxAt(const long long idx);
	///
	/// \brief vxAt
	/// \param idx
	/// \return
	///
	VoxelData vxAt(const long long idx) const;
	///
	/// \brief vxAtPosition
	/// \param position
	/// \return
	///
	VoxelData &vxAtPosition(const v3s &position);
	///
	/// \brief vxAt
	/// \param iX
	/// \param iY
	/// \param iZ
	/// \return
	///
	VoxelData &vxAt(const long iX, const long iY, const long iZ);
	///
	/// \brief vxAtPosition
	/// \param position
	/// \return
	///
	VoxelData vxAtPosition(const v3s &position) const;
	///
	/// \brief vxAt
	/// \param iX
	/// \param iY
	/// \param iZ
	/// \return
	///
	VoxelData vxAt(const long iX, const long iY, const long iZ) const;
	///
	/// \brief inGrid
	/// \param pnt
	/// \param tolerance
	/// \return
	///
	bool isInside(const v3s &pnt, scalar tolerance) const;
	///
	/// \brief inGrid
	/// \param pnt
	/// \return
	///
	bool isInside(const v3s &pnt) const;
	///
	/// \brief elementColorIndex
	/// \param x
	/// \param y
	/// \param z
	/// \return
	///
	unsigned char elementColorIndex(const long x, const long y,
									const long z) const;
	///
	/// \brief bitInBufferData
	/// \param idx
	/// \return
	///
	bool bitInBufferData(const long long idx) const;
	///
	/// \brief getComponentsOfIndex
	/// \param idx
	/// \param retx
	/// \param rety
	/// \param retz
	///
	void getComponentsOfIndex(const long idx, long &retx, long &rety,
							  long &retz) const;

	// renderable interface
	virtual bool throwRay(const Ray &ray) const override;
	virtual int throwRay(const Ray &ray, Collision &col) const override;
	virtual bool hasCollision(const Ray &ray) const override;

	// Geometry interface
	virtual void updateBoundingBox() override;
	long long legolizeColors();
	void createBox(const BoundingBox &bb, unsigned char colorIndex);
	/// Fraction of the voxel size. One stud, on +Y only.
	static constexpr scalar kStudRadiusScale = 0.28;
	static constexpr scalar kStudHeightScale = 0.18;
	///
	/// \brief fillCave
	/// \param roomMin
	/// \param roomMax
	/// \param mouth
	/// \param mouthRadius
	/// \param colorIndex
	/// Fills the grid, then clears a room, a capsule from the room center
	/// out through mouth, and a vertical shaft of skylightRadius so light
	/// from above can reach the room. A skylight radius of 0 leaves the roof.
	/// When floorY is above -1e19, voxels whose center is at or below floorY
	/// stay solid, so the mouth and the windows cannot dig the floor out.
	void fillCave(const v3s &roomMin, const v3s &roomMax, const v3s &mouth,
				  scalar mouthRadius, scalar skylightRadius,
				  unsigned char colorIndex, scalar floorY = -1.0e20);
	void fillColumns();
	/// Fill only air with no face-connected path to any outer face.
	void fillEnclosed(unsigned char palette);
	/// Remove centers inside a world-space ellipsoid, rolled from +X toward +Y.
	void carveEllipsoid(const v3s &center, const v3s &radii, scalar rollDegrees);
	/// Remove solids without a face-connected path to local y = 0.
	void keepGrounded();
	/// Highest exposed surface under the footprint that sits near nearY,
	/// including the stud. False when nothing qualifies.
	bool floorUnder(scalar minX, scalar maxX, scalar minZ, scalar maxZ,
					scalar nearY, scalar &height) const;
	///
	/// \brief applyNoise
	/// \param scale
	/// \param carveBelow
	/// \param addAbove
	/// \param colorIndex
	/// Samples 3D value noise at each voxel. Active voxels below carveBelow
	/// are removed. Empty voxels above addAbove that touch a solid neighbor
	/// are added, so the volume grows lumps and loses holes.
	/// floorY at or above -1e19 keeps voxels at or below that center from
	/// being carved, so a cave floor stays under the meshes.
	void applyNoise(scalar scale, scalar carveBelow, scalar addAbove,
					unsigned char colorIndex, scalar floorY = -1.0e20);
	Geometry *getVisibleVoxelGeo() const;
	void setVisibleVoxelGeo(Geometry *visibleVoxelGeo);
}; // namespace vxCore

/*
 *
  vxGrid grid(2.5, 2.5, 2.5, 5);
  grid.setResolution(5);

  for(int i=0; i<5; i++)
  {
  v3
 pos(i+.1,i+.1,i+.1);

  auto idx =
 grid.indexAtPosition(pos);

  std::cout <<
 "index at position " << pos
  << std::endl;

  std::cout << "
 is " << idx
  << std::endl;
  }
*/

} // namespace vxCore
#endif //_VXGRIDMC_
