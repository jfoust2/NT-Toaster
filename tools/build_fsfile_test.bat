@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d C:\claude\toaster\NT-Toaster\tools
if not exist build mkdir build
cl /nologo /W3 /O2 /std:c11 /D_CRT_SECURE_NO_WARNINGS /Fobuild\ /Febuild\fsfile_test.exe fsfile_test.c ..\libtoastercard\tc_fsfile.c ..\libtoastercard\tc_framestore.c ..\libtoastercard\tc_composite.c || exit /b 1
echo OK
