#pragma once

#include "PerfStats.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>

namespace vxCompute
{
class RenderProcess;

// Append only complete pixel spans. The bitmap and counter totals are immutable
// after loading, so a worker can skip restored spans without a shared lock.
class StillCheckpoint
{
	using Word = std::uint64_t;
	using Clock = std::chrono::steady_clock;
	RenderProcess &m_render;
	unsigned m_count;
	std::size_t m_words;
	std::vector<bool> m_done;
	vxCore::StatArray m_stats{};
	std::unique_ptr<std::FILE, decltype(&std::fclose)> m_file{nullptr, std::fclose};
	std::mutex m_lock;
	std::atomic<bool> m_failed{false};
	Clock::time_point m_start;

	template<bool loading> void pixels(unsigned begin, Word *data);
	void restore(std::vector<Word> &record);
	void append(const Word *data, std::size_t words);
public:
	static constexpr unsigned span = 64;
	StillCheckpoint(RenderProcess &render, unsigned count);
	bool restored(unsigned begin) const { return m_done[begin / span]; }
	const vxCore::StatArray &stats() const { return m_stats; }
	bool failed() const { return m_failed.load(); }
	void save(unsigned begin, Word samples, unsigned guarded, const vxCore::StatArray &before);
};
}
