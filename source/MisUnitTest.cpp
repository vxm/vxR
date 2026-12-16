#include "MisUnitTest.h"

#include "MathUtils.h"
#include "Mis.h"
#include "SkyDistribution.h"

#include <cmath>
#include <iostream>
#include <limits>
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
	return std::abs(a - b) <= scalar(1e-9);
}

void testSky()
{
	const v3s up = v3s::constY;
	const scalar uniform = 1 / (2 * MU::PI);
	{
		// A constant dome must have the same density at the pole and
		// equator, even though their texels have different areas.
		std::vector<scalar> rgba(7 * 5 * 4, 1);
		SkyDistribution sky(rgba.data(), 7, 5, 1, 0, 1, 0);
		if (sky.empty() || !near(sky.pdf(up, up), uniform) ||
			!near(sky.pdf(v3s(-1, 0.001, 0), up), uniform) ||
			sky.pdf(v3s::constMinusY, up) != 0)
		{
			fail("constant sky is not uniform in solid angle");
		}
		const scalar dark[] = {0, -1, 0, 1, 0, 0, std::numeric_limits<scalar>::infinity(), 1};
		SkyDistribution fallback(dark, 2, 1, 1, 0, 1, 0);
		if (!fallback.empty() || !near(fallback.pdf(fallback.sample(up), up), uniform))
		{
			fail("empty or invalid HDR did not fall back to the uniform hemisphere");
		}
	}
	{
		// Gamma 2 and intensity 2 turn the three lit texels into 8, 2
		// and 2. The first is capped at 4. The last folds onto the first.
		scalar rgba[4 * 2 * 4] = {};
		for (int c = 0; c < 3; ++c)
		{
			rgba[c] = 2;
			rgba[4 + c] = 1;
			rgba[6 * 4 + c] = 1;
		}
		SkyDistribution sky(rgba, 4, 2, 2, 0, 2, 4);
		const v3s first = MU::directionFromDomeUv({0.125, 0.75});
		const v3s second = MU::directionFromDomeUv({0.375, 0.75});
		const scalar area = MU::PI / 2;
		if (!near(sky.pdf(first, up) * area, 0.75) ||
			!near(sky.pdf(second, up) * area, 0.25) ||
			!near(sky.pdf(first.inverted(), up.inverted()) * area, 0.75))
		{
			fail("sky pdf did not include the clamped antipodal texel");
		}
		MU::seedRand(17, 131);
		constexpr int count = 8192;
		int inFirst = 0;
		scalar meanY = 0;
		for (int i = 0; i < count; ++i)
		{
			const v3s d = sky.sample(up);
			const auto uv = MU::normalToCartesian(d);
			if (!near(d.length(), 1) || !(d.y() > 0) || uv.x() >= 0.5 ||
				!(sky.pdf(d, up) > 0))
			{
				fail("sky sample fell outside its pdf support");
				break;
			}
			inFirst += uv.x() < 0.25;
			meanY += d.y();
		}
		if (std::abs(scalar(inFirst) / count - 0.75) > 0.025 ||
			std::abs(meanY / count - 0.5) > 0.025)
		{
			fail("sky draw frequencies or within-cell solid angles disagree with pdf");
		}
	}
	{
		// Both dimensions need downsampling. The only bright texel lies
		// between stride samples, in the partial last column near the pole.
		constexpr unsigned w = 1025, h = 513;
		std::vector<scalar> rgba(w * h * 4);
		rgba[4 * (w + w - 1)] = 30;
		SkyDistribution sky(rgba.data(), w, h, 1, 0, 1, 0);
		const scalar area = (2 * MU::PI / w) * (1 - std::cos(2 * MU::PI / h));
		const auto dir = MU::directionFromDomeUv({1 - 0.5 / w, 1 - 1.5 / h});
		if (!near(sky.pdf(dir, up) * area, 1) ||
			!near(sky.pdf(sky.sample(up), up) * area, 1))
		{
			fail("bounded sky table dropped a highlight or misweighted an edge cell");
		}
	}
}

} // namespace

