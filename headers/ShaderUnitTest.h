#ifndef VXSHADERUNITTEST_H
#define VXSHADERUNITTEST_H

namespace vxCore
{

///
/// Checks the shading math that does not need a full frame: color blends,
/// the reflection direction, and lights that are asked not to cast shadows.
/// Runs with `vxR -at`.
///
class ShaderUnitTest
{
public:
	/// Returns the number of failed checks, 0 when everything passed.
	static int run();
};

} // namespace vxCore
#endif
