// Linux implementation of RBX::MachineIdUploader::fillMachineId
// (util/MachineIdUploader.h). The other platforms resolve it in
// util/MachineIdUploader_Windows.cpp (GetAdaptersInfo),
// util/Darwin/MachineIdUploader_OSX.cpp (getifaddrs, AF_LINK,
// IFT_ETHER, "en*" names) and util/Android/MachineIdUploader.cpp
// (returns false; the JNI device-id code was never finished).
// Desktop Linux had no implementation at all: the App/CMakeLists.txt
// platform block listed Android, Win32 and Apple MachineIdUploader
// sources and only FileSystem.cpp / StringConv.cpp for RBX_LINUX,
// while the common util/MachineIdUploader.cpp is compiled on every
// platform and calls fillMachineId from both uploadMachineId and
// getMachineId -- so Linux would fail to link, and the only way to
// "fix" that with a stub would have been the Android shape,
// return false, which uploadMachineId treats as RESULT_MachineAccepted:
// a silent bypass of the banned-machine check that
// RobloxStudio/AuthenticationHelper.cpp runs at Studio startup.
// PHASES.md Phase 38: documented no-ops, never silent bypasses --
// so this gathers the real addresses instead.
//
// Linux enumeration is getifaddrs with AF_PACKET entries:
// sockaddr_ll carries the hardware address directly, sll_hatype
// says what kind of interface it is, and ifa_flags says whether it
// is loopback. Kept: ARPHRD_ETHER interfaces with a 6-byte address,
// not loopback, not all-zero (an unconfigured/virtual interface
// reporting 00:00:00:00:00:00 is not an identity), de-duplicated
// (bonded/aliased interfaces can report the same address twice, and
// the server-side list should name each machine address once).
// Interface names are not filtered: Darwin's "en*" test is a macOS
// naming convention, and Linux names (eth0, enp3s0, wlp2s0, ...)
// carry no such contract -- the hardware type is the filter.
//
// Return value follows Darwin: true when enumeration succeeded,
// even if no qualifying interface exists (a machine with no
// ethernet then uploads nothing and uploadMachineId's existing
// empty-list branch decides, exactly as on macOS); false only when
// getifaddrs itself fails. Nothing is fabricated either way.

#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)

#include "util/MachineIdUploader.h"

#include <cstring>

#include <ifaddrs.h>
#include <net/if.h>
#include <net/if_arp.h>
#include <netpacket/packet.h>
#include <sys/socket.h>
#include <sys/types.h>

using namespace RBX;

// This is only needed to satisfy the compiler (odr-used below),
// same as in the Darwin implementation:
const int MachineIdUploader::MacAddress::kBytesInMacAddress;

bool MachineIdUploader::fillMachineId(MachineId* out)
{
    ifaddrs* addresses = NULL;
    if (getifaddrs(&addresses) != 0)
        return false;

    for (ifaddrs* current = addresses; current != NULL;
         current = current->ifa_next)
    {
        if (current->ifa_addr == NULL ||
            current->ifa_addr->sa_family != AF_PACKET ||
            (current->ifa_flags & IFF_LOOPBACK) != 0)
            continue;

        const sockaddr_ll* link =
            reinterpret_cast<const sockaddr_ll*>(current->ifa_addr);
        if (link->sll_hatype != ARPHRD_ETHER ||
            link->sll_halen != MacAddress::kBytesInMacAddress)
            continue;

        MacAddress candidate;
        std::memcpy(candidate.address, link->sll_addr,
                    MacAddress::kBytesInMacAddress);

        bool allZero = true;
        for (int i = 0; i < MacAddress::kBytesInMacAddress; ++i)
            allZero = allZero && candidate.address[i] == 0;
        if (allZero)
            continue;

        bool duplicate = false;
        for (size_t i = 0; i < out->macAddresses.size(); ++i)
        {
            if (std::memcmp(out->macAddresses[i].address,
                            candidate.address,
                            MacAddress::kBytesInMacAddress) == 0)
                duplicate = true;
        }
        if (!duplicate)
            out->macAddresses.push_back(candidate);
    }

    freeifaddrs(addresses);
    return true;
}

#endif // (RBX_LINUX || __linux__) && !__ANDROID__
