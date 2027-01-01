// Phase 22 (Linux): sched_getaffinity/CPU_ALLOC need _GNU_SOURCE.
#if defined(__linux__) && !defined(__ANDROID__)
#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif
#endif

#include "CPUCount.h"

#if defined (_WIN32)
#   include <thread>
#else
#   include "rbx/SystemUtil.h"
#endif

#if defined(__linux__) && !defined(__ANDROID__)
#include <climits>
#include <cstdio>
#include <errno.h>
#include <sched.h>
#include <stdlib.h>
#include <string>
#include <vector>

namespace {

// Number of logical CPUs this process is actually allowed to run on
// (taskset, container cpuset), or 0 when the affinity mask cannot be
// read. The mask is allocated dynamically and grown on EINVAL, so
// machines with more than CPU_SETSIZE (1024) CPUs are counted
// correctly instead of being silently truncated.
unsigned int affinityCpuCount()
{
    for (int cpus = 1024; cpus <= (1 << 20); cpus *= 2)
    {
        cpu_set_t* set = CPU_ALLOC(cpus);
        if (!set)
            return 0;
        const size_t size = CPU_ALLOC_SIZE(cpus);
        if (sched_getaffinity(0, size, set) == 0)
        {
            const int count = CPU_COUNT_S(size, set);
            CPU_FREE(set);
            return count > 0 ? static_cast<unsigned int>(count) : 0;
        }
        CPU_FREE(set);
        if (errno != EINVAL)
            return 0;
    }
    return 0;
}

// --- Cgroup CPU quota (Phase 91) -------------------------------------
//
// Affinity answers "which CPUs may run"; a cgroup CPU quota answers
// "how much CPU time per period" (bandwidth throttling). A container
// limited to 2 CPUs of bandwidth on a 32-core host has full affinity,
// so without the quota Studio would size its thread pools for 32
// cores and every pool thread would queue behind the throttle.
// The quota is therefore folded into the usable count as a ceiling:
//
//     usable = min(physical cores, affinity CPUs, quota ceiling)
//
// Quota ceiling = ceil(quota / period), minimum 1. Ceil, not floor:
// a 2.5-CPU quota really does supply two and a half CPUs of work, so
// 3 threads can use it (the third runs half the time) while 2 would
// strand half a CPU; a 0.5 quota still needs its 1 thread. The mild
// oversubscription of the fractional part is the same trade-off the
// affinity cap already makes with hyperthreads.
//
// "No ceiling" is 0 and is the answer for every non-quota case:
// cpu.max = "max ...", a missing/unreadable/malformed file, or no
// cgroup entry at all. A machine without a quota therefore gets
// exactly the Phase 22 result; nothing is ever invented from a
// failed read. The quota only ever caps the count, it never raises
// it and never stands in for an unknown physical count (a quota can
// legitimately exceed the host's cores).
//
// The process's own cgroup is located through /proc/self/cgroup and
// its ancestors are walked up to the hierarchy root, because the
// binding quota is often set on a parent (a systemd slice or a
// container's parent cgroup throttles everything below it). The
// effective ceiling is the minimum over all levels that set one.

// Reads a small kernel file whole. False on any error or if the file
// is implausibly large for cpu.max / /proc/self/cgroup, so a
// truncated read is never parsed as if it were complete.
bool readSmallFile(const std::string& path, std::string& out)
{
    FILE* file = fopen(path.c_str(), "rb");
    if (!file)
        return false;
    char buffer[4096];
    size_t total = 0;
    for (;;)
    {
        const size_t read = fread(buffer, 1, sizeof(buffer), file);
        total += read;
        if (total > 65536)
        {
            fclose(file);
            return false;
        }
        out.append(buffer, read);
        if (read < sizeof(buffer))
        {
            const bool ok = feof(file) != 0;
            fclose(file);
            return ok;
        }
    }
}

// Strict unsigned decimal: digits only, whole token, no overflow.
// Kernel files are machine-written; anything else is malformed and
// must yield "no ceiling", not a best-effort number.
bool parseUnsigned(const std::string& token, unsigned long long& value)
{
    if (token.empty())
        return false;
    unsigned long long result = 0;
    for (size_t i = 0; i < token.size(); ++i)
    {
        if (token[i] < '0' || token[i] > '9')
            return false;
        const unsigned int digit = static_cast<unsigned int>(token[i] - '0');
        if (result > (ULLONG_MAX - digit) / 10)
            return false;
        result = result * 10 + digit;
    }
    value = result;
    return true;
}

std::vector<std::string> splitWhitespace(const std::string& text)
{
    std::vector<std::string> tokens;
    size_t i = 0;
    while (i < text.size())
    {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t' ||
               text[i] == '\n' || text[i] == '\r'))
            ++i;
        const size_t start = i;
        while (i < text.size() && text[i] != ' ' && text[i] != '\t' &&
               text[i] != '\n' && text[i] != '\r')
            ++i;
        if (i > start)
            tokens.push_back(text.substr(start, i - start));
    }
    return tokens;
}

