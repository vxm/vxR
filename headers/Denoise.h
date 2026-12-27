#ifndef VXDENOISE_H
#define VXDENOISE_H

#include <string>

namespace vxCore
{

///
/// \brief denoiseFrame
/// \param color
/// \param albedo
/// \param normal
/// \param width
/// \param height
/// \param cleanAux
/// \param error
/// \return
/// Filters a linear beauty image with Open Image Denoise. color, albedo and
/// normal are packed RGB floats, width * height * 3. albedo stays in 0..1 and
/// normal in -1..1. When cleanAux is false the auxiliary images are
/// prefiltered first. color is replaced with the denoised plate.
/// With reuseGuides, also return the filtered auxiliary images to the caller.
bool denoiseFrame(float *color, float *albedo, float *normal, int width,
				  int height, bool cleanAux, std::string &error, bool reuseGuides = false,
				  unsigned threads = 0);

} // namespace vxCore

#endif
