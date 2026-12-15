#include "TransformUnitTest.h"

#include <cmath>
#include <iostream>
#include <memory>
#include <string>

#include "Camera.h"
#include "ImageProperties.h"
#include "MathUtils.h"
#include "Matrix44.h"
#include "Sampler.h"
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

bool near(scalar a, scalar b, scalar eps = scalar(1e-9))
{
	return std::fabs(a - b) < eps;
}

bool nearVec(const v3s &a, const v3s &b, scalar eps = scalar(1e-9))
{
	return near(a.x(), b.x(), eps) && near(a.y(), b.y(), eps) &&
		   near(a.z(), b.z(), eps);
}

/// Maya row-major rotation around Y by 90 degrees (right-hand).
Matrix44 mayaYaw90(const v3s &translation = v3s::zero)
{
	return Matrix44{0.0, 0.0, -1.0, 0.0, 0.0, 1.0, 0.0, 0.0,
					1.0, 0.0, 0.0,  0.0, translation.x(), translation.y(),
					translation.z(), 1.0};
}

Camera makeTestCamera(const Matrix44 &worldFromCamera)
{
	std::shared_ptr<const ImageProperties> props =
		std::make_shared<ImageProperties>(100000u, 100000u);
	Camera cam(std::move(props));
	cam.set(v3s::zero, v3s::constZ, scalar(4.0), scalar(1.27), scalar(1.7786));
	cam.setFocalLength(scalar(2.0));
	cam.setLensSize(scalar(0.0));
	cam.setPixelRadius(scalar(0.0));
	cam.setTransform(worldFromCamera);
	return cam;
}

} // namespace

int TransformUnitTest::run()
{
	std::cout << "== transforms: 4x4 multiply, inverse, camera rays\n";
	g_fails = 0;

	{
		const Matrix44 a{2.0, 0.0, 0.0, 0.0, 0.0, 3.0, 0.0, 0.0,
						 0.0, 0.0, 4.0, 0.0, 5.0, 6.0, 7.0, 1.0};
		if (!a.isEquivalent(Matrix44::identity44 * a, scalar(1e-12)) ||
			!a.isEquivalent(a * Matrix44::identity44, scalar(1e-12)))
		{
			fail("identity multiply did not return the same matrix");
		}
		const Matrix44 back = a * a.inverse();
		if (!back.isEquivalent(Matrix44::identity44, scalar(1e-9)))
		{
			fail("A * inverse(A) was not identity at 1e-9");
		}
		const Matrix44 forth = a.inverse() * a;
		if (!forth.isEquivalent(Matrix44::identity44, scalar(1e-9)))
		{
			fail("inverse(A) * A was not identity at 1e-9");
		}
	}

	{
		const Matrix44 m{2.0, 0.0, 0.0, 0.0, 0.0, 3.0, 0.0, 0.0,
						 0.0, 0.0, 4.0, 0.0, 1.0, 2.0, 3.0, 1.0};
		const v3s p(4.0, 5.0, 6.0);
		const v3s got = m.transformPoint(p);
		const v3s old = (p * m.getScale()) + m.origin();
		if (!nearVec(got, old))
		{
			fail("diagonal scale+translate does not match the old vertex path");
		}
		if (!nearVec(m.transformPoint(v3s::zero), m.origin()))
		{
			fail("transformPoint(0) is not the translation row");
		}
	}

	{
		const Matrix44 yaw = mayaYaw90();
		const v3s x = yaw.transformVector(v3s::constX);
		const v3s z = yaw.transformVector(v3s::constZ);
		if (!nearVec(x, v3s(0.0, 0.0, -1.0)) || !nearVec(z, v3s(1.0, 0.0, 0.0)))
		{
			fail("90 degree Maya Y rotation did not map the XZ basis");
		}
		const v3s n = yaw.transformNormal(v3s::constX);
		if (!nearVec(n, v3s(0.0, 0.0, -1.0)))
		{
			fail("inverse-transpose of a pure rotation did not match the vector");
		}
	}

	{
		TriangleMesh mesh;
		mesh.setTransform(mayaYaw90(v3s(1.0, 2.0, 3.0)));
		mesh.open();
		mesh.addVertexTransformed(v3s::constX);
		mesh.addVertexNormalTransformed(v3s::constX);
		if (mesh.vertices().empty() || mesh.vertexNormals().empty() ||
			!nearVec(mesh.vertices().back(), v3s(1.0, 2.0, 2.0)) ||
			!nearVec(mesh.vertexNormals().back(), v3s(0.0, 0.0, -1.0)))
		{
			fail("mesh import did not apply the full matrix to points and normals");
		}
	}

	{
		Sampler a(1u);
		Sampler b(1u);
		Camera identity = makeTestCamera(Matrix44::identity44);
		const Matrix44 yaw = mayaYaw90(v3s(3.0, 4.0, 5.0));
		Camera rotated = makeTestCamera(yaw);
		const v2s center(0.5, 0.5);
		const Ray idRay = identity.ray(center, a);
		const Ray rotRay = rotated.ray(center, b);
		const v3s expectedDir = yaw.transformVector(idRay.direction()).unit();
		if (!nearVec(rotRay.direction().unit(), expectedDir, scalar(1e-9)))
		{
			fail("rotated camera ray did not match the rotated identity basis");
		}
		if (!nearVec(rotRay.origin(), v3s(3.0, 4.0, 5.0), scalar(1e-9)))
		{
			fail("zero-lens camera origin is not the translation row");
		}

		v3s localLook(0.0, 0.0, 1.0);
		localLook.rotateX(scalar(2.0) * (MU::PI / 8.0));
		localLook.setUnit();
		const v3s expectedLook = yaw.transformVector(localLook).unit();
		if (rotRay.direction().unit().dot(expectedLook) < scalar(0.999999))
		{
			fail("center ray is not the historical look rotated by the camera matrix");
		}
	}

	if (g_fails == 0)
	{
		std::cout << "  transforms: OK\n";
	}
	else
	{
		std::cout << "  transforms: FAILED (" << g_fails << ")\n";
	}
	return g_fails;
}
