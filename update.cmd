@echo off
net file 1>nul 2>nul && goto :run
powershell -NoProfile -Command "Start-Process -Verb RunAs -FilePath '%comspec%' -ArgumentList '/c \"%~fnx0\" %*'"
exit /b

:run
cd /d "%~dp0"
set "SRC=%~dp0out\spark"
set "DST=C:\Program Files\spark"

if not exist "%SRC%\spark.exe" goto :nobuild

rem The installation becomes a copy of out\spark: what is not in it any more is removed. Kept: the toolchains, the installed packages, the uninstaller.
rem (robocopy: 0 to 7 is success, 8 and more an error)
echo Updating "%DST%"
robocopy "%SRC%" "%DST%" /MIR /XD "%SRC%\packages" "%DST%\Packages" "%DST%\Toolchains" "%DST%\Toolchain" /XF unins* /COPY:DAT /DCOPY:DAT /R:3 /W:1 /MT:32
if errorlevel 8 goto :fail
if not exist "%SRC%\packages" goto :done
robocopy "%SRC%\packages" "%DST%\Packages" /E /COPY:DAT /DCOPY:DAT /R:3 /W:1
if errorlevel 8 goto :fail

:done
echo Finished.
pause
exit /b 0

:nobuild
echo No finished build in "%SRC%" - nothing was changed. Run build.bat first.
pause
exit /b 1

:fail
echo Copying failed - is spark, forge or a program of it still running?
pause
exit /b 1
