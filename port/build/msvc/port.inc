# port.inc - the port's own library (ns_c89.lib) and its target-side test.
# Included by netsurf.mak; see config.mak for the macros it relies on.
# Response files are named inline files; see genmak.py for why.

NS_C89_OBJDIR=$(OUTDIR)\obj\ns_c89
!IF [if not exist $(NS_C89_OBJDIR)\nul mkdir $(NS_C89_OBJDIR)]
!ENDIF

$(NS_C89_OBJDIR)\ns_c89.obj: $(PORT)\src\ns_c89.c $(PORT)\include\ns_c89.h
	$(CC) @<<$(NS_C89_OBJDIR)\ns_c89.rsp
$(CFLAGS) /c /Fo$(NS_C89_OBJDIR)\ns_c89.obj $(PORT)\src\ns_c89.c
<<

$(NS_C89_OBJDIR)\ns_posix.obj: $(PORT)\src\ns_posix.c $(PORT)\include\posix\dirent.h
	$(CC) @<<$(NS_C89_OBJDIR)\ns_posix.rsp
$(CFLAGS) /c /Fo$(NS_C89_OBJDIR)\ns_posix.obj $(PORT)\src\ns_posix.c
<<

$(OUTDIR)\lib\ns_c89.lib: $(NS_C89_OBJDIR)\ns_c89.obj $(NS_C89_OBJDIR)\ns_posix.obj
	$(LIBEXE) @<<$(NS_C89_OBJDIR)\lib.rsp
/nologo /out:$(OUTDIR)\lib\ns_c89.lib
$(NS_C89_OBJDIR)\ns_c89.obj
$(NS_C89_OBJDIR)\ns_posix.obj
<<

$(NS_C89_OBJDIR)\test_ns_c89_target.obj: $(PORT)\test\test_ns_c89_target.c \
		$(PORT)\include\ns_c89.h
	$(CC) @<<$(NS_C89_OBJDIR)\test_ns_c89_target.rsp
$(CFLAGS) /c /Fo$(NS_C89_OBJDIR)\test_ns_c89_target.obj $(PORT)\test\test_ns_c89_target.c
<<

$(OUTDIR)\test_ns_c89.exe: $(NS_C89_OBJDIR)\test_ns_c89_target.obj \
		$(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NS_C89_OBJDIR)\test_ns_c89.lnk
$(LFLAGS_CONSOLE) /out:$(OUTDIR)\test_ns_c89.exe
$(NS_C89_OBJDIR)\test_ns_c89_target.obj
$(OUTDIR)\lib\ns_c89.lib
<<

ns_c89: $(OUTDIR)\lib\ns_c89.lib

tests: $(OUTDIR)\test_ns_c89.exe

# Runs the test, so only for the CPU the build host itself is.
check: $(OUTDIR)\test_ns_c89.exe
	$(OUTDIR)\test_ns_c89.exe

clean_ns_c89:
	if exist $(NS_C89_OBJDIR)\*.obj del $(NS_C89_OBJDIR)\*.obj
	if exist $(OUTDIR)\lib\ns_c89.lib del $(OUTDIR)\lib\ns_c89.lib
	if exist $(OUTDIR)\test_ns_c89.exe del $(OUTDIR)\test_ns_c89.exe
	if exist $(OUTDIR)\qjs_run.exe del $(OUTDIR)\qjs_run.exe
	if exist $(OUTDIR)\t262_run.exe del $(OUTDIR)\t262_run.exe
	if exist $(OUTDIR)\svg2mvg.exe del $(OUTDIR)\svg2mvg.exe
	if exist $(OUTDIR)\wasm3_repl.exe del $(OUTDIR)\wasm3_repl.exe

# qjs_run: a minimal host for quickjs-ng's own test scripts (see
# port/test/qjs_run.c and port/tools/run_qjs_tests.sh).
$(NS_C89_OBJDIR)\qjs_run.obj: $(PORT)\test\qjs_run.c $(ROOT)\thirdparty\quickjs\quickjs.h
	$(CC) @<<$(NS_C89_OBJDIR)\qjs_run.rsp
