@echo off
rem The forge Command Prompt: forge and the other programs of this folder are found first, in this window only.
rem     forge-prompt.cmd [folder]        (the folder to work in; else "spark" in the folder of the user, which is made when it is missing)
rem setup.firesln packs it for Windows and puts the version in; Product.fire makes the entries in the start menu and in Windows Terminal.
set "FORGE_DIR=%~dp0"
if not "%FORGE_DIR:~3,1%"=="" set "FORGE_DIR=%FORGE_DIR:~0,-1%"
if /i "%FORGE_PROMPT%"=="%FORGE_DIR%" goto work
rem (without the quotes some entries have: they are not needed there, and with them an & or a parenthesis would end this line)
set "PATH=%FORGE_DIR%;%PATH:"=%"
set "FORGE_PROMPT=%FORGE_DIR%"
:work
set "FORGE_DIR="
set "FORGE_WORK=%USERPROFILE%\spark"
if not "%~1"=="" set "FORGE_WORK=%~1"
if not exist "%FORGE_WORK%\" mkdir "%FORGE_WORK%"
cd /d "%FORGE_WORK%"
if errorlevel 1 cd /d "%USERPROFILE%"
set "FORGE_WORK="
title forge Command Prompt
echo fire and spark {version}
echo forge is ready: "forge --help" lists its commands.
echo.
