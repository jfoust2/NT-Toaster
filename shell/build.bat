@echo off
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%i"
call "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d %~dp0
if not exist build mkdir build
rc /nologo /fo build\nt-toaster.res nt-toaster.rc || exit /b 1
cl /nologo /W4 /O2 /std:c11 /fp:strict /DTC_LZMA /Fobuild\ /Febuild\nt-toaster.exe nt-toaster.c panel.c nt_ndi.c remote.c ..\libtoastercard\tc_composite.c ..\libtoastercard\tc_regs.c ..\libtoastercard\tc_framestore.c ..\libtoastercard\tc_lines.c ..\libtoastercard\tc_dve.c ..\libtoastercard\tc_card.c ..\libtoastercard\tc_fx.c ..\libtoastercard\tc_fsfile.c ..\libtoastercard\lzma\LzmaDec.c build\nt-toaster.res /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib shell32.lib comdlg32.lib winmm.lib ws2_32.lib || exit /b 1
copy /y grid20.dat build\grid20.dat >nul
if exist grid31.dat copy /y grid31.dat build\grid31.dat >nul
if exist skin20.dat copy /y skin20.dat build\skin20.dat >nul
if exist skin31.dat copy /y skin31.dat build\skin31.dat >nul
echo NT-TOASTER OK