$(CFLAGS) /I$(ROOT)\thirdparty\quickjs /c /Fo$(NS_C89_OBJDIR)\qjs_run.obj $(PORT)\test\qjs_run.c
<<

# /STACK: QuickJS's parser recurses deeply; the default 1 MB is too little
# for some of the tests.
$(OUTDIR)\qjs_run.exe: $(NS_C89_OBJDIR)\qjs_run.obj $(OUTDIR)\lib\quickjs.lib \
		$(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NS_C89_OBJDIR)\qjs_run.lnk
$(LFLAGS_CONSOLE) /stack:8388608 /out:$(OUTDIR)\qjs_run.exe
$(NS_C89_OBJDIR)\qjs_run.obj
$(OUTDIR)\lib\quickjs.lib
$(OUTDIR)\lib\ns_c89.lib
<<

qjs_test: $(OUTDIR)\qjs_run.exe

# t262_run: the test262 host (port/test/t262_run.c, driven by
# port/tools/t262.py). Stack as for qjs_run, plus room for the 4 MB the
# runner lets QuickJS use.
$(NS_C89_OBJDIR)\t262_run.obj: $(PORT)\test\t262_run.c $(ROOT)\thirdparty\quickjs\quickjs.h
	$(CC) @<<$(NS_C89_OBJDIR)\t262_run.rsp
$(CFLAGS) /I$(ROOT)\thirdparty\quickjs /c /Fo$(NS_C89_OBJDIR)\t262_run.obj $(PORT)\test\t262_run.c
<<

$(OUTDIR)\t262_run.exe: $(NS_C89_OBJDIR)\t262_run.obj $(OUTDIR)\lib\quickjs.lib \
		$(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NS_C89_OBJDIR)\t262_run.lnk
$(LFLAGS_CONSOLE) /stack:16777216 /out:$(OUTDIR)\t262_run.exe
$(NS_C89_OBJDIR)\t262_run.obj
$(OUTDIR)\lib\quickjs.lib
$(OUTDIR)\lib\ns_c89.lib
<<

t262_test: $(OUTDIR)\t262_run.exe

# wasm3_repl: wasm3's spec-test repl in C89 (port/test/wasm3_repl.c), for
# wasm3/test/run-spec-test.py --exec "...\wasm3_repl.exe --spec-repl".
# Same flags as the library (WASM3_CFLAGS), so the configuration matches.
$(NS_C89_OBJDIR)\wasm3_repl.obj: $(PORT)\test\wasm3_repl.c $(ROOT)\thirdparty\wasm3\source\wasm3.h
	$(CC) @<<$(NS_C89_OBJDIR)\wasm3_repl.rsp
$(WASM3_CFLAGS) /I$(ROOT)\thirdparty\wasm3\platforms\app /c /Fo$(NS_C89_OBJDIR)\wasm3_repl.obj $(PORT)\test\wasm3_repl.c
<<

$(OUTDIR)\wasm3_repl.exe: $(NS_C89_OBJDIR)\wasm3_repl.obj $(WASM3_LIBS) \
		$(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NS_C89_OBJDIR)\wasm3_repl.lnk
$(LFLAGS_CONSOLE) /stack:4194304 /out:$(OUTDIR)\wasm3_repl.exe
$(NS_C89_OBJDIR)\wasm3_repl.obj
$(WASM3_LIBS)
$(OUTDIR)\lib\ns_c89.lib
<<

wasm3_test: $(OUTDIR)\wasm3_repl.exe

# svg2mvg: libsvgtiny's own test program (libsvgtiny\test\svg2mvg.c),
# built against the port's libraries for port\tools\run_svg_tests.sh.
$(NS_C89_OBJDIR)\svg2mvg.obj: $(ROOT)\core\libsvgtiny\test\svg2mvg.c
	$(CC) @<<$(NS_C89_OBJDIR)\svg2mvg.rsp
