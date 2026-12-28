#include "Temporal.h"
#include "Scene.h"
#include "CompensatedSum.h"
#include "tinyexr.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <future>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace vxCore
{
namespace
{
namespace fs = std::filesystem;
constexpr int radius = 2;

fs::path numbered(const fs::path &base, int frame)
{
	char suffix[32];
	std::snprintf(suffix, sizeof(suffix), ".%04d.exr", frame);
	return base.parent_path() / (base.stem().string() + suffix);
}

std::runtime_error exrError(const fs::path &file, const char *message)
{
	std::string error = file.string() + ": " + (message ? message : "EXR error");
	if (message) FreeEXRErrorMessage(message);
	return std::runtime_error(error);
}

struct Guide
{
	double depth = 0;
	const void *object = nullptr;
};

struct Frame
{
	int number;
	double offset;
	// Hold the codec's input buffer. All sampling and accumulation use doubles.
	std::unique_ptr<float, decltype(&std::free)> pixels{nullptr, std::free};
	std::vector<Guide> guides;

	Color read(size_t id) const
	{
		const float *p = pixels.get()+4*id;
		return {p[0],p[1],p[2],1};
	}
};

template<typename Function>
void rows(unsigned workers, int height, Function fn)
{
	std::atomic<int> next{0};
	std::vector<std::future<void>> jobs;
	for (unsigned i = 0; i < workers; ++i)
		jobs.emplace_back(std::async(std::launch::async, [&] {
			for (;;)
			{
				const int y = next.fetch_add(1, std::memory_order_relaxed);
				if (y >= height) return;
				fn(y);
			}
		}));
	for (auto &job : jobs) job.get();
}

// Static-scene dolly. Reconstruct a center-of-pupil visibility ray at the
// mean jitter position. Film row and column follow Camera::ray's gate axes.
struct Projection
{
	int w, h;
	v3s eye, across, up, forward, depthAxis;
	double focal, dx, dy, cx, cy;
	bool thin;

	explicit Projection(const Camera &camera)
	{
		w = camera.properties()->rx();
		h = camera.properties()->ry();
		const auto transform = camera.transform();
		eye = transform.origin();
		const double k = std::sqrt(.5);
		across = transform.transformVector({k,0,-k});
		up = transform.transformVector(v3s::constY);
		forward = transform.transformVector({k,0,k});
		// Depth in units of dolly travel, even with a scaled transform.
		const auto axis = across.cross(up);
		const double determinant = axis.dot(forward);
		focal = camera.focalLength();
		thin = camera.thinLens();
		dx = 2*std::tan(.5*camera.verticalAperture())/w;
		dy = 2*std::tan(.5*camera.horizontalAperture())/h;
		if (!(w > 0 && h > 0 && focal > 0 && dx > 0 && dy > 0 && std::abs(determinant)>1e-12))
			throw std::invalid_argument("invalid camera for reprojection");
		depthAxis = axis*(forward.length()/determinant);
		const double mean = (1+camera.pixelRadius())*.5;
		cx = w*.5-(camera.boxFilter() ? .5 : mean/(2*h*dx));
		cy = h*.5-(camera.boxFilter() ? .5 : mean/(2*w*dy));
	}

	Guide trace(const Scene &scene, const v3s &origin, int x, int y) const
	{
		const double u = (cx-x)*dx, v = (cy-y)*dy;
		// The legacy camera normalizes before rotating in the XZ plane.
		const double vertical = thin ? v : v*std::sqrt((u*u+focal*focal)/(u*u+v*v+focal*focal));
		const Ray ray(origin, forward*focal + across*u + up*vertical, VisionType::kAll);
		Collision hit;
		if (!scene.throwRay(ray, hit)) return {};
		const void *object = hit.m_geo;
		if (!object) object = hit.m_plane;
		if (!object) object = hit.m_shader;
		return {(hit.position()-origin).dot(depthAxis),object};
	}

	bool reproject(int x, int y, double scale, double &sx, double &sy) const
	{
		sx = cx + (x-cx)*scale;
		sy = cy + (y-cy)*scale;
		if (!thin)
		{
			const double u = (cx-x)*dx, v = (cy-y)*dy;
			const double m2 = u*u+focal*focal;
			const double n2 = scale*scale*u*u+focal*focal;
			const double denom = 1+v*v*(1/m2-scale*scale/n2);
			if (!(denom > 0)) return false;
			sy = cy + (sy-cy)/std::sqrt(denom);
		}
		return sx >= 0 && sy >= 0 && sx <= w-1 && sy <= h-1;
	}
};

Frame loadFrame(const fs::path &file, int number, double offset, const Projection &gate,
				const Scene &scene, unsigned workers)
{
	Frame frame{number, offset};
	const char *error = nullptr;
	float *data = nullptr;
	int width, height;
	if (LoadEXR(&data, &width, &height, file.string().c_str(), &error) != TINYEXR_SUCCESS)
		throw exrError(file,error);
	frame.pixels.reset(data);
	if (width != gate.w || height != gate.h)
		throw std::runtime_error(file.string()+": resolution differs from scene, check --res");
	frame.guides.resize(size_t(width)*height);
	const auto origin = gate.eye + gate.forward.unit()*offset;
	rows(workers,height,[&](int y) {
		for (int x=0; x<width; ++x)
		{
			const size_t id = size_t(y)*width+x;
			for (int c=0; c<3; ++c)
				if (!std::isfinite(data[4*id+c]))
					throw std::runtime_error(file.string()+": nonfinite RGB");
			frame.guides[id] = gate.trace(scene,origin,x,y);
		}
	});
	return frame;
}

// Reject incompatible taps before interpolation so even a partially
// occluded footprint cannot bring a different surface into the estimate.
void gather(const Projection &gate, const Frame &other, int x, int y, const Guide &hit,
			double delta, const Color &center, double kernel,
			RadianceSum &total, CompensatedSum &mass)
{
	double sx = x, sy = y;
	const double expected = hit.depth + delta;
	if (hit.depth != 0 && (!(expected > 0) ||
		!gate.reproject(x,y,hit.depth/expected,sx,sy))) return;
	const int left = int(sx), top = int(sy);
	const double fx = sx-left, fy = sy-top;
	RadianceSum value;
	CompensatedSum area;
	for (int t=0; t<2; ++t)
		for (int s=0; s<2; ++s)
		{
			const double weight = (s ? fx : 1-fx)*(t ? fy : 1-fy);
			if (weight == 0) continue;
			const size_t id = size_t(top+t)*gate.w+left+s;
			const Guide &tap = other.guides[id];
			if (tap.object != hit.object || (hit.depth == 0) != (tap.depth == 0)) continue;
			if (hit.depth != 0 && std::abs(tap.depth-expected) > .01*expected) continue;
			value.add(other.read(id)*weight);
			area.add(weight);
		}
	if (area.value() < .5) return;
	const auto sample = value.value()/area.value();
	// Glass and moving highlights may not follow first-surface motion.
	// A compact robust weight rejects large radiance or chromatic changes.
	auto distance = [](double a, double b) {
		return std::abs(a-b)/(.01+std::abs(a)+std::abs(b));
	};
	const double e = std::max({distance(center.r(),sample.r()), distance(center.g(),sample.g()),
							   distance(center.b(),sample.b())});
	constexpr double cutoff = .22;
	if (e >= cutoff) return;
	const double confidence = 1-(e/cutoff)*(e/cutoff);
	const double weight = kernel*area.value()*confidence*confidence;
	total.add(sample*weight);
	mass.add(weight);
}

void writeFrame(const fs::path &file, const Projection &gate, const std::deque<Frame> &frames,
				const Frame &current, unsigned workers)
{
	std::vector<float> output(size_t(gate.w)*gate.h*3);
	rows(workers,gate.h,[&](int y) {
		for (int x=0; x<gate.w; ++x)
		{
			const size_t id = size_t(y)*gate.w+x;
			const Color center = current.read(id);
			RadianceSum total;
			CompensatedSum mass;
			total.add(center);
			mass.add(1);
			for (const auto &other : frames)
			{
				const int gap = std::abs(other.number-current.number);
				if (!gap) continue;
				gather(gate,other,x,y,current.guides[id],current.offset-other.offset,
					   center,gap == 1 ? .8 : .45,total,mass);
			}
			const auto result = total.value()/mass.value();
			output[3*id] = float(result.r());
			output[3*id+1] = float(result.g());
			output[3*id+2] = float(result.b());
		}
	});
	const std::string temp = file.string()+".part";
	const char *error = nullptr;
	if (SaveEXR(output.data(),gate.w,gate.h,3,0,temp.c_str(),&error) != TINYEXR_SUCCESS)
		throw exrError(file,error);
	fs::rename(temp,file);
	std::cout << "Temporal frame " << current.number << " -> " << file << std::endl;
}
} // namespace

void filterDolly(const Scene &scene, const DollyPath &path, int first, int end, unsigned workers,
				 const fs::path &input, const fs::path &output)
{
	const auto camera = scene.camera();
	if (!camera || !(camera->focusDistance() > std::max(path.from,path.to)))
		throw std::invalid_argument("dolly needs a camera and cannot pass its focus");
	if (input.extension() != ".exr" || output.extension() != ".exr")
		throw std::invalid_argument("expected EXR input and output names");
	if (camera->hasTriplet())
		throw std::invalid_argument("Temporal reprojection requires an undistorted camera");
	const Projection gate(*camera);
	if (!workers) workers = std::max(1u, std::min(6u,std::thread::hardware_concurrency()));
	workers = std::min(workers,unsigned(gate.h));
	for (int i=first; i<end; ++i)
	{
		const auto src = numbered(input,i), dst = numbered(output,i);
		if (!fs::is_regular_file(src)) throw std::runtime_error("missing frame "+src.string());
		if (fs::exists(dst) || fs::exists(dst.string()+".part"))
			throw std::runtime_error("output already exists "+dst.string());
	}
	if (output.has_parent_path()) fs::create_directories(output.parent_path());
	std::deque<Frame> frames;
	int next = first;
	for (int i=first; i<end; ++i)
	{
		while (!frames.empty() && frames.front().number < i-radius) frames.pop_front();
		while (next < end && next-i <= radius)
		{
			frames.push_back(loadFrame(numbered(input,next),next,path.offset(next),gate,scene,workers));
			++next;
		}
		writeFrame(numbered(output,i),gate,frames,frames[i-frames.front().number],workers);
	}
}
} // namespace vxCore
