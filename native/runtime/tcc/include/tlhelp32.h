/* fire: the list of the processes (kernel32.dll) for TinyCC on Windows, whose headers lack tlhelp32.h - what the platform package uses, as the Windows SDK
 * declares it; with every compiler that has its own this folder is not on the include path (winsock2.h beside it says more). */
#ifndef _INC_TOOLHELP32
#define _INC_TOOLHELP32
#include <windows.h>
#define TH32CS_SNAPPROCESS 0x00000002
typedef struct tagPROCESSENTRY32W {
    DWORD dwSize, cntUsage, th32ProcessID; ULONG_PTR th32DefaultHeapID; DWORD th32ModuleID, cntThreads, th32ParentProcessID; LONG pcPriClassBase; DWORD dwFlags; WCHAR szExeFile[MAX_PATH];
} PROCESSENTRY32W, *LPPROCESSENTRY32W;
HANDLE WINAPI CreateToolhelp32Snapshot(DWORD flags, DWORD process);
BOOL WINAPI Process32FirstW(HANDLE snapshot, LPPROCESSENTRY32W entry);
BOOL WINAPI Process32NextW(HANDLE snapshot, LPPROCESSENTRY32W entry);
#endif
