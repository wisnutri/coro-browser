// Portable launcher for the browser.
//
// - Keeps all browser data in the "data" folder next to this program.
// - Limits the browser to the sites in allowed-sites.txt.
// - Refuses to run outside the user's own folder.
// - Asks whether to delete the session and cookies after the browser closes.
// - Never reads or writes the Windows registry.

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <string>
#include <vector>

namespace {

constexpr wchar_t kTitle[] = L"Portable Browser";
constexpr DWORD kDeleteAttempts = 25;
constexpr DWORD kDeleteRetryMs = 200;

// Data that keeps you signed in or shows what a site stored. Paths are relative
// to a profile folder. Passwords, bookmarks, history and settings are kept.
constexpr const wchar_t* kSessionPaths[] = {
    L"Network\\Cookies",
    L"Network\\Cookies-journal",
    L"Network\\Device Bound Sessions",
    L"Network\\Device Bound Sessions-journal",
    L"Network\\Trust Tokens",
    L"Network\\Trust Tokens-journal",
    L"Network\\Reporting and NEL",
    L"Network\\Reporting and NEL-journal",
    L"Cookies",
    L"Cookies-journal",
    L"Extension Cookies",
    L"Extension Cookies-journal",
    L"Safe Browsing Network",
    L"Sessions",
    L"Session Storage",
    L"Local Storage",
    L"File System",
    L"WebStorage",
    L"SharedStorage",
    L"SharedStorage-wal",
    L"Service Worker\\CacheStorage",
    L"blob_storage",
};

// Copies of page content. These are not encrypted, so they never stay behind.
constexpr const wchar_t* kProfileCachePaths[] = {
    L"Cache",           L"Code Cache",       L"GPUCache",
    L"DawnCache",       L"DawnGraphiteCache", L"DawnWebGPUCache",
    L"Shared Dictionary", L"Media Cache",
};
constexpr const wchar_t* kDataCachePaths[] = {
    L"ShaderCache", L"GrShaderCache", L"GraphiteDawnCache", L"temp",
};

struct Handle {
  HANDLE h = nullptr;
  Handle() = default;
  explicit Handle(HANDLE handle) : h(handle) {}
  Handle(const Handle&) = delete;
  Handle& operator=(const Handle&) = delete;
  ~Handle() {
    if (h && h != INVALID_HANDLE_VALUE)
      CloseHandle(h);
  }
  bool valid() const { return h && h != INVALID_HANDLE_VALUE; }
};

int Message(const std::wstring& text, UINT flags) {
  return MessageBoxW(nullptr, text.c_str(), kTitle,
                     flags | MB_SETFOREGROUND | MB_TOPMOST);
}

DWORD Attributes(const std::wstring& path) {
  return GetFileAttributesW(path.c_str());
}

bool Exists(const std::wstring& path) {
  return Attributes(path) != INVALID_FILE_ATTRIBUTES;
}

std::wstring ExeDirectory() {
  std::wstring buffer(32768, L'\0');
  DWORD length = GetModuleFileNameW(nullptr, buffer.data(),
                                    static_cast<DWORD>(buffer.size()));
  if (length == 0 || length >= buffer.size())
    return {};
  buffer.resize(length);
  return buffer.substr(0, buffer.find_last_of(L'\\'));
}

std::wstring Environment(const wchar_t* name) {
  DWORD size = GetEnvironmentVariableW(name, nullptr, 0);
  if (!size)
    return {};
  std::wstring value(size, L'\0');
  value.resize(GetEnvironmentVariableW(name, value.data(), size));
  return value;
}

// Resolves links and short names, so that a junction can't lead elsewhere.
std::wstring FinalPath(const std::wstring& path) {
  Handle dir(CreateFileW(path.c_str(), 0,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS,
                         nullptr));
  if (!dir.valid())
    return {};
  std::wstring buffer(32768, L'\0');
  DWORD length = GetFinalPathNameByHandleW(
      dir.h, buffer.data(), static_cast<DWORD>(buffer.size()), 0);
  if (length == 0 || length >= buffer.size())
    return {};
  buffer.resize(length);
  return buffer;
}

bool IsInside(const std::wstring& path, const std::wstring& parent) {
  if (path.empty() || parent.empty() || path.size() <= parent.size())
    return false;
  return CompareStringOrdinal(path.c_str(), static_cast<int>(parent.size()),
                              parent.c_str(), static_cast<int>(parent.size()),
                              TRUE) == CSTR_EQUAL &&
         path[parent.size()] == L'\\';
}

// Deletes a file or folder. Links are removed without following them.
bool DeleteTree(const std::wstring& path) {
  DWORD attributes = Attributes(path);
  if (attributes == INVALID_FILE_ATTRIBUTES) {
    DWORD error = GetLastError();
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
  }
  if (attributes & FILE_ATTRIBUTE_READONLY)
    SetFileAttributesW(path.c_str(), attributes & ~FILE_ATTRIBUTE_READONLY);
  if (!(attributes & FILE_ATTRIBUTE_DIRECTORY))
    return DeleteFileW(path.c_str()) != 0;

  bool ok = true;
  if (!(attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
    WIN32_FIND_DATAW found;
    HANDLE search = FindFirstFileW((path + L"\\*").c_str(), &found);
    if (search != INVALID_HANDLE_VALUE) {
      do {
        std::wstring name = found.cFileName;
        if (name != L"." && name != L"..")
          ok &= DeleteTree(path + L"\\" + name);
      } while (FindNextFileW(search, &found));
      FindClose(search);
    }
  }
  return RemoveDirectoryW(path.c_str()) && ok;
}

// Files can stay locked for a moment after the browser closes, so try again.
bool DeleteAll(const std::vector<std::wstring>& paths) {
  for (DWORD attempt = 0; attempt < kDeleteAttempts; ++attempt) {
    if (attempt)
      Sleep(kDeleteRetryMs);
    bool ok = true;
    for (const std::wstring& path : paths)
      ok &= DeleteTree(path);
    if (ok)
      return true;
  }
  return false;
}

std::vector<std::wstring> Subfolders(const std::wstring& path) {
  std::vector<std::wstring> result;
  WIN32_FIND_DATAW found;
  HANDLE search = FindFirstFileW((path + L"\\*").c_str(), &found);
  if (search == INVALID_HANDLE_VALUE)
    return result;
  do {
    std::wstring name = found.cFileName;
    if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
        !(found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
        name != L"." && name != L"..")
      result.push_back(name);
  } while (FindNextFileW(search, &found));
  FindClose(search);
  return result;
}

std::vector<std::wstring> ProfileFolders(const std::wstring& data) {
  std::vector<std::wstring> result;
  for (const std::wstring& name : Subfolders(data)) {
    const std::wstring folder = data + L"\\" + name;
    if (name == L"Default" || name.rfind(L"Profile ", 0) == 0 ||
        name == L"Guest Profile" || name == L"System Profile")
      result.push_back(folder);
  }
  return result;
}

std::vector<std::wstring> CacheTargets(const std::wstring& data) {
  std::vector<std::wstring> targets;
  for (const wchar_t* path : kDataCachePaths)
    targets.push_back(data + L"\\" + path);
  for (const std::wstring& profile : ProfileFolders(data))
    for (const wchar_t* path : kProfileCachePaths)
      targets.push_back(profile + L"\\" + path);
  return targets;
}

std::vector<std::wstring> SessionTargets(const std::wstring& data) {
  std::vector<std::wstring> targets;
  for (const std::wstring& profile : ProfileFolders(data)) {
    for (const wchar_t* path : kSessionPaths)
      targets.push_back(profile + L"\\" + path);
    // Extensions keep their own settings here, so leave those folders alone.
    const std::wstring databases = profile + L"\\IndexedDB";
    for (const std::wstring& name : Subfolders(databases))
      if (name.rfind(L"chrome-extension_", 0) != 0)
        targets.push_back(databases + L"\\" + name);
  }
  return targets;
}

// The browser holds this file open for as long as it uses the data folder.
bool BrowserIsUsing(const std::wstring& data) {
  const std::wstring path = data + L"\\lockfile";
  Handle lock(CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                          OPEN_EXISTING, 0, nullptr));
  const DWORD error = GetLastError();
  return !lock.valid() && error != ERROR_FILE_NOT_FOUND &&
         error != ERROR_PATH_NOT_FOUND;
}

// Reads the sites that the browser may reach. The browser blocks every other
// site. Returns an error for the user, or an empty string when the list is good.
std::wstring ReadAllowedSites(const std::wstring& path, std::wstring* sites) {
  constexpr DWORD kMaxSize = 16 * 1024;
  const std::wstring edit = L"\n\nFix the file and start the browser again.";
  Handle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                          OPEN_EXISTING, 0, nullptr));
  std::string text(kMaxSize + 1, '\0');
  DWORD size = 0;
  if (!file.valid() ||
      !ReadFile(file.h, text.data(), kMaxSize + 1, &size, nullptr))
    return L"allowed-sites.txt is missing or can't be read." + edit;
  if (size > kMaxSize)
    return L"allowed-sites.txt is too long." + edit;
  text.resize(size);
  if (text.rfind("\xEF\xBB\xBF", 0) == 0)
    text.erase(0, 3);

  int line_number = 0;
  for (size_t start = 0; start < text.size();) {
    ++line_number;
    const size_t end = std::min(text.find('\n', start), text.size());
    std::string line = text.substr(start, end - start);
    start = end + 1;
    line.resize(std::min(line.find('#'), line.size()));
    const size_t first = line.find_first_not_of(" \t\r");
    if (first == std::string::npos)
      continue;
    line = line.substr(first, line.find_last_not_of(" \t\r") - first + 1);

    std::wstring entry;
    bool good = true;
    for (char c : line) {
      if (c >= 'A' && c <= 'Z')
        c += 'a' - 'A';
      good &= (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
              c == '.' || (c == '+' && entry.empty());
      entry.push_back(static_cast<wchar_t>(c));
    }
    const size_t name = entry[0] == L'+' ? 1 : 0;
    const size_t dot = entry.find(L'.');
    good &= dot != std::wstring::npos && dot != name && entry.back() != L'.' &&
            entry.find(L"..") == std::wstring::npos;
    if (!good)
      return L"Line " + std::to_wstring(line_number) +
             L" of allowed-sites.txt is not a site name. Write only the name, "
             L"for example google.com." + edit;
    *sites += (sites->empty() ? L"" : L",") + entry;
  }
  return sites->empty() ? L"allowed-sites.txt has no sites in it." + edit : L"";
}

