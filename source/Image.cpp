#include "Image.h"
#include "SurfaceTexture.h"
#include "CompensatedSum.h"
#include "stb_image.h"
#include "tinyexr.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

using namespace vxCore;

namespace
{

bool hasExtension(const std::string &path, const char *extension)
{
	const auto extLength = std::strlen(extension);
	if (path.size() < extLength)
	{
		return false;
	}

	const auto start = path.size() - extLength;
	for (size_t i = 0; i < extLength; ++i)
	{
		char left = path[start + i];
		char right = extension[i];
		if (left >= 'A' && left <= 'Z')
		{
			left = static_cast<char>(left - 'A' + 'a');
		}
		if (right >= 'A' && right <= 'Z')
		{
			right = static_cast<char>(right - 'A' + 'a');
		}
		if (left != right)
		{
			return false;
		}
	}

	return true;
}

bool loadExr(const std::string &path, ImageData &data, ImagePropertiesHandle &prop)
{
	float *rgba = nullptr;
	int width = 0;
	int height = 0;
	const char *error = nullptr;
	const int status = LoadEXR(&rgba, &width, &height, path.c_str(), &error);
	if (status != TINYEXR_SUCCESS)
	{
		std::cout << "Could not load EXR '" << path << "'";
		if (error != nullptr)
		{
			std::cout << ": " << error;
			FreeEXRErrorMessage(error);
		}
		std::cout << std::endl;
		return false;
	}

	// TinyEXR returns float RGBA. Widen once, before any lighting math.
	std::unique_ptr<float, decltype(&std::free)> decoded(rgba, &std::free);
	prop = std::make_shared<ImageProperties>(width, height);
	prop->setFormat(ImageProperties::ImgFormat::k64);
	prop->setChannels(ImageProperties::ImgChannels::kRGBA);
	data.setProperties(prop);
	const size_t sampleCount = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
	data.m_hdr.assign(decoded.get(), decoded.get() + sampleCount);
	decoded.reset();
	const auto &pixels = data.m_hdr;
	scalar lowest = pixels[0];
	scalar highest = pixels[0];
	for (size_t i = 0; i < sampleCount; i += 4)
	{
		lowest = std::min({lowest, pixels[i], pixels[i + 1], pixels[i + 2]});
		highest = std::max({highest, pixels[i], pixels[i + 1], pixels[i + 2]});
	}

	std::cout << "Loaded HDR EXR '" << path << "' " << width << "x" << height
			  << " range " << lowest << " .. " << highest << std::endl;
	return true;
}

} // namespace

scalar Image::gain() const { return m_gain; }

void Image::setGain(const scalar &gain) { m_gain = gain; }

scalar Image::gamma() const { return m_gamma; }

void Image::setGamma(const scalar &gamma) { m_gamma = gamma; }

bool Image::operator==(const Image &other) const
{
	return m_path == other.path() && m_gain == other.m_gain &&
		   m_gamma == other.m_gamma;
}

Image::Image(const std::string &path) : m_path(path)
{
	// TODO:Constructor very populated.
	load();
}

bool Image::load()
{
	// TODO:I am reading this image as many times as it is invoked.
	if (m_path.empty())
	{
		return false;
	}

	if (m_data.hasData())
	{
		return true;
	}

	if (hasExtension(m_path, ".exr"))
	{
		return loadExr(m_path, m_data, m_prop);
	}

	int width = 0;
	int height = 0;
	int channels = 0;
	unsigned char *pixels =
		stbi_load(m_path.c_str(), &width, &height, &channels, 4);
	if (pixels == nullptr)
	{
		std::cout << "Could not load image '" << m_path << "' for environment"
				  << std::endl;
		return false;
	}

	std::cout << "Loaded image '" << m_path << "' for environment" << std::endl;

	m_prop = std::make_shared<ImageProperties>(width, height);

	m_prop->setFormat(ImageProperties::ImgFormat::k8);
	m_data.setProperties(m_prop);
	m_data.initialise();
	m_data.copyData(pixels);
	stbi_image_free(pixels);
	return true;
}

SkyDistribution Image::skyDistribution(scalar intensity, scalar lightClamp) const
{
	if (m_data.m_hdr.empty() || !m_prop)
	{
		return {};
	}
	return {m_data.m_hdr.data(), m_prop->rx(), m_prop->ry(),
			m_gamma, m_gain, intensity, lightClamp};
}

