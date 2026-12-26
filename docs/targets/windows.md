# Windows

The VM (spark, `forge`) and native programs (`-t windows`, the default on Windows).

## Setup

spark needs nothing but itself (it is built self-contained). A native build - and the natives of packages in the VM - need a C compiler:

- **spark installs one for you:** at the first native build without a compiler it offers to download **w64devkit** (GCC for Windows) into
  `Toolchains\w64devkit\` next to the program - portable, nothing is installed system-wide. *Tools > Toolchain Settings* shows what is used.
- Otherwise the compiler is looked for in `Toolchains\` (and the `Toolchain\` of older versions), well-known places and the `PATH`: GCC (MinGW), clang, or `cl` (msvc, from a Developer
  Command Prompt).

## First program

```fire
print("Hello from Windows")
```

```bash
forge run hello.fire
forge build hello.fire --engine native -o hello.exe
hello.exe
```

`#noconsole` (or the project setting) makes a program without a console window - for a program with windows only. Such a program that ends with
an unhandled exception or a crash shows a message box with the error and offers to save the crash report (`crash-<date>_<time>.txt`, see
[Crashes](../language/14-exceptions.md#crashes); `FIRE_CRASH_DIALOG=0` turns it off).

## Specifics

- **Windows:** Win32 windows, presented through DirectComposition (transparent backdrops: Mica, Acrylic on Windows 11). Dark mode, accent colour,
  font (Segoe UI) and DPI come from the system.
- **Sound:** winmm (`waveOut`, `waveIn`), nothing to install.
- **TLS:** SChannel - the certificate store of Windows, nothing to install.
- **USB:** WinUSB - the device needs the WinUSB driver (Zadig, or a WinUSB descriptor in the device).
- **Program information:** `#name`, `#description`, `#author`, `#version`, `#fileversion`, `#icon "app.ico"` go into the executable
  ([directives](../language/17-preprocessor.md)).
- **msvc** builds with `linkage: static` at most; `shared` and plugins need MinGW (GCC or clang).
- **TinyCC** (tcc 0.9.27 for Windows) brings only a part of the Windows headers: no `winsock2.h`/`ws2tcpip.h` and no `ws2_32.def`. forge adds
  `native/runtime/tcc/include` (Winsock as the sockets of the runtime, the debug agent and the `net` package use it) and `native/runtime/tcc/lib`
  (`ws2_32.def`) to a tcc that lacks them, so a program with sockets builds with it too. TLS (SChannel) needs MinGW or msvc.
- Cross-building from Linux works with MinGW (`x86_64-w64-mingw32-gcc` as the toolchain's compiler); the test suite runs such programs under Wine.
