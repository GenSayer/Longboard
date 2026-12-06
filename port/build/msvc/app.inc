# app.inc - longboard.exe, the win32legacy frontend program.
# Included by netsurf.mak; see config.mak for the macros it relies on.
# Response files are named inline files; see genmak.py for why.
#
# The resources come from port\generated\win32legacy, which
# port\tools\genres.py stages from the frontend's res directory (resolving
# git symlinks, converting bitmaps for NT 3.51 and Windows 95, splitting
# the messages); re-run it after changing them.

APP_OBJDIR=$(OUTDIR)\obj\netsurf-app
!IF [if not exist $(APP_OBJDIR)\nul mkdir $(APP_OBJDIR)]
!ENDIF

APP_RESDIR=$(PORT)\generated\win32legacy\res

# rc finds the files the script names relative to the current directory,
# so it runs from inside the staged res directory (as LIB does in the
# component rules, NMAKE keeps the cd for the commands that follow).
$(APP_OBJDIR)\netsurf.res: $(APP_RESDIR)\resource.rc \
		$(PORT)\generated\win32legacy\resourceid.h
	cd "$(MAKEDIR)"
	cd $(APP_RESDIR)
	$(RC) /r /fo"$(MAKEDIR)\$(APP_OBJDIR)\netsurf.res" resource.rc
	cd "$(MAKEDIR)"

# Windows' own libraries: only DLLs that NT 3.51 and Windows 95 have
# (wsock32 rather than ws2_32; comctl32 calls past 4.00 are looked up at
# run time by the code that uses them).
APP_SYSLIBS=kernel32.lib user32.lib gdi32.lib comctl32.lib comdlg32.lib \
	advapi32.lib shell32.lib wsock32.lib

# The decoders most pages do not need are DLLs next to longboard.exe, each
# behind three functions of its own (port\include\nsavif.h, nsjxl.h,
# nswebp.h): lbavif.dll (dav1d + libavif), lbjxl.dll (jxldec), lbwebp.dll
# (libwebp), and lbaudio.dll (port\include\nsaudio.h: dr_wav, dr_flac,
# libmad, libvorbis, libopus; its sources are the nsaudio component, so
# c89lint checks them) and lbvideo.dll (port\include\nsvideo.h: pl_mpeg,
# libtheora, libvpx, nestegg, minimp4, dav1d, with libvorbis and libopus for
# the sound; the nsvideo component), which loads lbmpeg2.dll (libmpeg2,
# GPL, so a DLL of its own; port\include\nsmpeg2.h) for MPEG-2 pictures
# when it is there.  longboard.exe checks at startup that
# the file is there and loads it the first time a file of that type is
# decoded (port\include\nsdll.h); without it, that format is simply missing.
# Each DLL has its own static C library: the interfaces pass no
# allocations across.  STATIC=1 (config.mak) links the same wrapper
# objects and libraries into longboard.exe instead and builds no DLLs.
NSAVIF_OBJDIR=$(OUTDIR)\obj\nsavif
!IF [if not exist $(NSAVIF_OBJDIR)\nul mkdir $(NSAVIF_OBJDIR)]
!ENDIF
NSJXL_OBJDIR=$(OUTDIR)\obj\nsjxl
!IF [if not exist $(NSJXL_OBJDIR)\nul mkdir $(NSJXL_OBJDIR)]
!ENDIF
NSWEBP_OBJDIR=$(OUTDIR)\obj\nswebp
!IF [if not exist $(NSWEBP_OBJDIR)\nul mkdir $(NSWEBP_OBJDIR)]
!ENDIF

$(NSAVIF_OBJDIR)\nsavif.obj: $(PORT)\src\nsavif\nsavif.c $(PORT)\include\nsavif.h
	$(CC) @<<$(NSAVIF_OBJDIR)\nsavif.rsp
$(LIBAVIF_CFLAGS) /c /Fo$(NSAVIF_OBJDIR)\nsavif.obj $(PORT)\src\nsavif\nsavif.c
<<

$(NSJXL_OBJDIR)\nsjxl.obj: $(PORT)\src\nsjxl\nsjxl.c $(PORT)\include\nsjxl.h
	$(CC) @<<$(NSJXL_OBJDIR)\nsjxl.rsp
$(JXLDEC_CFLAGS) /c /Fo$(NSJXL_OBJDIR)\nsjxl.obj $(PORT)\src\nsjxl\nsjxl.c
<<

