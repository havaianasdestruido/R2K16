#if defined(__linux__) && !defined(__ANDROID__)
// Phase 22: Linux has no GeekInfo (geekinfo.h is not in the tree for
// Linux and this file was not in the CMake build at all, so
// RBX::CPUCount was simply undefined on Linux). Answer from the
// Phase 20 SystemUtil queries instead: logical = online processors,
// core = unique (physical id, core id) pairs, physical = packages,
// each with the documented fallback in Base/rbx/Linux/SystemUtil.cpp.
#include "HardwareInfo.h"
#include "rbx/SystemUtil.h"

#include <limits>

namespace RBX {

unsigned char CPUCount(unsigned int *TotAvailLogical,
					   unsigned int *TotAvailCore,
					   unsigned int *PhysicalNum)
{
	// The GeekInfo implementation below dereferences all three
	// pointers unconditionally; a NULL out-parameter is a caller bug
	// we can report (status 1) instead of crashing Studio.
	if (!TotAvailLogical || !TotAvailCore || !PhysicalNum)
		return 1;

	const uint64_t logical = SystemUtil::getCPULogicalCount();
	const uint64_t core = SystemUtil::getCPUCoreCount();
	const uint64_t physical = SystemUtil::getCPUPhysicalCount();
	const uint64_t cap = std::numeric_limits<unsigned int>::max();

	*TotAvailLogical = static_cast<unsigned int>(logical > cap ? cap : logical);
	*TotAvailCore = static_cast<unsigned int>(core > cap ? cap : core);
	*PhysicalNum = static_cast<unsigned int>(physical > cap ? cap : physical);

	// 0 == success, as in the GeekInfo path. SystemUtil guarantees
	// at least 1 for each count, so a zero here means the query
	// layer changed underneath us; report it, do not fake a value.
	return (logical && core && physical) ? 0 : 1;
}

} // namespace

#else
#include "boost/lexical_cast.hpp"
#include "geekinfo.h"

namespace RBX {



unsigned char CPUCount(unsigned int *TotAvailLogical,
					   unsigned int *TotAvailCore,
					   unsigned int *PhysicalNum)
{
	// this is using GeekInfo library. EL.
	unsigned char StatusFlag(0);
	std::string val = systemMetric(kSystemMetricCPULogicalCount);
	try { *TotAvailLogical = boost::lexical_cast<unsigned int>(val.c_str());
	} catch (boost::bad_lexical_cast&)  { StatusFlag = 1; }
    val 	= systemMetric(kSystemMetricCPUCoreCount);
    try { *TotAvailCore 	= boost::lexical_cast<unsigned int>(val.c_str());
	} catch (boost::bad_lexical_cast&)  { StatusFlag = 1; }
    val 	= systemMetric(kSystemMetricCPUPhysicalCount);
    try { *PhysicalNum 	= boost::lexical_cast<unsigned int>(val.c_str());
	} catch (boost::bad_lexical_cast&)  { StatusFlag = 1; }

	return StatusFlag; // 0 == success
}

} // namespace


#endif // Linux desktop (Phase 22)

#if 0
#include <iostream>

// UNIT TEST (by eric l.)!

// to test this, use this line in the console (with gcc).
//
// g++ -IGeekInfo/src/geekinfo-2.1.4/include -I../boost_1_38_0/include HardwareInfo.cpp -o runHardareInfo -Wl,-syslibroot,/Developer/SDKs/MacOSX10.5.sdk -mmacosx-version-min=10.5 -arch i386 GeekInfo/src/geekinfo-2.1.4/build.x86_32/libgeekinfo.a -LGeekInfo/src/geekinfo-2.1.4/build.x86_32/lib -framework Carbon -framework IOKit -framework Cocoa -framework WebKit -framework AGL -framework OpenGL
//
//

int main() {
   std::cout << systemMetricName(kSystemMetricCPU) << ": " << systemMetric(kSystemMetricCPU) << std::endl;
   unsigned int l, c, p;
   NewCPUCount( &l, &c, &p );
   fprintf(stderr,"logical: %d Core: %d Physical: %d\n", l, c, p);
   return 0;
}

#endif

