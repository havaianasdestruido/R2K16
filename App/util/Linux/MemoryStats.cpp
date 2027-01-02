// Linux implementation of RBX::MemoryStats::usedMemoryBytes /
// freeMemoryBytes / totalMemoryBytes (util/MemoryStats.h). The other
// platforms resolve these in util/MemoryStats.cpp (Windows:
// WorkingSetSize / ullAvailPhys / ullTotalPhys), util/Darwin/
// MemoryStats.cpp (Mach task_info resident_size, vm_statistics
// free_count, HW_MEMSIZE) and util/Android/MemoryStats.cpp
// (/proc/meminfo). Desktop Linux had no implementation at all: the
// App/CMakeLists.txt platform block listed Android, Win32 and Apple
// MemoryStats sources and only FileSystem.cpp / StringConv.cpp for
// RBX_LINUX, so the common util/MemoryStatsCommon.cpp -- compiled on
// every platform, and calling all three functions from
// slowCheckMemoryLevel / minTargetMemoryBytes -- would fail to link
// on Linux.
//
// Semantics follow the Windows/Darwin pair, which is what
// MemoryStatsCommon assumes (used is compared against a fraction of
// total physical memory to decide streaming/GC pressure):
//   used  -> this process's resident set size, field 2 of
//            /proc/self/statm, in pages. (Android instead returns
//            system-wide total-minus-free; that is not copied here,
//            because on a desktop the question slowCheckMemoryLevel
//            asks is how much this process holds.)
//   free  -> MemAvailable from /proc/meminfo (kernel >= 3.14: the
//            estimate of memory available for new workloads without
//            swapping, the closest match to ullAvailPhys), falling
//            back to MemFree + Buffers + Cached, the Android
//            formula, on kernels too old to report MemAvailable.
//   total -> MemTotal from /proc/meminfo.
//
// Nothing is fabricated: an unreadable /proc entry returns 0, the
// same declared failure Darwin returns when task_info/sysctl fail.
// In particular there are no placeholder defaults -- the Android
// implementation seeds its fields with 1/1/1/3 KB, so a failed
// /proc/meminfo read there silently reports a 3 KB machine; here a
// failed read is visibly 0 and minTargetMemoryBytes' existing
// RBXASSERT(totalMemoryBytes() > 0) fires instead of streaming
// decisions being made against invented numbers.

#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)

#include "util/MemoryStats.h"

#include <cstdio>
#include <fstream>
#include <string>

#include <unistd.h>

namespace
{

// One "Key:   12345 kB" field of /proc/meminfo, in bytes. Returns
// false (and leaves *out untouched) when the file or the field
// cannot be read; meminfo values are always in kB (1024 bytes)
// despite the label.
bool memInfoFieldBytes(const char* key, RBX::MemoryStats::memsize_t* out)
{
    std::ifstream in("/proc/meminfo");
    if (!in)
        return false;

    const std::string prefix = std::string(key) + ":";
    std::string line;
    while (std::getline(in, line))
    {
        if (line.compare(0, prefix.size(), prefix) != 0)
            continue;
        unsigned long long kib = 0;
        if (std::sscanf(line.c_str() + prefix.size(), "%llu", &kib) != 1)
            return false;
        *out = static_cast<RBX::MemoryStats::memsize_t>(kib) * 1024;
        return true;
    }
    return false;
}

} // namespace

namespace RBX {
namespace MemoryStats {

memsize_t usedMemoryBytes()
{
    std::ifstream in("/proc/self/statm");
    if (!in)
        return 0;

    // statm fields, in pages: size resident shared text lib data dt.
    unsigned long long sizePages = 0;
    unsigned long long residentPages = 0;
    if (!(in >> sizePages >> residentPages))
        return 0;

    const long pageSize = sysconf(_SC_PAGESIZE);
    if (pageSize <= 0)
        return 0;

    return static_cast<memsize_t>(residentPages) *
           static_cast<memsize_t>(pageSize);
}

memsize_t freeMemoryBytes()
{
    memsize_t available = 0;
    if (memInfoFieldBytes("MemAvailable", &available))
        return available;

    // Pre-3.14 kernel: the Android formula. Every field must be
    // present; a partial sum would understate free memory and
    // trigger GC pressure that is not real, so fail declared.
    memsize_t freeBytes = 0;
    memsize_t buffers = 0;
    memsize_t cached = 0;
    if (!memInfoFieldBytes("MemFree", &freeBytes) ||
        !memInfoFieldBytes("Buffers", &buffers) ||
        !memInfoFieldBytes("Cached", &cached))
        return 0;
    return freeBytes + buffers + cached;
}

memsize_t totalMemoryBytes()
{
    memsize_t total = 0;
    if (!memInfoFieldBytes("MemTotal", &total))
        return 0;
    return total;
}

} // namespace MemoryStats
} // namespace RBX

#endif // (RBX_LINUX || __linux__) && !__ANDROID__
