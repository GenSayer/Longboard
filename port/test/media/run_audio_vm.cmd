@echo off
rem run_audio_vm.cmd - audio decoder test for the NT VMs (NetSurf
rem legacy-Windows port).  Shipped as audiotest\run.cmd in the binary zips,
rem next to test_audio_dec.exe and the corpus files.  Writes out\log.txt and
rem out\NAME.raw; copy the out folder back and check it on the build host
rem with: py port/tools/run_audio_tests.py --vm OUTDIR
if not exist out mkdir out
if exist out\log.txt del out\log.txt
for %%f in (*.wav *.flac *.mp3 *.mp2 *.ogg *.opus *.oga) do call :one %%f
type out\log.txt
goto :eof
:one
echo %1>> out\log.txt
.\test_audio_dec %1 out\%1.raw >> out\log.txt
goto :eof