int MisUnitTest::run()
{
	std::cout << "== mis: balance weights, sun disk and HDR sky\n";
	g_fails = 0;
	testSky();

	{
		if (Mis::balance(scalar(0.25), scalar(0.25)) != scalar(0.5))
		{
			fail("balance weight is not 1/2 when the pdfs match");
		}
		if (Mis::balance(scalar(0.4), scalar(0.0)) != scalar(1.0))
		{
			fail("balance weight is not 1 when the other pdf is 0");
		}
		if (Mis::balance(scalar(0.0), scalar(0.4)) != scalar(0.0))
		{
			fail("balance weight is not 0 when this pdf is 0");
		}
		if (Mis::balance(scalar(0.0), scalar(0.0)) != scalar(0.0))
		{
			fail("balance of two zero pdfs is not 0");
		}
		const scalar w0 = Mis::balance(scalar(1.0), scalar(1.0), scalar(1.0));
		const scalar w1 = Mis::balance(scalar(1.0), scalar(1.0), scalar(1.0));
		if (!near(w0 + w1 + w1, scalar(3.0) * w0) || !near(w0, scalar(1.0) / scalar(3.0)))
		{
			fail("three equal pdfs do not share the weight in thirds");
		}
		const scalar a = Mis::balance(scalar(0.2), scalar(0.3), scalar(0.5));
		const scalar b = Mis::balance(scalar(0.3), scalar(0.2), scalar(0.5));
		const scalar c = Mis::balance(scalar(0.5), scalar(0.2), scalar(0.3));
		if (!near(a + b + c, scalar(1.0)))
		{
			fail("balance weights of one direction do not sum to 1");
		}
	}

	{
		if (Mis::cosineHemispherePdf(scalar(1.0)) != scalar(1.0) / MU::PI ||
			Mis::cosineHemispherePdf(scalar(0.0)) != scalar(0.0) ||
			Mis::cosineHemispherePdf(scalar(-0.2)) != scalar(0.0))
		{
			fail("cosine hemisphere pdf is not cos/pi on the upper side");
		}
		if (!near(Mis::uniformHemispherePdf(scalar(0.3)),
				  scalar(1.0) / (scalar(2.0) * MU::PI)) ||
			Mis::uniformHemispherePdf(scalar(0.0)) != scalar(0.0))
		{
			fail("uniform hemisphere pdf is not 1/(2 pi)");
		}
	}

	{
		// A bright disk: Le = E/Ω is large. Dividing by pdf = 1/Ω and the
		// balance weight must bring the sample back to the irradiance, not
		// leave it at the raw radiance.
		const scalar solid = scalar(0.02);
		const scalar irradiance = scalar(2.0);
		const scalar le = irradiance / solid;
		const scalar cosTheta = scalar(0.7);
		const scalar pdfSun = scalar(1.0) / solid;
		const scalar pdfBrdf = Mis::cosineHemispherePdf(cosTheta);
		const scalar pdfEnv = Mis::uniformHemispherePdf(cosTheta);
		const scalar wSun = Mis::balance(pdfSun, pdfBrdf, pdfEnv);
		const scalar wBrdf = Mis::balance(pdfBrdf, pdfSun, pdfEnv);
		const scalar sunContrib = le * (cosTheta / MU::PI) / pdfSun * wSun;
		const scalar brdfContrib = le * wBrdf;
		const scalar expect = irradiance * (cosTheta / MU::PI) * wSun;
		if (!(wSun > scalar(0.9) && wSun < scalar(1.0)))
		{
			fail("sun strategy did not take almost all of the weight on the disk");
		}
		if (!(wBrdf > scalar(0.0) && wBrdf < scalar(0.02)))
		{
			fail("BRDF weight on the sun disk did not collapse");
		}
		if (!std::isfinite(sunContrib) || !(sunContrib > scalar(0.0)) ||
			!(sunContrib < irradiance) || !near(sunContrib, expect))
		{
			fail("sun-disk estimator passed the raw radiance through");
		}
		if (!std::isfinite(brdfContrib) || !(brdfContrib > scalar(0.0)) ||
			!(brdfContrib < irradiance))
		{
			fail("BRDF hit on the sun disk was added at full strength");
		}
	}

	{
		MU::seedRand(12345u, 7u);
		const v3s sun(0.0, 1.0, 0.0);
		const scalar solid = scalar(0.02);
		const scalar pdfExpect = scalar(1.0) / solid;
		for (int i = 0; i < 8; ++i)
		{
			scalar pdf = scalar(0.0);
			const v3s dir = Mis::sampleSunDisk(sun, solid, pdf);
			const scalar evaluated = Mis::sunDiskPdf(dir, sun, solid);
			if (!std::isfinite(pdf) || !(pdf > scalar(0.0)) || !near(pdf, pdfExpect))
			{
				fail("sun-disk sample pdf is not finite and 1/solidAngle");
				break;
			}
			if (!std::isfinite(dir.x()) || dir.length() < scalar(0.999))
			{
				fail("sun-disk sample direction is not a unit vector");
				break;
			}
			if (!near(evaluated, pdf) ||
				dir.dot(sun) + scalar(1e-7) < Mis::sunCosRadius(solid))
			{
				fail("sun-disk sample landed outside its own pdf support");
				break;
			}
		}
		if (Mis::sunDiskPdf(v3s(0.0, -1.0, 0.0), sun, solid) != scalar(0.0))
		{
			fail("direction opposite the sun has a sun-disk pdf");
		}
	}

	{
		MU::seedRand(99u, 3u);
		scalar cosTheta = scalar(0.0);
		scalar pdf = scalar(0.0);
		const v3s dir =
			Mis::sampleCosineHemisphere(v3s(0.0, 1.0, 0.0), cosTheta, pdf);
		if (!std::isfinite(pdf) || !(pdf > scalar(0.0)) || !(cosTheta > scalar(0.0)) ||
			!near(pdf, cosTheta / MU::PI) || dir.y() <= scalar(0.0))
		{
			fail("cosine hemisphere sample pdf is not cos/pi");
		}
	}

	if (g_fails == 0)
	{
		std::cout << "  mis: OK\n";
	}
	else
	{
		std::cout << "  mis: FAILED (" << g_fails << ")\n";
	}
	return g_fails;
}
