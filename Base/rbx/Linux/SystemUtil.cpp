// Linux counterpart of Base/rbx/Darwin/SystemUtil.cpp,
// Base/rbx/Win/SystemUtil.cpp and Base/rbx/Android/SystemUtil.cpp
// (PHASES.md Phase 20).
//
// Implements every function declared in Base/include/rbx/SystemUtil.h
// from real Linux sources (/proc, /sys, sysconf, sysinfo, uname) plus
// the Linux-only path/user/process helpers declared in
// Base/include/rbx/Linux/SystemUtilLinux.h. No fabricated values:
// where Linux has no equivalent source the function returns the same
// kind of sentinel the other platforms use (0 / empty / the Darwin
// "<... could not be found>" marker) and the comment says so.
//
// Units follow the existing implementations: getCPUSpeed() is MHz
// (Darwin: Hz / 1048576), getMBSysRAM()/getMBSysAvailableRAM() are
// MiB, getVideoMemory() is bytes, getMaxRes() is "WIDTHxHEIGHT".

#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)

// <cstdint> must come first: SystemUtil.h only typedefs uint64_t on
// _WIN32, so on Linux the type has to exist before the header is read
// (docs/linux-audit.md item 3.4; fixing the shared header itself is
// outside this phase's file ownership).
#include <cstdint>

#include "rbx/SystemUtil.h"
#include "rbx/Linux/SystemUtilLinux.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <dirent.h>
#include <limits.h>
#include <pwd.h>
#include <sys/sysinfo.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <unistd.h>

namespace
{

std::string trim(const std::string& value)
{
    const std::string::size_type first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return std::string();
    const std::string::size_type last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

// Whole file as text; empty string when it cannot be opened. Only used
// for small /proc and /sys files.
std::string readFile(const char* path)
{
    std::ifstream in(path);
    if (!in)
        return std::string();
    std::ostringstream contents;
    contents << in.rdbuf();
    return contents.str();
}

std::string readFirstLineTrimmed(const char* path)
{
    std::ifstream in(path);
    std::string line;
    if (!in || !std::getline(in, line))
        return std::string();
    return trim(line);
}

// "key : value" lines of /proc/cpuinfo and /proc/meminfo. Returns the
// trimmed value of the first line whose trimmed key matches, or "".
std::string procValue(const std::string& text, const char* key)
{
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line))
    {
        const std::string::size_type colon = line.find(':');
        if (colon == std::string::npos)
            continue;
        if (trim(line.substr(0, colon)) == key)
            return trim(line.substr(colon + 1));
    }
    return std::string();
}

bool parseUint64(const std::string& text, uint64_t& value)
{
    if (text.empty())
        return false;
    char* end = NULL;
    const unsigned long long parsed = std::strtoull(text.c_str(), &end, 10);
    if (end == text.c_str())
        return false;
    value = static_cast<uint64_t>(parsed);
    return true;
}

struct CpuInfo
{
    std::string modelName;
    double mhz;
    std::set<std::pair<long, long> > cores; // (physical id, core id)
    std::set<long> packages;                // physical id
    long processors;

    CpuInfo() : mhz(0.0), processors(0) {}
};

CpuInfo readCpuInfo()
{
    CpuInfo info;
    std::ifstream in("/proc/cpuinfo");
    if (!in)
        return info;

    // Per-processor fields, flushed at each blank line / new processor.
    long physicalId = -1;
    long coreId = -1;
    bool havePhysical = false;
    bool haveCore = false;

    std::string line;
    while (true)
    {
        const bool eof = !std::getline(in, line);
        const std::string::size_type colon = eof ? std::string::npos : line.find(':');
        const std::string key = colon == std::string::npos ? std::string() : trim(line.substr(0, colon));
        const std::string value = colon == std::string::npos ? std::string() : trim(line.substr(colon + 1));

        if (eof || key == "processor")
        {
            if (havePhysical || haveCore)
            {
                info.cores.insert(std::make_pair(havePhysical ? physicalId : 0, haveCore ? coreId : info.processors));
                if (havePhysical)
                    info.packages.insert(physicalId);
            }
            physicalId = -1;
            coreId = -1;
            havePhysical = false;
            haveCore = false;
            if (eof)
                break;
            ++info.processors;
            continue;
        }

        if (key == "model name" || key == "cpu model" || key == "Model" || key == "Hardware")
        {
            // x86 uses "model name"; ARM boards expose "Model"/"Hardware".
            // First non-empty wins, in file order.
            if (info.modelName.empty() && !value.empty())
                info.modelName = value;
        }
        else if (key == "cpu MHz")
        {
            if (info.mhz <= 0.0)
                info.mhz = std::strtod(value.c_str(), NULL);
        }
        else if (key == "physical id")
        {
            physicalId = std::strtol(value.c_str(), NULL, 10);
            havePhysical = true;
        }
        else if (key == "core id")
        {
            coreId = std::strtol(value.c_str(), NULL, 10);
            haveCore = true;
        }
    }
    return info;
}