$(NSWEBP_OBJDIR)\nswebp.obj: $(PORT)\src\nswebp\nswebp.c $(PORT)\include\nswebp.h
	$(CC) @<<$(NSWEBP_OBJDIR)\nswebp.rsp
$(LIBWEBP_CFLAGS) /I$(PORT)\stage\include /c /Fo$(NSWEBP_OBJDIR)\nswebp.obj $(PORT)\src\nswebp\nswebp.c
<<

NSAVIF_PARTS=$(NSAVIF_OBJDIR)\nsavif.obj $(LIBAVIF_LINK_LIBS)
NSJXL_PARTS=$(NSJXL_OBJDIR)\nsjxl.obj $(JXLDEC_LINK_LIBS)
NSWEBP_PARTS=$(NSWEBP_OBJDIR)\nswebp.obj $(LIBWEBP_LINK_LIBS)
# the object goes in by name as well as in nsaudio.lib: see the note on
# main.obj at longboard.exe below
NSAUDIO_PARTS=$(NSAUDIO_OBJDIR)\port_src_nsaudio_nsaudio.obj $(NSAUDIO_LINK_LIBS)
NSVIDEO_PARTS=$(NSVIDEO_OBJDIR)\port_src_nsvideo_nsvideo.obj $(NSVIDEO_LINK_LIBS)
NSMPEG2_PARTS=$(NSMPEG2_OBJDIR)\port_src_nsmpeg2_nsmpeg2.obj $(NSMPEG2_LINK_LIBS)

!IF "$(STATIC)" == "1"
CODEC_EXE_PARTS=$(NSAVIF_PARTS) $(NSJXL_PARTS) $(NSWEBP_PARTS) $(NSAUDIO_PARTS) \
	$(NSVIDEO_PARTS) $(NSMPEG2_PARTS)
CODEC_DLLS=
!ELSE
CODEC_EXE_PARTS=
CODEC_DLLS=$(OUTDIR)\lbavif.dll $(OUTDIR)\lbjxl.dll $(OUTDIR)\lbwebp.dll \
	$(OUTDIR)\lbaudio.dll $(OUTDIR)\lbvideo.dll $(OUTDIR)\lbmpeg2.dll
!ENDIF

$(OUTDIR)\lbavif.dll: $(NSAVIF_PARTS) $(PORT)\src\nsavif\nsavif.def \
		$(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NSAVIF_OBJDIR)\nsavif.lnk
$(LFLAGS_WINDOWS) /dll /out:$(OUTDIR)\lbavif.dll /map:$(OUTDIR)\lbavif.map
/def:$(PORT)\src\nsavif\nsavif.def /implib:$(NSAVIF_OBJDIR)\nsavif.lib
$(NSAVIF_PARTS)
$(OUTDIR)\lib\ns_c89.lib
kernel32.lib
<<

$(OUTDIR)\lbjxl.dll: $(NSJXL_PARTS) $(PORT)\src\nsjxl\nsjxl.def \
		$(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NSJXL_OBJDIR)\nsjxl.lnk
$(LFLAGS_WINDOWS) /dll /out:$(OUTDIR)\lbjxl.dll /map:$(OUTDIR)\lbjxl.map
/def:$(PORT)\src\nsjxl\nsjxl.def /implib:$(NSJXL_OBJDIR)\nsjxl.lib
$(NSJXL_PARTS)
$(OUTDIR)\lib\ns_c89.lib
kernel32.lib
<<

$(OUTDIR)\lbwebp.dll: $(NSWEBP_PARTS) $(PORT)\src\nswebp\nswebp.def \
		$(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NSWEBP_OBJDIR)\nswebp.lnk
$(LFLAGS_WINDOWS) /dll /out:$(OUTDIR)\lbwebp.dll /map:$(OUTDIR)\lbwebp.map
/def:$(PORT)\src\nswebp\nswebp.def /implib:$(NSWEBP_OBJDIR)\nswebp.lib
$(NSWEBP_PARTS)
$(OUTDIR)\lib\ns_c89.lib
kernel32.lib
<<

$(OUTDIR)\lbaudio.dll: $(NSAUDIO_PARTS) $(PORT)\src\nsaudio\nsaudio.def \
		$(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NSAUDIO_OBJDIR)\nsaudio.lnk
$(LFLAGS_WINDOWS) /dll /out:$(OUTDIR)\lbaudio.dll /map:$(OUTDIR)\lbaudio.map
/def:$(PORT)\src\nsaudio\nsaudio.def /implib:$(NSAUDIO_OBJDIR)\nsaudio_dll.lib
$(NSAUDIO_PARTS)
$(OUTDIR)\lib\ns_c89.lib
kernel32.lib
<<