$(CFLAGS) /I$(ROOT)\core\libsvgtiny\include /I$(PORT)\include\posix /c /Fo$(NS_C89_OBJDIR)\svg2mvg.obj $(ROOT)\core\libsvgtiny\test\svg2mvg.c
<<

$(OUTDIR)\svg2mvg.exe: $(NS_C89_OBJDIR)\svg2mvg.obj \
		$(LIBSVGTINY_LIBS) \
		$(LIBDOM_XML_LIBS) \
		$(LIBEXPAT_LIBS) \
		$(LIBDOM_LIBS) \
		$(LIBPARSERUTILS_LIBS) \
		$(LIBWAPCAPLET_LIBS) \
		$(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NS_C89_OBJDIR)\svg2mvg.lnk
$(LFLAGS_CONSOLE) /out:$(OUTDIR)\svg2mvg.exe
$(NS_C89_OBJDIR)\svg2mvg.obj
$(LIBSVGTINY_LIBS)
$(LIBDOM_XML_LIBS)
$(LIBEXPAT_LIBS)
$(LIBDOM_LIBS)
$(LIBPARSERUTILS_LIBS)
$(LIBWAPCAPLET_LIBS)
$(OUTDIR)\lib\ns_c89.lib
<<

svg_test: $(OUTDIR)\svg2mvg.exe

# tls_session_test: nstls (tls/win32) against real servers; see the
# source for usage. Built by `tests`, not run by `check` (it needs
# servers).
$(NS_C89_OBJDIR)\tls_session_test.obj: $(PORT)\test\tls_session_test.c \
		$(ROOT)\thirdparty\tls\win32\nstls.h
	$(CC) @<<$(NS_C89_OBJDIR)\tls_session_test.rsp
$(CFLAGS) /I$(ROOT)\thirdparty\tls\win32 /c /Fo$(NS_C89_OBJDIR)\tls_session_test.obj $(PORT)\test\tls_session_test.c
<<

$(OUTDIR)\tls_session_test.exe: $(NS_C89_OBJDIR)\tls_session_test.obj \
		$(TLS_CORE_LINK_LIBS) $(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NS_C89_OBJDIR)\tls_session_test.lnk
$(LFLAGS_CONSOLE) /out:$(OUTDIR)\tls_session_test.exe
$(NS_C89_OBJDIR)\tls_session_test.obj
$(TLS_CORE_LINK_LIBS)
$(OUTDIR)\lib\ns_c89.lib
kernel32.lib user32.lib wsock32.lib
<<

tls_test: $(OUTDIR)\tls_session_test.exe

tests: $(OUTDIR)\tls_session_test.exe

# Image decode tests: the libraries' own test decoders, in C89, so their
# outputs can be compared with libnsgif's and libnsbmp's reference images
# (port/tools/run_img_tests.sh). Built by `tests` and `img_test`.
$(NS_C89_OBJDIR)\test_nsgif_dec.obj: $(PORT)\test\test_nsgif_dec.c
	$(CC) @<<$(NS_C89_OBJDIR)\test_nsgif_dec.rsp
$(CFLAGS) /I$(ROOT)\core\libnsgif\include /c /Fo$(NS_C89_OBJDIR)\test_nsgif_dec.obj $(PORT)\test\test_nsgif_dec.c
<<

$(OUTDIR)\test_nsgif_dec.exe: $(NS_C89_OBJDIR)\test_nsgif_dec.obj \
		$(LIBNSGIF_LIBS) $(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NS_C89_OBJDIR)\test_nsgif_dec.lnk
$(LFLAGS_CONSOLE) /out:$(OUTDIR)\test_nsgif_dec.exe
$(NS_C89_OBJDIR)\test_nsgif_dec.obj
$(LIBNSGIF_LIBS)
$(OUTDIR)\lib\ns_c89.lib
<<

