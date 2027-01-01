/* fire: the memory of a process for TinyCC on Windows, whose headers lack psapi.h - what the process package uses, as the Windows SDK declares it;
 * with every compiler that has its own this folder is not on the include path (winsock2.h beside it says more). */
#ifndef _PSAPI_H_
#define _PSAPI_H_
#include <windows.h>
typedef struct _PROCESS_MEMORY_COUNTERS {
    DWORD cb, PageFaultCount; SIZE_T PeakWorkingSetSize, WorkingSetSize, QuotaPeakPagedPoolUsage, QuotaPagedPoolUsage, QuotaPeakNonPagedPoolUsage, QuotaNonPagedPoolUsage,
        PagefileUsage, PeakPagefileUsage;
} PROCESS_MEMORY_COUNTERS, *PPROCESS_MEMORY_COUNTERS;
#endif
