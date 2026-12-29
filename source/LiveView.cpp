#include "LiveView.h"
#include "MathUtils.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

namespace vxCompute
{
namespace
{
unsigned ceilDiv(unsigned n, unsigned divisor) { return 1 + (n - 1) / divisor; }

// Interleave X/Y bits from most to least significant. The first pass
// touches one pixel per 32x32 cell, the first four one per 16x16 cell, etc.
std::pair<unsigned, unsigned> offset(unsigned pass)
{
	unsigned x = 0, y = 0;
	for (unsigned bit = LiveView::stride / 2; bit; bit /= 2, pass /= 4)
	{
		if ((pass ^ (pass >> 1)) & 1) x |= bit;
		if (pass & 1) y |= bit;
	}
	return {x, y};
}
}

LiveView::LiveView(std::string path, unsigned width, unsigned height)
	: m_path(std::move(path)), m_width(width), m_height(height),
	  m_step(std::max(ceilDiv(width, 960), ceilDiv(height, 540))),
	  m_cols(ceilDiv(width, m_step)), m_rows(ceilDiv(height, m_step)),
	  m_boxes(m_cols * m_rows), m_rgba(4 * m_boxes.size())
{
	if (std::uint64_t(width) * height > std::numeric_limits<unsigned>::max())
		throw std::runtime_error("Live image exceeds the pixel address range");
	for (unsigned pass = 0; pass < stride * stride; ++pass)
	{
		const auto [x, y] = offset(pass);
		if (x >= width) continue;
		const unsigned columns = ceilDiv(width - x, stride);
		for (std::size_t row = y; row < height; row += stride)
			for (unsigned col = 0; col < columns; col += maxSpan)
				m_spans.push_back({unsigned(row * width + x + col * stride), std::min(maxSpan, columns - col)});
	}
	m_ready = std::make_unique<std::atomic<bool>[]>(size());
	for (std::size_t i = 0; i < size(); ++i) std::atomic_init(&m_ready[i], false);
}

void LiveView::publish(const vxCore::ContactBuffer &film)
{
	if (m_disabled) return;
	const auto previous = m_completed;
	// Consume a completed prefix in a fixed order, regardless of worker order.
	// Acquire pairs with complete() before any read from that span.
	while (m_next < size() && m_ready[m_next].load(std::memory_order_acquire))
	{
		const auto [begin, length] = span(m_next++);
		for (unsigned i = 0; i < length; ++i)
		{
			const unsigned id = begin + i * stride;
			const auto &c = film.m_pxs[id].m_color;
			auto &box = m_boxes[(id / m_width / m_step) * m_cols + (id % m_width) / m_step];
			box.radiance.add(c);
			++box.count;
			box.dirty = true;
			const double y = 0.2126 * c.r() + 0.7152 * c.g() + 0.0722 * c.b();
			m_sum.add(y);
			if (!m_completed || y > m_peak) m_peak = y;
			++m_completed;
		}
	}
	if (previous == m_completed) return;
	for (std::size_t i = 0; i < m_boxes.size(); ++i)
	{
		auto &box = m_boxes[i];
		if (!box.dirty) continue;
		box.dirty = false;
		const auto shown = vxCore::MathUtils::displayColor(box.radiance.mean(box.count));
		auto *dest = &m_rgba[4 * i];
		dest[0] = std::lround(255 * shown.r());
		dest[1] = std::lround(255 * shown.g());
		dest[2] = std::lround(255 * shown.b());
		dest[3] = 255;
	}
	if (!writeSnapshot())
	{
		std::cerr << "Cannot update live view at " << m_path << ". Continuing render.\n";
		m_disabled = true;
	}
}

bool LiveView::writeSnapshot()
{
	// Native-endian local protocol, 64 bytes without struct padding, then
	// top-down RGBA8. Alpha marks whether the box has any completed pixels.
	const std::uint32_t raster[] = {m_width, m_height, m_cols, m_rows};
	const double values[] = {m_sum.value() / m_completed, m_peak, 0, 0};
	static_assert(sizeof(values) == 32);
	auto temp = m_path + ".XXXXXX";
	const int fd = ::mkstemp(temp.data());
	if (fd < 0) return false;
	std::FILE *out = ::fdopen(fd, "wb");
	struct stat next{}, current{};
	bool ok = out && ::fstat(fd, &next) == 0 &&
		std::fwrite("VXRLIVE1", 8, 1, out) == 1 &&
		std::fwrite(raster, sizeof(raster), 1, out) == 1 &&
		std::fwrite(&m_completed, sizeof(m_completed), 1, out) == 1 &&
		std::fwrite(values, sizeof(values), 1, out) == 1 &&
		std::fwrite(m_rgba.data(), m_rgba.size(), 1, out) == 1;
	if (out) ok = std::fclose(out) == 0 && ok;
	else ::close(fd);
	// Publish without clobbering existing files. Only replace a previous
	// snapshot of this run. Concurrent readers see either complete version.
	if (ok && m_published)
		ok = ::lstat(m_path.c_str(), &current) == 0 && current.st_dev == m_device &&
			 current.st_ino == m_inode && ::rename(temp.c_str(), m_path.c_str()) == 0;
	else if (ok)
		ok = ::link(temp.c_str(), m_path.c_str()) == 0;
	if (!ok || !m_published) ::unlink(temp.c_str());
	if (ok)
	{
		m_device = next.st_dev;
		m_inode = next.st_ino;
		m_published = true;
	}
	return ok;
}
}