bool unameInfo(struct utsname& info)
{
    return uname(&info) == 0;
}

// Sorted entry names of a directory; empty when it cannot be opened.
std::vector<std::string> listDir(const char* path)
{
    std::vector<std::string> names;
    DIR* dir = opendir(path);
    if (!dir)
        return names;
    while (struct dirent* entry = readdir(dir))
    {
        if (std::strcmp(entry->d_name, ".") != 0 && std::strcmp(entry->d_name, "..") != 0)
            names.push_back(entry->d_name);
    }
    closedir(dir);
    std::sort(names.begin(), names.end());
    return names;
}

// DRM card directories: "card0", "card1", ... (connectors such as
// "card0-HDMI-A-1" are excluded by the all-digits suffix check).
std::vector<std::string> drmCards()
{
    std::vector<std::string> cards;
    const std::vector<std::string> names = listDir("/sys/class/drm");
    for (size_t i = 0; i < names.size(); ++i)
    {
        const std::string& name = names[i];
        if (name.compare(0, 4, "card") != 0 || name.size() == 4)
            continue;
        bool digits = true;
        for (size_t j = 4; j < name.size(); ++j)
            digits = digits && name[j] >= '0' && name[j] <= '9';
        if (digits)
            cards.push_back(name);
    }
    return cards;
}

std::string basenameOf(const std::string& path)
{
    const std::string::size_type slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string readLink(const std::string& path)
{
    char buffer[PATH_MAX];
    const ssize_t length = readlink(path.c_str(), buffer, sizeof(buffer) - 1);
    if (length <= 0)
        return std::string();
    return std::string(buffer, static_cast<size_t>(length));
}

bool isAbsolutePath(const char* path)
{
    return path != NULL && path[0] == '/';
}

std::string envOrEmpty(const char* name)
{
    const char* value = std::getenv(name);
    return value ? value : "";
}

} // namespace

