#ifndef VXSAMPLER_H
#define VXSAMPLER_H

#include "MathUtils.h"
#include "Object.h"
#include <cstdlib>
#include <math.h>
#include <vector>

namespace vxCore
{

///
/// Per-pixel sample positions. next() advances one sample; xy() is the
/// current offset, optionally jittered by pixelRadius.
///
class Sampler
{
	std::vector<scalar> m_x = {0.5};
	std::vector<scalar> m_y = {0.5};

	unsigned int m_iter{0};
	unsigned int m_nSamples{1};

	bool m_random{true};
	unsigned int m_k{0u};
	void populateFreeSamples();

public:
	Sampler(unsigned int nSamples);
	~Sampler();
	///
	/// \brief next
	/// Advances to the next sample. Wraps after the last one.
	void next();
	///
	/// \brief isDone
	/// \return
	/// True after the last sample has been consumed.
	bool isDone() const;

	scalar x() const;
	scalar y() const;

	///
	/// \brief xy
	/// \param jitter
	/// \return
	/// Current sample, shifted by a random offset of radius jitter.
	v2s xy(const scalar jitter = 0.0);

	void setSamples(unsigned int samples);
	///
	/// \brief resetIterator
	/// Back to the first sample. Called at the end of a pixel.
	void resetIterator();

	bool random() const;
	void setRandom(bool random);
};

} // namespace vxCore
#endif // VXSAMPLER_H