$(OUTDIR)\lbvideo.dll: $(NSVIDEO_PARTS) $(PORT)\src\nsvideo\nsvideo.def \
		$(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NSVIDEO_OBJDIR)\nsvideo.lnk
$(LFLAGS_WINDOWS) /dll /out:$(OUTDIR)\lbvideo.dll /map:$(OUTDIR)\lbvideo.map
/def:$(PORT)\src\nsvideo\nsvideo.def /implib:$(NSVIDEO_OBJDIR)\nsvideo_dll.lib
$(NSVIDEO_PARTS)
$(OUTDIR)\lib\ns_c89.lib
kernel32.lib
<<

$(OUTDIR)\lbmpeg2.dll: $(NSMPEG2_PARTS) $(PORT)\src\nsmpeg2\nsmpeg2.def \
		$(OUTDIR)\lib\ns_c89.lib
	$(LINKEXE) @<<$(NSMPEG2_OBJDIR)\nsmpeg2.lnk
$(LFLAGS_WINDOWS) /dll /out:$(OUTDIR)\lbmpeg2.dll /map:$(OUTDIR)\lbmpeg2.map
/def:$(PORT)\src\nsmpeg2\nsmpeg2.def /implib:$(NSMPEG2_OBJDIR)\nsmpeg2_dll.lib
$(NSMPEG2_PARTS)
$(OUTDIR)\lib\ns_c89.lib
kernel32.lib
<<

# /stack: 8 MB reserved (committed only as used). QuickJS's recursion
# guard is sized from what is really there (qjs_port_stack_room), less
# 1 MB for native frames; the 1 MB default let deep scripts overflow it.
# main.obj (WinMain) goes in as an object: with only libraries on the
# line, LINK has read no object's /MT default-library record (libcmt)
# when it looks for the entry point, WinMainCRTStartup.
$(OUTDIR)\longboard.exe: $(NETSURF_WIN32LEGACY_LINK_LIBS) $(CODEC_EXE_PARTS) \
		$(OUTDIR)\lib\ns_c89.lib $(APP_OBJDIR)\netsurf.res
	$(LINKEXE) @<<$(APP_OBJDIR)\netsurf.lnk
$(LFLAGS_WINDOWS) /out:$(OUTDIR)\longboard.exe /map:$(OUTDIR)\longboard.map
/stack:8388608
$(NETSURF_WIN32LEGACY_OBJDIR)\main.obj
$(APP_OBJDIR)\netsurf.res
$(NETSURF_WIN32LEGACY_LINK_LIBS)
$(CODEC_EXE_PARTS)
$(OUTDIR)\lib\ns_c89.lib
$(APP_SYSLIBS)
<<

# the codec DLLs alone (nothing to link in a STATIC=1 build)
codecs: ns_c89 dav1d libavif jxldec libwebp libogg libvorbis opus libmad \
		dr_libs nsaudio nsvideo libmpeg2 nsmpeg2 $(CODEC_EXE_PARTS) \
		$(CODEC_DLLS)
nsavif: codecs

netsurf: ns_c89 $(READY_COMPONENTS) netsurf-win32legacy codecs \
		$(OUTDIR)\longboard.exe

clean_netsurf:
	if exist $(APP_OBJDIR)\netsurf.res del $(APP_OBJDIR)\netsurf.res
	if exist $(OUTDIR)\longboard.exe del $(OUTDIR)\longboard.exe
	if exist $(NSAVIF_OBJDIR)\nsavif.obj del $(NSAVIF_OBJDIR)\nsavif.obj
	if exist $(OUTDIR)\lbavif.dll del $(OUTDIR)\lbavif.dll
	if exist $(NSJXL_OBJDIR)\nsjxl.obj del $(NSJXL_OBJDIR)\nsjxl.obj
	if exist $(OUTDIR)\lbjxl.dll del $(OUTDIR)\lbjxl.dll
	if exist $(NSWEBP_OBJDIR)\nswebp.obj del $(NSWEBP_OBJDIR)\nswebp.obj
	if exist $(OUTDIR)\lbwebp.dll del $(OUTDIR)\lbwebp.dll
	if exist $(OUTDIR)\lbaudio.dll del $(OUTDIR)\lbaudio.dll
	if exist $(OUTDIR)\lbvideo.dll del $(OUTDIR)\lbvideo.dll
	if exist $(OUTDIR)\lbmpeg2.dll del $(OUTDIR)\lbmpeg2.dll
