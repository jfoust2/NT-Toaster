@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d C:\claude\toaster\NT-Toaster\libtoastercard
if not exist build mkdir build
cl /nologo /W4 /O2 /std:c11 /Fobuild\ /Febuild\test_composite.exe tc_composite.c tests\test_composite.c || exit /b 1
cl /nologo /W4 /O2 /std:c11 /Fobuild\ /Febuild\test_regs.exe tc_regs.c tests\test_regs.c || exit /b 1
cl /nologo /W4 /O2 /std:c11 /Fobuild\ /Febuild\test_framestore.exe tc_composite.c tc_framestore.c tests\test_framestore.c || exit /b 1
cl /nologo /W4 /O2 /std:c11 /Fobuild\ /Febuild\test_lines.exe tc_lines.c tests\test_lines.c || exit /b 1
cl /nologo /W4 /O2 /std:c11 /fp:strict /Fobuild\ /Febuild\test_dve.exe tc_composite.c tc_lines.c tc_dve.c tests\test_dve.c || exit /b 1
cl /nologo /W4 /O2 /std:c11 /fp:strict /Fobuild\ /Febuild\test_card.exe tc_composite.c tc_regs.c tc_framestore.c tc_lines.c tc_dve.c tc_card.c tests\test_card.c || exit /b 1
cl /nologo /W4 /O2 /std:c11 /fp:strict /Fobuild\ /Febuild\test_fx.exe tc_composite.c tc_regs.c tc_framestore.c tc_lines.c tc_dve.c tc_card.c tc_fx.c tests\test_fx.c || exit /b 1
build\test_composite.exe || exit /b 1
build\test_regs.exe || exit /b 1
build\test_framestore.exe || exit /b 1
build\test_lines.exe || exit /b 1
build\test_dve.exe || exit /b 1
build\test_card.exe || exit /b 1
build\test_fx.exe || exit /b 1
echo ALL TESTS OK
