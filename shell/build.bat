@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d C:\claude\toaster\NT-Toaster\shell
if not exist build mkdir build
cl /nologo /W4 /O2 /std:c11 /fp:strict /Fobuild\ /Febuild\nt-toaster.exe nt-toaster.c panel.c nt_ndi.c ..\libtoastercard\tc_composite.c ..\libtoastercard\tc_regs.c ..\libtoastercard\tc_framestore.c ..\libtoastercard\tc_lines.c ..\libtoastercard\tc_dve.c ..\libtoastercard\tc_card.c ..\libtoastercard\tc_fx.c ..\libtoastercard\tc_fsfile.c /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib shell32.lib comdlg32.lib winmm.lib ws2_32.lib || exit /b 1
copy /y grid20.dat build\grid20.dat >nul
if exist grid31.dat copy /y grid31.dat build\grid31.dat >nul
echo NT-TOASTER OK