std::wstring Quote(const std::wstring& argument) {
  std::wstring result = L"\"";
  size_t slashes = 0;
  for (wchar_t c : argument) {
    if (c == L'\\') {
      ++slashes;
      continue;
    }
    result.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
    slashes = 0;
    result.push_back(c);
  }
  result.append(slashes * 2, L'\\');
  result.push_back(L'"');
  return result;
}

// Passes on web addresses and files only. Switches are dropped because some of
// them turn off encryption or move the data folder.
std::wstring BrowserCommand(const std::wstring& browser,
                            const std::wstring& data,
                            const std::wstring& sites) {
  std::wstring command = Quote(browser) + L" " +
                         Quote(L"--user-data-dir=" + data) +
                         L" --allowed-sites=" + sites +
                         L" --no-first-run --no-default-browser-check";
  int count = 0;
  wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
  std::wstring targets;
  for (int i = 1; arguments && i < count; ++i)
    if (arguments[i][0] && arguments[i][0] != L'-' && arguments[i][0] != L'/')
      targets += L" " + Quote(arguments[i]);
  LocalFree(arguments);
  return targets.empty() ? command : command + L" --" + targets;
}

// Runs the browser and, if asked, waits until all of its processes have ended.
bool RunBrowser(const std::wstring& browser,
                const std::wstring& data,
                const std::wstring& sites,
                bool wait) {
  Handle job(wait ? CreateJobObjectW(nullptr, nullptr) : nullptr);
  Handle port(wait ? CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 1)
                   : nullptr);
  bool use_job = job.valid() && port.valid();
  if (use_job) {
    JOBOBJECT_ASSOCIATE_COMPLETION_PORT link = {job.h, port.h};
    use_job = SetInformationJobObject(
        job.h, JobObjectAssociateCompletionPortInformation, &link,
        sizeof(link));
  }

  STARTUPINFOW startup = {};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process = {};
  std::wstring command = BrowserCommand(browser, data, sites);
  if (!CreateProcessW(browser.c_str(), command.data(), nullptr, nullptr, FALSE,
                      CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT, nullptr,
                      browser.substr(0, browser.find_last_of(L'\\')).c_str(),
                      &startup, &process))
    return false;
  Handle main_process(process.hProcess);
  Handle main_thread(process.hThread);
  if (use_job)
    use_job = AssignProcessToJobObject(job.h, process.hProcess);
  ResumeThread(process.hThread);
  if (!wait)
    return true;

  if (use_job) {
    DWORD message;
    ULONG_PTR key;
    OVERLAPPED* detail;
    while (GetQueuedCompletionStatus(port.h, &message, &key, &detail,
                                     INFINITE)) {
      if (message == JOB_OBJECT_MSG_ACTIVE_PROCESS_ZERO)
        break;
    }
  } else {
    WaitForSingleObject(process.hProcess, INFINITE);
  }
  while (BrowserIsUsing(data))
    Sleep(500);
  return true;
}

