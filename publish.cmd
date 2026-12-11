@echo off
if "%~1"=="clean" (
echo Cleaning local package cache..
rmdir /s /q "%LOCALAPPDATA%\fire\cache\native"
)
dotnet publish src/fire.Editor/fire.Editor.csproj -p:PublishProfile=FolderProfile