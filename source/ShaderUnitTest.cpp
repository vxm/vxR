#include "ShaderUnitTest.h"

#include <cmath>
#include <iostream>

#include "Camera.h"
#include "Collision.h"
#include "Color.h"
#include "Denoise.h"
#include "Light.h"
#include "MathUtils.h"
#include "Matrix44.h"
#include "Ray.h"

#include <string>
#include <vector>

using namespace vxCore;

namespace
{

int g_fails = 0;

void fail(const char *msg)
{
	std::cout << "  FAIL " << msg << std::endl;
	g_fails++;
}

bool near(scalar a, scalar b)
{
	return std::abs(a - b) < scalar(1e-5);
}

Collision hitAt(const v3s &pos, const v3s &n)
{
	Collision col;
	col.setPosition(pos);
	col.setNormal(n);
	col.setValid(true);
	return col;
}

} // namespace

int ShaderUnitTest::run()
{
	std::cout << "== shaders: color blend, reflection, unshadowed lights\n";
	g_fails = 0;

	{
		const Color a(1, 0, 0, 0);
		const Color b(0, 1, 0.25, 1);
		const Color mid = MU::lerp(a, b, scalar(0.5));
		if (!near(mid.r(), scalar(0.5)) || !near(mid.g(), scalar(0.5)) ||
			!near(mid.b(), scalar(0.125)) || !near(mid.alpha(), scalar(0.5)))
		{
			fail("color lerp wrote blue into alpha");
		}
	}

	{
		if (MU::filmic(0) != scalar(0.0) || MU::filmic(-2) != scalar(0.0))
		{
			fail("filmic shoulder let a dark value through");
		}
		const scalar mid = MU::filmic(1);
		const scalar hot = MU::filmic(4);
		if (!(mid > scalar(0.6) && mid < scalar(0.95) && hot > mid &&
			  hot < scalar(1.0) && MU::filmic(40) == scalar(1.0)))
		{
			fail("filmic shoulder did not compress a highlight");
		}
		const scalar encoded = MU::srgbEncode(scalar(0.18));
		if (!(encoded > scalar(0.45) && encoded < scalar(0.48)))
		{
			fail("sRGB encode of mid grey landed outside the display range");
		}
		const Color sun = MU::displayColor(Color(8, 2, 0.4, 1));
		if (!(sun.r() > sun.g() && sun.g() > sun.b() && sun.r() <= scalar(1.0)))
		{
			fail("display grade washed the sun out to white");
		}
	}

	{
		const scalar a = MU::noise3(0.2, 0.4, 0.8);
		const scalar b = MU::noise3(0.2, 0.4, 0.8);
		const scalar c = MU::noise3(4.2, 1.7, -2.0);
		if (!near(a, b) || a < scalar(0.0) || a > scalar(1.0) || c < scalar(0.0) ||
			c > scalar(1.0))
		{
			fail("3D noise left 0..1 or was not stable");
		}
	}

	{
		const Color a = Color::indexColor(0);
		const Color b = Color::indexColor(2);
		const Color c = Color::indexColor(9);
		if (near(a.r(), b.r()) && near(a.g(), b.g()) && near(a.b(), b.b()))
		{
			fail("brick colors 0 and 2 are the same");
		}
		if (!(c.b() > c.r() && c.b() > c.g()))
		{
			fail("brick color 9 is not the blue slot");
		}
	}

	{
		const v3s dir = v3s(0.3, 0.4, 0.8).unit();
		const v3s back = MU::directionFromDomeUv(MU::normalToCartesian(dir));
		if (dir.dot(back) < scalar(0.999))
		{
			fail("dome uv does not map back to the same direction");
		}
	}

	{
		const auto bounced = MU::reflect(v3s(0, -1, 0), v3s(0, 1, 0));
		if (!near(bounced.x(), 0) || !near(bounced.y(), 1) || !near(bounced.z(), 0))
		{
			fail("a downward ray on an upward normal did not reflect upward");
		}

		const auto i = v3s(1, -1, 0).unit();
		const auto grazed = MU::reflect(i, v3s(0, 1, 0));
		const auto expect = v3s(1, 1, 0).unit();
		if (!near(grazed.x(), expect.x()) || !near(grazed.y(), expect.y()) ||
			!near(grazed.z(), expect.z()))
		{
			fail("45 degree reflection is not the mirror of the incoming ray");
		}
	}

	{
		PointLight lamp;
		lamp.setColor(Color(1, 1, 1, 1));
		lamp.setIntensity(2);
		lamp.setComputeShadows(false);
		lamp.setPosition(v3s(0, 3, 0));

		const Ray down(v3s(0, 1, 0), v3s(0, -1, 0));
		const auto lit = lamp.acummulationLight(down, hitAt(v3s(0, 0, 0), v3s(0, 1, 0)));
		if (lit.r() <= 0 || lit.g() <= 0 || lit.b() <= 0)
		{
			fail("point light with shadows off did not light a facing surface");
		}

		const auto back =
			lamp.acummulationLight(down, hitAt(v3s(0, 0, 0), v3s(0, -1, 0)));
		if (back.r() != 0 || back.g() != 0 || back.b() != 0)
		{
			fail("point light lit a surface facing away from it");
		}
	}

	{
		SphereLight lamp;
		lamp.setColor(Color(1, 0.5, 0.25, 1));
		lamp.setIntensity(1);
		lamp.setRadius(0);
		lamp.setComputeShadows(false);
		lamp.setPosition(v3s(0, 4, 0));

		const Ray down(v3s(0, 1, 0), v3s(0, -1, 0));
		const auto lit = lamp.acummulationLight(down, hitAt(v3s(0, 0, 0), v3s(0, 1, 0)));
		if (lit.r() <= 0)
		{
			fail("sphere light with shadows off did not light a facing surface");
		}
	}

	{
		AreaLight lamp;
		lamp.setColor(Color(1, 1, 1, 1));
		lamp.setIntensity(1);
		lamp.setSamples(1);
		lamp.setComputeShadows(false);
		lamp.setMinX(0);
		lamp.setMaxX(0);
		lamp.setMinY(0);
		lamp.setMaxY(0);
		// The sample point is the transform origin. Put it above the surface.
		Matrix44 place = Matrix44::identity44;
		place.setOrigin(v3s(0, 2, 0));
		lamp.setTransform(place);

		const Ray down(v3s(0, 1, 0), v3s(0, -1, 0));
		const auto lit = lamp.acummulationLight(down, hitAt(v3s(0, 0, 0), v3s(0, 1, 0)));
		if (lit.r() <= 0)
		{
			fail("area light with shadows off did not light a facing surface");
		}
	}

	{
		Camera cam(v3s::zero, v3s::constZ, scalar(4.0), scalar(1.0), scalar(1.0));
		cam.setGlowSpread(scalar(0.08));
		const Ray primary(v3s(0, 0, 0), v3s(0, 0, 1));
		for (int i = 0; i < 24; i++)
		{
			const auto scattered = cam.glowRay(primary);
			const scalar align = primary.direction().unit().dot(scattered.direction().unit());
			if (align < std::cos(scalar(0.08)))
			{
				fail("lens glow ray scattered past glowSpread");
				break;
			}
		}
	}

	{
		const int side = 16;
		std::vector<float> color(static_cast<size_t>(side * side * 3), 0.35f);
		std::vector<float> albedo(static_cast<size_t>(side * side * 3), 0.7f);
		std::vector<float> normal(static_cast<size_t>(side * side * 3), 0.0f);
		for (int i = 0; i < side * side; ++i)
		{
			normal[static_cast<size_t>(i) * 3 + 1] = 1.0f;
		}
		std::string error;
		if (!denoiseFrame(color.data(), albedo.data(), normal.data(), side, side,
						  true, error))
		{
			fail(error.c_str());
		}
		else if (!(color[0] > 0.15f && color[0] < 0.6f))
		{
			fail("denoise moved a flat plate off its color");
		}
	}

	if (g_fails == 0)
	{
		std::cout << "  shaders: OK\n";
	}
	else
	{
		std::cout << "  shaders: FAILED (" << g_fails << ")\n";
	}
	return g_fails;
}
