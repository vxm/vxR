#ifndef VXSTATUS_H
#define VXSTATUS_H
#include <functional>
#include <iostream>

namespace vxCore {

class Status
{
	public:
		Status() = default;

	enum class code{ kError, kUnknown, kSuccess};

	code m_internalStatus{code::kSuccess};
	
	///
	/// \brief examine
	/// \param f
	/// \param msg
	/// Runs f. On false, prints msg and records kError.
	void examine(const std::function<bool()> &f, const std::string &msg);

	///
	/// \brief isSuccess
	/// \return
	///
	bool isSuccess();
};

}
#endif // VXSTATUS_H
