/* start.exe <file> <input>: runs the command line in the file (UTF-8) as Windows Terminal does, with the input typed in; PATH gets a part that is hard to handle (no %: Wine drops it from every %PATH%).
   Without arguments it is the forge of the test and says where it runs and its PATH. */
#include <windows.h>
#include <stdio.h>

int wmain(int argc, wchar_t** argv) {
    static char text[4096];
    static wchar_t line[4096], path[16384];
    STARTUPINFOW si = { sizeof si };
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    PROCESS_INFORMATION pi;
    DWORD code = 99;
    if (argc == 1) {
        GetCurrentDirectoryW(4096, line);
        WideCharToMultiByte(CP_UTF8, 0, line, -1, text, sizeof text, NULL, NULL);
        printf("folder=%s\n", text);
        GetEnvironmentVariableW(L"PATH", path, 16000);
        WideCharToMultiByte(CP_UTF8, 0, path, -1, text, sizeof text, NULL, NULL);
        printf("PATH=%s\n", text);
        return 0;
    }
    FILE* f = argc > 2 ? _wfopen(argv[1], L"rb") : NULL;
    if (!f) return 98;
    fread(text, 1, sizeof text - 1, f);
    fclose(f);
    MultiByteToWideChar(CP_UTF8, 0, text, -1, line, 4096);
    GetEnvironmentVariableW(L"PATH", path, 16000);
    wcscat(path, L";\"C:\\quoted (x86) & more\";C:\\a^b!c");
    SetEnvironmentVariableW(L"PATH", path);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = CreateFileW(argv[2], GENERIC_READ, FILE_SHARE_READ, &sa, OPEN_EXISTING, 0, NULL);
    si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    if (!CreateProcessW(NULL, line, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) { printf("not started: %lu\n", GetLastError()); return 97; }
    WaitForSingleObject(pi.hProcess, 60000);
    GetExitCodeProcess(pi.hProcess, &code);
    return (int)code;
}
