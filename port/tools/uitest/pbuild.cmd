@echo off
rem pbuild.cmd <vc6env|vc4env> <outname> "<OPT_CFLAGS>" : build netsurf in port\out\<outname>
call "C:\Users\anonymous\AppData\Local\Temp\claude\17924a73bbf44418\13edb1d2-5cc8-4acf-9186-e9a82d5ee9a1\scratchpad\%1.cmd"
cd /d C:\Users\anonymous\Documents\netsurf-win9x\port\build\msvc
nmake /nologo /f netsurf.mak CPU=i386 OUTDIR=..\..\out\%2 "OPT_CFLAGS=%~3" netsurf qjs_test
