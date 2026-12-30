#pragma once
#include <cstddef>
#include <stdexcept>

namespace vxr
{
// Each caller owns its jobs and durable checkpoints. Return true only when the
// current job has been verified and its completion recorded. A pause, failure
// or exception leaves the cursor on that job for the next attempt.
class RenderWrangler
{
public:
	explicit RenderWrangler(std::size_t count, std::size_t completed = 0)
		: m_count(count), m_completed(completed)
	{
		if (completed > count)
			throw std::out_of_range("Completed jobs exceed queue length");
	}

	std::size_t completed() const { return m_completed; }
	std::size_t count() const { return m_count; }
	bool finished() const { return m_completed == m_count; }

	// Called by the dispatch thread at a verified job boundary. A producer
	// may have appended comparisons while the current job was in flight.
	void extendTo(std::size_t count)
	{
		if (count < m_count)
			throw std::out_of_range("Cannot shrink a running queue");
		m_count = count;
	}

	template<class Run>
	bool run(Run execute)
	{
		while (!finished())
		{
			if (!execute(m_completed))
				return false;
			++m_completed;
		}
		return true;
	}

private:
	std::size_t m_count;
	std::size_t m_completed;
};
}
