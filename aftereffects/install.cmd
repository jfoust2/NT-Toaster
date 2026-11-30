@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Installs NT-Toaster Wipes for After Effects (and Premiere Pro): copies "NT-Toaster Wipes.aex" from this folder into
rem Adobe's shared plug-in folder. That folder needs administrator rights, so Windows asks first.
rem   install.cmd            install (or update)
rem   install.cmd remove     uninstall
setlocal
set "DEST=%ProgramFiles%\Adobe\Common\Plug-ins\7.0\MediaCore"
if defined NTW_TEST_DEST set "DEST=%NTW_TEST_DEST%" & goto admin_ok
net session >nul 2>&1 && goto admin_ok
echo Asking Windows for permission to install into %DEST% ...
powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -ArgumentList '%*' -Verb RunAs" || (echo Not installed: permission was not given. & pause & exit /b 1)
exit /b 0

:admin_ok
cd /d "%~dp0"
if /i "%~1"=="remove" goto remove
if not exist "NT-Toaster Wipes.aex" (
    echo "NT-Toaster Wipes.aex" is not next to install.cmd. Unzip the whole download first, then run install.cmd from there.
    goto done_fail
)
if not defined NTW_TEST_DEST tasklist /fi "imagename eq AfterFX.exe" 2>nul | find /i "AfterFX.exe" >nul && (echo Please quit After Effects first, then run install.cmd again. & goto done_fail)
if not defined NTW_TEST_DEST tasklist /fi "imagename eq Adobe Premiere Pro.exe" 2>nul | find /i "Premiere" >nul && (echo Please quit Premiere Pro first, then run install.cmd again. & goto done_fail)
if not exist "%DEST%" mkdir "%DEST%" || goto done_fail
copy /y "NT-Toaster Wipes.aex" "%DEST%\" >nul || (echo Could not copy the plug-in into %DEST%. & goto done_fail)
echo.
echo Installed: %DEST%\NT-Toaster Wipes.aex
echo Start After Effects: the effect is under Effect ^> NT-Toaster ^> NT-Toaster Wipes.
goto done

:remove
if not defined NTW_TEST_DEST tasklist /fi "imagename eq AfterFX.exe" 2>nul | find /i "AfterFX.exe" >nul && (echo Please quit After Effects first. & goto done_fail)
if exist "%DEST%\NT-Toaster Wipes.aex" (del "%DEST%\NT-Toaster Wipes.aex" && echo Removed NT-Toaster Wipes.) else (echo NT-Toaster Wipes is not installed.)
goto done

:done_fail
echo.
if not defined NTW_TEST_DEST pause
exit /b 1
:done
echo.
if not defined NTW_TEST_DEST pause
exit /b 0