$(NS_C89_OBJDIR)\test_nsbmp_decode_bmp.obj: $(PORT)\test\test_nsbmp_decode_bmp.c
	$(CC) @<<$(NS_C89_OBJDIR)\test_nsbmp_decode_bmp.rsp
$(CFLAGS) /I$(ROOT)\core\libnsbmp\include /c /Fo$(NS_C89_OBJDIR)\test_nsbmp_decode_bmp.obj $(PORT)\test\test_nsbmp_decode_bmp.c
<<

$(OUTDIR)\test_nsbmp_decode_bmp.exe: $(NS_C89_OBJDIR)\test_nsbmp_decode_bmp.obj \
		$(LIBNSBMP_LIBS) $(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NS_C89_OBJDIR)\test_nsbmp_decode_bmp.lnk
$(LFLAGS_CONSOLE) /out:$(OUTDIR)\test_nsbmp_decode_bmp.exe
$(NS_C89_OBJDIR)\test_nsbmp_decode_bmp.obj
$(LIBNSBMP_LIBS)
$(OUTDIR)\lib\ns_c89.lib
<<

$(NS_C89_OBJDIR)\test_nsbmp_decode_ico.obj: $(PORT)\test\test_nsbmp_decode_ico.c
	$(CC) @<<$(NS_C89_OBJDIR)\test_nsbmp_decode_ico.rsp
$(CFLAGS) /I$(ROOT)\core\libnsbmp\include /c /Fo$(NS_C89_OBJDIR)\test_nsbmp_decode_ico.obj $(PORT)\test\test_nsbmp_decode_ico.c
<<

$(OUTDIR)\test_nsbmp_decode_ico.exe: $(NS_C89_OBJDIR)\test_nsbmp_decode_ico.obj \
		$(LIBNSBMP_LIBS) $(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NS_C89_OBJDIR)\test_nsbmp_decode_ico.lnk
$(LFLAGS_CONSOLE) /out:$(OUTDIR)\test_nsbmp_decode_ico.exe
$(NS_C89_OBJDIR)\test_nsbmp_decode_ico.obj
$(LIBNSBMP_LIBS)
$(OUTDIR)\lib\ns_c89.lib
<<

img_test: $(OUTDIR)\test_nsgif_dec.exe $(OUTDIR)\test_nsbmp_decode_bmp.exe \
		$(OUTDIR)\test_nsbmp_decode_ico.exe

tests: img_test

# JPEG XL decode test: the jxldec component on its own, writing PPM/PAM
# for port/tools/run_jxl_tests.py.  Built by `tests` and `jxl_test`.
$(NS_C89_OBJDIR)\test_jxl_dec.obj: $(PORT)\test\test_jxl_dec.c
	$(CC) @<<$(NS_C89_OBJDIR)\test_jxl_dec.rsp
$(JXLDEC_CFLAGS) /c /Fo$(NS_C89_OBJDIR)\test_jxl_dec.obj $(PORT)\test\test_jxl_dec.c
<<

$(OUTDIR)\test_jxl_dec.exe: $(NS_C89_OBJDIR)\test_jxl_dec.obj \
		$(JXLDEC_LIBS) $(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NS_C89_OBJDIR)\test_jxl_dec.lnk
$(LFLAGS_CONSOLE) /out:$(OUTDIR)\test_jxl_dec.exe
$(NS_C89_OBJDIR)\test_jxl_dec.obj
$(JXLDEC_LIBS)
$(OUTDIR)\lib\ns_c89.lib
<<

jxl_test: $(OUTDIR)\test_jxl_dec.exe

tests: jxl_test

# AVIF decode test: libavif + dav1d on their own, writing PAM or raw planes
# for port/tools/run_avif_tests.py.  Built by `tests` and `avif_test`.
$(NS_C89_OBJDIR)\test_avif_dec.obj: $(PORT)\test\test_avif_dec.c
	$(CC) @<<$(NS_C89_OBJDIR)\test_avif_dec.rsp
