@echo off
setlocal
title Lobby Tapes - rendering the opening
color 0F
if not exist "%~dp0work\run.py" goto :notunpacked
set "HERE=%~dp0"
if not "%HERE:~80,1%"=="" goto :toodeep
cd /d "%~dp0work"
if exist blender\blender.exe goto :go
echo.
echo   First time: getting Blender (425 MB). It only lands in this folder, nothing is installed.
echo.
set WANT=7545c1e6e505297e8ba63d2cd6939daeba6c90c91946a8f6b7ef741e334b8005
if exist blender.zip call :check && goto :unpack
curl.exe -L --fail --retry 5 --retry-delay 3 -C - -# -o blender.zip https://download.blender.org/release/Blender5.3/blender-5.3.1-windows-x64.zip
if errorlevel 1 goto :nonet
call :check || goto :nonet
:unpack
echo.
echo   Unpacking Blender, about a minute...
if exist blender-5.3.1-windows-x64 rmdir /s /q blender-5.3.1-windows-x64
tar.exe -xf blender.zip
if errorlevel 1 goto :noroom
ren blender-5.3.1-windows-x64 blender
if errorlevel 1 goto :noroom
del blender.zip
:go
blender\5.3\python\bin\python.exe -X utf8 -I run.py %*
echo.
if not defined NOPAUSE pause
exit /b

:check
certutil -hashfile blender.zip SHA256 | findstr /i %WANT% >nul && exit /b 0
exit /b 1

:nonet
echo.
echo   Blender didn't come in completely. Is the internet on? Open RENDER again: it carries on from there.
if exist blender.zip for %%A in (blender.zip) do if %%~zA GEQ 425321584 del blender.zip
goto :end
:noroom
echo.
echo   Blender couldn't be unpacked. Is the drive full? It needs about 20 GB for everything.
goto :end
:toodeep
echo.
echo   This folder sits too deep for Windows. Move it to the start of a drive, like C:\tape, and open RENDER there.
goto :end
:notunpacked
echo.
echo   Unpack the zip first: right-click it, "Extract All", then open RENDER in the new folder.
:end
echo.
if not defined NOPAUSE pause
exit /b 1
