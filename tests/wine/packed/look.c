/* what Windows finds in a program: its icon in three sizes and its version info */
#include <windows.h>
#include <stdio.h>
int main(int n, char** v) {
    static char info[8192];
    static const int sizes[] = { 16, 32, 256 };
    HMODULE m = LoadLibraryExA(v[n - 1], NULL, LOAD_LIBRARY_AS_DATAFILE);
    DWORD zero;
    char* name;
    UINT length;
    int i;
    for (i = 0; i < 3; i++) {
        HICON h = m ? (HICON)LoadImageA(m, MAKEINTRESOURCEA(1), IMAGE_ICON, sizes[i], sizes[i], 0) : NULL;
        ICONINFO x;
        BITMAP b;
        printf("%d: %d\n", sizes[i], h && GetIconInfo(h, &x) && GetObjectA(x.hbmColor, sizeof b, &b) ? (int)b.bmWidth : 0);
    }
    if (GetFileVersionInfoA(v[n - 1], 0, sizeof info, info) && VerQueryValueA(info, "\\StringFileInfo\\040904B0\\ProductName", (void**)&name, &length)) printf("%s\n", name);
    return 0;
}
