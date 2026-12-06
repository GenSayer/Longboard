@echo off
rem build.cmd [CPU] [debug] [static] [aac] [qjsopt or qjsnoopt] [target ...]
rem
rem Builds Longboard (NetSurf for classic Windows) with whatever Visual C++ is set
rem up in this command prompt (PATH, INCLUDE, LIB for the target CPU):
rem Visual C++ 4.x for x86, MIPS, Alpha and PowerPC NT, through to the
rem current compilers for x64, ARM and ARM64.
rem
rem   CPU     i386 MIPS ALPHA PPC AXP64 IA64 AMD64 ARM ARM64, or PINT:
rem           ARM for Windows NT 4.0 (PINT) with the PINT 4.0 SDK set up
rem           (comp\pint40sdk\setenv.cmd); output port\out\Rel_PINT_...
rem           (x86 and x64 are accepted too).  With none, the makefiles
rem           take it from PROCESSOR_ARCHITECTURE.  The build stops if the
rem           compiler in PATH generates code for a different CPU.
rem   debug   unoptimised build with debug information
rem   static  link the AVIF, JPEG XL, WebP and MPEG-2 decoders into
rem           netsurf.exe instead of building lbavif.dll, lbjxl.dll,
rem           lbwebp.dll and lbmpeg2.dll;
rem           output in a separate ..._static directory
rem   aac     AAC through the operating system's decoder (Media Foundation
rem           or DirectShow), found at run time; output in ..._aac.
rem           Not for official binaries.
rem   qjsopt  leave the QuickJS functions that are guarded against the
rem           MSVC 4.x PowerPC optimizer bugs optimised, to test whether
rem           a CPU needs the guards.  Do not use it on PPC for real.
rem   qjsnoopt  force those guards on, with any compiler.  With neither
rem           word they are on for MSVC older than 6 on non-x86.  Changing
rem           this recompiles quickjs.c.
rem   target  all (default: the ready components and netsurf.exe),
rem           everything, netsurf, tests, check, clean, or a component
rem           name such as libwapcaplet - see port\build\msvc\netsurf.mak
rem
rem Examples:
rem   build.cmd                     default CPU: libraries and netsurf.exe
rem   build.cmd ALPHA debug         Alpha, debug
rem   build.cmd MIPS qjsopt         MIPS, QuickJS guards off, for testing
rem   build.cmd i386 check          build and run the tests
rem   build.cmd AMD64 libcss        one component
rem
rem Output: port\out\Rel_CPU_clNNNN or port\out\Dbg_CPU_clNNNN, NNNN being
rem the compiler version (_MSC_VER).  (No angle brackets or bars in these
rem comments: ntrun's command interpreter, used to cross compile for MIPS,
rem Alpha and PowerPC, takes them as redirection even after rem.)
rem
rem Run from the directory this file is in.  Written for the oldest NT
rem command interpreters: no "call :label", no pushd, no "if /i", no
rem "exit /b".  On a Windows 9x build host, where .cmd files do not run,
rem use nmake directly as described in port\build\msvc\netsurf.mak.

if not exist port\build\msvc\netsurf.mak goto wrongdir

set NSCPU=
set NSDBG=
set NSQJS=
set NSTGT=
set NSPINT=
set NSSTATIC=
set NSAAC=

