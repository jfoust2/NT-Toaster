@echo off
rem libtoastercard as a static library for WinUAE (x64, static CRT like WinUAE's Release)
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d %~dp0
if not exist build\lib mkdir build\lib
cl /nologo /c /W3 /O2 /MT /std:c11 /fp:strict /D_CRT_SECURE_NO_WARNINGS /Fobuild\lib\ tc_composite.c tc_regs.c tc_framestore.c tc_lines.c tc_dve.c tc_card.c tc_fx.c tc_fsfile.c || exit /b 1
lib /nologo /out:build\lib\libtoastercard.lib build\lib\tc_composite.obj build\lib\tc_regs.obj build\lib\tc_framestore.obj build\lib\tc_lines.obj build\lib\tc_dve.obj build\lib\tc_card.obj build\lib\tc_fx.obj build\lib\tc_fsfile.obj || exit /b 1
echo LIB OK
