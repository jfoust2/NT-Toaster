@echo off
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%i"
call "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d %~dp0
if not exist build mkdir build
cl /nologo /W3 /O2 /std:c11 /fp:strict /D_CRT_SECURE_NO_WARNINGS /Fobuild\ /Febuild\ref.exe ref.c ..\..\shell\panel.c ..\engine\lzma\LzmaDec.c ..\..\libtoastercard\tc_composite.c ..\..\libtoastercard\tc_regs.c ..\..\libtoastercard\tc_framestore.c ..\..\libtoastercard\tc_lines.c ..\..\libtoastercard\tc_dve.c ..\..\libtoastercard\tc_card.c ..\..\libtoastercard\tc_fx.c ..\..\libtoastercard\tc_fsfile.c || exit /b 1
echo REF OK
