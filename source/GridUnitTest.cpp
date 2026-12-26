#include "GridUnitTest.h"

#include <cmath>
#include <future>
#include <iostream>
#include <limits>
#include <stdexcept>

#include "Collision.h"
#include "Color.h"
#include "Cylinder.h"
#include "Grid.h"
#include "Volume.h"
#include "Ray.h"
#include "TriangleMesh.h"

using namespace vxCore;

namespace
{

int g_fails = 0;

void fail(const char *msg)
{
	std::cout << "  FAIL " << msg << std::endl;
	g_fails++;
}

bool near(scalar a, scalar b, scalar tol = scalar(1e-4))
{
	return std::abs(a - b) <= tol;
}

bool sameColor(const Color &a, const Color &b)
{
	return near(a.r(), b.r(), scalar(1e-5)) && near(a.g(), b.g(), scalar(1e-5)) &&
		   near(a.b(), b.b(), scalar(1e-5));
}

int cast(Grid &grid, const Ray &ray, Collision &col)
{
	if (!grid.testBoundingBox(ray, col))
	{
		col.setValid(false);
		return 0;
	}
	return grid.throwRay(ray, col);
}

void testBlockPaint()
{
	Grid grid(v3s::zero, 8);
	grid.setResolution(8);
	grid.setStuds(false);
	grid.vxAt(2, 3, 4).setByte(3);
	const Color tint(.6, .7, .8, .375);
	grid.setColor(tint);
	grid.updateCaches();
	const auto same = [](const Color &a, const Color &b) {
		return a.r() == b.r() && a.g() == b.g() && a.b() == b.b() && a.alpha() == b.alpha();
	};
	const auto face = [&](const v3s &n, scalar offset = 0, VisionType type = VisionType::kAll) {
		const auto tangent = n.x() == 0 ? v3s::constX : v3s::constZ;
		const Ray ray(grid.getVoxelPosition(2, 3, 4) + n * 2 + tangent * offset, n.inverted(), type);
		Collision hit;
		if (!cast(grid, ray, hit))
			fail("missing coloured voxel face");
		return hit;
	};
	const auto front = v3s::constZ;
	const auto plain = face(front);
	if (!same(plain.color(), Color::indexColor(3) * tint))
		fail("disabled block paint changed the palette");
	grid.setBlockVariation(.3);
	const auto varied = face(front).color();
	for (const auto &n : {v3s::constX, v3s::constMinusX, v3s::constY, v3s::constMinusY,
						  v3s::constZ, v3s::constMinusZ})
		if (!same(face(n, .3, VisionType::kOpaque).color(), varied))
			fail("block tint changed with face, UV or ray type");
	const auto repeat = std::async(std::launch::async, [&] {
		MU::seedRand(27, 2);
		const scalar expected = MU::getRand();
		MU::seedRand(27, 2);
		const auto sample = face(front);
		return same(varied, sample.color()) && MU::getRand() == expected;
	}).get();
	if (!repeat || same(plain.color(), varied) || varied.alpha() != tint.alpha())
		fail("block tint changed alpha, consumed sample randomness or varied between workers");

	// Each offset is a fraction of a unit cell, from the centre outwards.
	using Pattern = CirclesMap::Pattern;
	grid.setCircleStrength(1);
	const auto expect = [&](scalar distance, scalar gain) {
		for (const auto &n : {v3s::constX, v3s::constY, v3s::constZ})
		{
			const auto painted = face(n, distance).color();
			if (!sameColor(painted, varied * gain) || painted.alpha() != tint.alpha())
				fail("circle radius, pigment or alpha on a plain voxel");
		}
	};
	expect(0, 1.10); expect(.25, 1.10 * .82); expect(.34, 1); expect(.46, .72);
	grid.setCirclePattern(Pattern::Disk);
	expect(.349, 1.14); expect(.351, 1); expect(.495, 1);
	grid.setCirclePattern(Pattern::Rings);
	expect(.074, .68); expect(.076, 1); expect(.299, 1); expect(.305, .60);
	expect(.311, 1.18); expect(.399, 1.18); expect(.405, .60); expect(.411, .94);
	expect(.489, .94); expect(.491, .74);
	grid.setCircleStrength(.5);
	expect(.35, 1.09);
	const auto shadow = face(front, 0, VisionType::kOpaque);
	const auto c = grid.getVoxelPosition(2, 3, 4);
	if (!grid.occupancyValid() || shadow.m_primitiveId != plain.m_primitiveId ||
		shadow.normal() != plain.normal() || shadow.position() != plain.position() ||
		!grid.hasCollision(Ray(c + front * 2, v3s::constMinusZ)) ||
		grid.hasCollision(Ray(c + v3s(.51, 0, 2), v3s::constMinusZ)))
		fail("paint changed occupancy, normals or shadow geometry");

	grid.setCircleStrength(0);
	grid.setBlockVariation(0);
	if (!same(face(front).color(), plain.color()))
		fail("turning paint off did not recover the original colour");
	grid.setBlockVariation(.3);
	grid.setPosition({-8, 4, 1});
	grid.setStuds(true);
	grid.updateCaches();
	const auto seam = face(v3s::constY, .46).color();
	grid.setCircleStrength(1);
	if (!same(face(v3s::constY).color(), varied) || !same(seam, varied * .72) ||
		!same(face(v3s::constY, .46).color(), seam))
		fail("stud lost the supporting cell tint or acquired a second seam");

	grid.setStuds(false);
	grid.setCircleStrength(0);
	grid.setSize(16);
	for (long x = 0; x < 8; ++x)
		grid.vxAt(x, 3, 4).setByte(3);
	grid.updateCaches();
	bool brighter = false, darker = false, hue = false;
	const auto base = plain.color();
	for (long x = 0; x < 8; ++x)
	{
		const Ray ray(grid.getVoxelPosition(x, 3, 4) + front * 3, v3s::constMinusZ);
		Collision hit, ref;
		if (!grid.throwRay(ray, hit) || !grid.throwRayReference(ray, ref) ||
			!same(hit.color(), ref.color()) || (x == 2 && !same(hit.color(), varied)))
			fail("moving, resizing or changing traversal altered a cell tint");
		const auto p = hit.color();
		const scalar r = p.r() / base.r(), g = p.g() / base.g(), b = p.b() / base.b();
		brighter |= r > 1;
		darker |= r < 1;
		hue |= r != g;
		if (std::min({r, g, b}) < .7 || std::max({r, g, b}) > 1.3 ||
			std::max({r, g, b}) - std::min({r, g, b}) > .075 || p.alpha() != tint.alpha())
			fail("block variation exceeded its strength or hue budget");
	}
	if (!brighter || !darker || !hue)
		fail("nearby blocks lack independent intensity or hue variation");

	// At maximum strength some cells saturate before the circular highlight.
	grid.setColor(Color(1, 1, 1, tint.alpha()));
	grid.setBlockVariation(1);
	grid.setCirclePattern(Pattern::Disk);
	grid.setCircleStrength(1);
	for (long x = 0; x < 8; ++x)
	{
		Collision hit;
		if (!grid.throwRay(Ray(grid.getVoxelPosition(x, 3, 4) + front * 3, v3s::constMinusZ), hit))
			fail("lost a bright voxel");
		const auto p = hit.color();
		for (scalar channel : {p.r(), p.g(), p.b()})
			if (!(channel >= 0 && channel <= 1))
				fail("paint exceeded the albedo range");
	}
	for (auto setter : {&Grid::setBlockVariation, &Grid::setCircleStrength})
		for (scalar bad : {-0.1, 1.1, std::numeric_limits<scalar>::quiet_NaN()})
			try
			{
				(grid.*setter)(bad);
				fail("accepted an invalid block paint setting");
			}
			catch (const std::invalid_argument &) {}
}

void testBevels()
{
	const auto original = Grid::traversal();
	for (const auto mode : {Grid::Traversal::kAuto, Grid::Traversal::kReference})
		for (const long density : {4, 16, 37})
		{
			Grid::setTraversal(mode);
			Grid grid({0, 0, 0}, density);
			grid.setResolution(density);
			grid.setStuds(false);
			grid.activate(1, 1, 1);
			grid.updateCaches();
			const auto c = grid.getVoxelPosition(1, 1, 1);
			const Ray grazing(c + v3s(0.49, 2, 0.49), v3s::constMinusY);
			if (!grid.hasCollision(grazing))
				fail("sharp grid lost a corner");
			grid.setBevelRadius(0.1);
			Collision hit;
			if (cast(grid, grazing, hit) || grid.hasCollision(grazing))
				fail("rounded voxel casts a shadow outside its silhouette");
			// The edge arc has radius .1 and centre (.4, .4) in XZ.
			for (const scalar z : {2.0, 0.49})
				if (!cast(grid, Ray(c + v3s(0.46, 0, z), v3s::constMinusZ), hit) ||
					(hit.position() - c - v3s(0.46, 0, 0.48)).length() > 1e-12 ||
					(hit.normal() - v3s(0.6, 0, 0.8)).length() > 1e-12)
					fail("voxel bevel arc position or normal");
			const auto diagonal = v3s(1, 1, 1).unit();
			if (!cast(grid, Ray(c + diagonal * 2, diagonal.inverted()), hit) ||
				(hit.position() - c - v3s(0.4, 0.4, 0.4) - diagonal * 0.1).length() > 1e-12 ||
				(hit.normal() - diagonal).length() > 1e-12)
				fail("rounded voxel corner did not meet the three edge arcs");
			grid.setBevelRadius(10);
			if (!cast(grid, Ray(c + diagonal * 2, diagonal.inverted()), hit) ||
				(hit.position() - c - diagonal * 0.5).length() > 1e-12)
				fail("maximum bevel should reduce one plain voxel to an inscribed sphere");
			grid.setStuds(true);
			grid.updateCaches();
			const auto seat = Grid::kStudRadiusScale;
			const auto edge = seat + std::sqrt((0.5 - seat) * (0.5 - seat) - (0.49 - seat) * (0.49 - seat));
			if (!cast(grid, Ray(c + v3s(2, 0.49, 0), v3s::constMinusX), hit) ||
				!near(hit.position().x() - c.x(), edge, 1e-12))
				fail("an oversized bevel undercut the open base of a stud");
			grid.setStuds(false);
			grid.setBevelRadius(0.1);
			grid.activate(2, 1, 1);
			grid.updateCaches();
			if (!cast(grid, Ray(c + v3s(0.49, 0, 2), v3s::constMinusZ), hit) ||
				!near(hit.position().z() - c.z(), 0.5, 1e-12) || hit.normal() != v3s::constZ)
				fail("bevel opened a gap between coplanar neighbours");
		}
	Grid::setTraversal(original);

	Cylinder cylinder;
	cylinder.setRadius(0.5);
	cylinder.setHeight(1);
	cylinder.setBevelRadius(0.1);
	cylinder.updateBoundingBox();
	Collision hit;
	for (const auto &ray : {Ray({0.46, 2, 0}, v3s::constMinusY), Ray({0.46, 0, 0}, v3s::constY)})
		if (!cylinder.throwRay(ray, hit) || (hit.position() - v3s(0.46, 0.48, 0)).length() > 1e-12 ||
			(hit.normal() - v3s(0.6, 0.8, 0)).length() > 1e-12)
			fail("rounded cylinder rim on entry or exit");
	if (cylinder.hasCollision(Ray({0.49, 0.49, 2}, v3s::constMinusZ)))
		fail("rounded cylinder kept a sharp shadow");
	if (!Cylinder::intersectStanding(Ray({0.46, -1, 0}, v3s::constY), v3s::zero, 0.5, 1, hit, 0.1) ||
		!near(hit.position().y(), 0.98, 1e-12))
		fail("rounded stud lost its open bottom");
}

void testVoxelization()
{
	auto mesh = std::make_shared<TriangleMesh>();
	mesh->open();
	mesh->addVertexTransformed({0.1, 0.1, 4.5});
	mesh->addVertexTransformed({9.8, 0.1, 4.5});
	mesh->addVertexTransformed({0.1, 9.8, 4.5});
	mesh->addTriangle(0, 1, 2).computeArea();
	mesh->close();
	Grid grid({5, 5, 5}, 10);
	grid.setResolution(10);
	for (int pass = 0; pass < 2; ++pass)
	{
		grid.addGeometry(mesh);
		if (!grid.active(3, 3, 4) || (grid.vxAt(3, 3, 4).byte() & 0x7f) != 15 ||
			grid.active(8, 8, 4) || grid.active(3, 3, 5))
			fail("mesh voxelization missed a face interior or filled its bounds");
	}
	grid.vxAt(3, 3, 6).setByte(15);
	grid.vxAt(3, 1, 6).setByte(7);
	grid.fillColumns();
	if ((grid.vxAt(3, 2, 6).byte() & 0x7f) != 15 ||
		(grid.vxAt(3, 0, 6).byte() & 0x7f) != 7 ||
		grid.active(3, 0, 5) || grid.active(3, 9, 6))
		fail("column fill crossed a boundary or lost a palette index");
}

void testGrounded()
{
	Grid grid;
	grid.setResolution(8);
	grid.initialize(false);
	// A hooked overhang needs a sideways and then downward flood.
	for (long y = 0; y <= 4; ++y)
		grid.activate(2, y, 2);
	grid.activate(3, 4, 2);
	grid.activate(3, 4, 3);
	grid.vxAt(3, 3, 3).setByte(22);
	grid.activate(7, 0, 7); // Second component with its own ground contact.
	grid.activate(0, 1, 7); // No wrapping from x = 7 to x = 0.
	grid.activate(2, 7, 1); // No wrapping from y = 7 to y = 0.
	grid.activate(1, 5, 2); // Edge contact only.
	grid.activate(1, 6, 2);
	grid.updateCaches();
	grid.keepGrounded();
	if (grid.occupancyValid() || grid.numActiveVoxels() != 9 ||
		!grid.active(7, 0, 7) || (grid.vxAt(3, 3, 3).byte() & 127) != 22 ||
		grid.active(0, 1, 7) || grid.active(2, 7, 1) || grid.active(1, 5, 2))
		fail("grounded grid lost its overhang, palette or separate floor support, or kept an island");
	grid.deactivate(2, 0, 2);
	grid.deactivate(7, 0, 7);
	grid.keepGrounded();
	if (grid.numActiveVoxels() != 0)
		fail("grid with no support retained floating voxels");
}

void testFillEnclosed()
{
	Grid grid;
	grid.setResolution(7);
	for (int axis = 0; axis < 3; ++axis)
		for (int sign : {-1, 1})
		{
			grid.initialize(true);
			// Only one open face leads to the center. A separate cavity
			// touches the air at (0, 0, 1) along an edge, never a face.
			long p[] = {3, 3, 3};
			for (int step = 0; step <= 3; ++step)
			{
				p[axis] = 3 + sign * step;
				grid.deactivate(p[0], p[1], p[2]);
			}
			grid.deactivate(0, 0, 1);
			grid.deactivate(1, 1, 1);
			grid.deactivate(1, 1, 2);
			grid.vxAt(2, 1, 1).setByte(7);
			grid.updateCaches();
			grid.fillEnclosed(24);
			if (grid.occupancyValid() || grid.numActiveVoxels() != 343 - 5 ||
				grid.active(3, 3, 3) || grid.active(0, 0, 1) ||
				(grid.vxAt(1, 1, 1).byte() & 127) != 24 ||
				(grid.vxAt(1, 1, 2).byte() & 127) != 24 ||
				(grid.vxAt(2, 1, 1).byte() & 127) != 7)
				fail("enclosed fill leaked, closed an exterior tunnel or recolored a wall");
		}
	try
	{
		grid.fillEnclosed(25);
		fail("accepted an invalid interior palette");
	}
	catch (const std::invalid_argument &) {}
}

void testEllipsoid()
{
	Grid grid({-3, 2, 7}, 3.5);
	grid.setResolution(7);
	grid.setStuds(false);
	grid.initialize(true);
	grid.updateCaches();
	const auto center = grid.getVoxelPosition(3, 3, 3);
	grid.carveEllipsoid(center, {1.5, 0.2, 0.3}, 405);
	// At half-unit pitch, exactly five centers on the +X,+Y diagonal fit.
	if (grid.occupancyValid() || grid.numActiveVoxels() != 343 - 5 ||
		grid.active(1, 1, 3) || grid.active(5, 5, 3) || grid.active(3, 3, 3) ||
		!grid.active(4, 2, 3) || !grid.active(3, 3, 4))
		fail("ellipsoid roll, translated center or semiaxes");
	grid.carveEllipsoid(center, {0.3, 0.3, 2}, 0);
	grid.updateCaches();
	const auto front = center + v3s(0, 0, 3);
	if (grid.hasCollision(Ray(front, v3s::constMinusZ)) ||
		!grid.hasCollision(Ray(front + v3s(0.5, 0, 0), v3s::constMinusZ)))
		fail("through cut cast a shadow or opened a neighboring column");

	const auto invalid = [&](v3s c, v3s radii, scalar roll) {
		try
		{
			grid.carveEllipsoid(c, radii, roll);
			fail("accepted invalid ellipsoid parameters");
		}
		catch (const std::invalid_argument &) {}
	};
	const scalar inf = std::numeric_limits<scalar>::infinity();
	invalid(center, {0, 1, 1}, 0);
	invalid(center, {1, -1, 1}, 0);
	invalid(center, {1, 1, inf}, 0);
	invalid({inf, 0, 0}, {1, 1, 1}, 0);
	invalid(center, {1, 1, 1}, std::numeric_limits<scalar>::quiet_NaN());
}

void testFractal()
{
	Grid grid({2, 3, -1}, 4.25);
	grid.setResolution(17);
	grid.setStuds(false);
	Grid::Fractal shape;
	shape.center = grid.position();
	shape.depth = 0.75;
	shape.iterations = 32;
	grid.vxAt(8, 8, 8).setByte(7);
	grid.updateCaches();
	grid.addFractal(shape);
	// At pitch 0.25, columns 14, 10, 6 and 2 have c = -2, -1, 0 and 1.
	if (!grid.active(14, 8, 8) || !grid.active(10, 8, 8) ||
		!grid.active(6, 8, 8) || grid.active(2, 8, 8))
		fail("Mandelbrot membership or escape boundary");
	if (grid.active(6, 8, 6) || !grid.active(6, 8, 7) ||
		!grid.active(6, 8, 9) || grid.active(6, 8, 10))
		fail("Mandelbrot extrusion depth");
	if ((grid.vxAt(8, 8, 8).byte() & 127) != 7 ||
		(grid.vxAt(6, 8, 8).byte() & 127) != shape.palette)
		fail("Mandelbrot changed existing cells or lost its palette");
	const auto count = grid.numActiveVoxels();
	grid.addFractal(shape);
	shape.center = {2, 3, 20};
	grid.addFractal(shape);
	if (grid.numActiveVoxels() != count)
		fail("Mandelbrot repeat or clipping");

	grid.initialize(false);
	shape.center = grid.position();
	shape.orbitRelief = 0.9;
	shape.bands = 1;
	grid.addFractal(shape);
	if (!grid.active(6, 8, 7) || grid.active(8, 8, 7) ||
		(grid.vxAt(2, 8, 9).byte() & 127) != shape.rimPalette)
		fail("Mandelbrot orbit depth or exterior band");
	grid.initialize(false);
	shape.positive = true;
	grid.addFractal(shape);
	if (!grid.active(6,8,9) || grid.active(8,8,9) || !grid.active(2,8,7))
		fail("upward Mandelbrot extrusion must mirror the relief");
	shape.subtract = true;
	grid.vxAt(0,0,0).setByte(7);
	grid.addFractal(shape);
	if (grid.active(6,8,9) || grid.active(2,8,7) || !grid.active(0,0,0))
		fail("subtractive Mandelbrot clipping");
	shape.positive = false;
	shape.subtract = false;
	shape.orbitRelief = 0;
	shape.bands = 0;
	shape.terraces = 4;
	shape.layerPalette = {4, 7, 21};
	for (int axis = 0; axis < 3; ++axis)
	{
		grid.initialize(false);
		shape.axis = axis;
		grid.addFractal(shape);
		long cell[] = {8, 8, 8};
		for (int k = 6; k <= 10; ++k)
		{
			cell[axis] = k;
			const int expected = k >= 7 && k <= 9 ? shape.layerPalette[9 - k] : -1;
			const int actual = grid.active(cell[0], cell[1], cell[2])
				? grid.vxAt(cell[0], cell[1], cell[2]).byte() & 127 : -1;
			if (actual != expected)
				fail("Mandelbrot axis or rear-to-front color order");
		}
	}
	grid.initialize(false);
	shape.roll = 90;
	grid.addFractal(shape);
	if (!grid.active(8, 10, 8) || grid.active(8, 2, 8))
		fail("rotated Mandelbrot section");
	shape.layerPalette.push_back(-1);
	try
	{
		grid.addFractal(shape);
		fail("accepted invalid Mandelbrot layer color");
	}
	catch (const std::invalid_argument &) {}
	shape.layerPalette.clear();
	for (long invalid : {0L, -1L, std::numeric_limits<long>::max()})
	{
		try
		{
			grid.setResolution(invalid);
			fail("accepted invalid grid resolution");
		}
		catch (const std::invalid_argument &) {}
	}
	shape.iterations = 0;
	try
	{
		grid.addFractal(shape);
		fail("accepted zero Mandelbrot iterations");
	}
	catch (const std::invalid_argument &) {}
}

void testMedia()
{
	const Volume slab({0,0,0}, {2,3,4}, {.5,1,0}, 2);
	const Ray through({-1,1,1}, v3s::constX);
	const auto energy = slab.transmit(Color(1,2,3,.7), slab.column(through));
	if (!near(energy.r(), std::exp(-2.), 1e-14) || !near(energy.g(), 2*std::exp(-4.), 1e-14) ||
		energy.b() != 3 || energy.alpha() != .7 || slab.column(through, .5) != 0 ||
		slab.column(through, 1.5) != 1 || slab.column(Ray({1,1,1},v3s::constX)) != 2 ||
		slab.column(Ray({0,3,1},v3s::constX)) != 0)
		fail("bounded Beer-Lambert absorption or endpoint clipping");

	// Compare the ordered walk with independent intersections of every
	// cell on a translated, anisotropic lattice, including corner crossings.
	Volume field({-1,-2,-3}, {2,2,3}, {0,0,0});
	std::vector<scalar> cells;
	for (int i = 0; i < 24; ++i) cells.push_back((i*7)%13);
	field.setGrid({3,4,2}, cells);
	auto check = [&](const Ray &ray, scalar limit) {
		scalar expected = 0;
		for (int z = 0; z < 2; ++z)
			for (int y = 0; y < 4; ++y)
				for (int x = 0; x < 3; ++x)
				{
					const v3s low(x-1, y-2, 3*z-3);
					const Volume cell(low, low + v3s(1,1,3), v3s::zero, cells[x+3*y+12*z]);
					expected += cell.column(ray, limit);
				}
		if (!near(field.column(ray, limit), expected, 1e-12))
			fail("volume integration disagrees with per-cell clipping");
	};
	check(Ray({-2,-3,-6},{1,1,3}), 20);
	check(Ray({2,1,3},{-1,-1,-3}), 20);
	check(Ray({0,0,0},{-1,0,0}), 1);
	for (int i = 1; i <= 61; ++i)
		check(Ray({.2*i-6.,.3,-.4}, {std::cos(i),.36,std::sin(i)}), .17*i);

	Volume fog({0,0,0}, {4,2,2}, {.1,.1,.1});
	fog.setScattering({.4,.4,.4}, .55);
	fog.setGrid({4,1,1}, {0,1,0,2});
	const auto total = fog.column(through);
	if (total != 3) fail("volume density integral");
	for (scalar u : {.1,.8})
	{
		scalar distance;
		const auto weight = fog.sample(through, 10, total, u, distance);
		const scalar optical = -std::log1p(-u*(1-std::exp(-1.5)));
		if (!near(.5*fog.column(through, distance), optical, 1e-13) ||
			!near(weight.r(), .8*(1-std::exp(-1.5)), 1e-14))
			fail("scattering inverse CDF or constant source integral");
	}
	scalar sum = 0, moment = 0;
	constexpr int count = 32768;
	for (int i = 0; i < count; ++i)
	{
		const scalar c = 2*(i+.5)/count - 1;
		const scalar w = fog.phase(c)*4*std::acos(-1.)/count;
		sum += w;
		moment += c*w;
	}
	if (!near(sum,1,1e-7) || !near(moment,.55,1e-7))
		fail("Henyey-Greenstein normalization or mean cosine");
}

} // namespace

