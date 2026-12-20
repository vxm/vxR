#pragma once
#include <filesystem>

namespace vxCore
{
// Always evaluate the original trajectory, even when filtering a short interval.
struct DollyPath
{
	int start, end;
	double from, to;

	double offset(int frame) const
	{
		const double t = end-start > 1 ? double(frame-start)/(end-start-1) : 0;
		return from + (to-from)*t*t*(3-2*t);
	}
};

class Scene;
void filterDolly(const Scene &scene, const DollyPath &path, int first, int end, unsigned workers,
				 const std::filesystem::path &input, const std::filesystem::path &output);
}
