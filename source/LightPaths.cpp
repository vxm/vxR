#include "LightPaths.h"
#include "SpectralPath.h"
#include "Denoise.h"
#include "RgbNpy.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>

namespace vxCore
{
namespace
{
bool sharp(unsigned i)
{
	return i == indexOf(LightPath::Specular) || i == indexOf(LightPath::Transmission) ||
		   i == indexOf(LightPath::Engraving);
}

scalar luminance(const Color &c)
{
	return .2126 * c.r() + .7152 * c.g() + .0722 * c.b();
}
}

void PathPixel::add(const PathSums &sample, scalar weight)
{
	for (unsigned i = 0; i < pathCount; ++i)
	{
		const auto rgb = sample[i].value();
		const auto *band = SpectralPath::current();
		const Color c = (band ? band->project(rgb) : rgb) * weight;
		sums[i].add(c);
		if (sharp(i))
		{
			const scalar y = luminance(c);
			squares[i].add(y * y);
		}
	}
}

void LightPathFilm::reset(size_t pixels, bool filter)
{
	m_output.clear();
	for (unsigned i = 0; i < pathCount; ++i)
	{
		m_layers[i].resize(pixels);
		m_confidence[i].resize(filter && sharp(i) ? pixels : 0);
	}
}

void LightPathFilm::store(size_t pixel, const PathPixel &data, unsigned cap, unsigned samples)
{
	for (unsigned i = 0; i < pathCount; ++i)
	{
		m_layers[i][pixel] = data.sums[i].mean(cap);
		if (m_confidence[i].empty()) continue;
		// Estimate the relative error of the mean from complete camera
		// samples, never treating the two Fresnel branches as independent.
		// With adaptive weights this is a conservative support heuristic.
		const scalar total = luminance(data.sums[i].value());
		scalar trust = 0;
		if (samples >= 8 && total > 0)
		{
			const scalar n = samples;
			const scalar relativeVariance = std::max(scalar(0),
				(n * (data.squares[i].value() / total / total) - 1) / (n - 1));
			const scalar limit = i == indexOf(LightPath::Engraving) ? .18 : .08;
			const scalar ratio = relativeVariance / (limit * limit);
			trust = 1 / (1 + ratio * ratio);
		}
		m_confidence[i][pixel] = trust;
	}
}

bool LightPathFilm::writePlane(const std::string &file, unsigned layer, unsigned width, unsigned height) const
{
	const auto &pixels = layer == pathCount ? m_output : m_layers.at(layer);
	if (pixels.size() != size_t(width) * height) return false;
	std::ofstream out(file, std::ios::binary);
	if (!out || !writeRgbNpy(out, width, height, [&](size_t i) -> const Color & { return pixels[i]; }))
		return false;
	out.close();
	return out.good();
}

bool LightPathFilm::reconstruct(int width, int height, float *albedo, float *normal, bool cleanAux, unsigned threads)
{
	if (!m_output.empty()) return true;
	const size_t count = size_t(width) * height;
	std::vector<RadianceSum> sums(count);
	std::vector<float> buffer;
	for (unsigned i = 0; i < pathCount; ++i)
	{
		const auto &layer = m_layers[i];
		if (layer.size() != count) return false;
		// Keep direct views of the environment and emitters unchanged.
		if (!albedo || i == indexOf(LightPath::Emission))
		{
			for (size_t p = 0; p < count; ++p) sums[p].add(layer[p]);
			continue;
		}
		buffer.resize(count * 3);
		bool active = false;
		for (size_t p = 0; p < count; ++p)
		{
			const auto &c = layer[p];
			buffer[p*3] = static_cast<float>(std::max(0., c.r()));
			buffer[p*3+1] = static_cast<float>(std::max(0., c.g()));
			buffer[p*3+2] = static_cast<float>(std::max(0., c.b()));
			active |= c.r() != 0 || c.g() != 0 || c.b() != 0;
		}
		if (!active) continue;
		std::string error;
		std::cout << "Light path " << pathNames[i] << " ";
		if (!denoiseFrame(buffer.data(), albedo, normal, width, height, cleanAux, error, true, threads))
		{
			std::cerr << "Denoise: " << error << '\n';
			return false;
		}
		cleanAux = true; // the prefiltered features are shared by subsequent layers
		for (size_t p = 0; p < count; ++p)
		{
			const Color filtered(buffer[p*3], buffer[p*3+1], buffer[p*3+2], 1);
			const scalar trust = m_confidence[i].empty() ? 0 : m_confidence[i][p];
			sums[p].add(filtered * (1 - trust) + layer[p] * trust);
		}
	}
	m_output.resize(count);
	for (size_t p = 0; p < count; ++p) m_output[p] = sums[p].value();
	return true;
}
}
