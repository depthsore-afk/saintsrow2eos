/* Linux test doubles only. Never include these headers in a Windows build. */
#include <stdint.h>
#include <stddef.h>
#include <assert.h>
typedef void *HANDLE, *HMODULE, *WINTUN_ADAPTER_HANDLE, *WINTUN_SESSION_HANDLE;
typedef unsigned long DWORD;
typedef int BOOL, LONG;
typedef uint64_t ULONGLONG;
typedef uint8_t BYTE;
typedef void WINTUN_CREATE_ADAPTER_FUNC(void), WINTUN_CLOSE_ADAPTER_FUNC(void),
    WINTUN_GET_ADAPTER_LUID_FUNC(void), WINTUN_START_SESSION_FUNC(void), WINTUN_END_SESSION_FUNC(void);
typedef HANDLE WINTUN_GET_READ_WAIT_EVENT_FUNC(HANDLE);
typedef BYTE *WINTUN_RECEIVE_PACKET_FUNC(HANDLE, DWORD *);
typedef void WINTUN_RELEASE_RECEIVE_PACKET_FUNC(HANDLE, BYTE *), WINTUN_SEND_PACKET_FUNC(HANDLE, BYTE *);
typedef BYTE *WINTUN_ALLOCATE_SEND_PACKET_FUNC(HANDLE, DWORD);
static uint64_t now_ms;
static unsigned up_count, down_count;
#define WINAPI
#define TRUE 1
#define FALSE 0
#define CTRL_C_EVENT 0
#define CTRL_BREAK_EVENT 1
#define InterlockedExchange(a, b) (*(a) = b)
#define PeekNamedPipe(a, b, c, d, e, f) (*(e) = 0, 1)
#define GetTickCount64() now_ms
#define GetCurrentProcessId() 14u
#define INVALID_HANDLE_VALUE ((HANDLE) - 1)
#define ERROR_BUFFER_OVERFLOW 111
#define ERROR_NO_MORE_ITEMS 259
#define ERROR_ALREADY_EXISTS 183
#define GetLastError() 259ul
#define GetStdHandle(x) NULL
#define SetConsoleCtrlHandler(x, y) (void)0
#define GetPrivateProfileStringA(a, b, c, d, e, f) 0
#define WAIT_FAILED -1
#define WaitForSingleObject(h, ms) (now_ms += (ms), 0)
#define Sleep(x) (now_ms += (x))
