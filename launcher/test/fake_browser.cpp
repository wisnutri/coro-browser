// Stands in for chrome.exe: writes profile files, then lets a child process
// outlive it, as Chromium does when it restarts itself.
#include <windows.h>
#include <string>
static void Put(const std::wstring& path) {
  for (size_t i = path.find(L'\\', 3); i != std::wstring::npos;
       i = path.find(L'\\', i + 1))
    CreateDirectoryW(path.substr(0, i).c_str(), nullptr);
  HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                         0, nullptr);
  DWORD n;
  WriteFile(f, "x", 1, &n, nullptr);
  CloseHandle(f);
}
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR line, int) {
  std::wstring all = GetCommandLineW();
  size_t at = all.find(L"--user-data-dir=");
  if (at == std::wstring::npos) return 2;
  at += 16;
  std::wstring data = all.substr(at, all.find(L'"', at) - at);
  HANDLE log = CreateFileW((data + L"\\commands.log").c_str(), FILE_APPEND_DATA,
                           FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
  DWORD n;
  all += L"\n";
  WriteFile(log, all.data(), DWORD(all.size() * 2), &n, nullptr);
  CloseHandle(log);
  if (GetEnvironmentVariableW(L"FAKE_CHILD", nullptr, 0)) {
    HANDLE lock = CreateFileW((data + L"\\lockfile").c_str(), GENERIC_WRITE, 0,
                              nullptr, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE,
                              nullptr);
    Sleep(2000);
    Put(data + L"\\late-write");
    CloseHandle(lock);
    return 0;
  }
  const wchar_t* files[] = {
      L"Default\\Network\\Cookies", L"Default\\Sessions\\Tabs_1",
      L"Default\\Local Storage\\leveldb\\1.log",
      L"Default\\IndexedDB\\https_example.com_0.indexeddb.leveldb\\1.log",
      L"Default\\IndexedDB\\chrome-extension_abc_0.indexeddb.leveldb\\1.log",
      L"Default\\Cache\\Cache_Data\\data_0", L"Default\\Bookmarks",
      L"Default\\Login Data", L"Default\\History", L"Default\\Preferences",
      L"Profile 1\\Network\\Cookies", L"Profile 1\\Bookmarks", L"Local State",
      L"ShaderCache\\data_0"};
  for (auto f : files) Put(data + L"\\" + f);
  wchar_t self[MAX_PATH];
  GetModuleFileNameW(nullptr, self, MAX_PATH);
  SetEnvironmentVariableW(L"FAKE_CHILD", L"1");
  std::wstring command = L"\"" + std::wstring(self) + L"\" \"--user-data-dir=" + data + L"\"";
  STARTUPINFOW s = {sizeof(s)};
  PROCESS_INFORMATION p;
  CreateProcessW(self, command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                 nullptr, &s, &p);
  return 0;
}