int GridUnitTest::testGrid()
{
	std::cout << "== voxel coordinates, traversal and stud shading\n";
	g_fails = 0;
	testMedia();
	testBlockPaint();
	testBevels();
	testVoxelization();
	testGrounded();
	testFillEnclosed();
	testEllipsoid();
	testFractal();

	{
		Grid moved(v3s(-3, 2, 7), 1.0);
		moved.setResolution(8);
		moved.setSize(4.0);
		for (long long i = 0; i < moved.getNumberOfVoxels(); ++i)
		{
			if (moved.indexAtPosition(moved.getVoxelPosition(i)) != i)
			{
				fail("voxel center does not round-trip on a translated grid");
				break;
			}
		}

		const v3s corner(-1, 4, 9);
		const v3s face(-1, 1.25, 6.25);
		if (moved.indexAtPosition(corner) != moved.index(7, 7, 7) ||
			moved.indexAtPosition(face) != moved.index(7, 2, 2))
		{
			fail("a point on a maximum face wrapped to another row");
		}

		const v3s center = moved.getVoxelPosition(7, 2, 2);
		const v3s outside = face + v3s::constX;
		if (!moved.activate(face) || !moved.active(7, 2, 2) ||
			!moved.active(center) || !moved.activeInRange(center) ||
			moved.active(outside) || moved.activate(outside))
		{
			fail("world-space activation and lookup disagree");
		}
		VoxelInfo start{};
		start.x = 7;
		start.y = 2;
		start.z = 1;
		start.index = moved.index(start.x, start.y, start.z);
		const auto next = moved.neighbourVoxel(start, {0, 0, 1});
		const auto pastEdge = moved.neighbourVoxel(start, {1, 0, 0});
		if (next.index != moved.index(7, 2, 2) || !next.data.active() ||
			pastEdge.index != -1 || pastEdge.data.active())
		{
			fail("neighbour lookup used the wrong stride or crossed a grid edge");
		}
		const Ray hit(outside, v3s::constMinusX);
		const Ray miss(outside + v3s::constZ, v3s::constMinusX);
		// Writes invalidate occupancy. Direct queries must work even without
		// a previous bounding-box test or an explicit cache rebuild.
		if (!moved.hasCollision(hit) || moved.hasCollision(miss))
		{
			fail("uncached voxel occlusion");
		}
		moved.updateCaches();
		if (!moved.hasCollision(hit) || moved.hasCollision(miss))
		{
			fail("cached voxel occlusion");
		}
	}

	Grid grid(v3s::zero, scalar(1.0));
	grid.setResolution(4);
	grid.updateBoundingBox();
	const Color tint(0.5, 0.25, 0.8, 1.0);
	grid.setColor(tint);
	grid.vxAt(1, 1, 1).setByte(3);

	const v3s center = grid.getVoxelPosition(1, 1, 1);
	const scalar vs = scalar(1.0) / scalar(4.0);
	const scalar top = center.y() + vs * scalar(0.5);
	const scalar radius = vs * Grid::kStudRadiusScale;
	const scalar height = vs * Grid::kStudHeightScale;
	const Color brick = Color::indexColor(3) * tint;

	{
		Collision direct;
		const v3s base(center.x(), top, center.z());
		const Ray down(v3s(center.x(), scalar(2.0), center.z()), v3s(0.0, -1.0, 0.0));
		if (Cylinder::intersectStanding(down, base, radius, height, direct) != 1 ||
			!near(direct.position().y(), top + height) ||
			direct.normal().y() < scalar(0.9))
		{
			fail("stud cap is not the cylinder top");
		}
		const scalar dz = radius * scalar(0.6);
		const scalar expectX = center.x() - std::sqrt(radius * radius - dz * dz);
		Collision side;
		const Ray across(v3s(center.x() - scalar(2.0), top + height * scalar(0.5),
							 center.z() + dz),
						 v3s(1.0, 0.0, 0.0));
		if (Cylinder::intersectStanding(across, base, radius, height, side) != 1 ||
			!near(side.position().x(), expectX, scalar(1e-4)) ||
			std::abs(side.position().x() - (center.x() - radius)) < scalar(1e-4))
		{
			fail("stud side is not a round cylinder");
			std::cout << "    side x " << side.position().x() << " circle " << expectX
					  << " box " << (center.x() - radius) << std::endl;
		}
	}

	const auto check = [&](const char *label, bool hierarchical) {
		if (hierarchical)
		{
			grid.updateCaches();
			grid.setTraversal(Grid::Traversal::kAuto);
		}
		else
		{
			grid.setTraversal(Grid::Traversal::kReference);
		}

		{
			Collision col;
			col.setUV({0.01, 0.01});
			const Ray inside(center, v3s::constMinusY);
			if (grid.throwRay(inside, col) != 1 || !sameColor(col.color(), brick) ||
				!near(col.u(), 0.5) || !near(col.v(), 0.5) || grid.curvatureMask(col, vs) != 0)
			{
				fail("a ray starting inside inherited a previous brick seam");
			}
		}

		// Move across a stud and onto the top of the brick. Its upper lip
		// faces out, its foot faces in, and the center of the cap is flat.
		const auto topMask = [&](scalar offset) {
			Collision col;
			const Ray down({center.x() + offset, 2, center.z()}, v3s::constMinusY);
			if (!cast(grid, down, col))
				fail("missing stud or brick top");
			return grid.curvatureMask(col, vs * 0.1);
		};
		if (topMask(0) != 0 || topMask(radius - vs * 0.01) < 0.95 ||
			topMask(radius + vs * 0.01) > -0.95)
			fail("stud curvature did not distinguish lip and foot");

		for (long resolution : {4, 8})
		{
			// Keep the same world-space distance to an edge. Increasing the
			// grid density must not widen or narrow a resolved band.
			Grid wall({3, -1, 2}, 2);
			wall.setResolution(resolution);
			wall.activate(1, 1, 1);
			const scalar half = 1.0 / resolution;
			const v3s p = wall.getVoxelPosition(1, 1, 1);
			const Ray ray(p + v3s(half - 0.025, 0, -2), v3s::constZ);
			const auto mask = [&]() {
				if (hierarchical)
					wall.updateCaches();
				Collision col;
				if (!cast(wall, ray, col))
					fail("missing voxel side");
				return wall.curvatureMask(col, 0.05);
			};
			if (!near(mask(), 0.5, 1e-12))
				fail("exposed grid edge");
			wall.activate(2, 1, 1);
			if (mask() != 0)
				fail("coplanar brick join picked up curvature");
			wall.activate(2, 1, 0);
			if (!near(mask(), -0.5, 1e-12))
				fail("recessed grid edge");
		}

		{
			const Ray ray(v3s(center.x(), scalar(2.0), center.z()),
						  v3s(0.02, -1.0, 0.01));
			Collision col;
			const int hit = cast(grid, ray, col);
			if (hit != 1 || !sameColor(col.color(), brick) ||
				!near(col.position().y(), top + height, scalar(2e-3)) ||
				col.normal().y() < scalar(0.9))
			{
				fail(hierarchical ? "stud cap (hierarchy)" : "stud cap (reference)");
				std::cout << "    " << label << " ret " << hit << " cap y "
						  << col.position().y() << " expected " << (top + height)
						  << std::endl;
			}
		}

		{
			const scalar dz = radius * scalar(0.6);
			const scalar expectX =
				center.x() - std::sqrt(radius * radius - dz * dz);
			const Ray ray(v3s(center.x() - scalar(2.0), top + height * scalar(0.5),
							  center.z() + dz),
						  v3s(1.0, 0.002, 0.0));
			Collision col;
			if (cast(grid, ray, col) != 1 || !sameColor(col.color(), brick) ||
				!near(col.position().x(), expectX, scalar(1e-3)) ||
				col.normal().y() > scalar(0.2))
			{
				fail(hierarchical ? "stud side (hierarchy)" : "stud side (reference)");
				std::cout << "    " << label << " side x " << col.position().x()
						  << " expected " << expectX << " box would be "
						  << (center.x() - radius) << std::endl;
			}
		}

		{
			const Ray ray(v3s(center.x() + vs * scalar(0.42), scalar(2.0), center.z()),
						  v3s(0.002, -1.0, 0.0));
			Collision col;
			if (cast(grid, ray, col) != 1 || !near(col.position().y(), top, scalar(1e-3)) ||
				col.position().y() > top + height * scalar(0.5))
			{
				fail(hierarchical ? "brick top outside stud (hierarchy)"
								  : "brick top outside stud (reference)");
			}
		}

		{
			const Ray ray(v3s(center.x() - scalar(2.0), center.y(), center.z()),
						  v3s(1.0, 0.002, 0.001));
			Collision col;
			if (cast(grid, ray, col) != 1 || !sameColor(col.color(), brick) ||
				col.normal().x() > scalar(-0.5) ||
				!near(col.position().y(), center.y(), vs * scalar(0.2)))
			{
				fail(hierarchical ? "plain side face (hierarchy)"
								  : "plain side face (reference)");
			}
		}
	};

	const auto saved = Grid::traversal();
	check("reference", false);
	check("hierarchy", true);
	Grid::setTraversal(saved);

	if (g_fails == 0)
	{
		std::cout << "  voxel grid OK\n";
	}
	return g_fails;
}

GridUnitTest::GridUnitTest() {}
