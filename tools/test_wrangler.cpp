// c++ -std=c++17 tools/test_wrangler.cpp -o /tmp/test_wrangler && /tmp/test_wrangler
#include "../source/RenderWrangler.h"
#include <vector>

int main()
{
	using vxr::RenderWrangler;
	using std::size_t;

	try
	{
		RenderWrangler invalid(2, 3);
		return 1;
	}
	catch (const std::out_of_range &) {}

	std::vector<size_t> calls;
	auto run = [&](size_t i) {
		calls.push_back(i);
		return true;
	};
	if (!RenderWrangler(0).run(run) || !calls.empty())
		return 2;

	RenderWrangler queue(4, 1);
	if (queue.run([&](size_t i) { run(i); return i != 2; }) ||
		queue.completed() != 2 || queue.finished())
		return 3;

	RenderWrangler recovered(queue.count(), queue.completed());
	try
	{
		recovered.run([&](size_t i) -> bool {
			run(i);
			throw std::runtime_error("Interrupted");
		});
		return 4;
	}
	catch (const std::runtime_error &) {}

	if (recovered.completed() != 2 || !recovered.run(run) || !recovered.finished())
		return 5;
	if (!recovered.run(run) || calls != std::vector<size_t>{1, 2, 2, 2, 3})
		return 6;
	RenderWrangler live(1);
	calls.clear();
	if (!live.run([&](size_t i) {
		if (i == 0) live.extendTo(3);
		return run(i);
	}) || calls != std::vector<size_t>{0, 1, 2} || live.completed() != 3)
		return 7;
	try
	{
		live.extendTo(2);
		return 8;
	}
	catch (const std::out_of_range &) {}
}
