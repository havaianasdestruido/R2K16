#include "StringConv.h"

// Windows implementation only: SysPathString is std::wstring there
// and the conversions go through WideCharToMultiByte /
// MultiByteToWideChar with CP_UTF8. Every other platform defines
// these in its App platform file (util/Darwin/StringConv.cpp,
// util/Android/StringConv.cpp, util/Linux/StringConv.cpp), where
// SysPathString is std::string and the conversion is the identity.
// The guard keeps <windows.h> out of non-Windows compiles if this
// file is ever added to a target there (today it is only in the
// unbuilt ClientShared IDE list); it does not provide the symbols
// off Windows, so a missing platform implementation still fails
// to link instead of silently picking this one up.
#if defined(_WIN32)

#include <windows.h>

namespace RBX {

// convert wstring to UTF-8 string
std::string utf8_encode(const std::wstring &path)
{
	int size_needed = WideCharToMultiByte(CP_UTF8, 0, &path[0], (int)path.size(), NULL, 0, NULL, NULL);
	std::string tgt( size_needed, 0 );
	WideCharToMultiByte                  (CP_UTF8, 0, &path[0], (int)path.size(), &tgt[0], size_needed, NULL, NULL);
	return tgt;
}

// convert UTF-8 string to wstring
std::wstring utf8_decode(const std::string &path)
{
	int size_needed = MultiByteToWideChar(CP_UTF8, 0, &path[0], (int)path.size(), NULL, 0);
	std::wstring tgt( size_needed, 0 );
	MultiByteToWideChar                  (CP_UTF8, 0, &path[0], (int)path.size(), &tgt[0], size_needed);
	return tgt;
}

}

#endif // defined(_WIN32)
