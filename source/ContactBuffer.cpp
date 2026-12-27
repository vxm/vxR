#include "ContactBuffer.h"

#include "RgbNpy.h"

namespace vxCore
{

bool ContactBuffer::writeNpy(std::ostream &out, unsigned width, unsigned height) const
{
	if (!width || !height || m_pxs.size() != size_t(width) * height)
		return false;

	return writeRgbNpy(out, width, height,
					   [&](size_t index) -> const Color & { return m_pxs[index].m_color; });
}
}
