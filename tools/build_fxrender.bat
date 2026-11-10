@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d C:\claude\toaster\NT-Toaster\tools
if not exist build mkdir build
cl /nologo /W4 /O2 /std:c11 /fp:strict /Fobuild\ /Febuild\fxrender.exe fxrender.c ..\libtoastercard\tc_composite.c ..\libtoastercard\tc_regs.c ..\libtoastercard\tc_framestore.c ..\libtoastercard\tc_lines.c ..\libtoastercard\tc_dve.c ..\libtoastercard\tc_card.c ..\libtoastercard\tc_fx.c || exit /b 1
echo FXRENDER OK
