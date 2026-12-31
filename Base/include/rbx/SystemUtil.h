#pragma once

#include <cstdint>
#include <string>

#ifdef _WIN32
typedef unsigned __int64    uint64_t;
#else
// <cstdint> only guarantees std::uint64_t; the declarations below use
// the unqualified name (docs/linux-audit.md item 3.4: on Linux this
// header used to compile only when some other header had already
// defined ::uint64_t). Pull the std name into the global namespace so
// the header is self-contained on Linux, Android and macOS. On Windows
// the historical typedef above is kept as-is.
using std::uint64_t;
#endif

namespace RBX
{
    namespace SystemUtil
	{
		/// CPU Related
		std::string getCPUMake();		
		uint64_t getCPUSpeed();
		uint64_t getCPULogicalCount();
		uint64_t getCPUCoreCount();
		uint64_t getCPUPhysicalCount();
		bool isCPU64Bit();
		
		/// Memory Related
		uint64_t getMBSysRAM();
		uint64_t getMBSysAvailableRAM();
		uint64_t getVideoMemory();

		/// OS Related
        std::string osPlatform();
        int osPlatformId();
        std::string osVer();
		std::string deviceName();
		
		/// GPU Related
		std::string getGPUMake();
		
		// Display Resolution
		std::string getMaxRes();
    }
}