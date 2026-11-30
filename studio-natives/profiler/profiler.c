// bin/profiler.exe, the standalone Android Studio Profiler launcher.
//
// Google's x64 launcher (GameToolsWinLauncher, not published) does only this: it starts profiler.bat
// from its own folder with no console window, passes no arguments, and returns without waiting.
// profiler.bat then runs game-tools.bat with --mode APP --app-window PROFILER. This one also quotes
// the path, so an install folder with spaces in it is never split.
#include <windows.h>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR args, int show) {
  (void)instance; (void)previous; (void)args; (void)show;
  WCHAR path[32768];
  DWORD n = GetModuleFileNameW(NULL, path + 1, 32768 - 32);
  if (n == 0 || n >= 32768 - 32) return 1;
  WCHAR* slash = path + 1 + n;
  while (slash > path + 1 && *slash != L'\\') --slash;
  if (*slash != L'\\') return 1;
  path[0] = L'"';
  lstrcpyW(slash, L"\\profiler.bat\"");

  STARTUPINFOW si = { sizeof(si) };
  PROCESS_INFORMATION pi;
  if (!CreateProcessW(NULL, path, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) return 1;
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return 0;
}
