@echo off
net file 1>nul 2>nul && goto :run
powershell -NoProfile -Command "Start-Process -Verb RunAs -FilePath '%comspec%' -ArgumentList '/c \"%~fnx0\" %*'"
exit /b

:run
cd /d "%~dp0"


ECHO Removing old program files and prebuilts
del "C:\Program Files\spark\*.*" /Q /F
del "C:\Program Files\spark\Prebuilt\*.*" /S /Q /F
ECHO Copy new spark pub
robocopy out\spark\ "C:\Program Files\spark" /E /COPY:DAT /DCOPY:DAT /R:3 /W:1 /MT:32
ECHO Finished.
pause