// ceil(quota / period) for quota, period > 0, minimum 1, capped at
// UINT_MAX. (quota - 1) / period + 1 cannot overflow.
unsigned int quotaToCpuCap(unsigned long long quota, unsigned long long period)
{
    const unsigned long long cap = (quota - 1) / period + 1;
    if (cap > UINT_MAX)
        return UINT_MAX;
    return static_cast<unsigned int>(cap);
}

// A cgroup path from /proc/self/cgroup is absolute and kernel-owned,
// but it is still validated before being joined under the sysfs root:
// no ".." component may escape the hierarchy.
bool validCgroupPath(const std::string& path)
{
    if (path.empty() || path[0] != '/')
        return false;
    size_t i = 0;
    while (i < path.size())
    {
        const size_t slash = path.find('/', i);
        const size_t end = slash == std::string::npos ? path.size() : slash;
        if (path.compare(i, end - i, "..") == 0)
            return false;
        if (slash == std::string::npos)
            break;
        i = slash + 1;
    }
    return true;
}

// Directories from base + cgroupPath up to and including base itself.
std::vector<std::string> ancestorDirs(const std::string& base,
                                      const std::string& cgroupPath)
{
    std::vector<std::string> dirs;
    std::string dir = cgroupPath == "/" ? base : base + cgroupPath;
    for (;;)
    {
        dirs.push_back(dir);
        if (dir == base)
            break;
        const size_t slash = dir.rfind('/');
        if (slash == std::string::npos || slash < base.size())
            break;
        dir.erase(slash);
    }
    return dirs;
}

// Parses one line of /proc/self/cgroup ("hierarchy:controllers:path").
// Returns false when the line is not of that shape. The path keeps
// any further ':' characters; only the first two are separators.
bool parseCgroupLine(const std::string& line, std::string& hierarchy,
                     std::string& controllers, std::string& path)
{
    const size_t first = line.find(':');
    if (first == std::string::npos)
        return false;
    const size_t second = line.find(':', first + 1);
    if (second == std::string::npos)
        return false;
    hierarchy = line.substr(0, first);
    controllers = line.substr(first + 1, second - first - 1);
    path = line.substr(second + 1);
    return validCgroupPath(path);
}

std::vector<std::string> splitLines(const std::string& text)
{
    std::vector<std::string> lines;
    size_t start = 0;
    while (start < text.size())
    {
        const size_t newline = text.find('\n', start);
        const size_t end = newline == std::string::npos ? text.size() : newline;
        std::string line = text.substr(start, end - start);
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase(line.size() - 1);
        if (!line.empty())
            lines.push_back(line);
        if (newline == std::string::npos)
            break;
        start = newline + 1;
    }
    return lines;
}

// Ceiling from one cgroup v2 directory's cpu.max ("<quota|max>
// <period>", microseconds), or 0 for no ceiling at this level:
// "max", a missing file, or anything malformed.
unsigned int cpuMaxCap(const std::string& dir)
{
    std::string text;
    if (!readSmallFile(dir + "/cpu.max", text))
        return 0;
    const std::vector<std::string> tokens = splitWhitespace(text);
    if (tokens.size() != 2 || tokens[0] == "max")
        return 0;
    unsigned long long quota = 0;
    unsigned long long period = 0;
    if (!parseUnsigned(tokens[0], quota) || quota == 0 ||
        !parseUnsigned(tokens[1], period) || period == 0)
        return 0;
    return quotaToCpuCap(quota, period);
}

