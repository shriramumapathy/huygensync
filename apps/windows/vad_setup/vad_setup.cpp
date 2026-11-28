// UNTESTED: written on Linux, never compiled locally.
// huysync-vad-setup: installs or removes HuygenSync's virtual audio driver (W5). Run as administrator.
//   huysync-vad-setup install <path to huysync_vad.inf>   creates ROOT\HuygenSync and installs the driver
//   huysync-vad-setup remove                              removes the device and the driver package
// A root-enumerated device has no hardware to announce it, so this creates its device node, as Microsoft's
// devcon does (devcon itself is not redistributable).
// clang-format off
#include <windows.h>
#include <setupapi.h>
#include <newdev.h>
#include <devguid.h>
// clang-format on

#include <cstdio>
#include <cwchar>
#include <string>

namespace {

constexpr wchar_t kHardwareId[] = L"ROOT\\HuygenSync\0";  // a multi-string: ends in two nulls

int fail(const char* what) {
  std::fprintf(stderr, "huysync-vad-setup: %s failed (error %lu)\n", what, GetLastError());
  return 1;
}

int install(const wchar_t* inf) {
  wchar_t full[MAX_PATH];
  if (GetFullPathNameW(inf, MAX_PATH, full, nullptr) == 0) return fail("finding the INF");
  HDEVINFO set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_MEDIA, nullptr);
  if (set == INVALID_HANDLE_VALUE) return fail("SetupDiCreateDeviceInfoList");
  SP_DEVINFO_DATA dev{};
  dev.cbSize = sizeof(dev);
  int rc = 0;
  if (!SetupDiCreateDeviceInfoW(set, L"MEDIA", &GUID_DEVCLASS_MEDIA, L"HuygenSync", nullptr, DICD_GENERATE_ID,
                                &dev)) {
    rc = fail("SetupDiCreateDeviceInfo");
  } else if (!SetupDiSetDeviceRegistryPropertyW(set, &dev, SPDRP_HARDWAREID,
                                                reinterpret_cast<const BYTE*>(kHardwareId),
                                                sizeof(kHardwareId))) {
    rc = fail("setting the hardware id");
  } else if (!SetupDiCallClassInstaller(DIF_REGISTERDEVICE, set, &dev)) {
    rc = fail("registering the device");
  } else {
    BOOL reboot = FALSE;
    if (!UpdateDriverForPlugAndPlayDevicesW(nullptr, L"ROOT\\HuygenSync", full, INSTALLFLAG_FORCE, &reboot)) {
      rc = fail("installing the driver");
      SetupDiCallClassInstaller(DIF_REMOVE, set, &dev);  // no half-installed device left behind
    } else {
      std::printf("HuygenSync's audio output is installed%s\n", reboot ? "; restart Windows to finish" : "");
    }
  }
  SetupDiDestroyDeviceInfoList(set);
  return rc;
}

int remove() {
  HDEVINFO set = SetupDiGetClassDevsW(&GUID_DEVCLASS_MEDIA, nullptr, nullptr, 0);
  if (set == INVALID_HANDLE_VALUE) return fail("listing sound devices");
  SP_DEVINFO_DATA dev{};
  dev.cbSize = sizeof(dev);
  int removed = 0;
  for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &dev); ++i) {
    wchar_t ids[256] = {};
    if (!SetupDiGetDeviceRegistryPropertyW(set, &dev, SPDRP_HARDWAREID, nullptr, reinterpret_cast<BYTE*>(ids),
                                           sizeof(ids) - sizeof(wchar_t), nullptr))
      continue;
    if (_wcsicmp(ids, L"ROOT\\HuygenSync") != 0) continue;
    BOOL reboot = FALSE;
    if (DiUninstallDevice(nullptr, set, &dev, 0, &reboot)) ++removed;
  }
  SetupDiDestroyDeviceInfoList(set);
  std::printf("removed %d HuygenSync audio device(s)\n", removed);
  return 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  if (argc == 3 && std::wcscmp(argv[1], L"install") == 0) return install(argv[2]);
  if (argc == 2 && std::wcscmp(argv[1], L"remove") == 0) return remove();
  std::fprintf(stderr, "usage: huysync-vad-setup install <huysync_vad.inf> | remove\n");
  return 2;
}
