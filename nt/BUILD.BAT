@echo off
rem Native Windows NT (Win32) build script for majormud (WCCMMUD.DLL)
rem No Python required. Override tool paths via environment variables:
rem   set BC5_DIR=C:\BC5
rem   set WG_INC=C:\WGSDEV\INC
rem   set WG_LIB=C:\WGSDEV\LIB

if "%BC5_DIR%"=="" set BC5_DIR=C:\BC5
if "%WG_INC%"=="" set WG_INC=vendor\inc
if "%WG_LIB%"=="" set WG_LIB=vendor\lib

if not exist obj mkdir obj
if not exist out mkdir out

echo Building NT target WCCMMUD.DLL using %BC5_DIR%\BIN\BCC32.EXE ...
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNABIL.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNABTXT.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNACMB.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNACTS.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNADDON.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNBKGND.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNBUFF.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNBULL.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNCMDA.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNCMDB.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNCMDS.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNCOMBT.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNDISP.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNEVIL.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNEXITS.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNFIND.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNFORGT.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNGAME.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNGANG.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNGLOB2.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNGLOBL.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNHELP.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNLOG.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNLOG2.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNMAP.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNMISC1.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNMISC2.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNMISC3.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNMISC4.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNMISC5.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNMONST.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNMULT.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNPARSE.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNPEND.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNPERM.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNPRMPT.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNROOMC.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNRSTK.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNSPDAT.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNSPEC.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNSPELL.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNSUPP.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNTABLE.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNTELL.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNTOP.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNUPDT.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNUSE.C
if errorlevel 1 goto fail
%BC5_DIR%\BIN\BCC32.EXE -c -w- -3 -a8 -WM -D_RTLDLL -DGCWINNT -d -K -k- -N- -Od -I..\src -I%WG_INC% -I%BC5_DIR%\INCLUDE -nobj ..\src\LJNUTIL.C
if errorlevel 1 goto fail

echo Generating TLINK32 response file obj\link32.rsp ...
echo -Tpd -ap -c -m -V3.10 %BC5_DIR%\LIB\c0d32.obj + > obj\link32.rsp
echo obj\LJNABIL.obj + >> obj\link32.rsp
echo obj\LJNABTXT.obj + >> obj\link32.rsp
echo obj\LJNACMB.obj + >> obj\link32.rsp
echo obj\LJNACTS.obj + >> obj\link32.rsp
echo obj\LJNADDON.obj + >> obj\link32.rsp
echo obj\LJNBKGND.obj + >> obj\link32.rsp
echo obj\LJNBUFF.obj + >> obj\link32.rsp
echo obj\LJNBULL.obj + >> obj\link32.rsp
echo obj\LJNCMDA.obj + >> obj\link32.rsp
echo obj\LJNCMDB.obj + >> obj\link32.rsp
echo obj\LJNCMDS.obj + >> obj\link32.rsp
echo obj\LJNCOMBT.obj + >> obj\link32.rsp
echo obj\LJNDISP.obj + >> obj\link32.rsp
echo obj\LJNEVIL.obj + >> obj\link32.rsp
echo obj\LJNEXITS.obj + >> obj\link32.rsp
echo obj\LJNFIND.obj + >> obj\link32.rsp
echo obj\LJNFORGT.obj + >> obj\link32.rsp
echo obj\LJNGAME.obj + >> obj\link32.rsp
echo obj\LJNGANG.obj + >> obj\link32.rsp
echo obj\LJNGLOB2.obj + >> obj\link32.rsp
echo obj\LJNGLOBL.obj + >> obj\link32.rsp
echo obj\LJNHELP.obj + >> obj\link32.rsp
echo obj\LJNLOG.obj + >> obj\link32.rsp
echo obj\LJNLOG2.obj + >> obj\link32.rsp
echo obj\LJNMAP.obj + >> obj\link32.rsp
echo obj\LJNMISC1.obj + >> obj\link32.rsp
echo obj\LJNMISC2.obj + >> obj\link32.rsp
echo obj\LJNMISC3.obj + >> obj\link32.rsp
echo obj\LJNMISC4.obj + >> obj\link32.rsp
echo obj\LJNMISC5.obj + >> obj\link32.rsp
echo obj\LJNMONST.obj + >> obj\link32.rsp
echo obj\LJNMULT.obj + >> obj\link32.rsp
echo obj\LJNPARSE.obj + >> obj\link32.rsp
echo obj\LJNPEND.obj + >> obj\link32.rsp
echo obj\LJNPERM.obj + >> obj\link32.rsp
echo obj\LJNPRMPT.obj + >> obj\link32.rsp
echo obj\LJNROOMC.obj + >> obj\link32.rsp
echo obj\LJNRSTK.obj + >> obj\link32.rsp
echo obj\LJNSPDAT.obj + >> obj\link32.rsp
echo obj\LJNSPEC.obj + >> obj\link32.rsp
echo obj\LJNSPELL.obj + >> obj\link32.rsp
echo obj\LJNSUPP.obj + >> obj\link32.rsp
echo obj\LJNTABLE.obj + >> obj\link32.rsp
echo obj\LJNTELL.obj + >> obj\link32.rsp
echo obj\LJNTOP.obj + >> obj\link32.rsp
echo obj\LJNUPDT.obj + >> obj\link32.rsp
echo obj\LJNUSE.obj + >> obj\link32.rsp
echo obj\LJNUTIL.obj + >> obj\link32.rsp
echo , out\WCCMMUD.DLL, out\WCCMMUD.map, %WG_LIB%\wgserver.lib %WG_LIB%\galgsbl.lib %BC5_DIR%\LIB\import32.lib %BC5_DIR%\LIB\cw32mti.lib, WCCMMUD.DEF >> obj\link32.rsp
%BC5_DIR%\BIN\TLINK32.EXE @obj\link32.rsp
if errorlevel 1 goto fail
echo SUCCESS: Built out\WCCMMUD.DLL
goto end

:fail
echo ERROR: NT build of WCCMMUD.DLL failed.
exit /b 1

:end
