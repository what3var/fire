/* fire: a part of shell32.dll for TinyCC on Windows, whose headers lack shellapi.h - what the process and ui.host packages use, as the Windows SDK declares it;
 * with every compiler that has its own this folder is not on the include path (winsock2.h beside it says more). */
#ifndef _INC_SHELLAPI
#define _INC_SHELLAPI
#include <windows.h>
#define SEE_MASK_NOCLOSEPROCESS 0x00000040
#define SEE_MASK_NOASYNC 0x00000100
#define SEE_MASK_FLAG_NO_UI 0x00000400
DECLARE_HANDLE(HDROP);
typedef struct _SHELLEXECUTEINFOW {
    DWORD cbSize; ULONG fMask; HWND hwnd; LPCWSTR lpVerb, lpFile, lpParameters, lpDirectory; int nShow; HINSTANCE hInstApp; void* lpIDList; LPCWSTR lpClass; HKEY hkeyClass;
    DWORD dwHotKey; union { HANDLE hIcon; HANDLE hMonitor; }; HANDLE hProcess;
} SHELLEXECUTEINFOW, *LPSHELLEXECUTEINFOW;
BOOL WINAPI ShellExecuteExW(LPSHELLEXECUTEINFOW info);
HINSTANCE WINAPI ShellExecuteW(HWND window, LPCWSTR verb, LPCWSTR file, LPCWSTR parameters, LPCWSTR directory, INT show);
LPWSTR* WINAPI CommandLineToArgvW(LPCWSTR line, int* count);
void WINAPI DragAcceptFiles(HWND window, BOOL accept);
UINT WINAPI DragQueryFileW(HDROP drop, UINT file, LPWSTR name, UINT chars);
UINT WINAPI DragQueryFileA(HDROP drop, UINT file, LPSTR name, UINT chars);
BOOL WINAPI DragQueryPoint(HDROP drop, POINT* point);
void WINAPI DragFinish(HDROP drop);
#endif
