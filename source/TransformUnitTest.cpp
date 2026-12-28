#include "TransformUnitTest.h"

#include <cmath>
#include <iomanip>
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

/// Maya row-major rotation around X by 90 degrees (Y toward +Z).
Matrix44 mayaPitchX90(const v3s &translation = v3s::zero)
{
	return Matrix44{1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0,
					0.0, -1.0, 0.0, 0.0, translation.x(), translation.y(),
					translation.z(), 1.0};
}

/// Scene matrices from cam_identity / cam_from_below / cam_roll (translation last row).
Matrix44 sceneIdentityCam()
{
	return Matrix44{1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0,
					0.0, 0.0, 1.0, 0.0, -2.4, 0.5, -2.4, 1.0};
}

Matrix44 sceneFromBelowCam()
{
	return Matrix44{0.94312784449,   0.327529276362, -0.0568721555096, 0.0,
					-0.327529276362, 0.886255688981, -0.327529276362,  0.0,
					-0.0568721555096, 0.327529276362, 0.94312784449,   0.0,
					-1.15, -0.4, -1.15, 1.0};
}

Matrix44 sceneRollCam()
{
	return Matrix44{0.953153908355,  0.29883623875,  0.046846091645, 0.0,
					-0.29883623875,  0.906307787037, 0.29883623875,  0.0,
					0.046846091645, -0.29883623875,  0.953153908355, 0.0,
					-2.4, 0.5, -2.4, 1.0};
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

void printCenterRay(const char *label, Camera &cam)
{
	const Ray r = cam.lookRay();
	const v3s o = r.origin();
	const v3s d = r.direction().unit();
	std::cout << std::setprecision(17);
	std::cout << "  center-ray " << label << " origin=(" << o.x() << ", " << o.y()
			  << ", " << o.z() << ") dir=(" << d.x() << ", " << d.y() << ", "
			  << d.z() << ")\n";
}

void assertLookMatchesMatrix(const char *label, const Matrix44 &worldFromCamera)
{
	Camera cam = makeTestCamera(worldFromCamera);
	const Ray center = cam.lookRay();
	const v3s expected =
		worldFromCamera.transformVector(cam.cameraSpaceLook()).unit();
	if (!nearVec(center.direction().unit(), expected, scalar(1e-9)))
	{
		fail(label);
	}
	if (!nearVec(center.origin(), worldFromCamera.origin(), scalar(1e-9)))
	{
		fail(label);
	}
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
		// Recover the sampled row and column by intersecting the ray with
		// the focus plane. Exercise both gate axes and the frame corners.
		for (const auto width : {3840u, 79u})
		{
			const unsigned height = width == 3840 ? 2160 : 173;
			Camera cam(std::make_shared<ImageProperties>(width, height));
			cam.set(v3s::zero, v3s::constZ, 4, 1.12, 1.59);
			cam.setTransform(Matrix44::identity44);
			cam.setThinLens(true);
			cam.setFocalLength(2.3);
			cam.setLensSize(.05);
			cam.setBoxFilter(true);
			const auto axis = cam.cameraSpaceLook();
			const v3s across(std::sqrt(.5), 0, -std::sqrt(.5));
			for (const unsigned samples : {1u, 4u, 192u})
			{
				Sampler sampler(samples);
				for (unsigned i = 0; i < 48; ++i)
				{
					const unsigned row = (i%2) ? height-1 : 0;
					const unsigned col = (i%4 < 2) ? width-1 : 0;
					MU::seedRand(123, i);
					const scalar yf = (row+MU::getRand())/height;
					const scalar xf = (col+MU::getRand())/width;
					MU::seedRand(123, i);
					const auto ray = cam.ray({scalar(row)/height,scalar(col)/width}, sampler);
					const auto p = ray.origin()+ray.direction()*
						((4-axis.dot(ray.origin()))/axis.dot(ray.direction()));
					const scalar x = (.5-p.dot(across)*2.3/(8*std::tan(1.59/2)));
					const scalar y = (.5-p.y()*2.3/(8*std::tan(1.12/2)));
					if (std::abs(x-xf) > 2e-14 || std::abs(y-yf) > 2e-14)
					{
						fail("box sampling did not cover the correct sensor pixel");
						break;
					}
				}
			}
		}
	}

	{
		Camera cam = makeTestCamera(Matrix44::identity44);
		cam.setThinLens(true);
		const auto axis = cam.cameraSpaceLook();
		const v2s pixel(0.28, 0.71);
		Sampler sampler(1u);
		auto onPlane = [&](const Ray &ray) {
			return ray.origin() + ray.direction() *
				((4 - axis.dot(ray.origin())) / axis.dot(ray.direction()));
		};
		const auto expected = onPlane(cam.ray(pixel, sampler));
		cam.setLensSize(0.1);
		for (int i = 0; i < 32; ++i)
		{
			Sampler sample(1u);
			const auto ray = cam.ray(pixel, sample);
			if (std::abs(axis.dot(ray.origin())) > 1e-12 || ray.origin().length() > 0.100000001 ||
				!nearVec(onPlane(ray), expected, 1e-9))
				fail("circular aperture or off-axis planar focus");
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
		if (!nearVec(identity.cameraSpaceLook(), localLook, scalar(1e-9)))
		{
			fail("cameraSpaceLook is not +Z after the 45 degree XZ yaw");
		}

		assertLookMatchesMatrix(
			"90 degree Y: center ray != transformVector(cameraSpaceLook)", yaw);
		assertLookMatchesMatrix(
			"90 degree X: center ray != transformVector(cameraSpaceLook)",
			mayaPitchX90(v3s(1.0, 2.0, 3.0)));
		assertLookMatchesMatrix(
			"from-below: center ray != transformVector(cameraSpaceLook)",
			sceneFromBelowCam());
		assertLookMatchesMatrix(
			"roll: center ray != transformVector(cameraSpaceLook)", sceneRollCam());

		Camera idScene = makeTestCamera(sceneIdentityCam());
		Camera belowScene = makeTestCamera(sceneFromBelowCam());
		Camera rollScene = makeTestCamera(sceneRollCam());
		printCenterRay("identity", idScene);
		printCenterRay("from-below", belowScene);
		printCenterRay("roll", rollScene);

		const v3s belowDir = belowScene.lookRay().direction().unit();
		if (belowDir.y() <= scalar(0.3))
		{
			fail("from-below center ray should look toward +Y");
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
