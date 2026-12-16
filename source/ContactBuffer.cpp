#include "ContactBuffer.h"

#include <cstdint>
#include <string>

namespace vxCore
{

bool ContactBuffer::writeNpy(std::ostream &out, unsigned width, unsigned height) const
{
	if (!width || !height || m_pxs.size() != size_t(width) * height)
		return false;

	// NumPy v1 stores a little-endian header length. Describe the host byte
	// order for the payload so each binary64 channel can be copied verbatim.
	const std::uint16_t one = 1;
	const char order = *reinterpret_cast<const unsigned char *>(&one) ? '<' : '>';
	std::string header = "{'descr': '";
	header += order;
	header += "f8', 'fortran_order': False, 'shape': (" + std::to_string(height) +
			  ", " + std::to_string(width) + ", 3), }";
	constexpr size_t prefix = 10;
	header.append((64 - (prefix + header.size() + 1) % 64) % 64, ' ');
	header += '\n';
	out.write("\x93NUMPY\x01\x00", 8);
	out.put(static_cast<char>(header.size() & 255));
	out.put(static_cast<char>(header.size() >> 8));
	out.write(header.data(), header.size());
	std::vector<scalar> row(size_t(width) * 3);
	for (unsigned y = 0; y < height && out; ++y)
	{
		for (size_t x = 0; x < width; ++x)
		{
			const auto &c = m_pxs[size_t(y) * width + x].m_color;
			row[3 * x] = c.r();
			row[3 * x + 1] = c.g();
			row[3 * x + 2] = c.b();
		}
		out.write(reinterpret_cast<const char *>(row.data()), row.size() * sizeof(scalar));
	}
	return out.good();
}

}
