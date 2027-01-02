// Linux implementation of RBX::utf8_encode / RBX::utf8_decode
// (ClientShared/StringConv.h; PHASES.md Phase 27: UTF-8 end to end on
// Linux). The other platforms resolve these in
// ClientShared/StringConv.cpp (Windows: WideCharToMultiByte /
// MultiByteToWideChar against CP_UTF8, because SysPathString is
// std::wstring there), util/Darwin/StringConv.cpp and
// util/Android/StringConv.cpp. Desktop Linux had no implementation at
// all: the App/CMakeLists.txt platform block listed Android, Win32 and
// Apple implementations and only FileSystem.cpp for RBX_LINUX, so the
// common App sources that call utf8_decode -- util/MD5Hasher.cpp
// (CollectMd5Hash), gui/ProfanityFilter.cpp, util/Sound.cpp,
// v8datamodel/SafeChat.cpp, script/CoreScript.cpp -- would fail to
// link on Linux. Registered as the StringConv link gap in
// docs/linux-error-audit.md (wave 17 F4).
//
// Identity is the real semantics here, not a stub: StringConv.h
// typedefs SysPathString to std::string on every non-Windows
// platform ("assume we're on Linux / Unix, which usually don't
// require conversions"), and Linux pathnames are byte strings that
// the engine already treats as UTF-8 end to end, so the system-path
// form and the UTF-8 form are the same bytes. That is exactly what
// the Darwin and Android implementations do. No locale conversion is
// applied on purpose: transcoding through the process locale would
// corrupt non-UTF-8 filenames that open()/ifstream would otherwise
// handle byte-transparently, and would make the result depend on
// LC_ALL instead of on the path itself. Bytes are preserved verbatim
// -- including invalid UTF-8 sequences and embedded NULs -- matching
// the byte-transparent behaviour callers get from
// utf8_decode(name).c_str() into std::ifstream.

#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)

#include "StringConv.h"

namespace RBX {

std::string utf8_encode(const SysPathString &path)
{
	return path;
}

SysPathString utf8_decode(const std::string &path)
{
	return path;
}

} // namespace RBX

#endif // (RBX_LINUX || __linux__) && !__ANDROID__
