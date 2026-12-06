@echo off
rem run_video_vm.cmd - video decoder test for the NT VMs (NetSurf
rem legacy-Windows port).  Shipped as videotest\run.cmd in the binary zips,
rem next to test_video_dec.exe, lbmpeg2.dll and the clips.  Writes
rem out\log.txt and out\NAME.bgra; copy the out folder back and check it on
rem the build host with: py port/tools/run_video_tests.py --vm OUTDIR
if not exist out mkdir out
if exist out\log.txt del out\log.txt
for %%f in (*.mpg *.ogv *.webm *.mkv *.mp4) do call :one %%f
type out\log.txt
goto :eof
:one
echo %1>> out\log.txt
.\test_video_dec %1 out\%1.bgra >> out\log.txt
goto :eof
