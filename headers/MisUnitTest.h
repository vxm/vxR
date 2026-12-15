#ifndef VXMISUNITTEST_H
#define VXMISUNITTEST_H

namespace vxCore
{

///
/// Balance-heuristic weights and dome sampling. Runs with `vxR -at`.
///
class MisUnitTest
{
public:
	/// Returns the number of failed checks, 0 when everything passed.
	static int run();
};

} // namespace vxCore
#endif
