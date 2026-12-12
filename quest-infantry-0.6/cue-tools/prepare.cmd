@echo off
setlocal
if "%~1"=="" (echo Usage: prepare.cmd "Path to Battlefield 2" & exit /b 2)
set "CSC=%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
"%CSC%" /nologo /r:System.IO.Compression.dll /r:System.IO.Compression.FileSystem.dll /r:System.Web.Extensions.dll /out:"%~dp0CueTool.exe" "%~dp0CueTool.cs" || exit /b 1
"%~dp0CueTool.exe" "%~f1" "%~dp0recipes.json" "%~dp0..\reload_audio"
