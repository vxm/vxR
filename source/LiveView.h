#pragma once

#include "CompensatedSum.h"
#include "ContactBuffer.h"
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <sys/types.h>
#include <vector>

namespace vxCompute
{
// Only the existing render coordinator consumes spans and creates snapshots.
// A worker never writes to a span again after publishing its ready flag.
class LiveView
{
public:
	struct Span { unsigned begin, length; };
	static constexpr unsigned stride = 32;
	static constexpr unsigned maxSpan = 64;
	LiveView(std::string path, unsigned width, unsigned height);
	std::size_t size() const { return m_spans.size(); }
	Span span(std::size_t index) const { return m_spans[index]; }
	void complete(std::size_t index) { m_ready[index].store(true, std::memory_order_release); }
	void publish(const vxCore::ContactBuffer &film);

private:
	struct Box
	{
		vxCore::RadianceSum radiance;
		unsigned count = 0;
		bool dirty = false;
	};
	std::string m_path;
	unsigned m_width, m_height, m_step, m_cols, m_rows;
	std::vector<Span> m_spans;
	std::unique_ptr<std::atomic<bool>[]> m_ready;
	std::vector<Box> m_boxes;
	std::vector<unsigned char> m_rgba;
	std::size_t m_next = 0;
	std::uint64_t m_completed = 0;
	vxCore::CompensatedSum m_sum;
	double m_peak = 0;
	bool m_published = false, m_disabled = false;
	dev_t m_device{};
	ino_t m_inode{};
	bool writeSnapshot();
};
}
