#include "Denoise.h"

#include "OpenImageDenoise/oidn.h"

#include <iostream>
#include <vector>

using namespace vxCore;

namespace
{

bool deviceFailed(OIDNDevice device, std::string &error)
{
	const char *message = nullptr;
	if (oidnGetDeviceError(device, &message) != OIDN_ERROR_NONE)
	{
		error = message != nullptr ? message : "Open Image Denoise failed";
		return true;
	}
	return false;
}

OIDNDevice openDevice(std::string &which, unsigned threads)
{
	const OIDNDeviceType order[] = {OIDN_DEVICE_TYPE_METAL,
									OIDN_DEVICE_TYPE_DEFAULT};
	for (const auto type : order)
	{
		OIDNDevice device = oidnNewDevice(type);
		if (device == nullptr)
		{
			continue;
		}
		// Respect the render worker budget during CPU reconstruction too.
		if (threads && type != OIDN_DEVICE_TYPE_METAL)
			oidnSetDeviceInt(device, "numThreads", static_cast<int>(threads));
		oidnCommitDevice(device);
		const char *message = nullptr;
		if (oidnGetDeviceError(device, &message) == OIDN_ERROR_NONE)
		{
			which = type == OIDN_DEVICE_TYPE_METAL ? "Metal" : "CPU";
			return device;
		}
		oidnReleaseDevice(device);
	}
	return nullptr;
}

bool runFilter(OIDNDevice device, OIDNBuffer color, OIDNBuffer albedo,
			   OIDNBuffer normal, int width, int height, bool beauty,
			   bool cleanAux, std::string &error)
{
	OIDNFilter filter = oidnNewFilter(device, "RT");
	if (filter == nullptr)
	{
		error = "Open Image Denoise could not create a filter";
		return false;
	}

	if (beauty)
	{
		oidnSetFilterImage(filter, "color", color, OIDN_FORMAT_FLOAT3, width,
						   height, 0, 0, 0);
		oidnSetFilterImage(filter, "output", color, OIDN_FORMAT_FLOAT3, width,
						   height, 0, 0, 0);
		oidnSetFilterBool(filter, "hdr", true);
		oidnSetFilterBool(filter, "cleanAux", cleanAux);
		oidnSetFilterInt(filter, "quality", OIDN_QUALITY_HIGH);
	}
	else if (albedo != nullptr)
	{
		oidnSetFilterImage(filter, "albedo", albedo, OIDN_FORMAT_FLOAT3, width,
						   height, 0, 0, 0);
		oidnSetFilterImage(filter, "output", albedo, OIDN_FORMAT_FLOAT3, width,
						   height, 0, 0, 0);
	}
	else
	{
		oidnSetFilterImage(filter, "normal", normal, OIDN_FORMAT_FLOAT3, width,
						   height, 0, 0, 0);
		oidnSetFilterImage(filter, "output", normal, OIDN_FORMAT_FLOAT3, width,
						   height, 0, 0, 0);
	}

	if (beauty)
	{
		oidnSetFilterImage(filter, "albedo", albedo, OIDN_FORMAT_FLOAT3, width,
						   height, 0, 0, 0);
		oidnSetFilterImage(filter, "normal", normal, OIDN_FORMAT_FLOAT3, width,
						   height, 0, 0, 0);
	}

	oidnCommitFilter(filter);
	if (deviceFailed(device, error))
	{
		oidnReleaseFilter(filter);
		return false;
	}

	oidnExecuteFilter(filter);
	oidnSyncDevice(device);
	const bool ok = !deviceFailed(device, error);
	oidnReleaseFilter(filter);
	return ok;
}

} // namespace

bool vxCore::denoiseFrame(float *color, float *albedo, float *normal, int width,
						  int height, bool cleanAux, std::string &error, bool reuseGuides,
						  unsigned threads)
{
	if (color == nullptr || albedo == nullptr || normal == nullptr || width < 1 ||
		height < 1)
	{
		error = "denoise frame is empty";
		return false;
	}

	std::string deviceName;
	OIDNDevice device = openDevice(deviceName, threads);
	if (device == nullptr)
	{
		error = "Open Image Denoise has no device";
		return false;
	}

	const size_t bytes =
		static_cast<size_t>(width) * static_cast<size_t>(height) * 3 * sizeof(float);
	OIDNBuffer colorBuf = oidnNewBuffer(device, bytes);
	OIDNBuffer albedoBuf = oidnNewBuffer(device, bytes);
	OIDNBuffer normalBuf = oidnNewBuffer(device, bytes);
	if (colorBuf == nullptr || albedoBuf == nullptr || normalBuf == nullptr)
	{
		error = "Open Image Denoise could not allocate the frame";
		if (colorBuf != nullptr)
		{
			oidnReleaseBuffer(colorBuf);
		}
		if (albedoBuf != nullptr)
		{
			oidnReleaseBuffer(albedoBuf);
		}
		if (normalBuf != nullptr)
		{
			oidnReleaseBuffer(normalBuf);
		}
		oidnReleaseDevice(device);
		return false;
	}

	oidnWriteBuffer(colorBuf, 0, bytes, color);
	oidnWriteBuffer(albedoBuf, 0, bytes, albedo);
	oidnWriteBuffer(normalBuf, 0, bytes, normal);

	bool ok = true;
	if (!cleanAux)
	{
		ok = runFilter(device, nullptr, albedoBuf, nullptr, width, height, false,
					   false, error) &&
			 runFilter(device, nullptr, nullptr, normalBuf, width, height, false,
					   false, error);
	}
	if (ok)
	{
		ok = runFilter(device, colorBuf, albedoBuf, normalBuf, width, height, true,
					   true, error);
	}
	if (ok)
	{
		oidnReadBuffer(colorBuf, 0, bytes, color);
		if (!cleanAux && reuseGuides)
		{
			oidnReadBuffer(albedoBuf, 0, bytes, albedo);
			oidnReadBuffer(normalBuf, 0, bytes, normal);
		}
		std::cout << "Denoise: Open Image Denoise on " << deviceName;
		if (cleanAux)
		{
			std::cout << ", clean auxiliary features";
		}
		else
		{
			std::cout << ", prefiltered auxiliary features";
		}
		std::cout << std::endl;
	}

	oidnReleaseBuffer(colorBuf);
	oidnReleaseBuffer(albedoBuf);
	oidnReleaseBuffer(normalBuf);
	oidnReleaseDevice(device);
	return ok;
}
