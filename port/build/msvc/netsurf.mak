# netsurf.mak - top-level NMAKE file for the legacy-Windows port.
#
# Normally driven by build.cmd at the top of the tree.  To use it directly
# (for example on a Windows 9x build host, where .cmd files do not run),
# from port\build\msvc with the Visual C++ environment set:
#
#   nmake /f netsurf.mak CPU=i386 [DEBUG=1] [STATIC=1] [QJSOPT=0|1] [target]
#
# Targets:
#   all          ns_c89, every component marked ready, and longboard.exe
#                (default)
#   everything   every component, ready or not, to see what the compiler
#                makes of the ones still being ported, and longboard.exe
#   <component>  one component, e.g. libwapcaplet (names as in
#                port\tools\components.json)
#   netsurf      longboard.exe alone (with what it links), the win32legacy
#                frontend program
#   tests        the test programs
#   check        build and run them (host CPU only)
#   clean        delete this CPU's objects, libraries and programs
#
# The per-component rules live in gen\*.inc, written by
# port\tools\genmak.py from port\tools\components.json.  Re-run that after
# adding or removing source files; the build host itself does not need
# Python.

all:

!INCLUDE config.mak
# gen first: port.inc's test programs link through its $(X_LIBS) macros
!INCLUDE gen\components.inc
!INCLUDE port.inc
!INCLUDE app.inc

all: ns_c89 $(READY_COMPONENTS) netsurf

everything: ns_c89 $(ALL_COMPONENTS) netsurf

clean: clean_ns_c89 clean_netsurf $(CLEAN_COMPONENTS)
