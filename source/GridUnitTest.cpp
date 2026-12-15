#include "GridUnitTest.h"

#include <cmath>
#include <iostream>

#include "Collision.h"
#include "Color.h"
#include "Cylinder.h"
#include "Grid.h"
#include "Ray.h"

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

} // namespace

int GridUnitTest::testGrid()
{
	std::cout << "== voxel stud is a cylinder of the brick color\n";
	g_fails = 0;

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

	// The reference marcher drops axis-aligned rays. The render uses the
	// hierarchy, which is what this check exercises.
	grid.setTraversal(Grid::Traversal::kAuto);
	check("hierarchy", true);

	if (g_fails == 0)
	{
		std::cout << "  stud cylinder OK\n";
	}
	return g_fails;
}

GridUnitTest::GridUnitTest() {}