namespace RBX
{
namespace SystemUtil
{

std::string getCPUMake()
{
    const CpuInfo info = readCpuInfo();
    if (!info.modelName.empty())
        return info.modelName;
    struct utsname uts;
    if (unameInfo(uts) && uts.machine[0] != '\0')
        return uts.machine;
    return std::string();
}

uint64_t getCPUSpeed()
{
    // MHz, matching Darwin (hw.cpufrequency / 1048576). This is the
    // frequency the kernel reports right now, which on a cpufreq-scaled
    // machine can be below the rated maximum; the sysfs fallback below
    // is the maximum. 0 = unknown (the Android implementation's
    // sentinel), never a guessed clock.
    const CpuInfo info = readCpuInfo();
    if (info.mhz > 0.0)
        return static_cast<uint64_t>(info.mhz + 0.5);

    uint64_t khz = 0;
    if (parseUint64(readFirstLineTrimmed("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq"), khz) && khz > 0)
        return khz / 1000;
    return 0;
}

uint64_t getCPULogicalCount()
{
    // Host-wide online processors, like Darwin hw.logicalcpu; CPU
    // affinity and cgroup quotas are deliberately not folded in, so
    // the value means the same thing on every platform.
    long count = sysconf(_SC_NPROCESSORS_ONLN);
    if (count < 1)
        count = sysconf(_SC_NPROCESSORS_CONF);
    if (count < 1)
        count = 1; // Darwin's last-resort fallback.
    return static_cast<uint64_t>(count);
}

uint64_t getCPUCoreCount()
{
    // Physical cores (unique physical id + core id pairs), matching
    // Darwin hw.physicalcpu. Architectures whose cpuinfo has no core
    // topology (most ARM) fall back to the logical count, as Darwin
    // falls back to hw.logicalcpu.
    const CpuInfo info = readCpuInfo();
    const uint64_t logical = getCPULogicalCount();
    if (info.cores.empty())
        return logical;
    uint64_t cores = static_cast<uint64_t>(info.cores.size());
    if (cores > logical)
        cores = logical; // cpuinfo can list offline processors.
    return cores == 0 ? logical : cores;
}

uint64_t getCPUPhysicalCount()
{
    // CPU packages (unique physical ids), matching Darwin hw.packages.
    // No topology in cpuinfo means a single-package machine (the
    // normal case for the ARM boards that omit the field), so 1 --
    // not Darwin's buggy fallthrough to the logical count.
    const CpuInfo info = readCpuInfo();
    if (!info.packages.empty())
        return static_cast<uint64_t>(info.packages.size());
    return 1;
}

bool isCPU64Bit()
{
    // Whether the CPU/OS is 64-bit, not merely this process: the Win
    // implementation answers true for a 32-bit process under WOW64,
    // so a 32-bit process on a 64-bit kernel must answer true here
    // too. uname's machine field names the kernel's architecture.
    if (sizeof(void*) == 8)
        return true;
    struct utsname uts;
    if (!unameInfo(uts))
        return false;
    const std::string machine = uts.machine;
    return machine.find("64") != std::string::npos || machine == "s390x" || machine == "alpha";
}

uint64_t getMBSysRAM()
{
    struct sysinfo info;
    if (sysinfo(&info) == 0 && info.totalram > 0)
    {
        const uint64_t bytes = static_cast<uint64_t>(info.totalram) * info.mem_unit;
        return bytes / 1048576;
    }
    uint64_t kb = 0;
    if (parseUint64(procValue(readFile("/proc/meminfo"), "MemTotal"), kb))
        return kb / 1024;
    return 0;
}

uint64_t getMBSysAvailableRAM()
{
    // MemAvailable is the kernel's estimate of memory available to new
    // workloads without swapping -- the closest Linux analogue of
    // Darwin's free + inactive pages. Older kernels without it fall
    // back to free + buffers from sysinfo.
    uint64_t kb = 0;
    if (parseUint64(procValue(readFile("/proc/meminfo"), "MemAvailable"), kb))
        return kb / 1024;
    struct sysinfo info;
    if (sysinfo(&info) == 0)
    {
        const uint64_t bytes = (static_cast<uint64_t>(info.freeram) + info.bufferram) * info.mem_unit;
        return bytes / 1048576;
    }
    return 0;
}

uint64_t getVideoMemory()
{
    // Bytes, like Win/Darwin. The only dependency-free source is the
    // amdgpu driver's sysfs total; other drivers (i915, nouveau,
    // NVIDIA proprietary, virtio) expose no portable total without
    // linking a graphics API, which Base must not do. Unknown is 0
    // (the Win failure sentinel) -- explicitly not the fabricated
    // 64 MiB the Android/iOS implementations return.
    const std::vector<std::string> cards = drmCards();
    for (size_t i = 0; i < cards.size(); ++i)
    {
        const std::string path = "/sys/class/drm/" + cards[i] + "/device/mem_info_vram_total";
        uint64_t bytes = 0;
        if (parseUint64(readFirstLineTrimmed(path.c_str()), bytes) && bytes > 0)
            return bytes;
    }
    return 0;
}

std::string osPlatform()
{
    return "Linux"; // Win: "Win32", Darwin: "OSX"/"iOS", Android: "Android".
}

int osPlatformId()
{
    // No Linux equivalent of Win32's VER_PLATFORM_WIN32_NT or Android's
    // API level exists; Darwin likewise returns 0. The kernel version
    // is available as text through osVer() instead of inventing a
    // numeric encoding callers would misread as an API level.
    return 0;
}

std::string osVer()
{
    // "<distro PRETTY_NAME> (Linux <kernel release>)", e.g.
    // "Ubuntu 24.04.1 LTS (Linux 6.8.0-51-generic)". Without
    // /etc/os-release, just "Linux <kernel release>".
    std::string prettyName;
    const std::string osRelease = readFile("/etc/os-release");
    std::istringstream lines(osRelease);
    std::string line;
    while (std::getline(lines, line))
    {
        if (line.compare(0, 12, "PRETTY_NAME=") != 0)
            continue;
        std::string value = trim(line.substr(12));
        if (value.size() >= 2 && value[0] == '"' && value[value.size() - 1] == '"')
        {
            value = value.substr(1, value.size() - 2);
            std::string unescaped;
            for (size_t i = 0; i < value.size(); ++i)
            {
                if (value[i] == '\\' && i + 1 < value.size() && (value[i + 1] == '"' || value[i + 1] == '\\'))
                    ++i;
                unescaped += value[i];
            }
            value = unescaped;
        }
        prettyName = value;
        break;
    }

    struct utsname uts;
    const std::string release = unameInfo(uts) ? uts.release : "";
    if (!prettyName.empty() && !release.empty())
        return prettyName + " (Linux " + release + ")";
    if (!prettyName.empty())
        return prettyName;
    if (!release.empty())
        return "Linux " + release;
    return "Linux";
}

std::string deviceName()
{
    // Win returns the constant "PC", Darwin "Mac", Android the device
    // model. Linux equivalent of the model is the DMI product name;
    // firmware placeholder strings are rejected, then the host name,
    // then Win's "PC".
    static const char* const placeholders[] = {
        "To be filled by O.E.M.", "None", "Not Applicable",
        "System Product Name", "Default string", "Unknown"
    };
    const std::string product = readFirstLineTrimmed("/sys/devices/virtual/dmi/id/product_name");
    bool placeholder = product.empty();
    for (size_t i = 0; i < sizeof(placeholders) / sizeof(placeholders[0]); ++i)
        placeholder = placeholder || product == placeholders[i];
    if (!placeholder)
        return product;

    const std::string host = Linux::hostName();
    if (!host.empty())
        return host;
    return "PC";
}

std::string getGPUMake()
{
    // "<PCI vendor>:<PCI device> drv=<kernel driver>", mirroring
    // Darwin's "<model> drv=<version>" shape. Turning the PCI ids into
    // a marketing name needs the pci.ids database, which Base does not
    // ship; the ids are the honest, unambiguous answer. First DRM card
    // (sorted, so card0 first) that exposes ids wins.
    const std::vector<std::string> cards = drmCards();
    std::string driverOnly;
    for (size_t i = 0; i < cards.size(); ++i)
    {
        const std::string deviceDir = "/sys/class/drm/" + cards[i] + "/device";
        std::string vendor = readFirstLineTrimmed((deviceDir + "/vendor").c_str());
        std::string device = readFirstLineTrimmed((deviceDir + "/device").c_str());
        const std::string driver = basenameOf(readLink(deviceDir + "/driver"));
        if (vendor.compare(0, 2, "0x") == 0)
            vendor = vendor.substr(2);
        if (device.compare(0, 2, "0x") == 0)
            device = device.substr(2);
        if (!vendor.empty() && !device.empty())
        {
            std::string result = vendor + ":" + device;
            result += " drv=";
            result += driver.empty() ? "<driver version could not be found>" : driver;
            return result;
        }
        if (driverOnly.empty() && !driver.empty())
            driverOnly = driver;
    }
    if (!driverOnly.empty())
        return "<model could not be found> drv=" + driverOnly;
    // Same unknown markers Darwin uses when IOKit has no answer.
    return "<model could not be found> drv=<driver version could not be found>";
}

std::string getMaxRes()
{
    // Largest mode any DRM connector advertises, "WIDTHxHEIGHT" as on
    // Darwin; "" when unknown, as on Android. This is the maximum
    // supported resolution, not necessarily the current mode -- the
    // current mode belongs to the display layer (Phase 40+), and Base
    // links no X11/Wayland library to ask it.
    uint64_t bestWidth = 0;
    uint64_t bestHeight = 0;
    const std::vector<std::string> names = listDir("/sys/class/drm");
    for (size_t i = 0; i < names.size(); ++i)
    {
        if (names[i].find('-') == std::string::npos)
            continue; // card directories themselves have no modes file.
        std::ifstream modes(("/sys/class/drm/" + names[i] + "/modes").c_str());
        std::string mode;
        int linesRead = 0;
        while (std::getline(modes, mode) && linesRead++ < 512)
        {
            unsigned int width = 0;
            unsigned int height = 0;
            if (std::sscanf(mode.c_str(), "%ux%u", &width, &height) != 2)
                continue;
            const uint64_t area = static_cast<uint64_t>(width) * height;
            if (area > bestWidth * bestHeight || (area == bestWidth * bestHeight && width > bestWidth))
            {
                bestWidth = width;
                bestHeight = height;
            }
        }
    }
    if (bestWidth > 0 && bestHeight > 0)
    {
        std::ostringstream result;
        result << bestWidth << 'x' << bestHeight;
        return result.str();
    }

    // Framebuffer fallback: "WIDTH,HEIGHT".
    const std::string virtualSize = readFirstLineTrimmed("/sys/class/graphics/fb0/virtual_size");
    unsigned int width = 0;
    unsigned int height = 0;
    if (std::sscanf(virtualSize.c_str(), "%u,%u", &width, &height) == 2 && width > 0 && height > 0)
    {
        std::ostringstream result;
        result << width << 'x' << height;
        return result.str();
    }
    return std::string();
}

namespace Linux
{

std::string homeDir()
{
    const char* home = std::getenv("HOME");
    if (isAbsolutePath(home))
        return home;
    // getpwuid (not the _r variant): the result is copied immediately
    // and this matches how the rest of the tree treats passwd data.
    // A relative $HOME is invalid per the XDG spec and is ignored.
    if (struct passwd* entry = getpwuid(getuid()))
    {
        if (isAbsolutePath(entry->pw_dir))
            return entry->pw_dir;
    }
    return std::string();
}

namespace
{

std::string xdgDir(const char* envName, const char* homeSuffix)
{
    const char* override = std::getenv(envName);
    if (isAbsolutePath(override))
        return override;
    const std::string home = homeDir();
    if (home.empty())
        return std::string();
    return home + homeSuffix;
}

} // namespace

std::string configDir()
{
    return xdgDir("XDG_CONFIG_HOME", "/.config");
}

std::string dataDir()
{
    return xdgDir("XDG_DATA_HOME", "/.local/share");
}

std::string cacheDir()
{
    return xdgDir("XDG_CACHE_HOME", "/.cache");
}

std::string stateDir()
{
    return xdgDir("XDG_STATE_HOME", "/.local/state");
}

std::string userName()
{
    if (struct passwd* entry = getpwuid(getuid()))
    {
        if (entry->pw_name && entry->pw_name[0] != '\0')
            return entry->pw_name;
    }
    std::string user = envOrEmpty("USER");
    if (!user.empty())
        return user;
    return envOrEmpty("LOGNAME");
}

std::string hostName()
{
    char buffer[HOST_NAME_MAX + 1];
    if (gethostname(buffer, sizeof(buffer)) != 0)
        return std::string();
    buffer[sizeof(buffer) - 1] = '\0';
    return buffer;
}

std::string executablePath()
{
    std::string path = readLink("/proc/self/exe");
    const std::string deleted = " (deleted)";
    if (path.size() > deleted.size() &&
        path.compare(path.size() - deleted.size(), deleted.size(), deleted) == 0)
        path.erase(path.size() - deleted.size());
    return path;
}

int processId()
{
    return static_cast<int>(getpid());
}

uint64_t processMemoryBytes()
{
    uint64_t kb = 0;
    if (parseUint64(procValue(readFile("/proc/self/status"), "VmRSS"), kb))
        return kb * 1024;
    return 0;
}

} // namespace Linux
} // namespace SystemUtil
} // namespace RBX

#endif // (RBX_LINUX || __linux__) && !__ANDROID__