$(LIBAVIF_CFLAGS) /c /Fo$(NS_C89_OBJDIR)\test_avif_dec.obj $(PORT)\test\test_avif_dec.c
<<

$(OUTDIR)\test_avif_dec.exe: $(NS_C89_OBJDIR)\test_avif_dec.obj \
		$(LIBAVIF_LINK_LIBS) $(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NS_C89_OBJDIR)\test_avif_dec.lnk
$(LFLAGS_CONSOLE) /out:$(OUTDIR)\test_avif_dec.exe
$(NS_C89_OBJDIR)\test_avif_dec.obj
$(LIBAVIF_LINK_LIBS)
$(OUTDIR)\lib\ns_c89.lib
<<

avif_test: $(OUTDIR)\test_avif_dec.exe

# Audio decode test: nsaudio.c and its libraries linked in (not through
# lbaudio.dll), for port/tools/run_audio_tests.py.  Built by `tests` and
# `audio_test`.
$(NS_C89_OBJDIR)\test_audio_dec.obj: $(PORT)\test\test_audio_dec.c $(PORT)\include\nsaudio.h
	$(CC) @<<$(NS_C89_OBJDIR)\test_audio_dec.rsp
$(NSAUDIO_CFLAGS) /c /Fo$(NS_C89_OBJDIR)\test_audio_dec.obj $(PORT)\test\test_audio_dec.c
<<

$(OUTDIR)\test_audio_dec.exe: $(NS_C89_OBJDIR)\test_audio_dec.obj \
		$(NSAUDIO_LINK_LIBS) $(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NS_C89_OBJDIR)\test_audio_dec.lnk
$(LFLAGS_CONSOLE) /out:$(OUTDIR)\test_audio_dec.exe
$(NS_C89_OBJDIR)\test_audio_dec.obj
$(NSAUDIO_LINK_LIBS)
$(OUTDIR)\lib\ns_c89.lib
<<

audio_test: $(OUTDIR)\test_audio_dec.exe

# Video decode test: nsvideo.c and its backends linked in, for
# port/tools/run_video_tests.py.  Built by `tests` and `video_test`.  It
# needs only nsvideo.h: $(NSVIDEO_CFLAGS) on one response-file line is too
# long for MSVC 4.1's cl (MIPS lost part of the /Fo path).
$(NS_C89_OBJDIR)\test_video_dec.obj: $(PORT)\test\test_video_dec.c $(PORT)\include\nsvideo.h
	$(CC) @<<$(NS_C89_OBJDIR)\test_video_dec.rsp
$(CFLAGS) /I$(PORT)\include $(NS_CODEC_CFLAGS) /c /Fo$(NS_C89_OBJDIR)\test_video_dec.obj $(PORT)\test\test_video_dec.c
<<

# nsmpeg2's libraries are linked too: a static build calls them directly;
# otherwise nsv_mpeg2.c loads lbmpeg2.dll from the output directory
$(OUTDIR)\test_video_dec.exe: $(NS_C89_OBJDIR)\test_video_dec.obj \
		$(NSVIDEO_LINK_LIBS) $(NSMPEG2_LINK_LIBS) $(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NS_C89_OBJDIR)\test_video_dec.lnk
$(LFLAGS_CONSOLE) /out:$(OUTDIR)\test_video_dec.exe
$(NS_C89_OBJDIR)\test_video_dec.obj
$(NSVIDEO_LINK_LIBS)
$(NSMPEG2_LINK_LIBS)
$(OUTDIR)\lib\ns_c89.lib
<<

!IF "$(STATIC)" == "1"
video_test: $(OUTDIR)\test_video_dec.exe
!ELSE
video_test: $(OUTDIR)\test_video_dec.exe $(OUTDIR)\lbmpeg2.dll
!ENDIF

tests: avif_test audio_test video_test
