#ifndef IMAGEDATA_H
#define IMAGEDATA_H
#include "memory"
#include <array>
#include <vector>

#include "Vector.h"
#include "ImageProperties.h"

namespace vxCore {

class ImageData
{
public:
	///
	/// \brief ImageData
	/// \param prop
	///
	ImageData(ImagePropertiesHandle &prop);
	///
	/// \brief ImageData
	///
	ImageData() = default;

	bool hasData() const;
	///
	/// \brief setProperties
	/// \param prop
	///
	void setProperties(ImagePropertiesHandle &prop);
	///
	/// \brief m_prop
	///
	ImagePropertiesHandle m_prop;
	
	std::unique_ptr <unsigned char[]>	m_pc = nullptr;
	/// Linear RGBA promoted to the renderer's precision on decode.
	std::vector<scalar> m_hdr;
	///
	/// \brief get
	/// \param coords
	/// \return 
	///
	unsigned char *get(const v2s &coords) const;
	///
	/// \brief sample
	/// \param coords
	/// \return RGBA. 8-bit images are scaled to 0..1. Float images stay linear HDR.
	///
	std::array<scalar, 4> sample(const v2s &coords) const;
	/// Exact texel access for integration. Caller supplies in-bounds indices.
	std::array<scalar, 4> texel(unsigned x, unsigned y) const;
	///
	/// \brief initialise
	/// \return 
	///
	unsigned char *initialise();
	///
	/// \brief copyData
	/// \param iBuff
	///
	void copyData(const unsigned char *iBuff);
};

}
#endif // IMAGEDATA_H
