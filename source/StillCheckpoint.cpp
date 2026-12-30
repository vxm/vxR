#include "StillCheckpoint.h"
#include "LiveView.h"
#include "RenderProcess.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <stdexcept>
#include <sys/file.h>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>

namespace vxCompute
{
using namespace vxCore;
namespace
{
// Local format, native byte order, no struct padding. Every record has the
// same size, including zero padding in the last short span.
enum Field : size_t { Index, Samples, Guarded, Stochastic, ElapsedNs, Counters };
constexpr size_t Payload = Counters + std::tuple_size<StatArray>::value;
constexpr std::uint64_t Magic = 0x7658527374696c01ULL; // vxRstil + version
constexpr std::uint64_t LiveMagic = 0x7658526c69766501ULL; // vxRlive + version
constexpr auto SyncInterval = std::chrono::seconds(2);
constexpr size_t SyncBytes = 8 * 1024 * 1024;

// fflush makes spans visible to another process. For an unplanned restart
// request a storage barrier too. Never mask an actual device or quota error.
bool durable(int fd)
{
#if defined(__APPLE__) && defined(F_FULLFSYNC)
	for (;;)
	{
		if (fcntl(fd, F_FULLFSYNC) != -1) return true;
		if (errno == EINTR) continue;
		if (errno != EINVAL && errno != ENOTSUP && errno != ENOTTY && errno != ENOSYS)
			return false;
		break; // Filesystem without F_FULLFSYNC support.
	}
#endif
	while (fsync(fd) == -1)
		if (errno != EINTR) return false;
	return true;
}
}

StillCheckpoint::StillCheckpoint(RenderProcess &r, unsigned count, LiveView *live)
	: m_render(r), m_live(live), m_count(count), m_done(live ? live->size() : 1 + (count - 1) / span)
{
	size_t channels = 4 + (r.m_denoise ? 6 : 0);
	if (r.m_separatePaths)
	{
		channels += 3 * pathCount;
		for (const auto &layer : r.m_paths.m_confidence)
			channels += !layer.empty();
	}
	// Short rows, e.g. 640-pixel previews, never use a full interleaved span.
	const auto capacity = live ? std::min(LiveView::maxSpan, 1u + (r.m_properties->rx() - 1) / LiveView::stride) : span;
	m_words = Payload + channels * capacity + 1;
	const auto bytes = m_words * sizeof(Word);
	const std::array<Word, 4> header{live ? LiveMagic : Magic, r.m_checkpointKey, count, bytes};

	int fd = open(r.m_checkpointPath.c_str(), O_RDWR | O_CREAT | O_NOFOLLOW | O_NONBLOCK, 0600);
	if (fd < 0) throw std::runtime_error("Cannot open checkpoint " + r.m_checkpointPath);
	m_file.reset(fdopen(fd, "r+b"));
	if (!m_file)
	{
		close(fd);
		throw std::runtime_error("Cannot attach file to checkpoint");
	}
	struct stat status{};
	if (flock(fd, LOCK_EX | LOCK_NB) || fstat(fd, &status) || !S_ISREG(status.st_mode))
		throw std::runtime_error("Checkpoint must be an unlocked regular file");
	if (!status.st_size)
		append(header.data(), header.size());
	else
	{
		std::array<Word, 4> found{};
		if (std::fread(found.data(), sizeof(Word), found.size(), m_file.get()) != found.size() ||
			found != header)
			throw std::runtime_error("Checkpoint differs from this renderer, scene, assets or render settings");
		const auto records = (status.st_size - sizeof(header)) / bytes;
		if (records > m_done.size()) throw std::runtime_error("Too many checkpoint records");
		std::vector<Word> record(m_words);
		for (size_t i = 0; i < records; ++i)
		{
			if (std::fread(record.data(), sizeof(Word), m_words, m_file.get()) != m_words)
				throw std::runtime_error("Cannot read checkpoint record");
			restore(record);
		}
		// A killed writer can leave a partial last record. Discard only that
		// suffix, and only once every preceding complete record was verified.
		const off_t valid = sizeof(header) + records * bytes;
		if (fseeko(m_file.get(), valid, SEEK_SET) ||
			(valid != status.st_size && ftruncate(fd, valid)))
			throw std::runtime_error("Cannot seek to checkpoint boundary");
		m_records = records;
	}
	if (m_live)
	{
		// Persist the verified prefix (including a fresh header or a repaired
		// tail) and its directory entry before accepting any more work.
		if (!durable(fd))
			throw std::system_error(errno, std::generic_category(), "Cannot sync live checkpoint");
		auto parent = std::filesystem::path(r.m_checkpointPath).parent_path();
		if (parent.empty()) parent = ".";
		const int dir = open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
		if (dir < 0) throw std::system_error(errno, std::generic_category(), "Cannot open checkpoint folder");
		const int error = durable(dir) ? 0 : errno;
		close(dir);
		if (error) throw std::system_error(error, std::generic_category(), "Cannot sync checkpoint folder");
	}
	r.m_completedPixels = r.m_restoredPixels;
	m_start = Clock::now();
	m_nextSync = m_start + SyncInterval;
}

void StillCheckpoint::append(const Word *data, size_t words)
{
	if (failed() || std::fwrite(data, sizeof(Word), words, m_file.get()) != words ||
		std::fflush(m_file.get()))
	{
		m_failed = true;
		throw std::runtime_error("Checkpoint write failed");
	}
}

template<bool loading> unsigned StillCheckpoint::pixels(unsigned index, Word *data)
{
	static_assert(sizeof(scalar) == sizeof(Word));
	auto channel = [&](scalar &v) {
		if constexpr (loading) std::memcpy(&v, data, sizeof(v));
		else std::memcpy(data, &v, sizeof(v));
		++data;
	};
	auto rgb = [&](Color &c, bool alpha = false) {
		scalar r = 0, g = 0, b = 0, a = 1;
		if constexpr (!loading) { r = c.r(); g = c.g(); b = c.b(); a = c.alpha(); }
		channel(r);
		channel(g);
		channel(b);
		if (alpha) channel(a);
		if constexpr (loading) c = Color(r, g, b, a);
	};
	auto &r = m_render;
	const auto [begin, length] = m_live ? m_live->span(index) :
		LiveView::Span{index, std::min(span, m_count - index)};
	const unsigned stride = m_live ? LiveView::stride : 1;
	for (unsigned i = 0; i < length; ++i)
	{
		const unsigned id = begin + i * stride;
		rgb(r.m_contactBuffer.pixel(id), true);
		if (r.m_denoise)
		{
			rgb(r.m_albedo[id]);
			auto &n = r.m_normal[id];
			scalar x = n.x(), y = n.y(), z = n.z();
			channel(x);
			channel(y);
			channel(z);
			if constexpr (loading) n = v3s(x, y, z);
		}
		if (r.m_separatePaths)
		{
			for (auto &layer : r.m_paths.m_layers) rgb(layer[id]);
			for (auto &layer : r.m_paths.m_confidence)
				if (!layer.empty()) channel(layer[id]);
		}
	}
	return length;
}

void StillCheckpoint::restore(std::vector<Word> &record)
{
	const auto index = record[Index];
	if (record.back() != PerfStats::fnv1a64(record.data(), sizeof(Word) * (m_words - 1)) ||
		(m_live ? index >= m_done.size() : index >= m_count || index % span) ||
		restored(index) || record[ElapsedNs] > INT64_MAX)
		throw std::runtime_error("Corrupt or duplicate checkpoint record");
	auto &r = m_render;
	m_done[slot(index)] = true;
	r.m_restoredPixels += pixels<true>(index, record.data() + Payload);
	if (m_live) m_live->complete(index);
	r.m_restoredNs = record[ElapsedNs];
	r.m_primarySamples += record[Samples];
	r.m_highlightPixels += record[Guarded];
	if (record[Stochastic]) r.m_stochasticGuides = true;
	for (size_t i = 0; i < m_stats.size(); ++i) m_stats[i] += record[Counters + i];
}

void StillCheckpoint::save(unsigned index, Word samples, unsigned guarded, const StatArray &before)
{
	std::vector<Word> record(m_words);
	record[Index] = index;
	record[Samples] = samples;
	record[Guarded] = guarded;
	record[Stochastic] = m_render.m_stochasticGuides.load();
	if (PerfStats::enabled())
		for (size_t i = 0; i < before.size(); ++i)
			record[Counters + i] = PerfStats::local()[i] - before[i];
	pixels<false>(index, record.data() + Payload);
	std::lock_guard<std::mutex> guard(m_lock);
	const auto now = Clock::now();
	record[ElapsedNs] = m_render.m_restoredNs +
		std::chrono::duration_cast<std::chrono::nanoseconds>(now - m_start).count();
	record.back() = PerfStats::fnv1a64(record.data(), sizeof(Word) * (m_words - 1));
	append(record.data(), m_words);
	if (!m_live) return;
	// Count appended spans, not their ordinals. Workers finish out of order.
	// The final barrier must succeed before export is allowed to begin.
	++m_records;
	m_unsynced += sizeof(Word) * m_words;
	if (m_records == m_done.size() || now >= m_nextSync || m_unsynced >= SyncBytes)
	{
		if (!durable(fileno(m_file.get())))
		{
			const int error = errno;
			m_failed = true;
			throw std::system_error(error, std::generic_category(), "Cannot sync live checkpoint");
		}
		m_nextSync = Clock::now() + SyncInterval;
		m_unsynced = 0;
	}
}
}
