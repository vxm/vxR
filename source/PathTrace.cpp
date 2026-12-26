#include "PathTrace.h"
#include "PathRng.h"
#include "Scene.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

namespace vxCompute
{
namespace
{
namespace fs = std::filesystem;

bool g_enabled = false;
std::string g_directory;
int g_frame = 0;
unsigned g_rectX = 0, g_rectY = 0, g_rectW = 0, g_rectH = 0;
bool g_fullRect = false;

unsigned g_width = 0, g_height = 0, g_samples = 0;
std::uint64_t g_seed = 0;
bool g_pathRng = false;

std::vector<std::uint64_t> g_hashes;
std::vector<std::uint32_t> g_firstObject;
std::vector<std::uint32_t> g_firstPrim;
std::vector<std::vector<std::uint8_t>> g_events;

struct Event
{
	std::uint8_t bounce;
	std::uint8_t kind;
	std::uint16_t flags;
	std::uint32_t objectId;
	std::uint32_t primitiveId;
	std::uint32_t rngDraws;
};

struct Local
{
	bool live = false;
	unsigned pixel = 0;
	unsigned sample = 0;
	unsigned draws = 0;
	std::uint64_t hash = 14695981039346656037ull;
	bool inRect = false;
	std::vector<Event> events;
};

thread_local Local t_local;

std::uint64_t fnv(std::uint64_t hash, const void *data, std::size_t n)
{
	const auto *bytes = static_cast<const unsigned char *>(data);
	for (std::size_t i = 0; i < n; ++i)
	{
		hash ^= bytes[i];
		hash *= 1099511628211ull;
	}
	return hash;
}

void record(Event event)
{
	if (!t_local.live)
	{
		return;
	}
	event.rngDraws = t_local.draws;
	t_local.hash = fnv(t_local.hash, &event, sizeof(event));
	if (t_local.inRect)
	{
		t_local.events.push_back(event);
	}
}

std::uint32_t objectId(const vxCore::Scene &scene, const vxCore::Collision &col)
{
	return scene.hitObjectId(col);
}

std::string frameStem()
{
	char suffix[32];
	std::snprintf(suffix, sizeof(suffix), "%04d", g_frame);
	return (fs::path(g_directory) / suffix).string();
}
}

void PathTrace::configure(const std::string &directory, int frame, unsigned rectX,
						  unsigned rectY, unsigned rectW, unsigned rectH,
						  bool fullRect)
{
	g_enabled = !directory.empty();
	g_directory = directory;
	g_frame = frame;
	g_rectX = rectX;
	g_rectY = rectY;
	g_rectW = rectW;
	g_rectH = rectH;
	g_fullRect = fullRect;
}

bool PathTrace::enabled() { return g_enabled; }

void PathTrace::beginFrame(unsigned width, unsigned height, unsigned samples,
						   std::uint64_t seed, bool pathRng)
{
	if (!g_enabled)
	{
		return;
	}
	g_width = width;
	g_height = height;
	g_samples = samples;
	g_seed = seed;
	g_pathRng = pathRng;
	const std::size_t pixels = std::size_t(width) * height;
	g_hashes.assign(pixels * samples, 0);
	g_firstObject.assign(pixels * samples, 0xffffffffu);
	g_firstPrim.assign(pixels * samples, 0xffffffffu);

	if (g_fullRect || g_rectW == 0 || g_rectH == 0)
	{
		const std::uint64_t slots = std::uint64_t(pixels) * samples;
		if (g_fullRect || slots <= 384ull * 216ull * 32ull)
		{
			g_rectX = 0;
			g_rectY = 0;
			g_rectW = width;
			g_rectH = height;
		}
		else
		{
			g_rectW = std::min(width, 64u);
			g_rectH = std::min(height, 36u);
			g_rectX = (width - g_rectW) / 2;
			g_rectY = (height - g_rectH) / 2;
		}
	}
	g_rectX = std::min(g_rectX, width);
	g_rectY = std::min(g_rectY, height);
	g_rectW = std::min(g_rectW, width - g_rectX);
	g_rectH = std::min(g_rectH, height - g_rectY);
	g_events.assign(std::size_t(g_rectW) * g_rectH * samples, {});
	fs::create_directories(g_directory);
}

void PathTrace::beginSample(unsigned pixel, unsigned sample)
{
	if (!g_enabled)
	{
		return;
	}
	t_local.live = true;
	t_local.pixel = pixel;
	t_local.sample = sample;
	t_local.draws = 0;
	t_local.hash = 14695981039346656037ull;
	t_local.events.clear();
	const unsigned x = pixel % g_width;
	const unsigned y = pixel / g_width;
	t_local.inRect = x >= g_rectX && x < g_rectX + g_rectW && y >= g_rectY &&
					 y < g_rectY + g_rectH;
}

void PathTrace::endSample()
{
	if (!t_local.live)
	{
		return;
	}
	const std::size_t slot =
		std::size_t(t_local.pixel) * g_samples + t_local.sample;
	g_hashes[slot] = t_local.hash;
	if (t_local.inRect)
	{
		const unsigned x = t_local.pixel % g_width - g_rectX;
		const unsigned y = t_local.pixel / g_width - g_rectY;
		const std::size_t rectSlot =
			(std::size_t(y) * g_rectW + x) * g_samples + t_local.sample;
		auto &out = g_events[rectSlot];
		out.resize(t_local.events.size() * sizeof(Event));
		if (!t_local.events.empty())
		{
			std::copy(reinterpret_cast<const std::uint8_t *>(t_local.events.data()),
					  reinterpret_cast<const std::uint8_t *>(t_local.events.data()) +
						  out.size(),
					  out.begin());
		}
		for (const auto &event : t_local.events)
		{
			if (event.bounce == 0 && (event.kind == kHit || event.kind == kMiss))
			{
				g_firstObject[slot] = event.objectId;
				g_firstPrim[slot] = event.primitiveId;
				break;
			}
		}
	}
	else
	{
		// First-hit identity is still useful outside the detail rect.
		// Recover it from the hash stream by storing during hit().
	}
	t_local.live = false;
}

bool PathTrace::writeFrame()
{
	if (!g_enabled)
	{
		return true;
	}
	const auto stem = frameStem();
	{
		std::ofstream out(stem + ".hashes", std::ios::binary);
		if (!out)
		{
			std::cerr << "Cannot write " << stem << ".hashes\n";
			return false;
		}
		const char magic[4] = {'V', 'X', 'P', 'T'};
		const std::uint32_t version = 1;
		const std::uint32_t path = g_pathRng ? 1u : 0u;
		out.write(magic, 4);
		out.write(reinterpret_cast<const char *>(&version), 4);
		out.write(reinterpret_cast<const char *>(&g_width), 4);
		out.write(reinterpret_cast<const char *>(&g_height), 4);
		out.write(reinterpret_cast<const char *>(&g_samples), 4);
		out.write(reinterpret_cast<const char *>(&path), 4);
		out.write(reinterpret_cast<const char *>(&g_seed), 8);
		out.write(reinterpret_cast<const char *>(g_hashes.data()),
				  std::streamsize(g_hashes.size() * sizeof(std::uint64_t)));
		out.write(reinterpret_cast<const char *>(g_firstObject.data()),
				  std::streamsize(g_firstObject.size() * sizeof(std::uint32_t)));
		out.write(reinterpret_cast<const char *>(g_firstPrim.data()),
				  std::streamsize(g_firstPrim.size() * sizeof(std::uint32_t)));
		if (!out)
		{
			return false;
		}
	}
	{
		std::ofstream out(stem + ".events", std::ios::binary);
		if (!out)
		{
			std::cerr << "Cannot write " << stem << ".events\n";
			return false;
		}
		const char magic[4] = {'V', 'X', 'P', 'E'};
		const std::uint32_t version = 1;
		out.write(magic, 4);
		out.write(reinterpret_cast<const char *>(&version), 4);
		out.write(reinterpret_cast<const char *>(&g_rectX), 4);
		out.write(reinterpret_cast<const char *>(&g_rectY), 4);
		out.write(reinterpret_cast<const char *>(&g_rectW), 4);
		out.write(reinterpret_cast<const char *>(&g_rectH), 4);
		out.write(reinterpret_cast<const char *>(&g_samples), 4);
		const std::uint32_t eventBytes = sizeof(Event);
		out.write(reinterpret_cast<const char *>(&eventBytes), 4);
		for (const auto &blob : g_events)
		{
			const std::uint32_t count =
				eventBytes ? std::uint32_t(blob.size() / eventBytes) : 0;
			out.write(reinterpret_cast<const char *>(&count), 4);
			if (!blob.empty())
			{
				out.write(reinterpret_cast<const char *>(blob.data()),
						  std::streamsize(blob.size()));
			}
		}
		if (!out)
		{
			return false;
		}
	}
	std::ofstream meta(stem + ".meta");
	meta << "width " << g_width << "\nheight " << g_height << "\nsamples "
		 << g_samples << "\nseed " << g_seed << "\nrng "
		 << (g_pathRng ? "path" : "stream") << "\nrect " << g_rectX << " "
		 << g_rectY << " " << g_rectW << " " << g_rectH << "\n";
	std::cout << "Path trace " << stem << " hashes and events\n";
	return bool(meta);
}

void PathTrace::hit(const vxCore::Scene &scene, const vxCore::Collision &col)
{
	if (!t_local.live)
	{
		return;
	}
	Event event{};
	event.bounce = std::uint8_t(std::min(vxCore::PathRng::bounce(), 255u));
	event.kind = kHit;
	event.objectId = objectId(scene, col);
	event.primitiveId = col.m_primitiveId == vxCore::Collision::noPrimitive
							? 0xffffffffu
							: std::uint32_t(col.m_primitiveId);
	if (col.m_plane)
	{
		event.flags = 1;
	}
	record(event);
	if (event.bounce == 0)
	{
		const std::size_t slot =
			std::size_t(t_local.pixel) * g_samples + t_local.sample;
		if (g_firstObject[slot] == 0xffffffffu)
		{
			g_firstObject[slot] = event.objectId;
			g_firstPrim[slot] = event.primitiveId;
		}
	}
}

void PathTrace::miss()
{
	if (!t_local.live)
	{
		return;
	}
	Event event{};
	event.bounce = std::uint8_t(std::min(vxCore::PathRng::bounce(), 255u));
	event.kind = kMiss;
	event.objectId = 0xffffffffu;
	event.primitiveId = 0xffffffffu;
	record(event);
	if (event.bounce == 0)
	{
		const std::size_t slot =
			std::size_t(t_local.pixel) * g_samples + t_local.sample;
		if (g_firstObject[slot] == 0xffffffffu)
		{
			g_firstObject[slot] = event.objectId;
			g_firstPrim[slot] = event.primitiveId;
		}
	}
}

void PathTrace::lobes(std::uint16_t flags)
{
	if (!t_local.live)
	{
		return;
	}
	Event event{};
	event.bounce = std::uint8_t(std::min(vxCore::PathRng::bounce(), 255u));
	event.kind = kLobe;
	event.flags = flags;
	record(event);
}

void PathTrace::visibility(std::uint16_t strategy, bool blocked)
{
	if (!t_local.live)
	{
		return;
	}
	Event event{};
	event.bounce = std::uint8_t(std::min(vxCore::PathRng::bounce(), 255u));
	event.kind = kVis;
	event.flags = std::uint16_t(strategy | (blocked ? kBlocked : 0));
	record(event);
}

void PathTrace::ggx(bool specular)
{
	if (!t_local.live)
	{
		return;
	}
	Event event{};
	event.bounce = std::uint8_t(std::min(vxCore::PathRng::bounce(), 255u));
	event.kind = kGgx;
	event.flags = specular ? 1 : 0;
	record(event);
}

void PathTrace::sss(unsigned step, bool scatter)
{
	if (!t_local.live)
	{
		return;
	}
	Event event{};
	event.bounce = std::uint8_t(std::min(vxCore::PathRng::bounce(), 255u));
	event.kind = kSss;
	event.flags = scatter ? 1 : 0;
	event.primitiveId = step;
	record(event);
}

void PathTrace::volume(bool scattered)
{
	if (!t_local.live)
	{
		return;
	}
	Event event{};
	event.bounce = std::uint8_t(std::min(vxCore::PathRng::bounce(), 255u));
	event.kind = kVolume;
	event.flags = scattered ? 1 : 0;
	record(event);
}

std::uint32_t PathTrace::draws() { return t_local.live ? t_local.draws : 0; }

void PathTrace::countDraw()
{
	if (t_local.live)
	{
		++t_local.draws;
	}
}

} // namespace vxCompute
