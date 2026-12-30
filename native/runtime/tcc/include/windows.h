/* fire: windows.h for TinyCC on Windows. tcc 0.9.27 brings the headers of Windows XP: this file takes them (the next windows.h of the include path) and adds
 * what the runtime, the packages and forge use of the Windows after it and of the headers tcc does not have (winnls.h), as the Windows SDK declares it. The names
 * of the DLLs are in ../lib. With every compiler that has its own this folder is not on the include path (winsock2.h beside it says more). */
#ifndef FIRE_TCC_WINDOWS_H
#define FIRE_TCC_WINDOWS_H
#include_next <windows.h>

/* text (winnls.h) */
#ifndef CP_UTF8
#define CP_ACP 0
#define CP_OEMCP 1
#define CP_UTF8 65001
#define MB_ERR_INVALID_CHARS 0x00000008
#define WC_ERR_INVALID_CHARS 0x00000080
int WINAPI MultiByteToWideChar(UINT page, DWORD flags, LPCSTR text, int bytes, LPWSTR wide, int chars);
int WINAPI WideCharToMultiByte(UINT page, DWORD flags, LPCWSTR wide, int chars, LPSTR text, int bytes, LPCSTR fallback, LPBOOL usedFallback);
#endif

/* locks and waiting (Vista) */
#ifndef SRWLOCK_INIT
typedef struct _RTL_SRWLOCK { PVOID Ptr; } SRWLOCK, *PSRWLOCK;
typedef struct _RTL_CONDITION_VARIABLE { PVOID Ptr; } CONDITION_VARIABLE, *PCONDITION_VARIABLE;
#define SRWLOCK_INIT { 0 }
#define CONDITION_VARIABLE_INIT { 0 }
#define CONDITION_VARIABLE_LOCKMODE_SHARED 0x1
VOID WINAPI InitializeSRWLock(PSRWLOCK lock);
VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK lock);
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK lock);
VOID WINAPI AcquireSRWLockShared(PSRWLOCK lock);
VOID WINAPI ReleaseSRWLockShared(PSRWLOCK lock);
BOOLEAN WINAPI TryAcquireSRWLockExclusive(PSRWLOCK lock);
VOID WINAPI InitializeConditionVariable(PCONDITION_VARIABLE condition);
VOID WINAPI WakeConditionVariable(PCONDITION_VARIABLE condition);
VOID WINAPI WakeAllConditionVariable(PCONDITION_VARIABLE condition);
BOOL WINAPI SleepConditionVariableSRW(PCONDITION_VARIABLE condition, PSRWLOCK lock, DWORD ms, ULONG flags);
BOOL WINAPI SleepConditionVariableCS(PCONDITION_VARIABLE condition, PCRITICAL_SECTION section, DWORD ms);
#endif

/* the process and its stack */
#ifndef PROCESS_QUERY_LIMITED_INFORMATION
#define PROCESS_QUERY_LIMITED_INFORMATION 0x1000
typedef struct _TOKEN_ELEVATION { DWORD TokenIsElevated; } TOKEN_ELEVATION;
#define TokenElevation 20
ULONGLONG WINAPI GetTickCount64(void);
#endif
#undef CaptureStackBackTrace
#define CaptureStackBackTrace RtlCaptureStackBackTrace
USHORT WINAPI RtlCaptureStackBackTrace(ULONG skip, ULONG count, PVOID* frames, PULONG hash);
BOOL WINAPI SetThreadStackGuarantee(PULONG bytes);
PVOID WINAPI AddVectoredExceptionHandler(ULONG first, LONG (WINAPI* handler)(struct _EXCEPTION_POINTERS* e));

BOOL WINAPI SetProcessDPIAware(void);

/* fibers */
#ifndef FIBER_FLAG_FLOAT_SWITCH
#define FIBER_FLAG_FLOAT_SWITCH 0x1
#endif
LPVOID WINAPI CreateFiberEx(SIZE_T commit, SIZE_T reserve, DWORD flags, VOID (WINAPI* start)(LPVOID), LPVOID arg);
LPVOID WINAPI ConvertThreadToFiberEx(LPVOID arg, DWORD flags);
BOOL WINAPI ConvertFiberToThread(void);
BOOL WINAPI IsThreadAFiber(void);

/* what its winnt.h takes for part of the compiler, as it is in MSVC */
#if defined(__x86_64__)
#define __faststorefence fire_tccFence
#define __umulh fire_tccMulHigh
static void fire_tccFence(void) { __asm__ __volatile__("mfence"); }
static ULONGLONG fire_tccMulHigh(ULONGLONG a, ULONGLONG b) {
    ULONGLONG al = (DWORD)a, ah = a >> 32, bl = (DWORD)b, bh = b >> 32, m = ah * bl + ((al * bl) >> 32), n = al * bh + (DWORD)m;
    return ah * bh + (m >> 32) + (n >> 32);
}
#endif
#endif
