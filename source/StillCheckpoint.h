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
class LiveView;

// Append only complete pixel spans. The bitmap and counter totals are immutable
// after loading, so a worker can skip restored spans without a shared lock.
class StillCheckpoint
{
	using Word = std::uint64_t;
	using Clock = std::chrono::steady_clock;
	RenderProcess &m_render;
	LiveView *m_live;
	unsigned m_count;
	std::size_t m_words;
	std::vector<bool> m_done;
	vxCore::StatArray m_stats{};
	std::unique_ptr<std::FILE, decltype(&std::fclose)> m_file{nullptr, std::fclose};
	std::mutex m_lock;
	std::atomic<bool> m_failed{false};
	Clock::time_point m_start;
	Clock::time_point m_nextSync;
	std::size_t m_records = 0, m_unsynced = 0;

	// The work index is a first pixel offset for contiguous scans and an
	// ordinal in the deterministic span table for interleaved live renders.
	std::size_t slot(unsigned index) const { return m_live ? index : index / span; }
	template<bool loading> unsigned pixels(unsigned index, Word *data);
	void restore(std::vector<Word> &record);
	void append(const Word *data, std::size_t words);
public:
	static constexpr unsigned span = 64;
	StillCheckpoint(RenderProcess &render, unsigned count, LiveView *live);
	bool restored(unsigned index) const { return m_done[slot(index)]; }
	const vxCore::StatArray &stats() const { return m_stats; }
	bool failed() const { return m_failed.load(); }
	void save(unsigned index, Word samples, unsigned guarded, const vxCore::StatArray &before);
};
}
