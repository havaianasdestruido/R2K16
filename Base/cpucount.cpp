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
#include <errno.h>
#include <sched.h>
#include <stdlib.h>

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
    // Cgroup CPU *quota* (bandwidth) is deliberately not folded in:
    // it throttles rather than removes CPUs, and sizing threads to a
    // fractional quota is Phase 91 scheduler tuning, not a count.
    const uint64_t cores = RBX::SystemUtil::getCPUCoreCount();
    const unsigned int affinity = affinityCpuCount();
    uint64_t usable = cores;
    if (affinity > 0 && affinity < usable)
        usable = affinity;
    if (usable == 0)
        return defaultValue;
    return static_cast<unsigned int>(usable);
#else
    const uint64_t cores = RBX::SystemUtil::getCPUCoreCount();
    return cores ? static_cast<unsigned int>(cores) : defaultValue;
#endif
}
