#ifndef VXTRANSFORMUNITTEST_H
#define VXTRANSFORMUNITTEST_H

namespace vxCore
{

///
/// Numeric checks that scene 4x4 matrices multiply, invert, and drive camera
/// rays. Runs with `vxR -at`.
///
class TransformUnitTest
{
public:
	/// Returns the number of failed checks, 0 when everything passed.
	static int run();
};

} // namespace vxCore
#endif