bool WriteMarker(const std::wstring& path) {
  Handle file(CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                          CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
  return file.valid();
}

// The marker exists from when the browser starts until the question is
// answered. If it is still there at the next start, the question is asked then.
void AskAndClean(const std::wstring& data,
                 const std::wstring& marker,
                 bool from_last_time) {
  DeleteAll(CacheTargets(data));
  std::wstring question =
      from_last_time
          ? L"The browser was closed last time before you could answer.\n\n"
          : L"";
  question +=
      L"Delete your session and cookies?\n\n"
      L"Yes: you will be signed out of every site.\n"
      L"No: you stay signed in on this computer.\n\n"
      L"Bookmarks, history, saved passwords and settings are kept.";
  if (Message(question, MB_YESNO | MB_ICONQUESTION) == IDYES) {
    while (!DeleteAll(SessionTargets(data))) {
      if (Message(L"Some session files are still in use and were not deleted.",
                  MB_RETRYCANCEL | MB_ICONWARNING) != IDRETRY)
        return;  // The marker stays, so the question comes back next time.
    }
  }
  DeleteFileW(marker.c_str());
}

std::wstring MutexName(const std::wstring& root) {
  unsigned long long hash = 14695981039346656037ull;
  std::wstring lower = root;
  CharLowerBuffW(lower.data(), static_cast<DWORD>(lower.size()));
  for (wchar_t c : lower)
    hash = (hash ^ c) * 1099511628211ull;
  return L"Local\\PortableBrowser-" + std::to_wstring(hash);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);

  const std::wstring root = ExeDirectory();
  const std::wstring browser = root + L"\\app\\chrome.exe";
  const std::wstring data = root + L"\\data";
  const std::wstring marker = data + L"\\ask-to-delete-session";

  if (root.empty() || !Exists(browser)) {
    Message(L"The browser files are missing. Extract the whole folder and try "
            L"again.",
            MB_OK | MB_ICONERROR);
    return 1;
  }
  const std::wstring home = FinalPath(Environment(L"USERPROFILE"));
  if (!IsInside(FinalPath(root), home)) {
    Message(L"Move this folder into your user folder, for example Documents or "
            L"Desktop, and start it from there.\n\nThis browser only writes "
            L"inside your user folder.",
            MB_OK | MB_ICONERROR);
    return 1;
  }
  std::wstring sites;
  const std::wstring list_error =
      ReadAllowedSites(root + L"\\allowed-sites.txt", &sites);
  if (!list_error.empty()) {
    Message(list_error, MB_OK | MB_ICONERROR);
    return 1;
  }
  CreateDirectoryW(data.c_str(), nullptr);
  if (!IsInside(FinalPath(data), home)) {
    Message(L"The data folder can't be created, or it points outside your user "
            L"folder.",
            MB_OK | MB_ICONERROR);
    return 1;
  }

  // Only one launcher looks after a folder. Others hand over their link.
  Handle mutex(CreateMutexW(nullptr, FALSE, MutexName(root).c_str()));
  while (WaitForSingleObject(mutex.h, 0) == WAIT_TIMEOUT) {
    if (BrowserIsUsing(data))
      return RunBrowser(browser, data, sites, /*wait=*/false) ? 0 : 1;
    // The first launcher is starting, asking or cleaning up.
    const DWORD result = WaitForSingleObject(mutex.h, 500);
    if (result == WAIT_OBJECT_0 || result == WAIT_ABANDONED)
      break;
  }

  if (BrowserIsUsing(data)) {
    // The browser is running without its launcher, for example after a crash.
    if (!RunBrowser(browser, data, sites, /*wait=*/true))
      return 1;
    AskAndClean(data, marker, /*from_last_time=*/false);
    return 0;
  }
  if (Exists(marker))
    AskAndClean(data, marker, /*from_last_time=*/true);

  const std::wstring temp = data + L"\\temp";
  CreateDirectoryW(temp.c_str(), nullptr);
  SetEnvironmentVariableW(L"TEMP", temp.c_str());
  SetEnvironmentVariableW(L"TMP", temp.c_str());

  if (!WriteMarker(marker)) {
    Message(L"The data folder can't be written to.", MB_OK | MB_ICONERROR);
    return 1;
  }
  if (!RunBrowser(browser, data, sites, /*wait=*/true)) {
    DeleteFileW(marker.c_str());
    Message(L"The browser could not be started.", MB_OK | MB_ICONERROR);
    return 1;
  }
  AskAndClean(data, marker, /*from_last_time=*/false);
  return 0;
}