bool Image::sunIrradiance(v3s &direction, Color &irradiance,
							 scalar &solidAngle) const
{
	solidAngle = 0.0;
	if (!m_data.hasData() || !m_prop)
	{
		return false;
	}

	const unsigned rx = m_prop->rx();
	const unsigned ry = m_prop->ry();
	if (rx < 2 || ry < 2)
	{
		return false;
	}

	// The disk can be a single bright texel between stride samples. Use the
	// same image curve as lightRadiance and inspect every texel at full precision.
	auto radiance = [&](unsigned x, unsigned y) {
		const auto px = m_data.texel(x, y);
		Color c(px[0], px[1], px[2], 1);
		c.applyCurve(m_gamma, m_gain);
		return c;
	};
	auto luminance = [](const Color &c) {
		return 0.2126 * c.r() + 0.7152 * c.g() + 0.0722 * c.b();
	};

	scalar maxLum = 0;
	for (unsigned y = 0; y < ry; ++y)
		for (unsigned x = 0; x < rx; ++x)
		{
			const scalar lum = luminance(radiance(x, y));
			if (std::isfinite(lum))
				maxLum = std::max(maxLum, lum);
		}
	if (maxLum < 1)
		return false;

	const scalar threshold = maxLum * 0.5;
	const scalar dPhi = 2 * MU::PI / rx;
	const scalar dTheta = MU::PI / ry;
	RadianceSum sum;
	CompensatedSum dx, dy, dz, area;
	for (unsigned y = 0; y < ry; ++y)
	{
		// Integrate sin(theta) over this row. The sine product avoids
		// subtracting nearly equal cosines at the poles.
		const scalar w = dPhi * 2 * std::sin((y + 0.5) * dTheta) * std::sin(0.5 * dTheta);
		const scalar lat = 1 - (y + 0.5) / ry;
		for (unsigned x = 0; x < rx; ++x)
		{
			const Color c = radiance(x, y);
			const scalar lum = luminance(c);
			if (!std::isfinite(lum) || lum < threshold)
				continue;
			const v3s dir = MU::directionFromDomeUv(v2s((x + 0.5) / rx, lat));
			sum.add(c * w);
			dx.add(dir.x() * (lum * w));
			dy.add(dir.y() * (lum * w));
			dz.add(dir.z() * (lum * w));
			area.add(w);
		}
	}

	const v3s dirSum(dx.value(), dy.value(), dz.value());
	const scalar solid = area.value();
	// Wider than this is a bright sky, not a sun. Hemisphere sampling
	// already lights that case, and a single shadow ray would be wrong.
	if (solid <= 0.0 || solid > 0.25 || dirSum.length() < scalar(1e-8))
	{
		return false;
	}

	direction = dirSum.unit();
	irradiance = sum.value();
	solidAngle = solid;
	return true;
}

Color Image::compute(const Collision &collision) const
{
	if (m_data.hasData())
	{
		const auto px = m_data.sample(v2s(1.0 - collision.v(), collision.u()));

		Color c = {px[0], px[1], px[2], px[3]};
		c.applyCurve(gamma(), gain());

		return c;
	}

	auto r = pow(collision.v() + m_gain, m_gamma);
	return {r, r, r, r};
}
std::string Image::path() const { return m_path; }

void Image::setPath(const std::string &path) { m_path = path; }


SurfaceTexture::SurfaceTexture(const std::string &path, bool albedo, int taps)
	: channels(albedo ? 3 : 1), maxTaps(taps)
{
	if (taps < 0 || taps > 16) throw std::invalid_argument("Invalid texture tap limit");
	int width, height;
	std::vector<scalar> pixels;
	auto store = [&](const auto *src, scalar scale, bool srgb) {
		const size_t count = size_t(width) * height;
		pixels.resize(count * channels);
		for (size_t i = 0; i < count; ++i)
			for (int k = 0; k < channels; ++k)
			{
				scalar x = src[4*i+k] / scale;
				if (!std::isfinite(x))
					throw std::invalid_argument("Nonfinite texture sample in " + path);
				if (srgb)
					x = x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4);
				pixels[i*channels+k] = std::clamp(x, 0.0, 1.0);
			}
	};
	if (hasExtension(path, ".exr"))
	{
		ImageData data;
		ImagePropertiesHandle prop;
		if (!loadExr(path, data, prop))
			throw std::invalid_argument("Cannot load texture " + path);
		width = prop->rx();
		height = prop->ry();
		store(data.m_hdr.data(), 1, false);
	}
	else
	{
		int components;
		std::unique_ptr<stbi_us, decltype(&stbi_image_free)> image(
			stbi_load_16(path.c_str(), &width, &height, &components, 4), stbi_image_free);
		if (!image)
			throw std::invalid_argument("Cannot load texture " + path);
		store(image.get(), 65535, albedo);
	}
	levels.push_back({width, height, std::move(pixels)});
	if (maxTaps) buildLevels();
}

