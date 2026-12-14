#ifndef FILEUTILS_H
#define FILEUTILS_H

#include <string>
#include <fstream>
#include <cstring>
#include <sstream>
#include <iostream>
#include <stdlib.h>
#include <iomanip>
#include <regex>

#include "Vector.h"
#include "Manager.h"

namespace vxCore {


class FileUtils : public vxManager
{
	public:
		FileUtils() = default;
	
	struct fileDesc
	{
		std::string name;
		std::string ext;
		unsigned int number;
	};

	///
	/// \brief splitFileName
	/// \param filePath
	/// \return
	/// Pulls a name, a number, and an extension out of a render file name.
	static fileDesc splitFileName(const std::string &filePath);

	///
	/// \brief fileExists
	/// \param filePath
	/// \return
	///
	static bool fileExists(const std::string &filePath);

	///
	/// \brief makeUnique
	/// \param fileName
	/// \param suffix
	/// \return
	/// A path that does not exist yet, bumping the frame number when needed.
	static std::string makeUnique(const std::string &fileName, scalar suffix=0.0);

	///
	/// \brief removeLastFileOnRoute
	/// \param str
	/// \return
	/// The directory portion of str, including the trailing slash.
	static std::string removeLastFileOnRoute(std::string &str);

	/// Absolute paths are returned unchanged. Relative paths are joined to path.
	static std::string resolve(const std::string &filePath);

	static std::string path;
};

}
#endif // FileUtils_H
