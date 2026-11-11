@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d C:\claude\toaster\NT-Toaster\tools
if not exist build mkdir build
cl /nologo /W4 /O2 /std:c11 /Fobuild\ /Febuild\toaster-ndi.exe toaster-ndi.c ..\shell\nt_ndi.c /link /SUBSYSTEM:CONSOLE || exit /b 1
echo TOASTER-NDI OK
