#include "Sampler.h"

using namespace vxCore;

static const v2s uniformScatter1[]{v2s(0.5, 0.5)};

static const v2s uniformScatter2[]{
	v2s(0.30, 0.70),
	v2s(0.70, 0.30),
};

static const v2s uniformScatter3[]{
	v2s(0.5, 0.33),
	v2s(0.31, 0.69),
	v2s(0.66, 0.62),
};

static const v2s uniformScatter4[]{
	v2s(0.25, 0.25),
	v2s(0.75, 0.75),
	v2s(0.25, 0.75),
	v2s(0.75, 0.25),
};

Sampler::Sampler(unsigned int nSamples) : m_nSamples(nSamples) {}

void Sampler::next()
{
	m_iter++;

	if (m_iter == m_nSamples)
	{
		m_iter = 0;
	}
}

bool Sampler::isDone() const { return m_iter + 1 == m_nSamples; }

scalar Sampler::x() const { return MU::getRand(1.0); }

scalar Sampler::y() const { return MU::getRand(1.0); }

v2s Sampler::xy(const scalar jitter)
{
	// m_k used to step to m_nSamples before wrapping, reading one element past
	// the end of the table on every other call.
	if (m_k >= m_nSamples)
	{
		m_k = 0;
	}
	const auto k = m_k++;

	v2s ret;
	switch (m_nSamples)
	{
	case 1:
		ret = uniformScatter1[k] + MU::getRand(jitter);
		break;
	case 2:
		ret = uniformScatter2[k] + MU::getRand(jitter);
		break;
	case 3:
		ret = uniformScatter3[k] + MU::getRand(jitter);
		break;
	case 4:
		ret = uniformScatter4[k] + MU::getRand(jitter);
		break;
	default:
		ret = MU::getRand2d(1.0 + jitter);
		break;
	}

	return ret;
}

void Sampler::setSamples(unsigned int samples)
{
	m_nSamples = samples;
	resetIterator();
}

void Sampler::resetIterator()
{
	m_iter = 0;
	m_k = 0;
}

bool Sampler::random() const { return m_random; }

void Sampler::setRandom(bool random) { m_random = random; }
