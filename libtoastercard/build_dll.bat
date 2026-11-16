@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d C:\claude\toaster\NT-Toaster\libtoastercard
if not exist build mkdir build
cl /nologo /W4 /O2 /std:c11 /fp:strict /LD /Fobuild\ /Febuild\toastercard.dll /DTC_EXPORTS tc_composite.c tc_regs.c tc_framestore.c tc_lines.c tc_dve.c tc_card.c tc_fx.c tc_fsfile.c || exit /b 1
echo DLL OK
