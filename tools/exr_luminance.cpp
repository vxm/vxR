// Emit one row-major native binary64 luminance plane for compare_temporal.py.
#include "tinyexr.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

int main(int argc, char **argv)
{
	if (argc != 2) return 1;
	float *raw = nullptr;
	int width = 0, height = 0;
	const char *error = nullptr;
	if (LoadEXR(&raw, &width, &height, argv[1], &error) != TINYEXR_SUCCESS)
	{
		std::fprintf(stderr, "%s: %s\n", argv[1], error ? error : "EXR decoding failed");
		if (error) FreeEXRErrorMessage(error);
		return 1;
	}
	std::unique_ptr<float, decltype(&std::free)> pixels(raw, std::free);
	if (width != 3840 || height != 2160)
	{
		std::fprintf(stderr, "%s: expected a 3840 x 2160 frame\n", argv[1]);
		return 1;
	}
	std::vector<double> row(width);
	for (int y = 0; y < height; ++y)
	{
		for (int x = 0; x < width; ++x)
		{
			const float *p = raw + 4 * (y * width + x);
			row[x] = 0.2126 * p[0] + 0.7152 * p[1] + 0.0722 * p[2];
			if (!std::isfinite(row[x]) || !std::isfinite(p[3]))
			{
				std::fprintf(stderr, "%s: nonfinite pixel at (%d, %d)\n", argv[1], x, y);
				return 1;
			}
		}
		if (std::fwrite(row.data(), sizeof(double), row.size(), stdout) != row.size())
			return 1;
	}
	return 0;
}
