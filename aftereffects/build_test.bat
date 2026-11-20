@echo off
rem The plug-in's core as a native test program: build\tw_test.exe (run it from this folder).
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%i"
call "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d %~dp0
if not exist build mkdir build
set LIB_TC=..\libtoastercard\tc_composite.c ..\libtoastercard\tc_regs.c ..\libtoastercard\tc_framestore.c ..\libtoastercard\tc_lines.c ..\libtoastercard\tc_dve.c ..\libtoastercard\tc_card.c ..\libtoastercard\tc_fx.c
cl /nologo /W3 /O2 /fp:strict /D_CRT_SECURE_NO_WARNINGS /Fobuild\ /Febuild\tw_test.exe tw_test.c tw_core.c ..\web\engine\lzma\LzmaDec.c %LIB_TC% || exit /b 1
echo TW_TEST OK
