@echo off
rem NT-Toaster Wipes for After Effects: build\NT-Toaster Wipes.aex (Windows x64).
rem Needs the After Effects SDK (set AE_SDK, default below), build\scripts.bin (pack_ae.py, then
rem "build\tw_test.exe classify --write" after build_test.bat) and Visual Studio 2022.
setlocal
if "%AE_SDK%"=="" set "AE_SDK=%USERPROFILE%\Downloads\AfterEffectsSDK_27.0.0_win\AfterEffectsSDK\Examples"
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%i"
call "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d %~dp0
if not exist build\scripts.bin ( echo build\scripts.bin is missing: run pack_ae.py and classify first & exit /b 1 )
if not exist build\obj mkdir build\obj
set INC=/I "%AE_SDK%\Headers" /I "%AE_SDK%\Headers\SP" /I "%AE_SDK%\Headers\Win" /I "%AE_SDK%\Resources" /I "%AE_SDK%\Util"

rem the PiPL resource, as the SDK's sample projects make it
cl /nologo %INC% /EP NTToasterWipesPiPL.r > build\obj\pipl.rr || exit /b 1
"%AE_SDK%\Resources\PiPLTool.exe" build\obj\pipl.rr build\obj\pipl.rrc || exit /b 1
cl /nologo /D "MSWindows" /EP build\obj\pipl.rrc > build\obj\pipl.rc || exit /b 1
rc /nologo /fo build\obj\pipl.res build\obj\pipl.rc || exit /b 1
rem the recordings
> build\obj\data.rc echo 101 RCDATA "..\\scripts.bin"
rc /nologo /fo build\obj\data.res build\obj\data.rc || exit /b 1

set LIB_TC=..\libtoastercard\tc_composite.c ..\libtoastercard\tc_regs.c ..\libtoastercard\tc_framestore.c ..\libtoastercard\tc_lines.c ..\libtoastercard\tc_dve.c ..\libtoastercard\tc_card.c ..\libtoastercard\tc_fx.c
cl /nologo /c /O2 /fp:strict /MD /D_CRT_SECURE_NO_WARNINGS /Fobuild\obj\ tw_core.c ..\libtoastercard\lzma\LzmaDec.c %LIB_TC% || exit /b 1
cl /nologo /c /O2 /MD /EHsc /std:c++17 /DMSWindows /DWIN32 /D_WINDOWS /DWIN_ENV /D_CRT_SECURE_NO_WARNINGS %INC% /Fobuild\obj\ NTToasterWipes.cpp || exit /b 1
link /nologo /DLL /OUT:"build\NT-Toaster Wipes.aex" build\obj\NTToasterWipes.obj build\obj\tw_core.obj build\obj\LzmaDec.obj build\obj\tc_*.obj build\obj\pipl.res build\obj\data.res user32.lib kernel32.lib || exit /b 1
echo AEX OK
