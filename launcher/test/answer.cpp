// Waits for the launcher's message box, prints its text and presses a button.
// usage: answer.exe yes|no|ok|kill SECONDS
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
int wmain(int argc, wchar_t** argv) {
  int id = !wcscmp(argv[1], L"yes") ? IDYES : !wcscmp(argv[1], L"no") ? IDNO : IDOK;
  for (int i = 0; i < _wtoi(argv[2]) * 10; ++i, Sleep(100)) {
    HWND box = FindWindowW(L"#32770", L"Portable Browser");
    if (!box) continue;
    wchar_t text[1024] = L"";
    for (HWND c = GetWindow(box, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
      wchar_t t[1024];
      GetWindowTextW(c, t, 1024);
      if (wcslen(t) > wcslen(text)) wcscpy(text, t);
    }
    for (wchar_t* c = text; *c; ++c) if (*c == L'\n') *c = L' ';
    printf("BOX after %d ms: %ls\n", i * 100, text);
    if (!wcscmp(argv[1], L"kill")) {
      DWORD pid;
      GetWindowThreadProcessId(box, &pid);
      TerminateProcess(OpenProcess(PROCESS_TERMINATE, FALSE, pid), 9);
      return 0;
    }
    for (; IsWindow(box); Sleep(200)) PostMessageW(box, WM_COMMAND, id, 0);
    return 0;
  }
  printf("NO BOX\n");
  return 1;
}