// Cgroup v2 ceiling for this process, or 0 for none. The unified
// hierarchy is the "0::/path" line of /proc/self/cgroup; it is
// mounted at /sys/fs/cgroup on a pure v2 system and at
// /sys/fs/cgroup/unified on a hybrid one, so both bases are tried
// (the absent one simply yields no ceiling). Paths are parameters
// so the parsing can be exercised against fixture files.
unsigned int cgroupV2QuotaCap(const std::string& procCgroupPath,
                              const std::string& sysfsRoot)
{
    std::string text;
    if (!readSmallFile(procCgroupPath, text))
        return 0;
    const std::vector<std::string> lines = splitLines(text);
    for (size_t i = 0; i < lines.size(); ++i)
    {
        std::string hierarchy;
        std::string controllers;
        std::string path;
        if (!parseCgroupLine(lines[i], hierarchy, controllers, path) ||
            hierarchy != "0" || !controllers.empty())
            continue;
        unsigned int cap = 0;
        const std::string bases[2] = { sysfsRoot, sysfsRoot + "/unified" };
        for (int b = 0; b < 2; ++b)
        {
            const std::vector<std::string> dirs = ancestorDirs(bases[b], path);
            for (size_t d = 0; d < dirs.size(); ++d)
            {
                const unsigned int level = cpuMaxCap(dirs[d]);
                if (level > 0 && (cap == 0 || level < cap))
                    cap = level;
            }
        }
        return cap;
    }
    return 0;
}

unsigned int cgroupQuotaCpuCap(const std::string& procCgroupPath,
                               const std::string& sysfsRoot)
{
    return cgroupV2QuotaCap(procCgroupPath, sysfsRoot);
}


// The Phase 22 count with the Phase 91 quota ceiling applied:
// min(physical, affinity, quota), each cap applied only when it is
// known (> 0). Unknown physical count falls back to the caller's
// default, still bounded by a measured quota ceiling. With
// quotaCap == 0 this is exactly the Phase 22 result.
unsigned int combineUsableCoreCount(uint64_t cores, unsigned int affinity,
                                    unsigned int quotaCap,
                                    unsigned int defaultValue)
{
    uint64_t usable = cores;
    if (affinity > 0 && affinity < usable)
        usable = affinity;
    if (quotaCap > 0 && quotaCap < usable)
        usable = quotaCap;
    if (usable == 0)
    {
        if (quotaCap > 0 && defaultValue > quotaCap)
            return quotaCap;
        return defaultValue;
    }
    return static_cast<unsigned int>(usable);
}

} // namespace
#endif // Linux desktop

unsigned int RbxTotalUsableCoreCount(unsigned int defaultValue)
{
#ifdef _WIN32
    unsigned n = std::thread::hardware_concurrency();
    return n ? n : defaultValue;
#elif defined(__linux__) && !defined(__ANDROID__)
    // "Usable" is the operative word (Phase 22 gate: sane under
    // taskset and in a container). The physical core count alone
    // oversubscribes TaskScheduler when the process is pinned to a
    // subset of CPUs, so cap it by the affinity mask. With no pinning
    // the affinity count is the logical count, which is >= the
    // physical count, so the historical result is unchanged.
    // Phase 91 adds the cgroup CPU quota as a second ceiling: a
    // quota-only container keeps full affinity, so affinity alone
    // still oversubscribes it. With no quota the ceiling is 0 and
    // the Phase 22 result is returned untouched.
    const uint64_t cores = RBX::SystemUtil::getCPUCoreCount();
    const unsigned int affinity = affinityCpuCount();
    const unsigned int quotaCap =
        cgroupQuotaCpuCap("/proc/self/cgroup", "/sys/fs/cgroup");
    return combineUsableCoreCount(cores, affinity, quotaCap, defaultValue);
#else
    const uint64_t cores = RBX::SystemUtil::getCPUCoreCount();
    return cores ? static_cast<unsigned int>(cores) : defaultValue;
#endif
}