:opts
if "%1"=="" goto optsdone
set NSARG=%1
if "%NSARG%"=="i386" set NSCPU=i386
if "%NSARG%"=="I386" set NSCPU=i386
if "%NSARG%"=="x86" set NSCPU=i386
if "%NSARG%"=="X86" set NSCPU=i386
if "%NSARG%"=="MIPS" set NSCPU=MIPS
if "%NSARG%"=="mips" set NSCPU=MIPS
if "%NSARG%"=="Mips" set NSCPU=MIPS
if "%NSARG%"=="ALPHA" set NSCPU=ALPHA
if "%NSARG%"=="alpha" set NSCPU=ALPHA
if "%NSARG%"=="Alpha" set NSCPU=ALPHA
if "%NSARG%"=="PPC" set NSCPU=PPC
if "%NSARG%"=="ppc" set NSCPU=PPC
if "%NSARG%"=="Ppc" set NSCPU=PPC
if "%NSARG%"=="AXP64" set NSCPU=AXP64
if "%NSARG%"=="axp64" set NSCPU=AXP64
if "%NSARG%"=="Axp64" set NSCPU=AXP64
if "%NSARG%"=="IA64" set NSCPU=IA64
if "%NSARG%"=="ia64" set NSCPU=IA64
if "%NSARG%"=="Ia64" set NSCPU=IA64
if "%NSARG%"=="AMD64" set NSCPU=AMD64
if "%NSARG%"=="amd64" set NSCPU=AMD64
if "%NSARG%"=="Amd64" set NSCPU=AMD64
if "%NSARG%"=="x64" set NSCPU=AMD64
if "%NSARG%"=="X64" set NSCPU=AMD64
if "%NSARG%"=="ARM" set NSCPU=ARM
if "%NSARG%"=="arm" set NSCPU=ARM
if "%NSARG%"=="Arm" set NSCPU=ARM
if "%NSARG%"=="ARM64" set NSCPU=ARM64
if "%NSARG%"=="arm64" set NSCPU=ARM64
if "%NSARG%"=="Arm64" set NSCPU=ARM64
if "%NSARG%"=="PINT" set NSPINT=PINT=1
if "%NSARG%"=="pint" set NSPINT=PINT=1
if "%NSARG%"=="PINT" set NSCPU=ARM
if "%NSARG%"=="pint" set NSCPU=ARM
if "%NSARG%"=="PINT" goto next
if "%NSARG%"=="pint" goto next
if "%NSARG%"=="debug" goto isdebug
if "%NSARG%"=="DEBUG" goto isdebug
if "%NSARG%"=="Debug" goto isdebug
if "%NSARG%"=="static" goto isstatic
if "%NSARG%"=="STATIC" goto isstatic
if "%NSARG%"=="Static" goto isstatic
if "%NSARG%"=="aac" goto isaac
if "%NSARG%"=="AAC" goto isaac
if "%NSARG%"=="qjsopt" goto isqjsopt
if "%NSARG%"=="QJSOPT" goto isqjsopt
if "%NSARG%"=="qjsnoopt" goto isqjsnoopt
if "%NSARG%"=="QJSNOOPT" goto isqjsnoopt
if "%NSCPU%"=="%NSARG%" goto next
if "%NSARG%"=="x86" goto next
if "%NSARG%"=="X86" goto next
if "%NSARG%"=="I386" goto next
if "%NSARG%"=="x64" goto next
if "%NSARG%"=="X64" goto next
if "%NSARG%"=="mips" goto next
if "%NSARG%"=="Mips" goto next
if "%NSARG%"=="alpha" goto next
if "%NSARG%"=="Alpha" goto next
if "%NSARG%"=="ppc" goto next
if "%NSARG%"=="Ppc" goto next
if "%NSARG%"=="axp64" goto next
if "%NSARG%"=="Axp64" goto next
if "%NSARG%"=="ia64" goto next
if "%NSARG%"=="Ia64" goto next
if "%NSARG%"=="amd64" goto next
if "%NSARG%"=="Amd64" goto next
if "%NSARG%"=="arm" goto next
if "%NSARG%"=="Arm" goto next
if "%NSARG%"=="arm64" goto next
if "%NSARG%"=="Arm64" goto next
rem Anything else is an NMAKE target.
set NSTGT=%NSTGT% %NSARG%
goto next
:isdebug
set NSDBG=DEBUG=1
goto next
:isstatic
set NSSTATIC=STATIC=1
goto next
:isaac
set NSAAC=AAC=1
goto next
:isqjsopt
set NSQJS=QJSOPT=1
goto next
:isqjsnoopt
set NSQJS=QJSOPT=0
:next
shift
goto opts
:optsdone

set NSMAKE=
if not "%NSCPU%"=="" set NSMAKE=CPU=%NSCPU%
if not "%NSDBG%"=="" set NSMAKE=%NSMAKE% %NSDBG%
if not "%NSQJS%"=="" set NSMAKE=%NSMAKE% %NSQJS%
if not "%NSPINT%"=="" set NSMAKE=%NSMAKE% %NSPINT%
if not "%NSSTATIC%"=="" set NSMAKE=%NSMAKE% %NSSTATIC%
if not "%NSAAC%"=="" set NSMAKE=%NSMAKE% %NSAAC%

if "%NSCPU%"=="" echo === Building for the default CPU: %NSDBG% %NSSTATIC% %NSAAC% %NSQJS% %NSTGT%
if not "%NSCPU%"=="" echo === Building for %NSCPU%: %NSDBG% %NSSTATIC% %NSAAC% %NSQJS% %NSTGT%

cd port\build\msvc
nmake /nologo /f netsurf.mak %NSMAKE% %NSTGT%
if errorlevel 1 goto fail
cd ..\..\..
echo === Build succeeded.
goto end

:fail
cd ..\..\..
echo === Build FAILED.
goto end

:wrongdir
echo Run build.cmd from the directory it is in.

:end
set NSARG=
set NSCPU=
set NSDBG=
set NSQJS=
set NSTGT=
set NSPINT=
set NSMAKE=