Color SurfaceTexture::bilinear(const Level &level, scalar u, scalar v) const
{
	const int width = level.width, height = level.height;
	if (!std::isfinite(u) || !std::isfinite(v)) return Color::zero;
	// Bottom-left UV origin. Repeat across seams, including negative tiles.
	const scalar x = (u - std::floor(u)) * width - 0.5;
	const scalar y = (1 - (v - std::floor(v))) * height - 0.5;
	const int i = int(std::floor(x)), j = int(std::floor(y));
	const int x0 = i < 0 ? width-1 : i, x1 = (i+1)%width;
	const int y0 = j < 0 ? height-1 : j, y1 = (j+1)%height;
	auto channel = [&](int k) {
		auto row = [&](int r) {
			const auto *p = level.pixels.data() + size_t(r)*width*channels + k;
			return p[x0*channels]*(1-(x-i)) + p[x1*channels]*(x-i);
		};
		return row(y0)*(1-(y-j)) + row(y1)*(y-j);
	};
	const scalar red = channel(0);
	return channels == 1 ? Color(red, red, red, 1) : Color(red, channel(1), channel(2), 1);
}

void SurfaceTexture::buildLevels()
{
	while (levels.back().width > 1 || levels.back().height > 1)
	{
		const auto &src = levels.back();
		const int w = std::max(1, src.width/2), h = std::max(1, src.height/2);
		Level dst{w, h, std::vector<scalar>(size_t(w)*h*channels)};
		// Integrate the exact source rectangle, including fractional edge
		// coverage when an odd dimension shrinks. Never drop the last row.
		const scalar sx = scalar(src.width)/w, sy = scalar(src.height)/h;
		for (int y=0; y<h; ++y)
			for (int x=0; x<w; ++x)
			{
				const scalar x0=x*sx, x1=(x+1)*sx, y0=y*sy, y1=(y+1)*sy;
				auto *out = dst.pixels.data()+(size_t(y)*w+x)*channels;
				for (int j=int(y0); j<y1 && j<src.height; ++j)
					for (int i=int(x0); i<x1 && i<src.width; ++i)
					{
						const scalar weight = (std::min(x1,i+1.)-std::max(x0,scalar(i))) *
							(std::min(y1,j+1.)-std::max(y0,scalar(j))) / (sx*sy);
						const auto *p = src.pixels.data()+(size_t(j)*src.width+i)*channels;
						for (int k=0; k<channels; ++k) out[k] += p[k]*weight;
					}
			}
		levels.push_back(std::move(dst));
	}
}

Color SurfaceTexture::sample(scalar u, scalar v, const UvFootprint &f) const
{
	const auto &base = levels.front();
	if (!maxTaps || levels.size()==1) return bilinear(base,u,v);
	// Eigenvectors of J J^T lie in texel space. The singular values
	// give the two axis lengths even for sheared or mirrored UV charts.
	const scalar a=f.dx.x()*base.width, b=f.dy.x()*base.width;
	const scalar c=f.dx.y()*base.height, d=f.dy.y()*base.height;
	const scalar xx=a*a+b*b, xy=a*c+b*d, yy=c*c+d*d;
	const scalar major = std::sqrt((xx+yy+std::hypot(xx-yy,2*xy))*0.5);
	if (!std::isfinite(major)) return bilinear(levels.back(),u,v);
	if (major <= 1) return bilinear(base,u,v);
	const scalar minor = std::abs(a*d-b*c)/major;
	const scalar span = std::max({1.,minor,major/maxTaps});
	const scalar lod = std::log2(span);
	if (lod >= levels.size()-1) return bilinear(levels.back(),u,v);
	const size_t lo = size_t(lod);
	const scalar blend = lod-lo;
	auto lookup = [&](scalar s, scalar t) {
		const Color first = bilinear(levels[lo],s,t);
		if (blend == 0) return first;
		return first*(1-blend)+bilinear(levels[lo+1],s,t)*blend;
	};
	const int count = std::min(maxTaps, int(std::ceil(major/span)));
	if (count <= 1) return lookup(u,v);
	const scalar angle = .5*std::atan2(2*xy,xx-yy);
	const scalar length = std::sqrt(std::max(0.,major*major-span*span));
	const scalar du = length*std::cos(angle)/base.width;
	const scalar dv = length*std::sin(angle)/base.height;
	Color sum(0,0,0,0);
	for (int i=0; i<count; ++i)
	{
		const scalar offset = (i+.5)/count-.5;
		sum += lookup(u+du*offset,v+dv*offset);
	}
	return sum/scalar(count);
}
