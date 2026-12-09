#define UNICODE
#include <windows.h>
#include <wchar.h>

/* Keep the portable desktop runtime with the other support files. */
int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR args, int show)
{
    (void)instance; (void)previous; (void)args; (void)show;
    wchar_t path[32768];
    const wchar_t suffix[] = L"runtime\\desktop\\SR2-Companion.exe";
    DWORD length = GetModuleFileNameW(NULL, path, ARRAYSIZE(path));
    if (length && length < ARRAYSIZE(path)) {
        wchar_t *file = wcsrchr(path, L'\\');
        if (file && (size_t)(file + 1 - path) + ARRAYSIZE(suffix) <= ARRAYSIZE(path)) {
            wcscpy(file + 1, suffix);
            STARTUPINFOW startup = {0};
            PROCESS_INFORMATION process = {0};
            startup.cb = sizeof startup;
            if (CreateProcessW(path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process)) {
                CloseHandle(process.hThread);
                CloseHandle(process.hProcess);
                return 0;
            }
        }
    }
    MessageBoxW(NULL, L"Распакуйте архив целиком и запустите компаньон ещё раз.",
                L"Saints Row 2", MB_OK | MB_ICONERROR);
    return 1;
}
