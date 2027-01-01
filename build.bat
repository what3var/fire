@echo off
rem spark in fire and everything next to it, without .NET (docs/BUILDING.md "Building with build.bat"): the folder setup-fire.iss packs.
rem On Linux and macOS the Makefile does the same.
rem
rem   build.bat                     everything into out\spark\
rem   build.bat --quick             spark built with --quick (-O0: quicker, for trying it out)
rem   build.bat --out <folder>      another output folder (its work files go to <folder>.build)
rem   build.bat --setup             the installer as well: tools\setup\pub\spark-<version>-windows-x64-setup.exe (only from out\spark\)
rem   build.bat clean               removes out\spark and out\spark.build (with --out: that folder)
rem
rem Needs w64devkit (https://github.com/skeeto/w64devkit) in "C:\Program Files\spark\Toolchains\w64devkit" - where spark's Toolchains page puts it
rem for an installed spark -, or in the folder named by the variable W64DEVKIT. Its bin goes first on the PATH, so that forge-c is compiled with its gcc
rem and forge finds the same gcc (and windres) for the VM, Prebuilt\ and spark (spark: --toolchain gcc).
rem
rem The steps (the same as the Makefile):
rem   1 forge-c   native\forge\forge.c compiled with gcc                    -> <out>.build\forge-c.exe
rem   2 dist      forge-c package-dist <out>: forge, fire and its variants, native\, Source\, Templates\, Samples\, Prebuilt\, libforge/libfirevm
rem   3 ember     <out>\forge build tools\ember\ember.fireproj             -> <out>\ember.exe
rem   4 spark     <out>\forge build tools\spark\app\spark.fireproj --engine native --toolchain gcc [--quick]   -> <out>\spark.exe
rem   5 files     tools\spark\ext, tools\spark\api (without bin, obj, out, testing), docs\ (without ROADMAP*.md), tools\assistant\assistant.fire
rem               -> <out>\ext, api, docs, Assistant
rem   6 setup     (--setup) <out>\forge publish tools\setup\setup.firesln  -> tools\setup\pub\
rem Every run builds everything again (the output folder is made fresh). FIRE_BUILD_JOBS (the parallel compiles of forge) is passed through.

setlocal EnableExtensions DisableDelayedExpansion

set "REPO=%~dp0"
set "REPO=%REPO:~0,-1%"
set "OUT=%REPO%\out\spark"
set "QUICK="
set "CLEAN="
set "SETUP="
if not defined W64DEVKIT set "W64DEVKIT=C:\Program Files\spark\Toolchains\w64devkit"
if "%W64DEVKIT:~-1%"=="\" set "W64DEVKIT=%W64DEVKIT:~0,-1%"

:args
if "%~1"=="" goto :argsdone
if /i "%~1"=="--quick" goto :argquick
if /i "%~1"=="-q" goto :argquick
if /i "%~1"=="quick" goto :argquick
if /i "%~1"=="--setup" goto :argsetup
if /i "%~1"=="--out" goto :argout
if /i "%~1"=="-o" goto :argout
if /i "%~1"=="clean" goto :argclean
if /i "%~1"=="--clean" goto :argclean
if /i "%~1"=="--help" goto :usage
if /i "%~1"=="-h" goto :usage
if "%~1"=="/?" goto :usage
echo build.bat: unknown argument %1
goto :usage

:argquick
set "QUICK=--quick"
shift
goto :args

:argsetup
set "SETUP=1"
shift
goto :args

:argout
if "%~2"=="" goto :usage
set "OUT=%~f2"
shift
shift
goto :args

:argclean
set "CLEAN=1"
shift
goto :args

:usage
echo usage: build.bat [--quick] [--setup] [--out ^<folder^>] [clean]
echo   needs w64devkit in "C:\Program Files\spark\Toolchains\w64devkit" or in the folder of the variable W64DEVKIT
exit /b 2

:argsdone
if "%OUT:~-1%"=="\" set "OUT=%OUT:~0,-1%"
set "BUILD=%OUT%.build"

if not defined CLEAN goto :build
echo clean: "%OUT%" "%BUILD%"
if exist "%OUT%" rmdir /s /q "%OUT%"
if exist "%BUILD%" rmdir /s /q "%BUILD%"
exit /b 0

:build
if defined SETUP if /i not "%OUT%"=="%REPO%\out\spark" goto :setupout
rem ---- the compiler: w64devkit's gcc, first on the PATH
if not exist "%W64DEVKIT%\bin\gcc.exe" goto :nogcc
set "PATH=%W64DEVKIT%\bin;%PATH%"
rem (variables of another build must not steer this one; FIRE_PACKAGES: the store of the standard packages the build installs, not the user's)
set "FIRE_TABLES="
set "FIRE_NATIVE_ROOT="
set "FIRE_VM_EXE="
set "FIRE_PACKAGES=%BUILD%\Packages"

echo spark -^> "%OUT%"
echo gcc: "%W64DEVKIT%\bin\gcc.exe"

rem a fresh output folder: nothing of an older build stays
if exist "%OUT%" rmdir /s /q "%OUT%"
if exist "%OUT%" goto :busy
set "STEP=0 folders"
if not exist "%BUILD%" mkdir "%BUILD%"
if not exist "%BUILD%" goto :fail
mkdir "%OUT%"
if not exist "%OUT%" goto :fail

set "STEP=1 forge-c"
echo [%STEP%] gcc native\forge\forge.c
if exist "%BUILD%\forge-c.exe" del /q "%BUILD%\forge-c.exe"
gcc -O2 -fwrapv "%REPO%\native\forge\forge.c" -o "%BUILD%\forge-c.exe" -static
if errorlevel 1 goto :fail
if not exist "%BUILD%\forge-c.exe" goto :fail

set "STEP=2 dist"
echo [%STEP%] forge-c package-dist "%OUT%"
rem (forge-c reads the tables and native\ of this repository; the forge it copies into the folder builds the VM and Prebuilt\ with its own)
set "FIRE_TABLES=%REPO%\native\tables"
set "FIRE_NATIVE_ROOT=%REPO%\native"
"%BUILD%\forge-c.exe" package-dist "%OUT%"
if errorlevel 1 goto :fail
set "FIRE_TABLES="
set "FIRE_NATIVE_ROOT="
if not exist "%OUT%\forge.exe" goto :fail

set "STEP=3 ember"
echo [%STEP%] forge build tools\ember\ember.fireproj
"%OUT%\forge.exe" build "%REPO%\tools\ember\ember.fireproj" -o "%OUT%\ember.exe"
if errorlevel 1 goto :fail

set "STEP=4 spark"
echo [%STEP%] forge build tools\spark\app\spark.fireproj --engine native --toolchain gcc %QUICK% - the long step (minutes to most of an hour)
"%OUT%\forge.exe" build "%REPO%\tools\spark\app\spark.fireproj" --engine native --toolchain gcc %QUICK% -o "%OUT%\spark.exe"
if errorlevel 1 goto :fail
if not exist "%OUT%\spark.exe" goto :fail

set "STEP=5 files"
echo [%STEP%] ext\ api\ docs\ Assistant\
rem (robocopy: 0 to 7 is success, 8 and more an error)
robocopy "%REPO%\tools\spark\ext" "%OUT%\ext" /E /XD bin obj out testing /NFL /NDL /NJH /NJS /NP >nul
if errorlevel 8 goto :fail
robocopy "%REPO%\tools\spark\api" "%OUT%\api" /E /XD bin obj out testing /NFL /NDL /NJH /NJS /NP >nul
if errorlevel 8 goto :fail
robocopy "%REPO%\docs" "%OUT%\docs" /E /XF ROADMAP*.md /NFL /NDL /NJH /NJS /NP >nul
if errorlevel 8 goto :fail
mkdir "%OUT%\Assistant"
if errorlevel 1 goto :fail
copy /y "%REPO%\tools\assistant\assistant.fire" "%OUT%\Assistant\" >nul
if errorlevel 1 goto :fail

echo done: "%OUT%\spark.exe"
if not defined SETUP exit /b 0

set "STEP=6 setup"
echo [%STEP%] forge publish tools\setup\setup.firesln
rem (its scripts lie in this repository like this file: --trust allows exactly them, without a question)
set "HASH="
for /f %%H in ('call "%OUT%\forge.exe" trust --show "%REPO%\tools\setup\setup.firesln"') do if not defined HASH set "HASH=%%H"
if not defined HASH goto :fail
"%OUT%\forge.exe" publish "%REPO%\tools\setup\setup.firesln" --trust %HASH%
if errorlevel 1 goto :fail
echo done: "%REPO%\tools\setup\pub"
exit /b 0

:setupout
echo build.bat: --setup packs out\spark, build it without --out.
exit /b 2

:nogcc
echo.
echo build.bat: no gcc in "%W64DEVKIT%\bin".
echo   Unpack w64devkit - https://github.com/skeeto/w64devkit - to "C:\Program Files\spark\Toolchains\w64devkit",
echo   or set W64DEVKIT to the folder it is in, e.g.  set "W64DEVKIT=C:\w64devkit"
exit /b 1

:busy
echo.
echo build.bat: "%OUT%" could not be removed - is spark, forge or a program of it still running?
exit /b 1

:fail
echo.
echo build.bat: step %STEP% failed.
exit /b 1
