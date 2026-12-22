// The network game's COM objects made and the system asked (part 10d-iv / 10d-vii; a file of its own: the net
// harness supplies its fakes).
#include "net/dplay8.h"

#include "common/win_shim.h"
#if !LS3D_POSIX
#include <objbase.h>
#endif

HRESULT NetCreateInstance(const GUID &clsid, DWORD context, const GUID &iid, void **object)
{
#if !LS3D_POSIX
    return CoCreateInstance(clsid, nullptr, context, iid, object);
#else
    (void)clsid, (void)context, (void)iid;
    *object = nullptr;
    return REGDB_E_CLASSNOTREG;   // (no DirectPlay off Windows)
#endif
}

// (GetVersionExA: deprecated, kept: the original's test.)
#ifdef _MSC_VER
#pragma warning(disable : 4996)
#endif
bool NetFirewallAvailable()                             // (inline in ConfigureFirewall / FirewallBlocks)
{
#if LS3D_POSIX
    return false;   // (Windows XP's firewall only)
#else
    OSVERSIONINFOEXA buffer = {};                       // (Fix of the port: it was the smaller struct, and the system wrote past it.)
    OSVERSIONINFOA &version = reinterpret_cast<OSVERSIONINFOA &>(buffer);
    version.dwOSVersionInfoSize = sizeof(OSVERSIONINFOEXA);        // (0x9C first)
    if (!GetVersionExA(&version)) {
        version.dwOSVersionInfoSize = sizeof(OSVERSIONINFOA);
        if (!GetVersionExA(&version))
            return false;
    }
    // Fix (1.12-improved, S8): Windows XP and Server 2003 only (5.1, 5.2), whose firewall this API configures. The
    // original's test (major 5 or minor 1) was also true on Windows 2000 and Windows 7, where it changed the
    // system's connection sharing settings without the effect it meant.
    return version.dwPlatformId == VER_PLATFORM_WIN32_NT && version.dwMajorVersion == 5 && version.dwMinorVersion >= 1;
#endif
}
