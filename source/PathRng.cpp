#include "PathRng.h"

namespace vxCore
{
namespace
{
bool g_enabled = false;

struct State
{
	bool live = false;
	std::uint64_t seed = 0;
	std::uint32_t pixel = 0;
	std::uint32_t sample = 0;
	unsigned bounce = 0;
	unsigned branch = 0;
	unsigned dim = 0;
	unsigned walk = 0;
};

thread_local State t_state;

std::uint64_t splitMix64(std::uint64_t x)
{
	x += 0x9e3779b97f4a7c15ull;
	x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
	x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
	return x ^ (x >> 31);
}
}

void PathRng::setEnabled(bool enabled) { g_enabled = enabled; }

bool PathRng::enabled() { return g_enabled; }

bool PathRng::active() { return t_state.live; }

void PathRng::beginSample(std::uint64_t seed, std::uint32_t pixel,
						  std::uint32_t sample)
{
	t_state.live = g_enabled;
	t_state.seed = seed;
	t_state.pixel = pixel;
	t_state.sample = sample;
	t_state.bounce = 0;
	t_state.branch = kRoot;
	t_state.dim = 0;
	t_state.walk = 0;
}

void PathRng::endSample() { t_state.live = false; }

void PathRng::setBounce(unsigned bounce)
{
	t_state.bounce = bounce;
	t_state.dim = 0;
	t_state.walk = 0;
}

unsigned PathRng::bounce() { return t_state.bounce; }

void PathRng::setWalk(unsigned step)
{
	t_state.walk = step;
	t_state.dim = 0;
}

double PathRng::next(double range)
{
	std::uint64_t h = splitMix64(t_state.seed ^ 0x9e3779b97f4a7c15ull);
	h = splitMix64(h ^ t_state.pixel);
	h = splitMix64(h ^ (std::uint64_t(t_state.sample) << 32 | t_state.bounce));
	h = splitMix64(h ^ (std::uint64_t(t_state.branch) << 32 | t_state.walk));
	h = splitMix64(h ^ t_state.dim);
	++t_state.dim;
	// 53-bit mantissa, matching binary64 uniform spacing on [0, 1).
	const double u = double(h >> 11) * (1.0 / 9007199254740992.0);
	return u * range;
}

PathRng::ExitStream::ExitStream(unsigned visit) : seed(t_state.seed)
{
	if (t_state.live)
		t_state.seed = splitMix64(seed ^ 0x7a51b99323e07ac1ull ^
								  (std::uint64_t(t_state.bounce) << 32 | visit));
}

PathRng::ExitStream::~ExitStream()
{
	t_state.seed = seed;
}

PathRng::Scope::Scope(unsigned branch)
{
	if (!t_state.live)
	{
		return;
	}
	m_live = true;
	m_branch = t_state.branch;
	m_dim = t_state.dim;
	m_walk = t_state.walk;
	t_state.branch = branch;
	t_state.dim = 0;
	t_state.walk = 0;
}

PathRng::Scope::~Scope()
{
	if (!m_live)
	{
		return;
	}
	t_state.branch = m_branch;
	t_state.dim = m_dim;
	t_state.walk = m_walk;
}

} // namespace vxCore
