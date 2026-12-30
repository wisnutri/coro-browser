// Runs Chromium's two registry wrappers against a scratch key and checks that
// they can read it but never change it.
#include <cstdio>
#include "base/win/registry.h"
#include "chrome/chrome_elf/nt_registry/nt_registry.h"
#include "chrome/chrome_elf/third_party_dlls/beacon.h"
#include "shim.h"

constexpr wchar_t kKey[] = L"Software\\PortableBrowserTest";
constexpr wchar_t kNew[] = L"Software\\PortableBrowserTest\\New";
constexpr wchar_t kNewNt[] = L"Software\\PortableBrowserTest\\NewNt";
int failed = 0;
void Check(const char* what, bool ok) {
  printf("  %s: %s\n", ok ? "ok" : "FAILED", what);
  failed += !ok;
}
bool KeyExists(const wchar_t* path) {
  HKEY key;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, path, 0, KEY_READ, &key)) return false;
  RegCloseKey(key);
  return true;
}
DWORD Value(const wchar_t* name) {
  DWORD value = 0, size = sizeof(value);
  RegGetValueW(HKEY_CURRENT_USER, kKey, name, RRF_RT_REG_DWORD, nullptr, &value, &size);
  return value;
}

int main() {
  HKEY raw;
  DWORD seven = 7;
  RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\PortableBrowserTest\\Child", 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &raw, nullptr);
  RegCloseKey(raw);
  RegOpenKeyExW(HKEY_CURRENT_USER, kKey, 0, KEY_ALL_ACCESS, &raw);
  RegSetValueExW(raw, L"kept", 0, REG_DWORD, reinterpret_cast<BYTE*>(&seven), sizeof(seven));
  RegCloseKey(raw);

  printf("base::win::RegKey\n");
  {
    using base::win::RegKey;
    DWORD value = 0;
    RegKey all(HKEY_CURRENT_USER, kKey, KEY_ALL_ACCESS);
    Check("reads a value from a key opened for writing", all.Valid() && !all.ReadValueDW(L"kept", &value) && value == 7);
    Check("reads through a write-only open", !RegKey(HKEY_CURRENT_USER, kKey, KEY_SET_VALUE | KEY_WOW64_64KEY).ReadValueDW(L"kept", &value));
    all.WriteValue(L"kept", DWORD{8});
    all.WriteValue(L"new", L"text");
    all.DeleteValue(L"kept");
    all.DeleteKey(L"Child", RegKey::RecursiveDelete(true));
    all.DeleteKey(L"Child", RegKey::RecursiveDelete(false));
    Check("value not changed or deleted", Value(L"kept") == 7);
    Check("no value added", !all.HasValue(L"new"));
    Check("subkey not deleted", KeyExists(L"Software\\PortableBrowserTest\\Child"));
    RegKey fresh;
    fresh.Create(HKEY_CURRENT_USER, kNew, KEY_WRITE);
    RegKey(HKEY_CURRENT_USER, kNew, KEY_SET_VALUE);
    RegKey(HKEY_CURRENT_USER, kKey, KEY_READ).CreateKey(L"New", KEY_ALL_ACCESS);
    Check("no key created", !KeyExists(kNew));
    RegKey(HKEY_CURRENT_USER).WriteValue(L"PortableBrowserTest", DWORD{1});
    Check("no value written to the root", RegGetValueW(HKEY_CURRENT_USER, nullptr, L"PortableBrowserTest", RRF_RT_ANY, nullptr, nullptr, nullptr) != ERROR_SUCCESS);
    RegDeleteValueW(HKEY_CURRENT_USER, L"PortableBrowserTest");
  }

  printf("chrome_elf nt_registry\n");
  {
    HANDLE key = nullptr;
    DWORD value = 0;
    Check("reads a value from a key opened for writing", nt::CreateRegKey(nt::HKCU, kKey, KEY_ALL_ACCESS, &key) && nt::QueryRegValueDWORD(key, L"kept", &value) && value == 7);
    nt::SetRegValueDWORD(key, L"kept", 9);
    nt::SetRegValueDWORD(nt::HKCU, nt::NONE, kKey, L"kept", 9);
    nt::CloseRegKey(key);
    Check("value not changed", Value(L"kept") == 7);
    HANDLE made = nullptr;
    if (nt::CreateRegKey(nt::HKCU, kNewNt, KEY_ALL_ACCESS, &made)) nt::CloseRegKey(made);
    Check("no key created", !KeyExists(kNewNt));
    nt::DeleteRegKey(nt::HKCU, nt::NONE, L"Software\\PortableBrowserTest\\Child");
    Check("subkey not deleted", KeyExists(L"Software\\PortableBrowserTest\\Child"));
  }
  Check("DLL injection protection is on without a beacon", third_party_dlls::LeaveSetupBeacon());
  RegDeleteTreeW(HKEY_CURRENT_USER, kKey);
  return failed != 0;
}
